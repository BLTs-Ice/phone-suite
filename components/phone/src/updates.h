#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QTimer>
#include <functional>

// A newer Phone Suite: whether there is one, and its installation. The suite's
// phone-suite-update does both. It installs in a process of its own, which goes
// on without this window, and writes down how far it is. Without the suite, as
// in Phone built alone, there is nothing to update.
class Updates : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    // "unknown", "checking", "latest", "available", "downloading",
    // "installing", "done" or "failed".
    Q_PROPERTY(QString phase READ phase NOTIFY changed)
    // Whether it is looking that failed, and not an installation.
    Q_PROPERTY(bool unchecked READ unchecked NOTIFY changed)
    // Why it failed: "network", "check", "call", "password", "busy" or "install".
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    Q_PROPERTY(QString installed READ installed NOTIFY changed)
    Q_PROPERTY(QString newest READ newest NOTIFY changed)
    Q_PROPERTY(QString size READ size NOTIFY changed)
    Q_PROPERTY(QStringList news READ news NOTIFY changed)
    Q_PROPERTY(QDateTime checked READ checked NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(bool automatic READ automatic WRITE setAutomatic NOTIFY changed)

public:
    struct Places {
        QString program = QStringLiteral("/usr/bin/phone-suite-update");
        QString installed = QStringLiteral("/usr/share/licenses/phone-suite/components.lock");
        QString known = {}, state = {}, settings = {}, told = {}; // empty: the user's own
    };
    explicit Updates(QObject *parent = nullptr) : Updates(Places(), parent) {}
    explicit Updates(const Places &places, QObject *parent = nullptr);

    bool available() const { return m_available; }
    QString phase() const { return m_phase; }
    QString problem() const { return m_problem; }
    bool unchecked() const { return m_phase == "failed" && m_unchecked; }
    QString installed() const { return m_installed; }
    QString newest() const { return m_known.value("version").toString(); }
    QString size() const;
    QStringList news() const;
    QDateTime checked() const;
    double progress() const { return m_progress; }
    bool automatic() const;
    void setAutomatic(bool on);
    void setLanguage(const QString &language);

    // The page is on screen: look again if the last look is an hour old.
    Q_INVOKABLE void open();
    // What the page's button does now.
    Q_INVOKABLE void proceed();

    // For the agent: looks once a day, if the user wants that, and tells of
    // each version once.
    void tellWhenNew(std::function<void(const QString &version)> tell);

signals:
    void changed();
    void restartRequested();

private:
    void look();
    void install();
    void follow();
    void settle();
    void set(const QString &phase, const QString &problem = {});
    bool newer() const;
    static QString versionIn(const QString &lock);

    Places m_places;
    bool m_available;
    QString m_phase = QStringLiteral("unknown"), m_problem, m_installed, m_language;
    QJsonObject m_known;
    double m_progress = 0.;
    bool m_unchecked = false;
    QProcess m_check;
    QTimer m_follow, m_daily;
    qint64 m_asked = 0;
    std::function<void(const QString &)> m_tell;
};
