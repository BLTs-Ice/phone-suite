#include "notifier.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QProcess>
#include <QVariantMap>

namespace {

QDBusMessage notifications(const QString &method) {
    return QDBusMessage::createMethodCall("org.freedesktop.Notifications", "/org/freedesktop/Notifications",
                                          "org.freedesktop.Notifications", method);
}

} // namespace

QString Notifier::glyph(Kind kind) {
    // Material Design Icons in the shell's Nerd Font: an envelope for a
    // message, a handset for a call, the handset with its arrow for a missed one.
    switch (kind) {
    case Message:
        return QString::fromUcs4(U"\U000F01EE"); // md-email
    case Call:
        return QString::fromUcs4(U"\U000F03F2"); // md-phone
    case MissedCall:
        return QString::fromUcs4(U"\U000F03FA"); // md-phone_missed
    case Sim:
        return QString::fromUcs4(U"\U000F04A7"); // md-sim
    case Recording:
        return QString::fromUcs4(U"\U000F0EC3"); // md-record_circle_outline
    case Update:
        return QString::fromUcs4(U"\U000F06B0"); // md-update
    }
    return {};
}

void Notifier::show(const QString &key, Kind kind, const QString &summary, const QString &body, bool urgent) {
    QDBusMessage call = notifications("Notify");
    const QVariantMap hints{{"urgency", QVariant::fromValue(uchar(urgent ? 2 : 1))}, {"omarchy-glyph", glyph(kind)}};
    const QString app = kind == Message ? QStringLiteral("SMS") : kind == Sim ? QStringLiteral("SIM")
                      : kind == Update ? QStringLiteral("Phone Suite") : tr("Calls");
    call << app << m_ids.value(key, 0u) << QString() << summary << body << QStringList() << hints << (urgent ? 0 : -1);
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, key](QDBusPendingCallWatcher *w) {
        const QDBusPendingReply<uint> reply = *w;
        if (reply.isValid())
            m_ids.insert(key, reply.value());
        w->deleteLater();
    });
}

void Notifier::withdraw(const QString &key) {
    const uint id = m_ids.take(key);
    if (!id)
        return;
    QDBusMessage call = notifications("CloseNotification");
    call << id;
    QDBusConnection::sessionBus().asyncCall(call);
}

#ifndef SMS_AGENT_ONLY
Ringer::~Ringer() { stop(); }

Ringer::Ringer(const Ringtones &tones, QObject *parent) : QObject(parent), m_tones(tones) {}

void Ringer::start() {
    if (m_ringing)
        return;
    m_ringing = true;
    // Read now: the window may have changed it since the last call.
    const QString tone = m_tones.current();
    m_standard = tone == Ringtones::standard();
    m_file = m_tones.file(tone);
    playOnce();
}

void Ringer::playOnce() {
    if (!m_ringing)
        return;
    m_player = new QProcess(this);
    m_started.start();
    connect(m_player, &QProcess::finished, this, [this, player = m_player](int code, QProcess::ExitStatus status) {
        player->deleteLater();
        // A player stop() killed is no longer m_player, and is not a failure.
        if (m_player != player)
            return;
        m_player = nullptr;
        if (code != 0 || status != QProcess::NormalExit) {
            qWarning("phone-agent: pw-play failed (%d): %s", code, player->readAllStandardError().trimmed().constData());
            failed();
        } else if (m_started.elapsed() < 100) {
            qWarning("phone-agent: the ringtone has no sound");
            failed();
        } else {
            // One cycle per run, until the call stops ringing.
            playOnce();
        }
    });
    connect(m_player, &QProcess::errorOccurred, this, [this, player = m_player](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart && m_player == player) {
            qWarning("phone-agent: cannot ring: %s", qPrintable(player->errorString()));
            m_player = nullptr;
            m_ringing = false;
            player->deleteLater();
        }
    });
    m_player->start(m_program, {m_file});
}

// A file of the user that cannot be played must not cost them the call. The
// standard tone gets one try, so that nothing restarts in a tight loop.
void Ringer::failed() {
    if (m_standard) {
        m_ringing = false;
        return;
    }
    m_standard = true;
    m_file = m_tones.file(Ringtones::standard());
    playOnce();
}

void Ringer::stop() {
    m_ringing = false;
    if (QProcess *player = m_player) {
        m_player = nullptr;
        // Its finished handler deletes it; this player is no longer m_player,
        // so the handler does not start another cycle.
        player->kill();
    }
}
#endif
