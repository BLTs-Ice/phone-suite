#include "launcher.h"

#include <QDBusConnection>
#include <QDBusMessage>

namespace {

bool send(const QString &app, const QString &method, const QString &number) {
    QDBusMessage message = QDBusMessage::createMethodCall("org.omarchy." + app, "/org/omarchy/" + app,
                                                          "org.omarchy." + app, method);
    message << number;
    // No reply is awaited: starting the app can take longer than a click should.
    return QDBusConnection::sessionBus().send(message);
}

} // namespace

bool DBusLauncher::call(const QString &number) { return send("PhoneApp", "Call", number); }

bool DBusLauncher::message(const QString &number) { return send("MessagesApp", "Open", number); }
