#include "recorder.h"

#include <cmath>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/display.h>
#include <libavutil/opt.h>
}

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QProcess>
#include <QProcessEnvironment>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "previewitem.h"
#include <QPainter>
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

class CameraTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Material");
        qmlRegisterType<PreviewItem>("Camera", 1, 0, "Preview");
        qmlRegisterUncreatableType<Backend>("Camera", 1, 0, "Backend", "The backend is made in C++.");
    }

    // A directory with no video devices in it, and nowhere real to save.
    static Places emptyPlaces(const QTemporaryDir &dir) {
        Places places;
        places.probe = false;
        // An encoder to record with, as on the phone.
        places.encoder = dir.path() + "/dev/video9";
        places.devices = dir.path() + "/dev";
        places.photos = dir.path() + "/photos";
        places.videos = dir.path() + "/videos";
        // No sensor: a test says how the device is held.
        places.sensor = false;
        QDir().mkpath(places.devices);
        return places;
    }

    void standInCamerasAreListedWithoutADevice() {
        QTemporaryDir dir;
        Places places = emptyPlaces(dir);
        for (const char *name : {"Rear camera", "Front camera"}) {
            CameraInfo camera;
            camera.name = QString::fromLatin1(name);
            camera.front = camera.name.startsWith("Front");
            places.standIns << camera;
        }
        Backend backend(places);
        QCOMPARE(backend.cameras(), QStringList({"Rear camera", "Front camera"}));
        QCOMPARE(backend.problem(), QString());
        // Starting and switching open nothing, so nothing can fail.
        backend.start();
        backend.flip();
        QVERIFY(backend.front());
        QCOMPARE(backend.problem(), QString());
    }

    void withoutACameraItSaysSo() {
        QTemporaryDir dir;
        Backend backend(emptyPlaces(dir));
        QCOMPARE(backend.problem(), QString("nocamera"));
        QVERIFY(backend.cameras().isEmpty());
        // The shutter does nothing rather than failing.
        backend.primaryAction();
        QVERIFY(!backend.busy());
        QVERIFY(!backend.recording());
        QVERIFY(!QDir(dir.path() + "/photos").exists());
    }

    void notEveryVideoDeviceIsACamera() {
        QTemporaryDir dir;
        QDir().mkpath(dir.path() + "/dev");
        QFile plain(dir.path() + "/dev/video0");
        QVERIFY(plain.open(QIODevice::WriteOnly));
        plain.close();
        QVERIFY(findCameras(dir.path() + "/dev").isEmpty());
    }

    void exposureBiasStaysInRange() {
        QTemporaryDir dir;
        Backend backend(emptyPlaces(dir));
        backend.setExposureBias(40);
        QCOMPARE(backend.exposureBias(), 12);
        backend.setExposureBias(-3);
        QCOMPARE(backend.exposureBias(), 0);
    }

    void focusingByHandTurnsAutoFocusOff() {
        QTemporaryDir dir;
        Backend backend(emptyPlaces(dir));
        QVERIFY(backend.autoFocus());
        backend.setFocusPosition(300);
        QVERIFY(!backend.autoFocus());
        QCOMPARE(backend.focusPosition(), 255);
        backend.setLocked(true);
        backend.refocus();
        QVERIFY(backend.autoFocus());
        QVERIFY(!backend.locked());
    }

    // A 4x2 NV12 picture: luma counts up along each line, chroma is neutral,
    // so every pixel is a grey whose level says where it came from.
    static QByteArray ramp() {
        QByteArray data;
        for (int y = 0; y < 2; ++y)
            for (int x = 0; x < 4; ++x)
                data.append(char(10 * y + x));
        data.append(QByteArray(4, char(128)));
        return data;
    }

    void picturesAreTurnedUpright() {
        const QByteArray data = ramp();
        const uchar *bits = reinterpret_cast<const uchar *>(data.constData());
        const QImage plain = toImage(bits, QSize(4, 2), 4, 0, false, 1);
        QCOMPARE(plain.size(), QSize(4, 2));
        QCOMPARE(qRed(plain.pixel(3, 1)), 13);
        // Turned a quarter clockwise, the left column becomes the top row
        // and the bottom line the left column.
        const QImage turned = toImage(bits, QSize(4, 2), 4, 90, false, 1);
        QCOMPARE(turned.size(), QSize(2, 4));
        QCOMPARE(qRed(turned.pixel(1, 0)), 0);
        QCOMPARE(qRed(turned.pixel(0, 0)), 10);
        QCOMPARE(qRed(turned.pixel(0, 3)), 13);
        const QImage back = toImage(bits, QSize(4, 2), 4, 270, false, 1);
        QCOMPARE(qRed(back.pixel(0, 3)), 0);
        QCOMPARE(qRed(back.pixel(1, 0)), 13);
        const QImage over = toImage(bits, QSize(4, 2), 4, 180, false, 1);
        QCOMPARE(qRed(over.pixel(3, 1)), 0);
        // A mirror swaps left and right after the turn.
        const QImage mirrored = toImage(bits, QSize(4, 2), 4, 90, true, 1);
        QCOMPARE(qRed(mirrored.pixel(0, 0)), 0);
        QCOMPARE(qRed(mirrored.pixel(1, 3)), 13);
        QCOMPARE(qRed(toImage(bits, QSize(4, 2), 4, 0, true, 1).pixel(0, 0)), 3);
        // Shrinking takes every second pixel each way.
        const QImage small = toImage(bits, QSize(4, 2), 4, 0, false, 2);
        QCOMPARE(small.size(), QSize(2, 1));
        QCOMPARE(qRed(small.pixel(1, 0)), 2);
    }

    void filesAreNamedByTheirTime() {
        const QDateTime when(QDate(2026, 12, 5), QTime(17, 4, 9));
        QCOMPARE(Backend::stampedName("IMG", "jpg", when), QString("IMG_20261205_170409.jpg"));
    }

    void videoQualitiesFollowTheCamera() {
        CameraInfo camera;
        camera.rateHd = 60;
        camera.rateUhd = 60;
        const QList<VideoQuality> all = Backend::qualitiesFor(camera);
        QCOMPARE(all.size(), 4);
        QCOMPARE(all.last().size, QSize(3840, 2160));
        QCOMPARE(all.last().rate, 60);
        // 4K at 60 is HEVC, as on iOS; the others H.264.
        QVERIFY(all.last().hevc);
        QVERIFY(!all[2].hevc);
        camera.rateUhd = 30;
        QCOMPARE(Backend::qualitiesFor(camera).size(), 3);
        camera.rateUhd = 0;
        camera.rateHd = 30;
        QCOMPARE(Backend::qualitiesFor(camera).size(), 1);
    }

    void theRecorderWritesPicturesAndSoundTogether() {
        // Pictures from a software encoder stand in for the phone's.
        const AVCodec *codec = avcodec_find_encoder_by_name("libx264");
        if (!codec)
            QSKIP("no libx264 to make pictures with");
        AVCodecContext *encoder = avcodec_alloc_context3(codec);
        encoder->width = 64;
        encoder->height = 48;
        encoder->pix_fmt = AV_PIX_FMT_YUV420P;
        encoder->time_base = AVRational{1, 30};
        encoder->gop_size = 10;
        encoder->max_b_frames = 0;
        av_opt_set(encoder->priv_data, "preset", "ultrafast", 0);
        av_opt_set(encoder->priv_data, "tune", "zerolatency", 0);
        QVERIFY(avcodec_open2(encoder, codec, nullptr) >= 0);

        QTemporaryDir dir;
        const QString file = dir.path() + "/out.mp4";
        Recorder recorder;
        QVERIFY(recorder.begin({file, QSize(64, 48), 30, false, 90, true}));
        // The clock starts anywhere: the file's time starts at the first
        // picture. Sound comes in from half a second before it.
        const qint64 origin = 5000000000;
        std::vector<float> tone(441);
        for (size_t i = 0; i < tone.size(); ++i)
            tone[i] = 0.2f * float(std::sin(2 * M_PI * 440 * double(i) / Recorder::soundRate));
        for (int block = -50; block < 200; ++block)
            recorder.sound(tone.data(), tone.size(), origin + qint64(block) * 10000);
        AVFrame *frame = av_frame_alloc();
        AVPacket *packet = av_packet_alloc();
        for (int i = 0; i < 60; ++i) {
            frame->format = AV_PIX_FMT_YUV420P;
            frame->width = 64;
            frame->height = 48;
            QVERIFY(av_frame_get_buffer(frame, 0) >= 0);
            memset(frame->data[0], 16 + i * 3, size_t(frame->linesize[0]) * 48);
            memset(frame->data[1], 128, size_t(frame->linesize[1]) * 24);
            memset(frame->data[2], 128, size_t(frame->linesize[2]) * 24);
            frame->pts = i;
            QVERIFY(avcodec_send_frame(encoder, frame) >= 0);
            av_frame_unref(frame);
            while (avcodec_receive_packet(encoder, packet) == 0) {
                recorder.video(packet->data, size_t(packet->size), origin + packet->pts * 1000000 / 30,
                               packet->flags & AV_PKT_FLAG_KEY);
                av_packet_unref(packet);
            }
            recorder.pump();
        }
        QCOMPARE(recorder.frames(), 60);
        QVERIFY(recorder.end());
        avcodec_free_context(&encoder);
        av_frame_free(&frame);

        // Read back: an ordinary MP4 with both, the sound beginning with
        // the first picture and ending with the last, and the turn
        // written in.
        AVFormatContext *in = nullptr;
        QVERIFY(avformat_open_input(&in, file.toLocal8Bit().constData(), nullptr, nullptr) >= 0);
        QVERIFY(avformat_find_stream_info(in, nullptr) >= 0);
        QCOMPARE(in->nb_streams, 2u);
        const AVStream *pictures = in->streams[0];
        const AVStream *sounds = in->streams[1];
        QCOMPARE(pictures->codecpar->codec_id, AV_CODEC_ID_H264);
        QCOMPARE(sounds->codecpar->codec_id, AV_CODEC_ID_AAC);
        QCOMPARE(sounds->codecpar->sample_rate, 44100);
        QCOMPARE(pictures->nb_frames, 60);
        const double pictureSeconds = pictures->duration * av_q2d(pictures->time_base);
        const double soundSeconds = sounds->duration * av_q2d(sounds->time_base);
        QVERIFY2(qAbs(pictureSeconds - 2.0) < 0.05, qPrintable(QString::number(pictureSeconds)));
        QVERIFY2(qAbs(soundSeconds - 2.0) < 0.1, qPrintable(QString::number(soundSeconds)));
        const AVPacketSideData *turn = av_packet_side_data_get(pictures->codecpar->coded_side_data,
                                                               pictures->codecpar->nb_coded_side_data,
                                                               AV_PKT_DATA_DISPLAYMATRIX);
        QVERIFY(turn);
        QCOMPARE(qRound(av_display_rotation_get(reinterpret_cast<const int32_t *>(turn->data))), -90);
        QCOMPARE(pictures->codecpar->color_range, AVCOL_RANGE_JPEG);
        // The first picture is at the file's beginning, and so is the sound.
        int seen = 0;
        while (av_read_frame(in, packet) == 0 && seen < 2) {
            if (packet->pts * av_q2d(in->streams[packet->stream_index]->time_base) < 0.05)
                ++seen;
            av_packet_unref(packet);
        }
        QCOMPARE(seen, 2);
        av_packet_free(&packet);
        avformat_close_input(&in);
    }

    void theSoundKeepsItsPlace_data() {
        QTest::addColumn<int>("leadMs");
        QTest::newRow("sound from before the first picture") << -500;
        QTest::newRow("sound from after the first picture") << 50;
    }

    void theSoundKeepsItsPlace() {
        QFETCH(int, leadMs);
        const AVCodec *codec = avcodec_find_encoder_by_name("libx264");
        if (!codec)
            QSKIP("no libx264 to make pictures with");
        AVCodecContext *encoder = avcodec_alloc_context3(codec);
        encoder->width = 64;
        encoder->height = 48;
        encoder->pix_fmt = AV_PIX_FMT_YUV420P;
        encoder->time_base = AVRational{1, 30};
        encoder->gop_size = 10;
        encoder->max_b_frames = 0;
        av_opt_set(encoder->priv_data, "preset", "ultrafast", 0);
        av_opt_set(encoder->priv_data, "tune", "zerolatency", 0);
        QVERIFY(avcodec_open2(encoder, codec, nullptr) >= 0);

        QTemporaryDir dir;
        const QString file = dir.path() + "/out.mp4";
        Recorder recorder;
        QVERIFY(recorder.begin({file, QSize(64, 48), 30, false, 0, true}));
        // Silence, but for a clap one second after the first picture.
        const qint64 origin = 7000000000;
        const int clapAt = Recorder::soundRate;
        const int first = leadMs * Recorder::soundRate / 1000;
        std::vector<float> block(441);
        for (int at = first; at < 2 * Recorder::soundRate; at += int(block.size())) {
            for (size_t i = 0; i < block.size(); ++i) {
                const int sample = at + int(i);
                block[i] = sample >= clapAt && sample < clapAt + 2205 ? ((sample / 20) % 2 ? 0.8f : -0.8f) : 0.0f;
            }
            recorder.sound(block.data(), block.size(), origin + qint64(at) * 1000000 / Recorder::soundRate);
        }
        AVFrame *frame = av_frame_alloc();
        AVPacket *packet = av_packet_alloc();
        for (int i = 0; i < 60; ++i) {
            frame->format = AV_PIX_FMT_YUV420P;
            frame->width = 64;
            frame->height = 48;
            QVERIFY(av_frame_get_buffer(frame, 0) >= 0);
            memset(frame->data[0], 16 + i * 3, size_t(frame->linesize[0]) * 48);
            memset(frame->data[1], 128, size_t(frame->linesize[1]) * 24);
            memset(frame->data[2], 128, size_t(frame->linesize[2]) * 24);
            frame->pts = i;
            QVERIFY(avcodec_send_frame(encoder, frame) >= 0);
            av_frame_unref(frame);
            while (avcodec_receive_packet(encoder, packet) == 0) {
                recorder.video(packet->data, size_t(packet->size), origin + packet->pts * 1000000 / 30,
                               packet->flags & AV_PKT_FLAG_KEY);
                av_packet_unref(packet);
            }
            recorder.pump();
        }
        QVERIFY(recorder.end());
        avcodec_free_context(&encoder);

        // Played back, the sound runs on from the file's beginning without
        // a hole, and the clap is where it was made.
        AVFormatContext *in = nullptr;
        QVERIFY(avformat_open_input(&in, file.toLocal8Bit().constData(), nullptr, nullptr) >= 0);
        QVERIFY(avformat_find_stream_info(in, nullptr) >= 0);
        const int sounds = av_find_best_stream(in, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
        QVERIFY(sounds >= 0);
        const AVCodec *reader = avcodec_find_decoder(in->streams[sounds]->codecpar->codec_id);
        AVCodecContext *decoder = avcodec_alloc_context3(reader);
        QVERIFY(avcodec_parameters_to_context(decoder, in->streams[sounds]->codecpar) >= 0);
        decoder->pkt_timebase = in->streams[sounds]->time_base;
        QVERIFY(avcodec_open2(decoder, reader, nullptr) >= 0);
        qint64 next = 0;
        qint64 clap = -1;
        bool more = true;
        while (more) {
            more = av_read_frame(in, packet) == 0;
            if (more && packet->stream_index != sounds) {
                av_packet_unref(packet);
                continue;
            }
            avcodec_send_packet(decoder, more ? packet : nullptr);
            av_packet_unref(packet);
            while (avcodec_receive_frame(decoder, frame) == 0) {
                const qint64 at = av_rescale_q(frame->pts, in->streams[sounds]->time_base,
                                               AVRational{1, Recorder::soundRate});
                QCOMPARE(at, next);
                next = at + frame->nb_samples;
                const float *samples = reinterpret_cast<const float *>(frame->data[0]);
                for (int i = 0; i < frame->nb_samples && clap < 0; ++i) {
                    if (qAbs(samples[i]) > 0.3f)
                        clap = at + i;
                }
                av_frame_unref(frame);
            }
        }
        QVERIFY2(qAbs(clap - clapAt) < Recorder::soundRate / 500, qPrintable(QString::number(clap)));
        avcodec_free_context(&decoder);
        av_frame_free(&frame);
        av_packet_free(&packet);
        avformat_close_input(&in);
    }

    void thePictureLiesAboveTheControlsWhenItFits() {
        QTemporaryDir dir;
        Backend backend(emptyPlaces(dir));
        PreviewItem preview;
        preview.setSource(&backend);
        preview.setWidth(360);
        preview.setHeight(640);
        preview.setInset(120);

        // A photo, three to four, has room above the controls.
        QImage photo(300, 400, QImage::Format_RGB32);
        photo.fill(Qt::gray);
        emit backend.preview(photo);
        QCOMPARE(preview.pictureRect(), QRectF(0, 20, 360, 480));

        // A video, nine to sixteen, fills the window, beneath them too.
        QImage video(90, 160, QImage::Format_RGB32);
        video.fill(Qt::gray);
        emit backend.preview(video);
        QCOMPARE(preview.pictureRect(), QRectF(0, 0, 360, 640));

        // Drawn, the strips the photo leaves are the photo's own colour,
        // dimmed, rather than black.
        emit backend.preview(photo);
        QImage drawn(360, 640, QImage::Format_RGB32);
        drawn.fill(Qt::black);
        QPainter painter(&drawn);
        preview.paint(&painter);
        painter.end();
        QVERIFY(qGray(drawn.pixel(180, 5)) > 40);
        QVERIFY(qGray(drawn.pixel(180, 5)) < qGray(drawn.pixel(180, 300)));
    }

    void aVideoRunsOnUnderTheDesktopsBar() {
        // A phone's screen, 360 by 640, of which the bar takes the top 24.
        QTemporaryDir dir;
        Backend backend(emptyPlaces(dir));
        PreviewItem preview;
        preview.setSource(&backend);
        preview.setWidth(360);
        preview.setHeight(616);
        preview.setInset(120);
        preview.setUnder(24);

        // A video is the screen's shape: it keeps the screen's whole width,
        // and its top lies under the bar.
        QImage video(90, 160, QImage::Format_RGB32);
        video.fill(Qt::gray);
        emit backend.preview(video);
        QCOMPARE(preview.pictureRect(), QRectF(0, -24, 360, 640));

        // A photo has room below the bar and above the controls.
        QImage photo(300, 400, QImage::Format_RGB32);
        photo.fill(Qt::gray);
        emit backend.preview(photo);
        QCOMPARE(preview.pictureRect(), QRectF(0, 8, 360, 480));
    }

    void thePictureLiesBesideTheControlsWhenTheDeviceIsOnItsSide() {
        QTemporaryDir dir;
        Backend backend(emptyPlaces(dir));
        PreviewItem preview;
        preview.setSource(&backend);
        preview.setWidth(640);
        preview.setHeight(360);
        preview.setInset(120);

        // A photo, four to three, has room beside controls on either side.
        QImage photo(400, 300, QImage::Format_RGB32);
        photo.fill(Qt::gray);
        emit backend.preview(photo);
        preview.setInsetEdge(Qt::LeftEdge);
        QCOMPARE(preview.pictureRect(), QRectF(140, 0, 480, 360));
        preview.setInsetEdge(Qt::RightEdge);
        QCOMPARE(preview.pictureRect(), QRectF(20, 0, 480, 360));
    }

    void aTurnedDeviceTurnsItsPictures_data() {
        QTest::addColumn<bool>("front");
        QTest::addColumn<int>("rotation");
        QTest::addColumn<int>("turn");
        QTest::addColumn<int>("upright");
        // The rear sensor needs a quarter turn while the phone is upright,
        // and none once the phone itself has made up for it.
        QTest::newRow("rear upright") << false << 90 << 0 << 90;
        QTest::newRow("rear, turned clockwise") << false << 90 << 90 << 180;
        QTest::newRow("rear, turned back") << false << 90 << 270 << 0;
        QTest::newRow("rear, upside down") << false << 90 << 180 << 270;
        // The front one looks the other way, and sees the turn reversed.
        QTest::newRow("front upright") << true << 270 << 0 << 270;
        QTest::newRow("front, turned clockwise") << true << 270 << 90 << 180;
        QTest::newRow("front, turned back") << true << 270 << 270 << 0;
    }

    void aTurnedDeviceTurnsItsPictures() {
        QFETCH(bool, front);
        QFETCH(int, rotation);
        QFETCH(int, turn);
        CameraInfo camera;
        camera.front = front;
        camera.rotation = rotation;
        QTEST(uprightTurn(camera, turn), "upright");
    }

    void theSensorsWordsAreTurns() {
        QCOMPARE(DeviceOrientation::turnOf("normal"), 0);
        QCOMPARE(DeviceOrientation::turnOf("left-up"), 90);
        QCOMPARE(DeviceOrientation::turnOf("bottom-up"), 180);
        QCOMPARE(DeviceOrientation::turnOf("right-up"), 270);
        // Lying flat says nothing about a turn.
        QCOMPARE(DeviceOrientation::turnOf("undefined"), -1);
    }

    void theScreenFollowsTheDeviceOnlyWhenTheDesktopTurnsIt() {
        // No sensor, as on a laptop: a wide window is just a wide window.
        QCOMPARE(Backend::screenTurnFor(false, true, 0, 0), 0);
        // The device is turned and the window has gone sideways with it.
        QCOMPARE(Backend::screenTurnFor(true, true, 90, 0), 90);
        QCOMPARE(Backend::screenTurnFor(true, true, 270, 0), 270);
        // Turned, with the window still upright: rotation is locked, or the
        // desktop has not caught up yet.
        QCOMPARE(Backend::screenTurnFor(true, false, 90, 0), 0);
        // Back upright before the desktop turns the window back.
        QCOMPARE(Backend::screenTurnFor(true, true, 0, 270), 270);

        QTemporaryDir dir;
        Backend backend(emptyPlaces(dir));
        QSignalSpy turned(&backend, &Backend::turnChanged);
        backend.setDeviceTurn(90);
        QCOMPARE(backend.deviceTurn(), 90);
        QCOMPARE(backend.screenTurn(), 0);
        backend.setWindowSideways(true);
        QCOMPARE(backend.screenTurn(), 90);
        QCOMPARE(turned.count(), 2);
    }

    void zoomTakesTheMiddleOfTheFrame() {
        QCOMPARE(zoomedPart(QSize(1024, 768), 100), QRect(0, 0, 1024, 768));
        QCOMPARE(zoomedPart(QSize(1024, 768), 200), QRect(256, 192, 512, 384));
        // Always on even pixels, whatever the zoom.
        const QRect odd = zoomedPart(QSize(1024, 768), 130);
        QCOMPARE(odd.x() % 2, 0);
        QCOMPARE(odd.y() % 2, 0);
        QCOMPARE(odd.width() % 2, 0);
        QCOMPARE(odd.height() % 2, 0);

        // A frame dark all over but for a bright middle: zoomed in to the
        // middle, the picture is bright from edge to edge.
        const QSize size(64, 48);
        QByteArray frame(size.width() * size.height() * 3 / 2, char(128));
        for (int y = 0; y < size.height(); ++y) {
            for (int x = 0; x < size.width(); ++x) {
                const bool middle = x >= 16 && x < 48 && y >= 12 && y < 36;
                frame[y * size.width() + x] = char(middle ? 235 : 16);
            }
        }
        const auto *data = reinterpret_cast<const uchar *>(frame.constData());
        const QImage whole = toImage(data, size, size.width(), 0, false, 1);
        QCOMPARE(whole.size(), size);
        QVERIFY(qGray(whole.pixel(2, 2)) < 40);
        const QImage zoomed = toImage(data, size, size.width(), 0, false, 1, zoomedPart(size, 200));
        QCOMPARE(zoomed.size(), QSize(32, 24));
        QVERIFY(qGray(zoomed.pixel(0, 0)) > 200);
        QVERIFY(qGray(zoomed.pixel(31, 23)) > 200);
        // Turned, the crop is the same part of the scene.
        const QImage turned = toImage(data, size, size.width(), 90, false, 1, zoomedPart(size, 200));
        QCOMPARE(turned.size(), QSize(24, 32));
        QVERIFY(qGray(turned.pixel(0, 0)) > 200);

        // The camera takes what it can of a zoom; the rest is cropped.
        QCOMPARE(cameraZoom(150, 219), 150);
        QCOMPARE(cameraZoom(400, 219), 219);
        QCOMPARE(cameraZoom(400, 0), 100);
        QCOMPARE(cameraZoom(50, 219), 100);

        // The backend keeps the zoom within what a photo can be cropped to,
        // and a video is zoomed only as far as its camera zooms.
        QTemporaryDir dir;
        Backend backend(emptyPlaces(dir));
        backend.setZoom(2.5);
        QCOMPARE(backend.zoom(), 2.5);
        backend.setZoom(40);
        QCOMPARE(backend.zoom(), Backend::maxZoom);
        backend.setZoom(0.2);
        QCOMPARE(backend.zoom(), 1.0);
        backend.setZoom(3);
        backend.setVideoMode(true);
        QVERIFY(!backend.canZoom());
        backend.setZoom(3);
        QCOMPARE(backend.zoom(), 1.0);
        backend.cameraZooms(219);
        QVERIFY(backend.canZoom());
        backend.setZoom(3);
        QCOMPARE(backend.zoom(), 2.19);
        backend.cameraZooms(110);
        QCOMPARE(backend.zoom(), 1.1);
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void helpAndVersionNeedNoDisplay() {
        // The binary beside the tests, with every way to a display taken away.
        const QString binary = QCoreApplication::applicationDirPath() + "/camera";
        QVERIFY2(QFile::exists(binary), qPrintable(binary));
        QProcessEnvironment bare = QProcessEnvironment::systemEnvironment();
        for (const char *name : {"WAYLAND_DISPLAY", "DISPLAY", "QT_QPA_PLATFORM"})
            bare.remove(name);
        const auto run = [&](const QStringList &arguments, QByteArray *out, QByteArray *err) {
            QProcess process;
            process.setProcessEnvironment(bare);
            process.start(binary, arguments);
            if (!process.waitForFinished(10000))
                return -1;
            *out = process.readAllStandardOutput();
            *err = process.readAllStandardError();
            return process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
        };
        QByteArray out, err;
        QCOMPARE(run({"--version"}, &out, &err), 0);
        QVERIFY2(out.startsWith("camera "), out.constData());
        QCOMPARE(run({"--help"}, &out, &err), 0);
        QVERIFY(out.contains("Usage: camera"));
        QCOMPARE(run({"--nonsense"}, &out, &err), 1);
        QVERIFY(err.contains("unknown argument --nonsense"));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(emptyPlaces(dir));

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // With no camera the window says so, and the shutter is dimmed.
        auto *problem = item(window->contentItem(), "problem");
        QVERIFY(problem);
        QVERIFY(problem->property("visible").toBool());
        QCOMPARE(problem->property("text").toString(), QString("No camera found"));
        auto *shutter = item(window->contentItem(), "shutter");
        QVERIFY(shutter);
        QVERIFY(shutter->property("opacity").toReal() < 1.0);

        // The keyboard reaches the backend: V switches to video and back.
        QTest::keyClick(window, Qt::Key_V);
        QVERIFY(backend.videoMode());
        QTest::keyClick(window, Qt::Key_V);
        QVERIFY(!backend.videoMode());
        QTest::keyClick(window, Qt::Key_Up);
        QCOMPARE(backend.exposureBias(), 7);
        auto *bias = item(window->contentItem(), "biasLabel");
        QVERIFY(bias);
        QCOMPARE(bias->property("text").toString(), QString("+0.3"));
        QTest::keyClick(window, Qt::Key_L);
        QVERIFY(backend.locked());

        // The caption reads on the accent: black on the fallback yellow.
        auto *button = item(window->contentItem(), "autoFocus");
        QVERIFY(button);
        QVERIFY(button->property("on").toBool());
        QCOMPARE(button->property("color").value<QColor>(), theme.accent());

        // A tap on a control stays there: the viewfinder beneath neither
        // focuses nor shows its ring. A tap on the viewfinder does.
        auto *ring = item(window->contentItem(), "focusRing");
        QVERIFY(ring);
        for (const char *name : {"videoMode", "autoFocus"}) {
            auto *control = item(window->contentItem(), name);
            QVERIFY(control);
            QTest::mouseClick(window, Qt::LeftButton, {}, control->mapToScene(QPointF(control->width() / 2,
                                                                                   control->height() / 2)).toPoint());
            QTest::qWait(150);
            QCOMPARE(ring->property("opacity").toReal(), 0.0);
        }
        QVERIFY(backend.videoMode());
        QVERIFY(!backend.autoFocus());
        QTest::mouseClick(window, Qt::LeftButton, {}, QPoint(window->width() / 2, window->height() / 4));
        QTRY_VERIFY(ring->property("opacity").toReal() > 0.0);

        // The keyboard zooms a photo, and the lens in use says how far.
        QTest::keyClick(window, Qt::Key_V);
        QVERIFY(!backend.videoMode());
        QTest::keyClick(window, Qt::Key_Plus);
        QCOMPARE(backend.zoom(), 1.25);
        QTest::keyClick(window, Qt::Key_Minus);
        QCOMPARE(backend.zoom(), 1.0);

        // Held on its side with the desktop following, the controls keep
        // their place on the device: the deck turns with the screen, and
        // the controls lie along the window's side.
        auto *deck = item(window->contentItem(), "deck");
        auto *preview = item(window->contentItem(), "preview");
        QVERIFY(deck && preview);
        QCOMPARE(deck->rotation(), 0.0);
        QCOMPARE(preview->property("insetEdge").toInt(), int(Qt::BottomEdge));
        const QSize upright = window->size();
        backend.setDeviceTurn(90);
        window->resize(upright.transposed());
        QTRY_COMPARE(backend.screenTurn(), 90);
        QCOMPARE(deck->rotation(), 90.0);
        QCOMPARE(preview->property("insetEdge").toInt(), int(Qt::LeftEdge));
        QCOMPARE(deck->width(), qreal(upright.width()));
        QCOMPARE(deck->height(), qreal(upright.height()));
        backend.setDeviceTurn(0);
        window->resize(upright);
        QTRY_COMPARE(backend.screenTurn(), 0);

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(CameraTests)
#include "camera_tests.moc"
