#include "appservice.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QUrl>

bool AppService::claim(const QString &number) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.registerService("org.omarchy.MessagesApp")) {
        bus.registerObject("/org/omarchy/MessagesApp", this, QDBusConnection::ExportScriptableSlots);
        return true;
    }
    QDBusMessage show = QDBusMessage::createMethodCall("org.omarchy.MessagesApp", "/org/omarchy/MessagesApp",
                                                       "org.omarchy.MessagesApp", number.isEmpty() ? "Show" : "Open");
    if (!number.isEmpty())
        show << number;
    bus.call(show, QDBus::Block, 2000);
    return false;
}

QString AppService::numberFrom(const QStringList &arguments) {
    // `messages NUMBER`, or an sms: link (sms:NUMBER, sms:NUMBER?body=...).
    for (const QString &argument : arguments) {
        if (argument.startsWith('-'))
            continue;
        QString number = argument;
        if (number.startsWith("sms:", Qt::CaseInsensitive) || number.startsWith("smsto:", Qt::CaseInsensitive))
            number = QUrl::fromPercentEncoding(number.section(':', 1).toUtf8());
        number = number.section('?', 0, 0).section(';', 0, 0).section(',', 0, 0).trimmed();
        if (!number.isEmpty())
            return number;
    }
    return {};
}

void AppService::Show() { emit showRequested(); }

void AppService::Open(const QString &number) {
    emit openRequested(number);
    emit showRequested();
}
