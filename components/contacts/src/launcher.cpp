#include "launcher.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

namespace {

bool send(const QString &app, const QString &method, const QVariant &argument) {
    QDBusMessage message = QDBusMessage::createMethodCall("org.omarchy." + app, "/org/omarchy/" + app,
                                                          "org.omarchy." + app, method);
    message << argument;
    // No reply is awaited: starting the app can take longer than a click should.
    return QDBusConnection::sessionBus().send(message);
}

} // namespace

bool DBusLauncher::call(const QString &number) { return send("PhoneApp", "Call", number); }

bool DBusLauncher::message(const QString &number) { return send("MessagesApp", "Open", number); }

void DBusLauncher::recordings(const QStringList &numbers, std::function<void(int count)> done) {
    auto message = QDBusMessage::createMethodCall("org.omarchy.Phone", "/org/omarchy/Phone", "org.omarchy.Phone",
                                                  "RecordingCount");
    message << numbers;
    message.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message, 2000));
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher, [watcher, done] {
        // A Phone from before recordings answers with an error.
        const QDBusPendingReply<int> reply = *watcher;
        done(reply.isValid() ? reply.value() : 0);
        watcher->deleteLater();
    });
}

bool DBusLauncher::showRecordings(const QStringList &numbers) { return send("PhoneApp", "ShowRecordings", numbers); }
