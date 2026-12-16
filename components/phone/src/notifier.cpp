#include "notifier.h"
#include "wave.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QVariantMap>
#include <QtEndian>
#include <cmath>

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
    }
    return {};
}

void Notifier::show(const QString &key, Kind kind, const QString &summary, const QString &body, bool urgent) {
    QDBusMessage call = notifications("Notify");
    const QVariantMap hints{{"urgency", QVariant::fromValue(uchar(urgent ? 2 : 1))}, {"omarchy-glyph", glyph(kind)}};
    const QString app = kind == Message ? QStringLiteral("SMS") : kind == Sim ? QStringLiteral("SIM") : tr("Calls");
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

Ringer::~Ringer() { stop(); }

QByteArray Ringer::ringWave() {
    constexpr int rate = 16000;
    QByteArray samples;
    // A phone's small speaker barely plays a few hundred hertz, and the ear
    // hears 2 to 4 kHz best, so the ring is a trill of 2 and 2.5 kHz,
    // switching 20 times a second like a bell. The sine is softly squared
    // off: as loud at its peaks, but with more energy between them.
    auto tone = [&](double seconds) {
        const int n = int(seconds * rate);
        double phase = 0;
        for (int i = 0; i < n; ++i) {
            // A short fade at each end keeps the bursts from clicking.
            const double edge = qMin(1.0, qMin(i, n - i) / (0.01 * rate));
            const double frequency = (i / (rate / 20)) % 2 ? 2500 : 2000;
            phase += 2 * M_PI * frequency / rate;
            const double squared = std::tanh(2.5 * std::sin(phase)) / std::tanh(2.5);
            const qint16 sample = qToLittleEndian(qint16(0.9 * edge * squared * 32767));
            samples.append(reinterpret_cast<const char *>(&sample), 2);
        }
    };
    auto silence = [&](double seconds) { samples.append(QByteArray(int(seconds * rate) * 2, '\0')); };
    tone(0.4);
    silence(0.2);
    tone(0.4);
    silence(2.0);

    return waveFile(samples, rate);
}

void Ringer::start() {
    if (m_ringing)
        return;
    m_ringing = true;
    if (m_file.isEmpty()) {
        const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        m_file = QDir(runtime.isEmpty() ? QDir::tempPath() : runtime).filePath("phone-ring.wav");
        QFile file(m_file);
        if (file.open(QIODevice::WriteOnly))
            file.write(ringWave());
    }
    playOnce();
}

void Ringer::playOnce() {
    if (!m_ringing)
        return;
    m_player = new QProcess(this);
    connect(m_player, &QProcess::finished, this, [this, player = m_player](int code, QProcess::ExitStatus status) {
        player->deleteLater();
        // A player stop() killed is no longer m_player, and is not a failure.
        if (m_player == player) {
            m_player = nullptr;
            if (code != 0 || status != QProcess::NormalExit) {
                qWarning("phone-agent: pw-play failed (%d): %s", code, player->readAllStandardError().trimmed().constData());
                code = 1;
            }
            // One cycle per run, until the call stops ringing; a player that
            // fails would otherwise be restarted in a tight loop.
            if (code == 0)
                playOnce();
            else
                m_ringing = false;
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
    m_player->start("pw-play", {m_file});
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
