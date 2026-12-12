#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusUnixFileDescriptor>

// A dark display is fine during a call. Suspending the application processor
// would stop audio. The lock belongs to the call, including during a retry.
class CallSleep final : public QObject {
public:
    CallSleep() {
        auto request = QDBusMessage::createMethodCall("org.freedesktop.login1", "/org/freedesktop/login1",
                                                      "org.freedesktop.login1.Manager", "Inhibit");
        request << "sleep" << "phone-voice" << "Active phone call" << "block";
        auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(request, 2000), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
            QDBusPendingReply<QDBusUnixFileDescriptor> reply = *watcher;
            if (reply.isValid())
                descriptor = reply.value();
            if (!held())
                qWarning("phone-voice: sleep inhibition unavailable");
            watcher->deleteLater();
        });
    }
    bool held() const { return descriptor.isValid(); }

private:
    QDBusUnixFileDescriptor descriptor;
};
