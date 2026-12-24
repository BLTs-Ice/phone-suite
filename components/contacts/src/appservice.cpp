#include "appservice.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QFileInfo>

bool AppService::claim(const QStringList &files) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.registerService("org.omarchy.ContactsApp")) {
        bus.registerObject("/org/omarchy/ContactsApp", this, QDBusConnection::ExportScriptableSlots);
        return true;
    }
    const auto ask = [&bus](const QString &method, const QVariantList &arguments = {}) {
        QDBusMessage message = QDBusMessage::createMethodCall("org.omarchy.ContactsApp", "/org/omarchy/ContactsApp",
                                                              "org.omarchy.ContactsApp", method);
        message.setArguments(arguments);
        bus.call(message, QDBus::Block, 2000);
    };
    for (const QString &file : files)
        ask("Import", {file});
    ask("Show");
    return false;
}

QStringList AppService::filesFrom(const QStringList &arguments) {
    QStringList files;
    for (const QString &argument : arguments)
        if (const QFileInfo file(argument); !argument.startsWith('-') && file.isFile())
            files << file.absoluteFilePath();
    return files;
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

void AppService::Import(const QString &path) { emit importRequested(path); }
