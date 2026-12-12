#pragma once

#include <QElapsedTimer>
#include <QEventLoopLocker>
#include <QHash>
#include <QObject>
#include <QSize>
#include <QStringList>
#include <QTimer>
#include <QImage>

#include <memory>

#include "capture.h"
#include "orientation.h"

// Where the app looks for cameras and keeps what it makes. The tests point
// these at temporary directories.
struct Places {
    QString devices = QStringLiteral("/dev");
    QString photos;
    QString videos;
    // Whether to look for the hardware video encoder; the tests say what
    // there is instead.
    bool probe = true;
    // The encoder's device: videos are recorded through it, and without
    // one there is no video mode.
    QString encoder;
    // Whether to ask the accelerometer how the device is held.
    bool sensor = true;
    // Cameras to show in place of looking for any: stand-ins with no device
    // behind them, for a look at the window where there is no camera.
    QList<CameraInfo> standIns;
};

// One way a video can be recorded.
struct VideoQuality {
    QString label;
    QSize size;
    int rate = 30;
    bool hevc = false;
    int bitrate = 0;
};

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList cameras READ cameras CONSTANT)
    Q_PROPERTY(int camera READ camera NOTIFY cameraChanged)
    Q_PROPERTY(bool front READ front NOTIFY cameraChanged)
    Q_PROPERTY(bool videoMode READ videoMode NOTIFY videoModeChanged)
    Q_PROPERTY(bool canRecord READ canRecord CONSTANT)
    Q_PROPERTY(QStringList videoQualities READ videoQualities NOTIFY cameraChanged)
    Q_PROPERTY(int videoQuality READ videoQuality NOTIFY videoQualityChanged)
    Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
    Q_PROPERTY(int recordedSeconds READ recordedSeconds NOTIFY recordedSecondsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
    Q_PROPERTY(QString problemDetail READ problemDetail NOTIFY problemChanged)
    Q_PROPERTY(QString lastFile READ lastFile NOTIFY lastFileChanged)
    Q_PROPERTY(int exposureBias READ exposureBias NOTIFY controlsChanged)
    Q_PROPERTY(bool autoFocus READ autoFocus NOTIFY controlsChanged)
    Q_PROPERTY(int focusPosition READ focusPosition NOTIFY controlsChanged)
    Q_PROPERTY(bool locked READ locked NOTIFY controlsChanged)
    Q_PROPERTY(int deviceTurn READ deviceTurn NOTIFY turnChanged)
    Q_PROPERTY(bool handheld READ handheld NOTIFY turnChanged)
    Q_PROPERTY(int screenTurn READ screenTurn NOTIFY turnChanged)
    Q_PROPERTY(qreal zoom READ zoom NOTIFY zoomChanged)
    Q_PROPERTY(bool canZoom READ canZoom NOTIFY zoomRangeChanged)

public:
    explicit Backend(const Places &places = Places(), QObject *parent = nullptr);
    ~Backend() override;

    // Starts the camera; the window calls it once it is up.
    Q_INVOKABLE void start();
    // The preview has drawn the picture it was sent, and can take the next.
    void previewShown() { m_capture.consumed(); }

    QStringList cameras() const;
    int camera() const { return m_camera; }
    bool front() const;
    bool videoMode() const { return m_videoMode; }
    bool canRecord() const { return !m_places.encoder.isEmpty(); }
    bool recording() const { return m_recording; }
    QStringList videoQualities() const;
    int videoQuality() const { return m_quality; }
    int recordedSeconds() const { return m_recordedSeconds; }
    bool busy() const { return m_busy; }
    // "" when all is well, else "nocamera", "camera", or "recorder"; the
    // window words it, so it follows a language switch.
    QString problem() const { return m_problem; }
    QString problemDetail() const { return m_problemDetail; }
    QString lastFile() const { return m_lastFile; }
    // 0 to 12, in thirds of a stop around 6.
    int exposureBias() const { return m_exposureBias; }
    bool autoFocus() const { return m_autoFocus; }
    int focusPosition() const { return m_focusPosition; }
    bool locked() const { return m_locked; }
    // Degrees the device is turned clockwise from upright: what is on the
    // controls turns against it, and photos and videos are saved upright
    // for whoever holds it so.
    int deviceTurn() const { return m_deviceTurn; }
    // A device that knows how it is held is one held in the hand, where the
    // camera takes the whole screen.
    bool handheld() const { return m_orientation.present(); }
    // Degrees the desktop has turned the screen to follow the device: the
    // window is upright for whoever holds the device turned that far.
    int screenTurn() const { return m_screenTurn; }
    // 1 shows all the camera sees; more crops to its middle.
    qreal zoom() const { return m_zoom; }
    // Photos are cropped to the zoom. A video's frames go to the encoder
    // as the camera gives them, so a video is zoomed as far as the camera
    // zooms them itself, which may be not at all.
    qreal topZoom() const { return m_videoMode ? m_videoZoom : maxZoom; }
    bool canZoom() const { return topZoom() > 1.0; }
    static constexpr qreal maxZoom = 5.0;
    // The camera's word on how far it zooms the stream that began, in percent.
    void cameraZooms(int percent);

    // The main action: a photo, or starting and stopping a recording.
    Q_INVOKABLE void primaryAction();
    Q_INVOKABLE void selectCamera(int index);
    // The next camera, back around to the first.
    Q_INVOKABLE void nextCamera();
    // From a rear camera to the front one and back.
    Q_INVOKABLE void flip();
    Q_INVOKABLE void setVideoMode(bool video);
    Q_INVOKABLE void nextVideoQuality();
    Q_INVOKABLE void setExposureBias(int step);
    Q_INVOKABLE void setAutoFocus(bool automatic);
    Q_INVOKABLE void setFocusPosition(int position);
    Q_INVOKABLE void refocus();
    Q_INVOKABLE void setLocked(bool locked);
    Q_INVOKABLE void openLast();
    Q_INVOKABLE void setZoom(qreal zoom);
    // The window says whether it is wider than tall: with the sensor, that
    // tells whether the desktop has turned the screen to follow the device.
    Q_INVOKABLE void setWindowSideways(bool sideways);
    // What the sensor says; also for the tests, which have none.
    void setDeviceTurn(int turn);
    // The turn of the screen that goes with a window's shape and a device's
    // turn. A desktop that follows the device shows a sideways window when
    // the device is; one that doesn't, or a computer with no sensor, leaves
    // the window as it was.
    static int screenTurnFor(bool sensor, bool sideways, int deviceTurn, int previous);

    // The ways the camera's video can be recorded.
    static QList<VideoQuality> qualitiesFor(const CameraInfo &camera);
    static QString stampedName(const QString &prefix, const QString &suffix, const QDateTime &when);

signals:
    void preview(const QImage &image);
    void cameraChanged();
    void videoModeChanged();
    void videoQualityChanged();
    void recordingChanged();
    void recordedSecondsChanged();
    void busyChanged();
    void problemChanged();
    void lastFileChanged();
    void controlsChanged();
    void turnChanged();
    void zoomChanged();
    void zoomRangeChanged();

private:
    void restart();
    void startRecording();
    void stopRecording();
    void onRecorded(const QString &file, int frames);
    VideoQuality quality() const;
    void setProblem(const QString &problem, const QString &detail = QString());
    void applyControls();
    void applyView();
    QSize previewSize() const;

    Places m_places;
    QList<CameraInfo> m_cameras;
    Capture m_capture;
    bool m_started = false;
    int m_camera = 0;
    bool m_videoMode = false;
    bool m_busy = false;
    // Photos taken and not yet written, and the last photo's name, which
    // the next one within the same second must not take.
    int m_unsaved = 0;
    QString m_lastStamp;
    int m_sameStamp = 0;
    QString m_problem;
    QString m_problemDetail;
    QString m_lastFile;
    int m_exposureBias = 6;
    bool m_autoFocus = true;
    int m_focusPosition = 128;
    bool m_locked = false;
    DeviceOrientation m_orientation;
    bool m_sensor = false;
    bool m_sideways = false;
    int m_deviceTurn = 0;
    int m_screenTurn = 0;
    qreal m_zoom = 1.0;
    qreal m_videoZoom = 1.0;

    bool m_recording = false;
    int m_quality = 0;
    // Keeps the app alive until a recording that has stopped is on disk.
    QHash<QString, std::shared_ptr<QEventLoopLocker>> m_finishingFiles;
    // Recordings stopped and not yet finished on disk.
    int m_finishing = 0;
    QString m_recordingFile;
    QElapsedTimer m_recordingClock;
    QTimer m_recordingTick;
    int m_recordedSeconds = 0;
};
