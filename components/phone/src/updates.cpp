#include "updates.h"
#include "settingsfile.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QLocale>
#include <QSaveFile>
#include <QStandardPaths>
#include <QVersionNumber>
#include <signal.h>

namespace {
constexpr int Hour = 3600;

QString orOwn(const QString &path, QStandardPaths::StandardLocation place, const char *name) {
    return path.isEmpty() ? QStandardPaths::writableLocation(place) + name : path;
}
} // namespace

Updates::Updates(const Places &places, QObject *parent) : QObject(parent), m_places(places) {
    m_places.known = orOwn(places.known, QStandardPaths::GenericStateLocation, "/phone-suite/update.json");
    m_places.told = orOwn(places.told, QStandardPaths::GenericStateLocation, "/phone-suite/told");
    m_places.state = orOwn(places.state, QStandardPaths::RuntimeLocation, "/phone-suite-update.json");
    m_places.settings = SettingsFile::path(places.settings);
    m_installed = versionIn(m_places.installed);
    m_available = !m_installed.isEmpty() && QFileInfo(m_places.program).isExecutable();
    m_known = SettingsFile::read(m_places.known);
    if (!newest().isEmpty())
        m_phase = newer() ? "available" : "latest";

    connect(&m_check, &QProcess::finished, this, [this](int code) {
        if (code == 0) {
            m_known = SettingsFile::read(m_places.known);
            settle();
        } else {
            set("failed", code == 3 ? "network" : "check");
        }
    });
    connect(&m_check, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            set("failed", "check");
    });
    m_follow.setInterval(300);
    connect(&m_follow, &QTimer::timeout, this, &Updates::follow);
    // An installation that an earlier window began.
    if (m_available)
        follow();
}

QString Updates::versionIn(const QString &lock) { return SettingsFile::read(lock).value("version").toString(); }

bool Updates::newer() const {
    return QVersionNumber::fromString(newest()) > QVersionNumber::fromString(m_installed);
}

void Updates::settle() { set(newest().isEmpty() ? "unknown" : newer() ? "available" : "latest"); }

void Updates::set(const QString &phase, const QString &problem) {
    m_phase = phase;
    m_problem = problem;
    emit changed();
}

QString Updates::size() const { return QLocale(m_language).formattedDataSize(qint64(m_known.value("size").toDouble()), 1, QLocale::DataSizeSIFormat); }

QStringList Updates::news() const {
    const QJsonObject all = m_known.value("news").toObject();
    QJsonValue lines = all.value(m_language);
    if (lines.isUndefined())
        lines = all.value(m_language.section('-', 0, 0));
    if (lines.isUndefined())
        lines = all.value("en");
    QStringList news;
    for (const QJsonValue &line : lines.toArray())
        if (news.size() < 8)
            news << line.toString().left(200);
    return news;
}

QDateTime Updates::checked() const { return QDateTime::fromSecsSinceEpoch(qint64(m_known.value("checked").toDouble())); }

bool Updates::automatic() const {
    return SettingsFile::read(m_places.settings).value("updates").toObject().value("automatic").toBool();
}

void Updates::setAutomatic(bool on) {
    SettingsFile::write(m_places.settings, "updates", QJsonObject{{"automatic", on}});
    emit changed();
}

void Updates::setLanguage(const QString &language) {
    m_language = language;
    emit changed();
}

void Updates::open() {
    if (m_phase == "failed")
        settle();
    if ((m_phase == "unknown" || m_phase == "latest" || m_phase == "available")
        && qAbs(checked().secsTo(QDateTime::currentDateTime())) > Hour)
        look();
}

void Updates::proceed() {
    if (m_phase == "available")
        install();
    else if (m_phase == "done")
        emit restartRequested();
    else if (m_phase == "failed" && newer() && !m_unchecked)
        install();
    else if (m_phase == "unknown" || m_phase == "latest" || m_phase == "failed")
        look();
}

void Updates::look() {
    if (!m_available || m_check.state() != QProcess::NotRunning)
        return;
    m_unchecked = true;
    set("checking");
    m_check.setStandardOutputFile(QProcess::nullDevice());
    m_check.setStandardErrorFile(QProcess::nullDevice());
    m_check.start(m_places.program, {"check"});
}

void Updates::install() {
    QFile::remove(m_places.state);
    m_unchecked = false;
    m_progress = 0.;
    m_asked = QDateTime::currentSecsSinceEpoch();
    QProcess program;
    program.setProgram(m_places.program);
    program.setArguments({"install"});
    program.setStandardOutputFile(QProcess::nullDevice());
    program.setStandardErrorFile(QProcess::nullDevice());
    if (!program.startDetached())
        return set("failed", "install");
    set("downloading");
    m_follow.start();
}

void Updates::follow() {
    const QJsonObject state = SettingsFile::read(m_places.state);
    const QString phase = state.value("phase").toString();
    const pid_t pid = state.value("pid").toInt();
    const bool working = phase == "downloading" || phase == "installing";
    const bool alive = pid > 1 && kill(pid, 0) == 0;
    if (!m_follow.isActive()) {
        // Only an earlier window's that still runs. Old news is no news.
        if (!working || !alive)
            return;
        m_follow.start();
    } else if (state.isEmpty() && QDateTime::currentSecsSinceEpoch() - m_asked < 10) {
        return; // it has not begun to write
    }
    m_progress = qBound(0., state.value("progress").toDouble() / 100., 1.);
    if (working && alive)
        return set(phase);
    m_follow.stop();
    m_installed = versionIn(m_places.installed);
    if (phase == "done")
        set("done");
    else
        set("failed", phase == "failed" ? state.value("problem").toString() : "install");
}

void Updates::tellWhenNew(std::function<void(const QString &)> tell) {
    m_tell = std::move(tell);
    const auto told = [this] {
        QFile file(m_places.told);
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.read(64)).trimmed() : QString();
    };
    connect(this, &Updates::changed, this, [this, told] {
        if (m_phase != "available" || !automatic() || told() == newest())
            return;
        QDir().mkpath(QFileInfo(m_places.told).path());
        QSaveFile file(m_places.told);
        if (file.open(QIODevice::WriteOnly) && file.write(newest().toUtf8()) > 0 && file.commit())
            m_tell(newest());
    });
    const auto daily = [this] {
        // The package may have been replaced by hand since.
        m_installed = versionIn(m_places.installed);
        m_known = SettingsFile::read(m_places.known);
        if (automatic() && qAbs(checked().secsTo(QDateTime::currentDateTime())) > 24 * Hour)
            look();
    };
    connect(&m_daily, &QTimer::timeout, this, daily);
    m_daily.setTimerType(Qt::VeryCoarseTimer);
    m_daily.start(Hour * 1000);
    if (m_available)
        QTimer::singleShot(0, this, daily);
}
