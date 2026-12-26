#include "sleepguard.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

SleepGuard::SleepGuard(const QString &why, QObject *parent) : QObject(parent) {
    auto request = QDBusMessage::createMethodCall("org.freedesktop.login1", "/org/freedesktop/login1",
                                                  "org.freedesktop.login1.Manager", "Inhibit");
    request << "sleep" << "phone" << why << "block";
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(request, 2000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        const QDBusPendingReply<QDBusUnixFileDescriptor> reply = *watcher;
        if (reply.isValid())
            m_lock = reply.value();
        else
            qWarning("phone: the phone may sleep: %s", qPrintable(reply.error().message()));
        watcher->deleteLater();
    });
}
