#include "appservice.h"

#include <QDBusConnection>
#include <QDBusMessage>

bool AppService::claim() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.registerService("org.omarchy.ContactsApp")) {
        bus.registerObject("/org/omarchy/ContactsApp", this, QDBusConnection::ExportScriptableSlots);
        return true;
    }
    bus.call(QDBusMessage::createMethodCall("org.omarchy.ContactsApp", "/org/omarchy/ContactsApp",
                                            "org.omarchy.ContactsApp", "Show"), QDBus::Block, 2000);
    return false;
}

void AppService::Show() { emit showRequested(); }

void AppService::Add(const QString &number) {
    emit addRequested(number);
    emit showRequested();
}

void AppService::Edit(const QString &key) {
    emit editRequested(key);
    emit showRequested();
}
