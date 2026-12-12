#pragma once

#include <QMutex>
#include <QRect>
#include <QSize>
#include <QString>
#include <QThread>
#include <QThreadPool>
#include <QByteArray>
#include <QImage>

#include <atomic>

// What a V4L2 capture device says about itself, read once at start.
struct CameraInfo {
    QString path;
    QString name;
    bool front = false;
    // Degrees the picture has to turn clockwise to stand upright when the
    // device is held upright.
    int rotation = 0;
    QSize largest;
    // The most frames a second it gives at 1920x1080 and at 3840x2160; 0
    // when it doesn't have the size.
    int rateHd = 0;
    int rateUhd = 0;
    // The device that gives its photos while it streams, by a read, with
    // their size and layout; empty when it has none, and the stream stops
    // for a photo.
    QString stills;
    QSize stillSize;
    int stillStride = 0;
    int stillBytes = 0;
};

// A recording made by handing the camera's frames to a hardware encoder as
// they are, without copying them, and writing its pictures and the
// microphone's sound into the file as they come: the encoder's device, the
// file, and how it is encoded.
struct DirectRecording {
    QString device;
    QString file;
    bool hevc = false;
    int bitrate = 0;
    bool sound = true;
};

// One NV12 picture as the camera gave it: the luma lines, then the
// interleaved chroma lines at half height, each line stride bytes long.
struct RawFrame {
    QByteArray data;
    QSize size;
    int stride = 0;
    // When it was captured, on CLOCK_MONOTONIC, in microseconds.
    qint64 time = 0;
};
Q_DECLARE_METATYPE(RawFrame)

// Turns NV12 into a picture, upright: rotation is the clockwise turn in
// degrees (0, 90, 180, 270), mirror flips it left to right afterwards, and
// shrink takes every nth pixel each way, for a preview that costs less.
// Only the part of the frame within crop is taken, when one is given.
QImage toImage(const uchar *data, const QSize &size, int stride, int rotation, bool mirror, int shrink,
               const QRect &crop = QRect());

// The middle of a frame that a zoom leaves, in percent: 100 is all of it,
// 200 half its width and height. It starts on even pixels, as NV12 needs.
QRect zoomedPart(const QSize &size, int percent);

// Of a zoom in percent, the part the camera itself takes when it zooms as
// far as top: what is left over is cropped from its frames.
int cameraZoom(int percent, int top);

// Degrees a camera's picture has to turn clockwise to stand upright while
// the device itself is turned clockwise by turn degrees. A front camera
// looks back at whoever holds it, and sees the device turn the other way.
int uprightTurn(const CameraInfo &camera, int turn);

// The cameras under devDir, in device order. Devices that can't capture NV12
// are left out.
QList<CameraInfo> findCameras(const QString &devDir);

// The V4L2 video encoder (a memory-to-memory device) under devDir; empty
// when there is none.
QString findEncoder(const QString &devDir);

// Sets one V4L2 control on a device, through its own file descriptor, so it
// works while the capture thread streams from the same device.
bool setControl(const QString &path, quint32 id, qint32 value);
bool getControl(const QString &path, quint32 id, qint32 *value);

// Streams NV12 frames from one camera on its own thread. A photo stops the
// preview, takes one frame at the sensor's full size, and starts it again.
class Capture : public QThread {
    Q_OBJECT

public:
    explicit Capture(QObject *parent = nullptr) : QThread(parent) {}
    ~Capture() override { stop(); }

    // video streams for a recording: the camera zooms its frames itself,
    // as far as it can, so the encoder gets them zoomed.
    void begin(const CameraInfo &camera, const QSize &preview, int rate = 30, bool video = false);
    void stop();
    void takePhoto(const QString &file);
    // Starts a recording with the next frame, and ends it; recorded
    // follows once the encoder has given its last picture.
    void record(const DirectRecording &recording);
    void finish();
    // The receiver says when it is done with a frame; until then no further
    // frame is sent, so a slow window drops frames rather than queueing them.
    void consumed() { m_pending = false; }
    // How the device is held and how far it is zoomed in, followed while it
    // streams: view turns the preview, to stand upright in the window; file
    // turns the photos and videos, to stand upright for whoever took them;
    // zoom, in percent, crops the preview and the photos, and is the
    // camera's own while it streams for video.
    void setView(int view, int file, int zoom) {
        m_viewTurn = view;
        m_fileTurn = file;
        m_zoom = zoom;
    }

signals:
    void preview(const QImage &image);
    // How far the camera zooms the stream that just began, in percent.
    void zoomRange(int top);
    // A photo was taken while the camera streams on, and is being written:
    // photoSaved follows.
    void photoTaken();
    void photoSaved(const QString &file);
    void failed(const QString &message);
    // A recording is on disk, with this many pictures; none means
    // it failed.
    void recorded(const QString &file, int frames);

protected:
    void run() override;

private:
    struct Stream;
    struct Encoder;
    bool open(Stream &stream, const QSize &size, int rate, QString *error);
    void close(Stream &stream);
    // Takes the next frame off the camera, without waiting: its buffer's
    // index, or -1. The frame is read in place until its buffer goes back.
    int dequeue(Stream &stream, RawFrame *out, QString *error);
    bool requeue(Stream &stream, int index, QString *error);
    // A photo from the camera's stills device, taken while it streams.
    bool readStill(RawFrame *out);
    // Turns a frame into the photo's file and says how it went.
    void savePhoto(const RawFrame &still, const QString &file);
    bool openEncoder(Encoder &encoder, const Stream &stream, const DirectRecording &recording);
    // Takes what the encoder has finished: frames go back to the camera,
    // pictures into the file. True once the last picture is out.
    bool serveEncoder(Encoder &encoder, Stream &stream);
    void closeEncoder(Encoder &encoder, Stream &stream, bool complete);

    CameraInfo m_camera;
    QSize m_preview;
    int m_rate = 30;
    bool m_video = false;
    DirectRecording m_request;
    bool m_requested = false;
    bool m_finish = false;
    std::atomic<bool> m_stop{false};
    std::atomic<bool> m_pending{false};
    std::atomic<int> m_viewTurn{0};
    std::atomic<int> m_fileTurn{0};
    std::atomic<int> m_zoom{100};
    QMutex m_mutex;
    QString m_photoFile;
    // Photos being written while the camera streams on.
    QThreadPool m_savers;
};
