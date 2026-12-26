#include "appservice.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QUrl>

bool AppService::claim(const QString &number, bool sim) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.registerService("org.omarchy.PhoneApp")) {
        bus.registerObject("/org/omarchy/PhoneApp", this, QDBusConnection::ExportScriptableSlots);
        return true;
    }
    QDBusMessage show = QDBusMessage::createMethodCall("org.omarchy.PhoneApp", "/org/omarchy/PhoneApp",
                                                       "org.omarchy.PhoneApp",
                                                       sim ? "ShowSim" : number.isEmpty() ? "Show" : "Dial");
    if (!sim && !number.isEmpty())
        show << number;
    bus.call(show, QDBus::Block, 2000);
    return false;
}

void AppService::Show() { emit showRequested(); }

void AppService::Dial(const QString &number) {
    emit dialRequested(number);
    emit showRequested();
}

void AppService::Call(const QString &number) {
    emit callRequested(number);
    emit showRequested();
}

void AppService::ShowSim() {
    emit simRequested();
    emit showRequested();
}

void AppService::ShowRecordings(const QStringList &numbers) {
    emit recordingsRequested(numbers);
    emit showRequested();
}

QString AppService::numberFrom(const QStringList &arguments) {
    // `phone NUMBER` or `phone tel:NUMBER` (the launcher's %u for a tel: link).
    for (const QString &argument : arguments) {
        if (argument.startsWith('-') || argument == "agent")
            continue;
        QString number = argument;
        if (number.startsWith("tel:", Qt::CaseInsensitive))
            number = QUrl::fromPercentEncoding(number.mid(4).toUtf8());
        number = number.section(';', 0, 0).trimmed();
        if (!number.isEmpty())
            return number;
    }
    return {};
}
