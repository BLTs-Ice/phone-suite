#pragma once

#include <QHash>
#include <QObject>
#include <QString>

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
    enum Kind { Message, Call, MissedCall, Sim };
    using QObject::QObject;

    static QString glyph(Kind kind);
    virtual void show(const QString &key, Kind kind, const QString &summary, const QString &body, bool urgent = false);
    virtual void withdraw(const QString &key);

private:
    QHash<QString, uint> m_ids;
};

// The ring of an incoming call, played on the speakers until stopped.
class Ringer : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;
    ~Ringer() override;

    virtual void start();
    virtual void stop();
    bool ringing() const { return m_ringing; }

    // A two-tone ring (400 and 450 Hz, twice 0.4 s, then 2 s of silence) as
    // 16-bit mono WAV, made here rather than shipped as a sound file.
    static QByteArray ringWave();

protected:
    bool m_ringing = false;

private:
    void playOnce();

    class QProcess *m_player = nullptr;
    QString m_file;
};
