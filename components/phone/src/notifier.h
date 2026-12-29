#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QString>

#include "ringtones.h"

// Desktop notifications (org.freedesktop.Notifications). A key names a
// notification so a later one replaces it, and so it can be withdrawn: the
// ringing call's notification goes once the call is answered or ends.
//
// Each carries a glyph (the omarchy-glyph hint) rather than an icon: the
// Omarchy shell draws it in the theme's colours. The shell prefers any icon
// it can find for the app's name, so the names are ones no icon theme has
// ("Phone" would find Adwaita's picture of a handset device).
class Notifier : public QObject {
    Q_OBJECT

public:
    enum Kind { Message, Call, MissedCall, Sim, Recording, Update };
    using QObject::QObject;

    static QString glyph(Kind kind);
    virtual void show(const QString &key, Kind kind, const QString &summary, const QString &body, bool urgent = false);
    virtual void withdraw(const QString &key);

private:
    QHash<QString, uint> m_ids;
};

#ifndef SMS_AGENT_ONLY
// The ring of an incoming call: the chosen ringtone, played on the speakers
// until stopped.
class Ringer : public QObject {
    Q_OBJECT

public:
    explicit Ringer(const Ringtones &tones = Ringtones(), QObject *parent = nullptr);
    ~Ringer() override;

    virtual void start();
    virtual void stop();
    bool ringing() const { return m_ringing; }

    // Tests run a program of their own in place of pw-play.
    void setProgram(const QString &program) { m_program = program; }

protected:
    bool m_ringing = false;

private:
    void playOnce();
    void failed();

    Ringtones m_tones;
    class QProcess *m_player = nullptr;
    QString m_program = QStringLiteral("pw-play");
    QString m_file;
    bool m_standard = false;
    QElapsedTimer m_started;
};
#endif
