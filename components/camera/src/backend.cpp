#include "backend.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QEventLoopLocker>
#include <QFile>
#include <QStandardPaths>
#include <QUrl>

#include <linux/videodev2.h>
#include <memory>

Backend::Backend(const Places &places, QObject *parent)
    : QObject(parent), m_places(places), m_orientation(places.sensor) {
    connect(&m_orientation, &DeviceOrientation::changed, this, [this] { setDeviceTurn(m_orientation.turn()); });
    if (m_places.photos.isEmpty())
        m_places.photos = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + "/Camera";
    if (m_places.videos.isEmpty())
        m_places.videos = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + "/Camera";

    m_cameras = m_places.standIns.isEmpty() ? findCameras(m_places.devices) : m_places.standIns;
    if (m_places.probe)
        m_places.encoder = findEncoder(m_places.devices);
    if (m_cameras.isEmpty())
        m_problem = "nocamera";

    connect(&m_capture, &Capture::preview, this, &Backend::preview);
    connect(&m_capture, &Capture::recorded, this, &Backend::onRecorded);
    connect(&m_capture, &Capture::zoomRange, this, &Backend::cameraZooms);
    connect(&m_capture, &Capture::photoSaved, this, [this](const QString &file) {
        m_lastFile = file;
        emit lastFileChanged();
        m_unsaved = qMax(0, m_unsaved - 1);
        m_busy = false;
        emit busyChanged();
    });
    // A camera that gives photos while it streams takes the next one while
    // this one is written, but no more than two wait to be written.
    connect(&m_capture, &Capture::photoTaken, this, [this] {
        if (++m_unsaved < 2 && m_busy) {
            m_busy = false;
            emit busyChanged();
        }
    });
    connect(&m_capture, &Capture::failed, this, [this](const QString &message) {
        m_unsaved = 0;
        if (m_busy) {
            m_busy = false;
            emit busyChanged();
        }
        stopRecording();
        setProblem("camera", message);
    });

    m_recordingTick.setInterval(250);
    connect(&m_recordingTick, &QTimer::timeout, this, [this] {
        const int seconds = int(m_recordingClock.elapsed() / 1000);
        if (seconds != m_recordedSeconds) {
            m_recordedSeconds = seconds;
            emit recordedSecondsChanged();
        }
    });
}

Backend::~Backend() {
    // A recording still running when the app goes is finished, not cut off.
    stopRecording();
    m_capture.stop();
    QElapsedTimer patience;
    patience.start();
    while (m_finishing > 0 && patience.elapsed() < 20000)
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 100);
}

void Backend::start() {
    if (m_started)
        return;
    m_started = true;
    restart();
}

QStringList Backend::cameras() const {
    QStringList names;
    for (const CameraInfo &camera : m_cameras)
        names << camera.name;
    return names;
}

bool Backend::front() const {
    return m_camera < m_cameras.size() && m_cameras[m_camera].front;
}

QSize Backend::previewSize() const {
    // Video is recorded at the preview's size; a photo's preview has the
    // photo's 4:3 shape.
    return m_videoMode ? quality().size : QSize(1024, 768);
}

QList<VideoQuality> Backend::qualitiesFor(const CameraInfo &camera) {
    // iOS's rates: H.264 at 130 MB a minute for 1080p30, 175 MB for
    // 1080p60 and 350 MB for 4K30; 4K60 only as HEVC, at 400 MB.
    QList<VideoQuality> qualities{{"1080p 30", QSize(1920, 1080), 30, false, 17000000}};
    if (camera.rateHd >= 60)
        qualities << VideoQuality{"1080p 60", QSize(1920, 1080), 60, false, 23000000};
    if (camera.rateUhd >= 30)
        qualities << VideoQuality{"4K 30", QSize(3840, 2160), 30, false, 46000000};
    if (camera.rateUhd >= 60)
        qualities << VideoQuality{"4K 60", QSize(3840, 2160), 60, true, 54000000};
    return qualities;
}

VideoQuality Backend::quality() const {
    if (m_camera >= m_cameras.size())
        return qualitiesFor(CameraInfo()).first();
    const QList<VideoQuality> qualities = qualitiesFor(m_cameras[m_camera]);
    return qualities.value(m_quality, qualities.first());
}

QStringList Backend::videoQualities() const {
    QStringList labels;
    if (m_camera < m_cameras.size()) {
        for (const VideoQuality &quality : qualitiesFor(m_cameras[m_camera]))
            labels << quality.label;
    }
    return labels;
}

void Backend::nextVideoQuality() {
    const int count = videoQualities().size();
    if (count < 2 || m_busy || recording())
        return;
    m_quality = (m_quality + 1) % count;
    emit videoQualityChanged();
    if (m_videoMode)
        restart();
}

int Backend::screenTurnFor(bool sensor, bool sideways, int deviceTurn, int previous) {
    if (!sensor)
        return 0;
    const int first = sideways ? 90 : 0;
    const auto fits = [first](int turn) { return turn == first || turn == first + 180; };
    return fits(deviceTurn) ? deviceTurn : fits(previous) ? previous : first;
}

void Backend::setDeviceTurn(int turn) {
    m_sensor = true;
    m_deviceTurn = ((turn % 360) + 360) % 360 / 90 * 90;
    m_screenTurn = screenTurnFor(m_sensor, m_sideways, m_deviceTurn, m_screenTurn);
    applyView();
    emit turnChanged();
}

void Backend::setWindowSideways(bool sideways) {
    if (sideways == m_sideways)
        return;
    m_sideways = sideways;
    const int turn = screenTurnFor(m_sensor, m_sideways, m_deviceTurn, m_screenTurn);
    if (turn == m_screenTurn)
        return;
    m_screenTurn = turn;
    applyView();
    emit turnChanged();
}

void Backend::setZoom(qreal zoom) {
    zoom = qBound(1.0, zoom, topZoom());
    if (qFuzzyCompare(zoom, m_zoom))
        return;
    m_zoom = zoom;
    applyView();
    emit zoomChanged();
}

void Backend::cameraZooms(int percent) {
    const qreal top = qMax(1.0, percent / 100.0);
    if (qFuzzyCompare(top, m_videoZoom))
        return;
    m_videoZoom = top;
    emit zoomRangeChanged();
    setZoom(m_zoom);
}

void Backend::applyView() {
    m_capture.setView(m_screenTurn, m_deviceTurn, qRound(m_zoom * 100));
}

void Backend::restart() {
    if (m_cameras.isEmpty() || !m_started)
        return;
    stopRecording();
    m_capture.stop();
    setProblem(QString());
    // Each camera, and each of photo and video, starts with all it sees.
    setZoom(1.0);
    cameraZooms(100);
    applyView();
    // A stand-in has no device to open.
    if (m_cameras[m_camera].path.isEmpty())
        return;
    m_capture.begin(m_cameras[m_camera], previewSize(), m_videoMode ? quality().rate : 30, m_videoMode);
    applyControls();
}

void Backend::primaryAction() {
    if (m_cameras.isEmpty() || !m_problem.isEmpty() || m_busy)
        return;
    if (m_videoMode) {
        if (recording())
            stopRecording();
        else
            startRecording();
        return;
    }
    if (!QDir().mkpath(m_places.photos)) {
        setProblem("recorder", m_places.photos);
        return;
    }
    m_busy = true;
    emit busyChanged();
    // Photos follow each other faster than their names' seconds.
    QString name = stampedName("IMG", "jpg", QDateTime::currentDateTime());
    if (name == m_lastStamp) {
        name.insert(name.lastIndexOf('.'), QString("_%1").arg(++m_sameStamp + 1));
    } else {
        m_lastStamp = name;
        m_sameStamp = 0;
    }
    m_capture.takePhoto(m_places.photos + "/" + name);
}

QString Backend::stampedName(const QString &prefix, const QString &suffix, const QDateTime &when) {
    return QString("%1_%2.%3").arg(prefix, when.toString("yyyyMMdd_HHmmss"), suffix);
}

void Backend::startRecording() {
    if (!canRecord())
        return;
    if (!QDir().mkpath(m_places.videos)) {
        setProblem("recorder", m_places.videos);
        return;
    }
    m_recordingFile = m_places.videos + "/" + stampedName("VID", "mp4", QDateTime::currentDateTime());
    // The camera's frames go to the encoder as they are, and its pictures
    // and the microphone's sound are written into the file together, as
    // they come.
    const VideoQuality chosen = quality();
    m_recording = true;
    m_capture.record({m_places.encoder, m_recordingFile, chosen.hevc, chosen.bitrate, true});
    m_recordedSeconds = 0;
    emit recordedSecondsChanged();
    m_recordingClock.start();
    m_recordingTick.start();
    emit recordingChanged();
}

void Backend::onRecorded(const QString &file, int frames) {
    // An encoder that gave up ends the recording by itself.
    if (m_recording && file == m_recordingFile)
        stopRecording();
    if (!m_finishingFiles.remove(file))
        return;
    --m_finishing;
    if (frames > 0) {
        m_lastFile = file;
        emit lastFileChanged();
    } else if (m_problem.isEmpty()) {
        setProblem("recorder", file);
    }
}

void Backend::stopRecording() {
    if (!m_recording)
        return;
    m_recording = false;
    m_recordingTick.stop();
    emit recordingChanged();
    // The file is finished on the camera's thread, which can outlast the
    // window: the app stays alive until it has.
    ++m_finishing;
    m_finishingFiles.insert(m_recordingFile, std::make_shared<QEventLoopLocker>());
    m_capture.finish();
}

void Backend::selectCamera(int index) {
    if (index < 0 || index >= m_cameras.size() || index == m_camera || m_busy)
        return;
    m_camera = index;
    m_quality = 0;
    emit videoQualityChanged();
    // Each camera has its own controls, and starts from its defaults.
    m_exposureBias = 6;
    m_autoFocus = true;
    m_locked = false;
    emit cameraChanged();
    emit controlsChanged();
    restart();
}

void Backend::nextCamera() {
    if (!m_cameras.isEmpty())
        selectCamera((m_camera + 1) % m_cameras.size());
}

void Backend::flip() {
    for (int i = 0; i < m_cameras.size(); ++i) {
        if (m_cameras[i].front != front()) {
            selectCamera(i);
            return;
        }
    }
}

void Backend::setVideoMode(bool video) {
    if (video == m_videoMode || m_busy || (video && !canRecord()))
        return;
    stopRecording();
    m_videoMode = video;
    emit videoModeChanged();
    emit zoomRangeChanged();
    setZoom(m_zoom);
    restart();
}

void Backend::applyControls() {
    if (m_cameras.isEmpty())
        return;
    const QString &path = m_cameras[m_camera].path;
    setControl(path, V4L2_CID_AUTO_EXPOSURE_BIAS, m_exposureBias);
    setControl(path, V4L2_CID_FOCUS_AUTO, m_autoFocus);
    if (!m_autoFocus)
        setControl(path, V4L2_CID_FOCUS_ABSOLUTE, m_focusPosition);
    setControl(path, V4L2_CID_3A_LOCK, m_locked ? V4L2_LOCK_EXPOSURE | V4L2_LOCK_WHITE_BALANCE | V4L2_LOCK_FOCUS : 0);
}

void Backend::setExposureBias(int step) {
    step = qBound(0, step, 12);
    if (step == m_exposureBias)
        return;
    m_exposureBias = step;
    emit controlsChanged();
    applyControls();
}

void Backend::setAutoFocus(bool automatic) {
    if (automatic == m_autoFocus)
        return;
    m_autoFocus = automatic;
    if (!automatic && !m_cameras.isEmpty()) {
        // Manual focus starts from where the lens is.
        qint32 position = m_focusPosition;
        if (getControl(m_cameras[m_camera].path, V4L2_CID_FOCUS_ABSOLUTE, &position))
            m_focusPosition = position;
    }
    emit controlsChanged();
    applyControls();
}

void Backend::setFocusPosition(int position) {
    position = qBound(0, position, 255);
    if (position == m_focusPosition && !m_autoFocus)
        return;
    m_focusPosition = position;
    m_autoFocus = false;
    emit controlsChanged();
    applyControls();
}

void Backend::refocus() {
    if (!m_autoFocus || m_locked) {
        m_autoFocus = true;
        m_locked = false;
        emit controlsChanged();
        applyControls();
    }
    if (!m_cameras.isEmpty())
        setControl(m_cameras[m_camera].path, V4L2_CID_AUTO_FOCUS_START, 1);
}

void Backend::setLocked(bool locked) {
    if (locked == m_locked)
        return;
    m_locked = locked;
    emit controlsChanged();
    applyControls();
}

void Backend::openLast() {
    if (!m_lastFile.isEmpty())
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_lastFile));
}

void Backend::setProblem(const QString &problem, const QString &detail) {
    if (problem == m_problem && detail == m_problemDetail)
        return;
    m_problem = problem;
    m_problemDetail = detail;
    emit problemChanged();
}
