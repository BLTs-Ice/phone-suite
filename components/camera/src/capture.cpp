#include "capture.h"
#include "recorder.h"

#include <QDir>
#include <QImage>
#include <QFile>
#include <QImageWriter>
#include <QSaveFile>

#include <cerrno>
#include <cstring>
#include <ctime>
#include <cstdio>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

namespace {

int xioctl(int fd, unsigned long request, void *arg) {
    int result;
    do {
        result = ioctl(fd, request, arg);
    } while (result == -1 && errno == EINTR);
    return result;
}

QString errnoText(const char *what) {
    return QString("%1: %2").arg(QString::fromLatin1(what), QString::fromLocal8Bit(strerror(errno)));
}

} // namespace

int cameraZoom(int percent, int top) {
    return qBound(100, percent, qMax(100, top));
}

QRect zoomedPart(const QSize &size, int percent) {
    percent = qMax(100, percent);
    const int width = qMax(2, int(qint64(size.width()) * 100 / percent) & ~1);
    const int height = qMax(2, int(qint64(size.height()) * 100 / percent) & ~1);
    return QRect(((size.width() - width) / 2) & ~1, ((size.height() - height) / 2) & ~1, width, height);
}

int uprightTurn(const CameraInfo &camera, int turn) {
    return ((camera.rotation + (camera.front ? 360 - turn : turn)) % 360 + 360) % 360;
}

QImage toImage(const uchar *data, const QSize &size, int stride, int rotation, bool mirror, int shrink,
               const QRect &crop) {
    shrink = qMax(1, shrink);
    // A crop starts on even pixels, so its chroma starts with a U.
    const QRect part = crop.isValid() ? crop.intersected(QRect(QPoint(0, 0), size)) : QRect(QPoint(0, 0), size);
    const int left = part.x() & ~1;
    const int top = part.y() & ~1;
    const int width = part.width() / shrink;
    const int height = part.height() / shrink;
    const bool sideways = rotation == 90 || rotation == 270;
    QImage image(sideways ? QSize(height, width) : QSize(width, height), QImage::Format_RGB32);
    if (image.isNull() || width <= 0 || height <= 0)
        return QImage();
    const uchar *chroma = data + size_t(stride) * size.height() + size_t(stride) * (top / 2) + left;
    data += size_t(stride) * top + left;
    const int outWidth = image.width();
    const int outHeight = image.height();
    QRgb *pixels = reinterpret_cast<QRgb *>(image.bits());
    const qsizetype outStride = image.bytesPerLine() / qsizetype(sizeof(QRgb));
    // Where a source pixel lands, as a start and a step per source column,
    // so the inner loop has no branches for the turn or the mirror.
    for (int y = 0; y < height; ++y) {
        const int sy = y * shrink;
        const uchar *luma = data + size_t(stride) * sy;
        const uchar *uv = chroma + size_t(stride) * (sy / 2);
        qsizetype at;
        qsizetype step;
        switch (rotation) {
        case 90: // (x, y) lands at (height - 1 - y, x)
            at = mirror ? y : (outWidth - 1 - y);
            step = outStride;
            break;
        case 180:
            at = qsizetype(outHeight - 1 - y) * outStride + (mirror ? 0 : outWidth - 1);
            step = mirror ? 1 : -1;
            break;
        case 270: // (x, y) lands at (y, width - 1 - x)
            at = qsizetype(outHeight - 1) * outStride + (mirror ? (outWidth - 1 - y) : y);
            step = -outStride;
            break;
        default:
            at = qsizetype(y) * outStride + (mirror ? outWidth - 1 : 0);
            step = mirror ? -1 : 1;
            break;
        }
        QRgb *to = pixels + at;
        for (int x = 0; x < width; ++x, to += step) {
            const int sx = x * shrink;
            // Full-range BT.601, in 8.8 fixed point.
            const int luminance = luma[sx] << 8;
            const int u = uv[sx & ~1] - 128;
            const int v = uv[(sx & ~1) + 1] - 128;
            const int red = (luminance + 359 * v) >> 8;
            const int green = (luminance - 88 * u - 183 * v) >> 8;
            const int blue = (luminance + 454 * u) >> 8;
            *to = qRgb(qBound(0, red, 255), qBound(0, green, 255), qBound(0, blue, 255));
        }
    }
    return image;
}

QString findEncoder(const QString &devDir) {
    const QStringList names = QDir(devDir).entryList({"video*"}, QDir::System | QDir::Files, QDir::Name);
    for (const QString &name : names) {
        const QString path = QDir(devDir).filePath(name);
        const int fd = ::open(path.toLocal8Bit().constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;
        v4l2_capability cap{};
        const bool encoder = xioctl(fd, VIDIOC_QUERYCAP, &cap) == 0 && (cap.device_caps & V4L2_CAP_VIDEO_M2M_MPLANE);
        ::close(fd);
        if (encoder)
            return path;
    }
    return QString();
}

namespace {

// The id of the control a driver calls name; 0 when it has none.
quint32 controlNamed(int fd, const char *name) {
    v4l2_queryctrl query{};
    query.id = V4L2_CTRL_FLAG_NEXT_CTRL;
    while (xioctl(fd, VIDIOC_QUERYCTRL, &query) == 0) {
        if (!qstricmp(reinterpret_cast<const char *>(query.name), name))
            return query.id;
        query.id |= V4L2_CTRL_FLAG_NEXT_CTRL;
    }
    return 0;
}

// A driver may keep 3840x2160 behind a control, for the apps that would
// stream the largest size they find.
void allowUhd(int fd, bool allow) {
    v4l2_control control{};
    control.id = controlNamed(fd, "UHD Video");
    control.value = allow;
    if (control.id)
        xioctl(fd, VIDIOC_S_CTRL, &control);
}

// A driver may keep video scaled from the whole sensor, which leaves room to
// zoom, behind a control: the frames are noisier in the dark.
void allowUnbinned(int fd, bool allow) {
    v4l2_control control{};
    control.id = controlNamed(fd, "Unbinned Video");
    control.value = allow;
    if (control.id)
        xioctl(fd, VIDIOC_S_CTRL, &control);
}

// The most frames a second the camera gives at a size, up to 60: what a
// video is recorded at, not slow motion.
int topRate(int fd, int width, int height) {
    int top = 0;
    for (quint32 i = 0;; ++i) {
        v4l2_frmivalenum interval{};
        interval.index = i;
        interval.pixel_format = V4L2_PIX_FMT_NV12;
        interval.width = width;
        interval.height = height;
        if (xioctl(fd, VIDIOC_ENUM_FRAMEINTERVALS, &interval) != 0)
            break;
        if (interval.type != V4L2_FRMIVAL_TYPE_DISCRETE || !interval.discrete.numerator)
            continue;
        const int rate = int(interval.discrete.denominator / interval.discrete.numerator);
        if (rate <= 60)
            top = qMax(top, rate);
    }
    return top;
}

double monotonic() {
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec + now.tv_nsec / 1e9;
}

} // namespace

QList<CameraInfo> findCameras(const QString &devDir) {
    QList<CameraInfo> cameras;
    const QStringList names = QDir(devDir).entryList({"video*"}, QDir::System | QDir::Files, QDir::Name);
    for (const QString &name : names) {
        const QString path = QDir(devDir).filePath(name);
        const int fd = ::open(path.toLocal8Bit().constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;
        v4l2_capability cap{};
        bool usable = xioctl(fd, VIDIOC_QUERYCAP, &cap) == 0
            && (cap.device_caps & V4L2_CAP_VIDEO_CAPTURE) && (cap.device_caps & V4L2_CAP_STREAMING);
        CameraInfo info;
        info.path = path;
        info.name = QString::fromUtf8(reinterpret_cast<const char *>(cap.card));
        if (usable) {
            // The largest NV12 size is the photo size.
            for (quint32 i = 0;; ++i) {
                v4l2_frmsizeenum size{};
                size.index = i;
                size.pixel_format = V4L2_PIX_FMT_NV12;
                if (xioctl(fd, VIDIOC_ENUM_FRAMESIZES, &size) != 0)
                    break;
                if (size.type != V4L2_FRMSIZE_TYPE_DISCRETE)
                    continue;
                const QSize found(size.discrete.width, size.discrete.height);
                if (found.width() * found.height() > info.largest.width() * info.largest.height())
                    info.largest = found;
            }
            usable = info.largest.isValid();
            // A sensor's full size may be left off the list, for the apps
            // that would pick it for video: ask for the most a phone sensor
            // gives and take what the driver makes of it.
            v4l2_format wish{};
            wish.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
            wish.fmt.pix.width = 4032;
            wish.fmt.pix.height = 3024;
            wish.fmt.pix.pixelformat = V4L2_PIX_FMT_NV12;
            if (usable && xioctl(fd, VIDIOC_TRY_FMT, &wish) == 0 && wish.fmt.pix.pixelformat == V4L2_PIX_FMT_NV12
                && qint64(wish.fmt.pix.width) * wish.fmt.pix.height > qint64(info.largest.width()) * info.largest.height())
                info.largest = QSize(wish.fmt.pix.width, wish.fmt.pix.height);
        }
        if (usable) {
            v4l2_control control{};
            control.id = V4L2_CID_CAMERA_ORIENTATION;
            if (xioctl(fd, VIDIOC_G_CTRL, &control) == 0)
                info.front = control.value == V4L2_CAMERA_ORIENTATION_FRONT;
            control.id = V4L2_CID_CAMERA_SENSOR_ROTATION;
            if (xioctl(fd, VIDIOC_G_CTRL, &control) == 0)
                info.rotation = (360 - control.value % 360) % 360;
            info.rateHd = topRate(fd, 1920, 1080);
            allowUhd(fd, true);
            info.rateUhd = topRate(fd, 3840, 2160);
            allowUhd(fd, false);
            cameras << info;
        }
        ::close(fd);
    }
    // A camera's photos may come from a device of their own, named after it,
    // that is read from and doesn't stream.
    for (const QString &name : names) {
        const QString path = QDir(devDir).filePath(name);
        const int fd = ::open(path.toLocal8Bit().constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;
        v4l2_capability cap{};
        v4l2_format format{};
        format.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        if (xioctl(fd, VIDIOC_QUERYCAP, &cap) == 0 && (cap.device_caps & V4L2_CAP_VIDEO_CAPTURE)
            && (cap.device_caps & V4L2_CAP_READWRITE) && !(cap.device_caps & V4L2_CAP_STREAMING)
            && xioctl(fd, VIDIOC_G_FMT, &format) == 0 && format.fmt.pix.pixelformat == V4L2_PIX_FMT_NV12) {
            const QString card = QString::fromUtf8(reinterpret_cast<const char *>(cap.card));
            for (CameraInfo &camera : cameras) {
                if (card != camera.name + " stills")
                    continue;
                camera.stills = path;
                camera.stillSize = QSize(format.fmt.pix.width, format.fmt.pix.height);
                camera.stillStride = int(format.fmt.pix.bytesperline);
                camera.stillBytes = int(format.fmt.pix.sizeimage);
            }
        }
        ::close(fd);
    }
    return cameras;
}

bool setControl(const QString &path, quint32 id, qint32 value) {
    const int fd = ::open(path.toLocal8Bit().constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return false;
    v4l2_control control{};
    control.id = id;
    control.value = value;
    const bool ok = xioctl(fd, VIDIOC_S_CTRL, &control) == 0;
    ::close(fd);
    return ok;
}

bool getControl(const QString &path, quint32 id, qint32 *value) {
    const int fd = ::open(path.toLocal8Bit().constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return false;
    v4l2_control control{};
    control.id = id;
    const bool ok = xioctl(fd, VIDIOC_G_CTRL, &control) == 0;
    if (ok)
        *value = control.value;
    ::close(fd);
    return ok;
}

struct Capture::Stream {
    int fd = -1;
    QSize size;
    int stride = 0;
    int rate = 0;
    struct Buffer {
        void *start = nullptr;
        size_t length = 0;
        // The buffer as a file an encoder can take; -1 when the driver
        // doesn't export it.
        int shared = -1;
        // With the encoder, not the camera.
        bool lent = false;
    };
    QList<Buffer> buffers;
    bool streaming = false;
    // How far the camera zooms this stream, and how far it is zoomed.
    int zoomTop = 100;
    int zoomSet = 100;
};

struct Capture::Encoder {
    int fd = -1;
    QString file;
    struct Buffer {
        void *start = nullptr;
        size_t length = 0;
    };
    QList<Buffer> coded;
    // The file, and the microphone that is heard into it.
    Recorder recorder;
    Microphone microphone;
    bool ending = false;
    bool active() const { return fd >= 0; }
    void reset() {
        fd = -1;
        coded.clear();
        ending = false;
    }
};

void Capture::begin(const CameraInfo &camera, const QSize &preview, int rate, bool video) {
    stop();
    // One photo is written at a time: each is held as it came off the sensor.
    m_savers.setMaxThreadCount(1);
    m_video = video;
    m_camera = camera;
    m_preview = preview;
    m_rate = rate;
    m_stop = false;
    m_pending = false;
    m_requested = false;
    m_finish = false;
    start();
}

void Capture::stop() {
    m_stop = true;
    wait();
    m_savers.waitForDone();
}

bool Capture::readStill(RawFrame *out) {
    if (m_camera.stills.isEmpty() || m_camera.stillBytes <= 0)
        return false;
    const int fd = ::open(m_camera.stills.toLocal8Bit().constData(), O_RDWR | O_CLOEXEC);
    if (fd < 0)
        return false;
    out->data.resize(m_camera.stillBytes);
    ssize_t got;
    do {
        got = ::read(fd, out->data.data(), size_t(out->data.size()));
    } while (got < 0 && errno == EINTR);
    ::close(fd);
    out->size = m_camera.stillSize;
    out->stride = m_camera.stillStride;
    return got == m_camera.stillBytes;
}

void Capture::savePhoto(const RawFrame &still, const QString &photoFile) {
    // A front camera's photo is kept as the preview showed it, mirrored, so
    // what was framed is what is saved.
    const QImage image = toImage(reinterpret_cast<const uchar *>(still.data.constData()), still.size, still.stride,
                                 uprightTurn(m_camera, m_fileTurn), m_camera.front, 1,
                                 zoomedPart(still.size, m_zoom));
    // Written beside the target and renamed, so a photo is never left half
    // written.
    QSaveFile file(photoFile);
    file.setDirectWriteFallback(false);
    QImageWriter writer(&file, "jpeg");
    writer.setQuality(92);
    if (!image.isNull() && file.open(QIODevice::WriteOnly) && writer.write(image) && file.commit())
        emit photoSaved(photoFile);
    else
        emit failed(file.error() != QFileDevice::NoError ? file.errorString() : writer.errorString());
}

void Capture::record(const DirectRecording &recording) {
    QMutexLocker lock(&m_mutex);
    m_request = recording;
    m_requested = true;
    m_finish = false;
}

void Capture::finish() {
    QMutexLocker lock(&m_mutex);
    if (m_requested) {
        // Never begun: nothing was recorded.
        m_requested = false;
        emit recorded(m_request.file, 0);
        return;
    }
    m_finish = true;
}

void Capture::takePhoto(const QString &file) {
    QMutexLocker lock(&m_mutex);
    m_photoFile = file;
}

bool Capture::open(Stream &stream, const QSize &size, int rate, QString *error) {
    stream.fd = ::open(m_camera.path.toLocal8Bit().constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (stream.fd < 0) {
        *error = errnoText("open");
        return false;
    }
    allowUhd(stream.fd, size.width() > 1920 && size.height() == size.width() * 9 / 16);
    // Video zooms in the whole sensor's picture, and a camera gives its
    // photos while it streams only from there.
    allowUnbinned(stream.fd, m_video || !m_camera.stills.isEmpty());
    // A stream starts with all the camera sees, whatever the last one or
    // another program left the zoom at.
    v4l2_control unzoomed{};
    unzoomed.id = V4L2_CID_ZOOM_ABSOLUTE;
    unzoomed.value = 100;
    xioctl(stream.fd, VIDIOC_S_CTRL, &unzoomed);
    v4l2_format format{};
    format.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    format.fmt.pix.width = size.width();
    format.fmt.pix.height = size.height();
    format.fmt.pix.pixelformat = V4L2_PIX_FMT_NV12;
    format.fmt.pix.field = V4L2_FIELD_NONE;
    if (xioctl(stream.fd, VIDIOC_S_FMT, &format) != 0 || format.fmt.pix.pixelformat != V4L2_PIX_FMT_NV12) {
        *error = errnoText("VIDIOC_S_FMT");
        return false;
    }
    stream.size = QSize(format.fmt.pix.width, format.fmt.pix.height);
    stream.stride = format.fmt.pix.bytesperline ? int(format.fmt.pix.bytesperline) : stream.size.width();
    // The rate is asked for every time: the driver keeps the last one, and
    // a photo must not be taken at a video's 60.
    v4l2_streamparm parm{};
    parm.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    parm.parm.capture.timeperframe.numerator = 1;
    parm.parm.capture.timeperframe.denominator = quint32(rate);
    stream.rate = rate;
    if (xioctl(stream.fd, VIDIOC_S_PARM, &parm) == 0 && parm.parm.capture.timeperframe.numerator)
        stream.rate = int(parm.parm.capture.timeperframe.denominator / parm.parm.capture.timeperframe.numerator);

    v4l2_requestbuffers request{};
    // Enough for the encoder to hold a few while the camera fills others.
    request.count = 6;
    request.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    request.memory = V4L2_MEMORY_MMAP;
    if (xioctl(stream.fd, VIDIOC_REQBUFS, &request) != 0 || request.count < 2) {
        *error = errnoText("VIDIOC_REQBUFS");
        return false;
    }
    for (quint32 i = 0; i < request.count; ++i) {
        v4l2_buffer buffer{};
        buffer.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buffer.memory = V4L2_MEMORY_MMAP;
        buffer.index = i;
        if (xioctl(stream.fd, VIDIOC_QUERYBUF, &buffer) != 0) {
            *error = errnoText("VIDIOC_QUERYBUF");
            return false;
        }
        void *start = mmap(nullptr, buffer.length, PROT_READ, MAP_SHARED, stream.fd, buffer.m.offset);
        if (start == MAP_FAILED) {
            *error = errnoText("mmap");
            return false;
        }
        v4l2_exportbuffer shared{};
        shared.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        shared.index = i;
        shared.flags = O_CLOEXEC;
        const bool exported = xioctl(stream.fd, VIDIOC_EXPBUF, &shared) == 0;
        stream.buffers << Stream::Buffer{start, buffer.length, exported ? shared.fd : -1, false};
        if (xioctl(stream.fd, VIDIOC_QBUF, &buffer) != 0) {
            *error = errnoText("VIDIOC_QBUF");
            return false;
        }
    }
    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (xioctl(stream.fd, VIDIOC_STREAMON, &type) != 0) {
        *error = errnoText("VIDIOC_STREAMON");
        return false;
    }
    stream.streaming = true;
    // The driver knows how far a stream zooms once it runs.
    v4l2_queryctrl zoom{};
    zoom.id = V4L2_CID_ZOOM_ABSOLUTE;
    if (m_video && xioctl(stream.fd, VIDIOC_QUERYCTRL, &zoom) == 0 && zoom.minimum == 100)
        stream.zoomTop = qMax(100, zoom.maximum);
    return true;
}

void Capture::close(Stream &stream) {
    if (stream.fd >= 0 && stream.streaming) {
        int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        xioctl(stream.fd, VIDIOC_STREAMOFF, &type);
    }
    if (stream.fd >= 0) {
        // The camera is left as other programs expect to find it.
        v4l2_control unzoomed{};
        unzoomed.id = V4L2_CID_ZOOM_ABSOLUTE;
        unzoomed.value = 100;
        xioctl(stream.fd, VIDIOC_S_CTRL, &unzoomed);
        allowUnbinned(stream.fd, false);
    }
    for (const Stream::Buffer &buffer : std::as_const(stream.buffers)) {
        munmap(buffer.start, buffer.length);
        if (buffer.shared >= 0)
            ::close(buffer.shared);
    }
    if (stream.fd >= 0)
        ::close(stream.fd);
    stream = Stream();
}

int Capture::dequeue(Stream &stream, RawFrame *out, QString *error) {
    v4l2_buffer buffer{};
    buffer.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    buffer.memory = V4L2_MEMORY_MMAP;
    if (xioctl(stream.fd, VIDIOC_DQBUF, &buffer) != 0) {
        if (errno != EAGAIN)
            *error = errnoText("VIDIOC_DQBUF");
        return -1;
    }
    const size_t needed = size_t(stream.stride) * stream.size.height() * 3 / 2;
    if ((buffer.flags & V4L2_BUF_FLAG_ERROR) || buffer.index >= quint32(stream.buffers.size())
        || needed > stream.buffers[buffer.index].length) {
        if (buffer.index < quint32(stream.buffers.size()))
            requeue(stream, int(buffer.index), error);
        return -1;
    }
    // Read where the camera put it: a 4K frame is 12 MB, and sixty copies
    // a second are more than the phone has time for.
    out->data = QByteArray::fromRawData(static_cast<const char *>(stream.buffers[buffer.index].start), qsizetype(needed));
    out->size = stream.size;
    out->stride = stream.stride;
    out->time = qint64(buffer.timestamp.tv_sec) * 1000000 + buffer.timestamp.tv_usec;
    return int(buffer.index);
}

bool Capture::requeue(Stream &stream, int index, QString *error) {
    v4l2_buffer buffer{};
    buffer.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    buffer.memory = V4L2_MEMORY_MMAP;
    buffer.index = quint32(index);
    stream.buffers[index].lent = false;
    if (xioctl(stream.fd, VIDIOC_QBUF, &buffer) != 0) {
        *error = errnoText("VIDIOC_QBUF");
        return false;
    }
    return true;
}

bool Capture::openEncoder(Encoder &encoder, const Stream &stream, const DirectRecording &recording) {
    encoder.reset();
    encoder.file = recording.file;
    for (const Stream::Buffer &buffer : stream.buffers) {
        if (buffer.shared < 0)
            return false;
    }
    encoder.fd = ::open(recording.device.toLocal8Bit().constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (encoder.fd < 0)
        return false;
    // The coded side first: it says which codec the raw side is for.
    v4l2_format coded{};
    coded.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    coded.fmt.pix_mp.width = quint32(stream.size.width());
    coded.fmt.pix_mp.height = quint32(stream.size.height());
    coded.fmt.pix_mp.pixelformat = recording.hevc ? V4L2_PIX_FMT_HEVC : V4L2_PIX_FMT_H264;
    coded.fmt.pix_mp.num_planes = 1;
    coded.fmt.pix_mp.plane_fmt[0].sizeimage = 4 << 20;
    v4l2_format raw{};
    raw.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
    raw.fmt.pix_mp.width = quint32(stream.size.width());
    raw.fmt.pix_mp.height = quint32(stream.size.height());
    raw.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12;
    raw.fmt.pix_mp.num_planes = 1;
    raw.fmt.pix_mp.plane_fmt[0].bytesperline = quint32(stream.stride);
    // The camera's pictures are full-range BT.601; said here, the encoder
    // writes it into the stream, and players don't show them washed out.
    raw.fmt.pix_mp.colorspace = V4L2_COLORSPACE_SRGB;
    raw.fmt.pix_mp.ycbcr_enc = V4L2_YCBCR_ENC_601;
    raw.fmt.pix_mp.quantization = V4L2_QUANTIZATION_FULL_RANGE;
    raw.fmt.pix_mp.xfer_func = V4L2_XFER_FUNC_SRGB;
    v4l2_streamparm parm{};
    parm.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
    parm.parm.output.timeperframe.numerator = 1;
    parm.parm.output.timeperframe.denominator = quint32(stream.rate);
    bool ok = xioctl(encoder.fd, VIDIOC_S_FMT, &coded) == 0 && xioctl(encoder.fd, VIDIOC_S_FMT, &raw) == 0
        && raw.fmt.pix_mp.pixelformat == V4L2_PIX_FMT_NV12 && raw.fmt.pix_mp.plane_fmt[0].bytesperline == quint32(stream.stride)
        && raw.fmt.pix_mp.width == quint32(stream.size.width()) && raw.fmt.pix_mp.height == quint32(stream.size.height());
    if (ok) {
        xioctl(encoder.fd, VIDIOC_S_PARM, &parm);
        v4l2_control control{};
        control.id = V4L2_CID_MPEG_VIDEO_BITRATE;
        control.value = recording.bitrate;
        xioctl(encoder.fd, VIDIOC_S_CTRL, &control);
        // A key frame every second, as iOS has it.
        control.id = V4L2_CID_MPEG_VIDEO_GOP_SIZE;
        control.value = stream.rate;
        xioctl(encoder.fd, VIDIOC_S_CTRL, &control);
        v4l2_requestbuffers request{};
        request.count = quint32(stream.buffers.size());
        request.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
        request.memory = V4L2_MEMORY_DMABUF;
        ok = xioctl(encoder.fd, VIDIOC_REQBUFS, &request) == 0 && request.count >= quint32(stream.buffers.size());
    }
    v4l2_requestbuffers request{};
    request.count = 4;
    request.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    request.memory = V4L2_MEMORY_MMAP;
    ok = ok && xioctl(encoder.fd, VIDIOC_REQBUFS, &request) == 0;
    for (quint32 i = 0; ok && i < request.count; ++i) {
        v4l2_plane plane{};
        v4l2_buffer buffer{};
        buffer.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        buffer.memory = V4L2_MEMORY_MMAP;
        buffer.index = i;
        buffer.m.planes = &plane;
        buffer.length = 1;
        ok = xioctl(encoder.fd, VIDIOC_QUERYBUF, &buffer) == 0;
        if (!ok)
            break;
        void *start = mmap(nullptr, plane.length, PROT_READ, MAP_SHARED, encoder.fd, plane.m.mem_offset);
        ok = start != MAP_FAILED;
        if (ok) {
            encoder.coded << Encoder::Buffer{start, plane.length};
            ok = xioctl(encoder.fd, VIDIOC_QBUF, &buffer) == 0;
        }
    }
    int type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
    ok = ok && xioctl(encoder.fd, VIDIOC_STREAMON, &type) == 0;
    type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    ok = ok && xioctl(encoder.fd, VIDIOC_STREAMON, &type) == 0;
    ok = ok && encoder.recorder.begin({recording.file, stream.size, stream.rate, recording.hevc,
                                       uprightTurn(m_camera, m_fileTurn),
                                       recording.sound});
    if (!ok) {
        encoder.recorder.end();
        QFile::remove(recording.file);
        for (const Encoder::Buffer &buffer : std::as_const(encoder.coded))
            munmap(buffer.start, buffer.length);
        ::close(encoder.fd);
        encoder.reset();
        return false;
    }
    // A recording without a sound server is a silent one.
    if (recording.sound)
        encoder.microphone.begin(&encoder.recorder);
    return true;
}

bool Capture::serveEncoder(Encoder &encoder, Stream &stream) {
    QString ignored;
    for (;;) {
        v4l2_plane plane{};
        v4l2_buffer buffer{};
        buffer.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
        buffer.memory = V4L2_MEMORY_DMABUF;
        buffer.m.planes = &plane;
        buffer.length = 1;
        if (xioctl(encoder.fd, VIDIOC_DQBUF, &buffer) != 0)
            break;
        if (buffer.index < quint32(stream.buffers.size()))
            requeue(stream, int(buffer.index), &ignored);
    }
    for (;;) {
        v4l2_plane plane{};
        v4l2_buffer buffer{};
        buffer.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        buffer.memory = V4L2_MEMORY_MMAP;
        buffer.m.planes = &plane;
        buffer.length = 1;
        if (xioctl(encoder.fd, VIDIOC_DQBUF, &buffer) != 0)
            break;
        // Each picture carries the time its frame was captured at, which
        // the encoder hands on from the frame.
        if (buffer.index < quint32(encoder.coded.size()) && plane.bytesused)
            encoder.recorder.video(static_cast<const uint8_t *>(encoder.coded[buffer.index].start), plane.bytesused,
                                   qint64(buffer.timestamp.tv_sec) * 1000000 + buffer.timestamp.tv_usec,
                                   buffer.flags & V4L2_BUF_FLAG_KEYFRAME);
        if (buffer.flags & V4L2_BUF_FLAG_LAST)
            return true;
        xioctl(encoder.fd, VIDIOC_QBUF, &buffer);
    }
    return false;
}

void Capture::closeEncoder(Encoder &encoder, Stream &stream, bool complete) {
    if (!encoder.active())
        return;
    int type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
    xioctl(encoder.fd, VIDIOC_STREAMOFF, &type);
    type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    xioctl(encoder.fd, VIDIOC_STREAMOFF, &type);
    for (const Encoder::Buffer &buffer : std::as_const(encoder.coded))
        munmap(buffer.start, buffer.length);
    ::close(encoder.fd);
    encoder.microphone.end();
    const int frames = encoder.recorder.frames();
    const bool written = encoder.recorder.end() && complete;
    // The frames the encoder still had are the camera's again.
    QString ignored;
    for (int i = 0; i < stream.buffers.size(); ++i) {
        if (stream.buffers[i].lent && stream.streaming)
            requeue(stream, i, &ignored);
    }
    // What was written of a recording that did not end well is kept: it
    // plays as far as it goes.
    emit recorded(encoder.file, written ? frames : 0);
    encoder.reset();
}

void Capture::run() {
    Stream stream;
    Encoder encoder;
    QString error;
    if (!open(stream, m_preview, m_rate, &error)) {
        close(stream);
        emit failed(error);
        return;
    }
    emit zoomRange(stream.zoomTop);
    // Ends a recording that is still running, waiting for the encoder's
    // last pictures: before the camera's buffers go.
    auto endRecording = [&] {
        if (!encoder.active())
            return;
        v4l2_encoder_cmd command{};
        command.cmd = V4L2_ENC_CMD_STOP;
        bool complete = false;
        if (encoder.ending || xioctl(encoder.fd, VIDIOC_ENCODER_CMD, &command) == 0) {
            const double until = monotonic() + 3;
            while (!complete && monotonic() < until) {
                pollfd waiting{encoder.fd, POLLIN | POLLOUT, 0};
                if (poll(&waiting, 1, 100) > 0)
                    complete = serveEncoder(encoder, stream);
            }
        }
        closeEncoder(encoder, stream, complete);
    };
    double quiet = monotonic();
    while (!m_stop) {
        QString photoFile;
        DirectRecording request;
        bool requested = false;
        bool finish = false;
        {
            QMutexLocker lock(&m_mutex);
            photoFile.swap(m_photoFile);
            requested = m_requested;
            request = m_request;
            finish = m_finish;
            m_requested = m_finish = false;
        }
        if (!photoFile.isEmpty()) {
            // A camera that gives its photos while it streams is read, and
            // the photo written while the preview goes on.
            if (RawFrame still; readStill(&still)) {
                emit photoTaken();
                m_savers.start([this, still, photoFile] { savePhoto(still, photoFile); });
                continue;
            }
            // The sensor's full size needs its own stream: stop the preview,
            // let exposure settle over a few frames, keep one, and go back.
            endRecording();
            close(stream);
            RawFrame still;
            bool got = false;
            if (open(stream, m_camera.largest, 30, &error)) {
                int seen = 0;
                const double until = monotonic() + 30;
                while (!m_stop && seen < 24 && monotonic() < until) {
                    pollfd waiting{stream.fd, POLLIN, 0};
                    if (poll(&waiting, 1, 250) <= 0)
                        continue;
                    RawFrame frame;
                    const int index = dequeue(stream, &frame, &error);
                    if (index >= 0) {
                        ++seen;
                        if (seen == 24) {
                            // Kept past the buffer's return to the camera.
                            still = frame;
                            still.data.detach();
                            got = true;
                        }
                        requeue(stream, index, &error);
                    }
                    if (!error.isEmpty())
                        break;
                }
            }
            close(stream);
            if (got) {
                savePhoto(still, photoFile);
            } else {
                emit failed(error.isEmpty() ? QStringLiteral("no frame") : error);
            }
            error.clear();
            if (m_stop)
                break;
            if (!open(stream, m_preview, m_rate, &error)) {
                close(stream);
                emit failed(error);
                return;
            }
            emit zoomRange(stream.zoomTop);
            quiet = monotonic();
            continue;
        }
        const int zoomed = cameraZoom(m_zoom, stream.zoomTop);
        if (zoomed != stream.zoomSet) {
            v4l2_control control{};
            control.id = V4L2_CID_ZOOM_ABSOLUTE;
            control.value = zoomed;
            xioctl(stream.fd, VIDIOC_S_CTRL, &control);
            stream.zoomSet = zoomed;
        }
        if (requested) {
            endRecording();
            if (!openEncoder(encoder, stream, request))
                emit recorded(request.file, 0);
        }
        if (finish && encoder.active() && !encoder.ending) {
            v4l2_encoder_cmd command{};
            command.cmd = V4L2_ENC_CMD_STOP;
            if (xioctl(encoder.fd, VIDIOC_ENCODER_CMD, &command) == 0)
                encoder.ending = true;
            else
                closeEncoder(encoder, stream, false);
        }

        pollfd waiting[2] = {{stream.fd, POLLIN, 0}, {encoder.fd, POLLIN | POLLOUT, 0}};
        const int ready = poll(waiting, encoder.active() ? 2 : 1, 250);
        if (ready < 0 && errno != EINTR) {
            emit failed(errnoText("poll"));
            break;
        }
        if (encoder.active())
            encoder.recorder.pump();
        if (ready > 0 && encoder.active() && waiting[1].revents) {
            if (serveEncoder(encoder, stream))
                closeEncoder(encoder, stream, true);
            else if (waiting[1].revents & POLLERR && !(waiting[1].revents & (POLLIN | POLLOUT)))
                closeEncoder(encoder, stream, false);
        }
        RawFrame frame;
        const int index = ready > 0 && (waiting[0].revents & POLLIN) ? dequeue(stream, &frame, &error) : -1;
        if (index >= 0) {
            quiet = monotonic();
            // The preview is converted here, off the window's thread, and
            // shrunk when the frames are large: the phone draws without a
            // GPU.
            if (!m_pending.exchange(true)) {
                // Zoomed in, fewer pixels are left to show, and fewer are skipped.
                const QRect part = zoomedPart(frame.size, m_zoom * 100 / stream.zoomSet);
                const int shrink = part.width() > 1920 ? 4 : part.width() > 1280 ? 2 : 1;
                emit preview(toImage(reinterpret_cast<const uchar *>(frame.data.constData()), frame.size,
                                     frame.stride, uprightTurn(m_camera, m_viewTurn), m_camera.front, shrink, part));
            }
            bool lent = false;
            if (encoder.active() && !encoder.ending) {
                // The encoder reads the camera's own buffer, which goes
                // back to the camera when the encoder is done with it.
                v4l2_plane plane{};
                plane.m.fd = stream.buffers[index].shared;
                plane.bytesused = quint32(frame.data.size());
                plane.length = quint32(stream.buffers[index].length);
                v4l2_buffer buffer{};
                buffer.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
                buffer.memory = V4L2_MEMORY_DMABUF;
                buffer.index = quint32(index);
                buffer.m.planes = &plane;
                buffer.length = 1;
                buffer.timestamp.tv_sec = frame.time / 1000000;
                buffer.timestamp.tv_usec = frame.time % 1000000;
                lent = xioctl(encoder.fd, VIDIOC_QBUF, &buffer) == 0;
                if (lent)
                    stream.buffers[index].lent = true;
            }
            if (!lent && !requeue(stream, index, &error)) {
                emit failed(error);
                break;
            }
        } else if (!error.isEmpty()) {
            emit failed(error);
            break;
        } else if (monotonic() - quiet > 5) {
            // Five seconds without a frame: the camera has stopped answering.
            emit failed(QStringLiteral("timeout"));
            break;
        }
    }
    endRecording();
    close(stream);
    QMutexLocker lock(&m_mutex);
    // One asked for and never begun.
    if (m_requested)
        emit recorded(m_request.file, 0);
    m_requested = m_finish = false;
}
