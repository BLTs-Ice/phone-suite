#include "audio.h"
#include "callgate.h"
#include "callpath.h"
#include "callsleep.h"
#include "modem/cellularlink.h"
#include "modem/endpoints.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QFile>
#include <QJsonDocument>
#include <QTimer>
#include <array>
#include <sys/prctl.h>

namespace {
QJsonObject snapshot(const QString &file) {
    QFile status(file);
    if (!status.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(status.readAll()).object();
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    prctl(PR_SET_DUMPABLE, 0);
    QString error;
    const auto endpoints = ModemEndpoints::load(&error);
    if (!endpoints) {
        qCritical("phone-voice: %s", qPrintable(error));
        return 1;
    }
    if (!endpoints->basebandAudio)
        return 0;
    const bool stats = app.arguments().contains("--stats");
    const bool once = app.arguments().contains("--once");
    auto bus = QDBusConnection::sessionBus();
    if (!bus.registerService("org.omarchy.PhoneVoice")) {
        qWarning("phone-voice: another instance or no session bus");
        return 1;
    }
    CellularLink link(endpoints->control, endpoints->events);
    Voice::CallGate calls;
    QTimer tick, guard, retry;
    tick.setTimerType(Qt::PreciseTimer);
    tick.setInterval(5);
    guard.setInterval(80);
    retry.setSingleShot(true);
    retry.setInterval(500);
    // Retain a mute across device retries, hold and a temporary loss of the
    // modem subscription. An ended call or fresh dial/ring resets both controls.
    std::array<Voice::Mode, 256> modes{};
    std::unique_ptr<Audio> audio;
    std::unique_ptr<CallSleep> sleep;
    int current = -1, retries = 0;
    auto closeAudio = [&] {
        tick.stop();
        retry.stop();
        audio.reset();
    };

    auto reconcile = [&] {
        const int id = calls.pending() ? calls.selected(snapshot(endpoints->status)) : -1;
        if (current != id) {
            closeAudio();
            sleep.reset();
            if (current >= 0) {
                qInfo("phone-voice: closed");
                if (once) {
                    app.exit(0);
                    return;
                }
            }
            retries = 0;
            current = id;
            if (current >= 0)
                sleep = std::make_unique<CallSleep>();
        }
        if (!calls.pending())
            guard.stop();
        else if (!guard.isActive())
            guard.start();
        if (current >= 0 && !audio && !retry.isActive() && retries <= 2) {
            audio = std::make_unique<Audio>(stats, current, modes[current]);
            tick.start();
        }
    };

    QObject::connect(&link, &CellularLink::connectedChanged, &app, [&](bool connected) {
        // The service may have been updated to one that carries the sound of
        // calls. The unit checks this too, but only when it starts.
        if (connected && QFile::exists(QStringLiteral("/usr/lib/cellular/out/voice/cellular-voice"))) {
            qInfo("phone-voice: the cellular service carries the sound");
            closeAudio();
            QMetaObject::invokeMethod(&app, &QCoreApplication::quit, Qt::QueuedConnection);
            return;
        }
        calls.connected(connected);
        reconcile();
        if (connected && stats)
            qInfo("phone-voice: waiting for an answered call");
    });
    QObject::connect(&link, &CellularLink::callEvent, &app, [&](const QJsonObject &event) {
        const int id = event["id"].toInt(-1);
        const auto state = event["state"].toString();
        if (id >= 0 && id < int(modes.size()) &&
            (state == "ended" || state == "incoming" || state == "dialing"))
            modes[id] = {};
        calls.event(event);
        reconcile();
    });
    QObject::connect(&guard, &QTimer::timeout, &app, reconcile);
    QObject::connect(&retry, &QTimer::timeout, &app, reconcile);
    QObject::connect(&tick, &QTimer::timeout, &app, [&] {
        if (!audio)
            return;
        if (!audio->advance()) {
            // Allow a transient device/server failure to clear. Every retry
            // passes the same live-call checks and gets fresh, empty buffers.
            closeAudio();
            if (++retries <= 2)
                retry.start();
            else if (once)
                app.exit(2);
        }
    });
    link.start();
    return app.exec();
}
