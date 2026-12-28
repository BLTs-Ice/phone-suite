// Records synthetic calls. The call's own streams are the ones the cellular
// service uses. Run through tests/with-sound.
#include "soundfile.h"
#include "streams.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPointer>
#include <QProcess>
#include <QScopeGuard>
#include <QTest>
#include <cmath>
#include <memory>
#include <unistd.h>

namespace {
constexpr int Far = 500, Near = 950, Music = 1700;

// One tone, played to a device by another program.
class Tone {
public:
    Tone(const char *device, int hz) : m_hz(hz) {
        m_player.start("pacat", {"-p", "-d", device, "--channels=1", "--rate=16000", "--format=s16le",
                                 "--latency-msec=40", "--raw"});
        m_player.waitForStarted(2000);
    }
    ~Tone() {
        m_player.kill();
        m_player.waitForFinished(1000);
    }
    void feed() {
        while (m_player.bytesToWrite() < 2560) {
            int16_t samples[320];
            for (auto &sample : samples)
                sample = int16_t(3500 * std::sin(2 * M_PI * (m_at++) * m_hz / 16000));
            m_player.write(reinterpret_cast<const char *>(samples), sizeof samples);
        }
        m_player.waitForBytesWritten(0);
    }

private:
    QProcess m_player;
    int m_hz;
    qint64 m_at = 0;
};

// How strong this tone is from one second to another.
double level(const std::vector<int16_t> &sound, int hz, double from, double to) {
    const size_t begin = size_t(from * 16000), end = std::min(sound.size(), size_t(to * 16000));
    double real = 0., imaginary = 0.;
    for (size_t i = begin; i < end; ++i) {
        real += sound[i] * std::cos(2 * M_PI * i * hz / 16000);
        imaginary += sound[i] * std::sin(2 * M_PI * i * hz / 16000);
    }
    return end > begin ? 2 * std::hypot(real, imaginary) / double(end - begin) : 0.;
}

// One channel of a file: 0 is the left, 1 the right.
std::vector<int16_t> soundOf(const QString &path, int channel) {
    SF_INFO info{};
    SNDFILE *file = sf_open(path.toUtf8().constData(), SFM_READ, &info);
    if (!file)
        return {};
    // Opus files play at 48 kHz, whatever went in.
    const auto channels = size_t(info.channels);
    std::vector<int16_t> all(size_t(info.frames) * channels), sound;
    all.resize(size_t(sf_readf_short(file, all.data(), info.frames)) * channels);
    sf_close(file);
    for (size_t i = size_t(channel); i < all.size(); i += size_t(info.samplerate / 16000) * channels)
        sound.push_back(all[i]);
    return sound;
}

QByteArray pactl(const QStringList &arguments) {
    QProcess process;
    process.start("pactl", arguments);
    process.waitForFinished(3000);
    return process.readAllStandardOutput().trimmed();
}
} // namespace

class RecordingTests : public QObject {
    Q_OBJECT

    QString file(const char *name) const { return qEnvironmentVariable("PHONE_TEST_DIR") + '/' + name; }

    std::unique_ptr<Tone> m_voice, m_music;
    std::unique_ptr<Voice::Streams> m_call;
    Voice::Mode m_mode;
    int m_uplinkPeak = 0;
    qint64 m_heard = 0;
    bool m_ended = false;

    // Each side has a tone of its own.
    void writeTone(const QString &path, int seconds, bool bothSides = true) {
        std::vector<Recording::Frame> samples(size_t(seconds * 16000));
        for (size_t i = 0; i < samples.size(); ++i)
            samples[i] = {int16_t(8000 * std::sin(2 * M_PI * double(i) * Far / 16000)),
                          int16_t(bothSides ? 8000 * std::sin(2 * M_PI * double(i) * Near / 16000) : 0.)};
        Recording::Writer writer;
        QVERIFY(writer.open(path.toStdString()) && writer.write(samples) && writer.close());
    }

    void connectCall() {
        m_call = std::make_unique<Voice::Streams>(16000, 256, m_mode, "Phone IMS");
        QVERIFY(m_call->start());
    }

    // Lets the call go on for so many milliseconds.
    void talk(int ms) {
        QElapsedTimer clock;
        clock.start();
        qint64 fed = 0;
        while (clock.elapsed() < ms) {
            for (auto *tone : {m_voice.get(), m_music.get()})
                if (tone)
                    tone->feed();
            if (m_call) {
                for (; fed < clock.elapsed() * 16; ++fed)
                    m_call->path.listen(int16_t(1950 * std::sin(2 * M_PI * (m_heard++) * Far / 16000)));
                QVERIFY(m_call->service() && m_call->write());
                auto &sent = m_call->path.speech;
                while (sent.size())
                    m_uplinkPeak = std::max(m_uplinkPeak, std::abs(int(sent.pop())));
            }
            QTest::qWait(4);
        }
    }

    void begin(QProcess &recorder, const QString &path) {
        recorder.start(PHONE_RECORDING, {"record", path});
        QVERIFY(recorder.waitForStarted(2000));
    }

    QByteArray end(QProcess &recorder) {
        recorder.write("stop\n");
        recorder.waitForFinished(4000);
        return recorder.readAllStandardOutput();
    }

private slots:
    void initTestCase() {
        QVERIFY2(qEnvironmentVariable("PULSE_SERVER").startsWith("unix:/tmp/"), "run this through tests/with-sound");
        m_voice = std::make_unique<Tone>("synthetic_input", Near);
    }

    void init() {
        m_uplinkPeak = 0;
        m_mode = {};
        connectCall();
        talk(700);
    }

    void cleanup() {
        m_call.reset();
        m_music.reset();
    }

    void bothSidesAndNothingElse() {
        m_music = std::make_unique<Tone>("alsa_output.platform-sound.HiFi__Speaker__sink", Music);
        talk(400);
        QProcess recorder;
        begin(recorder, file("both.opus"));
        talk(3500);
        const QByteArray said = end(recorder);
        QVERIFY2(said.startsWith("recording\nsaved 3."), said.constData());
        // The other side is on the left and the user on the right.
        const auto left = soundOf(file("both.opus"), 0), right = soundOf(file("both.opus"), 1);
        qInfo("%.2f s, left: far %.0f, near %.0f, music %.0f; right: far %.0f, near %.0f, music %.0f; %lld bytes", left.size() / 16000.,
              level(left, Far, 1, 3), level(left, Near, 1, 3), level(left, Music, 1, 3), level(right, Far, 1, 3),
              level(right, Near, 1, 3), level(right, Music, 1, 3), QFile(file("both.opus")).size());
        QVERIFY(level(left, Far, 1, 3) > 2000 && level(right, Far, 1, 3) < 60);
        QVERIFY(level(right, Near, 1, 3) > 2000 && level(left, Near, 1, 3) < 60);
        // Both clients get the same 3500-peak signal, independently.
        const bool calibrated = qEnvironmentVariableIntValue("PHONE_TEST_SYSTEM_GAIN") == 1;
        qInfo("system gain %d, uplink peak %d", calibrated, m_uplinkPeak);
        if (calibrated) {
            QVERIFY(m_uplinkPeak > 3000 && m_uplinkPeak < 4500);
            QVERIFY(level(right, Near, 1, 3) < 4300);
        } else {
            QVERIFY(m_uplinkPeak > 6000);
            QVERIFY(level(right, Near, 1, 3) > 5500);
        }
        QVERIFY(level(left, Music, 1, 3) < 60 && level(right, Music, 1, 3) < 60);
        QCOMPARE(QFile::permissions(file("both.opus")) & 0x0077, QFile::Permissions());
    }

    void aMutedMicrophoneIsNotRecorded() {
        QProcess recorder;
        begin(recorder, file("muted.opus"));
        talk(2000);
        // What Streams does for the Mute button.
        Voice::Mode muted{true, false};
        m_mode = muted;
        m_call.reset();
        connectCall();
        talk(2500);
        const QByteArray said = end(recorder);
        QVERIFY2(said.contains("saved"), said.constData());
        const auto far = soundOf(file("muted.opus"), 0), near = soundOf(file("muted.opus"), 1);
        qInfo("near before %.0f, after %.0f, far after %.0f", level(near, Near, .8, 1.6), level(near, Near, 2.2, 4),
              level(far, Far, 3, 4));
        QVERIFY(level(near, Near, .8, 1.6) > 2000);
        QVERIFY(level(near, Near, 2.2, 4) < 60);
        QVERIFY(level(far, Far, 3, 4) > 2000);
    }

    void aCallThatMovesToAnotherNetworkGoesOn() {
        QProcess recorder;
        begin(recorder, file("moved.opus"));
        talk(1500);
        m_call.reset();
        talk(800);
        connectCall();
        talk(2200);
        const QByteArray said = end(recorder);
        QVERIFY2(said.contains("saved 4."), said.constData());
        const auto far = soundOf(file("moved.opus"), 0), near = soundOf(file("moved.opus"), 1);
        qInfo("far %.0f, gap %.0f, far %.0f", level(far, Far, .7, 1.3), level(far, Far, 1.8, 2.2), level(far, Far, 3.2, 4.2));
        QVERIFY(level(far, Far, .7, 1.3) > 2000);
        QVERIFY(level(far, Far, 1.8, 2.2) < 60);
        QVERIFY(level(far, Far, 3.2, 4.2) > 2000);
        QVERIFY(level(near, Near, 3.2, 4.2) > 2000);
    }

    void withoutACallThereIsNoFile() {
        m_call.reset();
        QProcess recorder;
        begin(recorder, file("none.opus"));
        talk(900);
        QCOMPARE(end(recorder), QByteArray("failed silent\n"));
        QVERIFY(!QFile::exists(file("none.opus")));
    }

    void aPausedRecordingLeavesTheTimeOut() {
        QProcess recorder;
        begin(recorder, file("held.opus"));
        talk(1500);
        recorder.write("pause\n");
        talk(1500);
        recorder.write("resume\n");
        talk(1500);
        const QByteArray said = end(recorder);
        const double seconds = Recording::lengthOf(file("held.opus").toStdString());
        qInfo("%.2f s", seconds);
        QVERIFY2(seconds > 2.7 && seconds < 3.4, said.constData());
        QVERIFY(level(soundOf(file("held.opus"), 0), Far, 2.2, 2.9) > 2000);
    }

    // PHONE_TEST_LONG is its length in seconds.
    void aLongCallKeepsItsLength() {
        const int seconds = qEnvironmentVariableIntValue("PHONE_TEST_LONG");
        if (!seconds)
            QSKIP("PHONE_TEST_LONG is not set");
        QProcess recorder;
        begin(recorder, file("long.opus"));
        QElapsedTimer clock;
        clock.start();
        talk(seconds * 1000);
        const double lasted = clock.elapsed() / 1000.;
        QFile usage(QString("/proc/%1/stat").arg(recorder.processId())), memory(QString("/proc/%1/statm").arg(recorder.processId()));
        QVERIFY(usage.open(QIODevice::ReadOnly) && memory.open(QIODevice::ReadOnly));
        const auto fields = usage.readAll().split(' ');
        const double busy = (fields[13].toDouble() + fields[14].toDouble()) / sysconf(_SC_CLK_TCK);
        const auto pages = memory.readAll().split(' ').value(1).toInt();
        const QByteArray said = end(recorder);
        QVERIFY2(said.startsWith("recording\nsaved "), said.constData());
        const double length = Recording::lengthOf(file("long.opus").toStdString());
        const auto far = soundOf(file("long.opus"), 0), near = soundOf(file("long.opus"), 1);
        qInfo("%.2f s of %.2f s, %.1f MB an hour, %.1f%% of a core, %d MB of memory, near the end far %.0f, near %.0f", length, lasted,
              QFile(file("long.opus")).size() / length * 3600 / 1e6, busy / lasted * 100, pages * 4 / 1024,
              level(far, Far, length - 3, length - 2), level(near, Near, length - 3, length - 2));
        QVERIFY(std::abs(length - lasted) < .5);
    }

    void aKilledRecorderLeavesWhatItHad() {
        QProcess recorder;
        begin(recorder, file("killed.opus"));
        talk(4500);
        recorder.kill();
        recorder.waitForFinished(1000);
        const double seconds = Recording::lengthOf(file("killed.opus").toStdString());
        qInfo("%.1f of 4.5 s left", seconds);
        QVERIFY(seconds > 2.4);
    }

    void playsFasterAtTheSamePitch() {
        m_call.reset();
        const QString path = file("tone.opus");
        writeTone(path, 6, false);
        QProcess listener;
        listener.start("parec", {"-d", "alsa_output.platform-sound.HiFi__Speaker__sink.monitor", "--channels=1",
                                 "--rate=16000", "--format=s16le", "--latency-msec=40", "--raw"});
        QVERIFY(listener.waitForStarted(2000));
        QProcess player;
        player.start(PHONE_RECORDING, {"play", path});
        QVERIFY(player.waitForStarted(2000));
        QTest::qWait(1200);
        player.write("speed 2\n");
        QElapsedTimer clock;
        clock.start();
        QByteArray said;
        while (!said.contains("end\n") && clock.elapsed() < 6000) {
            player.waitForReadyRead(100);
            said += player.readAllStandardOutput();
            listener.waitForReadyRead(0);
        }
        const auto rest = clock.elapsed();
        listener.kill();
        listener.waitForFinished(1000);
        const QByteArray raw = listener.readAllStandardOutput();
        const auto *samples = reinterpret_cast<const int16_t *>(raw.constData());
        const std::vector<int16_t> heard(samples, samples + raw.size() / 2);
        const double end = heard.size() / 16000.;
        qInfo("the rest took %lld ms, %d Hz: %.0f then %.0f, an octave up: %.0f", rest, Far, level(heard, Far, .5, 1),
              level(heard, Far, end - 1.6, end - .6), level(heard, 2 * Far, end - 1.6, end - .6));
        QVERIFY2(said.startsWith("length 6.0\n"), said.constData());
        QVERIFY(rest > 1900 && rest < 3400);
        QVERIFY(level(heard, Far, .5, 1) > 2000);
        QVERIFY(level(heard, Far, end - 1.6, end - .6) > 2000);
        QVERIFY(level(heard, 2 * Far, end - 1.6, end - .6) < 200);
    }

    // On a phone the left channel can be the speaker and the right one the earpiece.
    void headphonesGetASideForEachEar() {
        m_call.reset();
        const QString path = file("sides.opus");
        writeTone(path, 5);
        const QByteArray speaker = "alsa_output.platform-sound.HiFi__Speaker__sink", module = pactl({"load-module", "module-null-sink",
            "sink_name=headphones", "rate=48000", "channels=2", "sink_properties=device.form_factor=headphone"});
        QVERIFY(!module.isEmpty());
        const auto unload = qScopeGuard([&] {
            pactl({"set-default-sink", speaker});
            pactl({"unload-module", module});
        });
        pactl({"set-default-sink", speaker});
        QProcess listeners[2];
        for (int i : {0, 1}) {
            listeners[i].start("parec", {"-d", QString(i ? "headphones" : speaker) + ".monitor", "--channels=2", "--rate=16000",
                                         "--format=s16le", "--latency-msec=40", "--raw"});
            QVERIFY(listeners[i].waitForStarted(2000));
        }
        QProcess player;
        player.start(PHONE_RECORDING, {"play", path});
        QVERIFY(player.waitForStarted(2000));
        QTest::qWait(1700);
        // Headphones connected while it plays.
        pactl({"set-default-sink", "headphones"});
        QTest::qWait(1700);
        std::vector<int16_t> heard[2][2];
        for (int i : {0, 1}) {
            listeners[i].kill();
            listeners[i].waitForFinished(1000);
            const QByteArray raw = listeners[i].readAllStandardOutput();
            const auto *samples = reinterpret_cast<const int16_t *>(raw.constData());
            for (qsizetype at = 0; at < raw.size() / 2; ++at)
                heard[i][at % 2].push_back(samples[at]);
        }
        player.kill();
        player.waitForFinished(1000);
        const double end = heard[1][0].size() / 16000.;
        for (int side : {0, 1})
            qInfo("%s: speaker %.0f and %.0f, headphones %.0f and %.0f", side ? "right" : "left", level(heard[0][side], Far, .7, 1.4),
                  level(heard[0][side], Near, .7, 1.4), level(heard[1][side], Far, end - .8, end - .1), level(heard[1][side], Near, end - .8, end - .1));
        for (int side : {0, 1}) {
            QVERIFY(level(heard[0][side], Far, .7, 1.4) > 2000 && level(heard[0][side], Near, .7, 1.4) > 2000);
            QVERIFY(level(heard[1][side], side ? Near : Far, end - .8, end - .1) > 2000);
            QVERIFY(level(heard[1][side], side ? Far : Near, end - .8, end - .1) < 60);
        }
    }

    void playerSeeksPausesAndPlaysAgain() {
        m_call.reset();
        const QString path = file("seek.opus");
        writeTone(path, 5);
        QProcess player;
        player.start(PHONE_RECORDING, {"play", path});
        const auto at = [&](int ms) {
            QByteArray said;
            for (QElapsedTimer clock; !clock.isValid() || clock.elapsed() < ms;) {
                if (!clock.isValid())
                    clock.start();
                player.waitForReadyRead(20);
                said += player.readAllStandardOutput();
            }
            m_ended = said.contains("end\n");
            const auto last = said.lastIndexOf("at ");
            return last < 0 ? -1. : said.mid(last + 3).split('\n').first().toDouble();
        };
        const double played = at(1500);
        player.write("pause\n");
        const double paused = at(500), later = at(500);
        player.write("seek 4\n");
        const double sought = at(400);
        player.write("resume\n");
        at(1500);
        const bool ended = m_ended;
        player.write("seek 1\n");
        const double again = at(600);
        qInfo("%.2f, paused %.2f and %.2f, sought %.2f, again %.2f", played, paused, later, sought, again);
        QVERIFY(played > .9 && played < 1.6);
        QVERIFY(std::abs(later - paused) < .05);
        QVERIFY(std::abs(sought - 4) < .1);
        QVERIFY(ended);
        QVERIFY(again > 1.1 && again < 1.7);
        player.closeWriteChannel();
        QVERIFY(player.waitForFinished(1000));
    }

    // The whole way, with a service that only says how the call goes.
    void theAgentRecordsAndFinishesAfterACrash() {
        QLocalServer service;
        QVERIFY(service.listen(file("service.sock")));
        QPointer<QLocalSocket> events;
        connect(&service, &QLocalServer::newConnection, this, [&] {
            auto *wire = service.nextPendingConnection();
            connect(wire, &QLocalSocket::readyRead, this, [&events, wire] {
                const bool subscribed = wire->readLine().trimmed() == "events";
                wire->write(subscribed ? "ok\n" : "error: Unknown command\n");
                if (subscribed)
                    events = wire;
                else
                    wire->disconnectFromServer();
            });
        });
        const auto say = [&](const char *state) {
            events->write(QByteArray(R"({"event":"call","id":1,"direction":"outgoing","number":"+12025550101","state":")") + state + "\"}\n");
            events->flush();
        };
        const auto ask = [](const char *method, const QVariantList &arguments = {}) {
            auto call = QDBusMessage::createMethodCall("org.omarchy.Phone", "/org/omarchy/Phone", "org.omarchy.Phone", method);
            call.setArguments(arguments);
            return QDBusConnection::sessionBus().call(call, QDBus::BlockWithGui, 1000).arguments().value(0);
        };
        const auto count = [&] { return ask("RecordingCount", {QStringList{"+12025550101"}}).toInt(); };
        QVERIFY(QDir().mkpath(qEnvironmentVariable("XDG_CONFIG_HOME") + "/phone"));
        QFile settings(qEnvironmentVariable("XDG_CONFIG_HOME") + "/phone/settings.json");
        QVERIFY(settings.open(QIODevice::WriteOnly) && settings.write(R"({"recording":{"automatic":"all"}})") > 0);
        settings.close();
        qputenv("PHONE_CELLULAR_SOCKET", service.fullServerName().toUtf8());

        auto agent = std::make_unique<QProcess>();
        agent->setProcessChannelMode(QProcess::ForwardedChannels);
        agent->start(PHONE_PROGRAM, {"agent"});
        QTRY_VERIFY(events);
        say("dialing");
        QTRY_VERIFY(ask("RecordingState").toString().contains("armed"));
        say("active");
        talk(2500);
        QVERIFY(ask("RecordingState").toString().contains("\"recording\""));
        say("ended");
        QTRY_COMPARE(count(), 1);
        const QDir directory(qEnvironmentVariable("XDG_DATA_HOME") + "/phone/recordings");
        QCOMPARE(directory.entryList(QDir::Files).size(), 1);
        const QString path = directory.filePath(directory.entryList(QDir::Files)[0]);
        const auto far = soundOf(path, 0), near = soundOf(path, 1);
        const double seconds = far.size() / 16000.;
        qInfo("%.1f s, far %.0f, near %.0f", seconds, level(far, Far, .5, 1.5), level(near, Near, .5, 1.5));
        QVERIFY(seconds > 2 && seconds < 3.2);
        QVERIFY(level(far, Far, .5, 1.5) > 2000 && level(near, Near, .5, 1.5) > 2000);

        // An agent that dies leaves a recording that the next one completes.
        say("active");
        talk(2000);
        QCOMPARE(directory.entryList(QDir::Files).size(), 2);
        agent->kill();
        QVERIFY(agent->waitForFinished(2000));
        events = nullptr;
        agent->start(PHONE_PROGRAM, {"agent"});
        QTRY_VERIFY(events);
        QTRY_COMPARE(count(), 2);
        QCOMPARE(directory.entryList(QDir::Files).size(), 2);
        agent->terminate();
        QVERIFY(agent->waitForFinished(2000));
    }
};

QTEST_GUILESS_MAIN(RecordingTests)
#include "recording_tests.moc"
