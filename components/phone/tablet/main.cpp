// The Messages client uses the same D-Bus name on both device families.
// This service has no call methods, window, ringer or audio helpers.
#include <QGuiApplication>
#include <QStandardPaths>

#include "agent.h"
#include "contactbook.h"
#include "modem/cellularlink.h"
#include "modem/endpoints.h"
#include "notifier.h"
#include "settingsfile.h"
#include "store.h"
#include "translator.h"

int main(int argc, char *argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    QCoreApplication::setApplicationName("messages-agent");
    Translator translator;
    translator.followSettings(SettingsFile::path());
    app.installTranslator(&translator);

    // Retain conversations when switching from an older combined installation.
    const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    Store store(qEnvironmentVariable("PHONE_STORE", data + "/phone/phone.sqlite"));
    QString error;
    const auto endpoints = ModemEndpoints::load(&error);
    if (!endpoints || !store.open(&error)) {
        qCritical("messages-agent: %s", qPrintable(error));
        return 1;
    }
    CellularLink link(endpoints->control, endpoints->events);
    Notifier notifier;
    ContactBook book(qEnvironmentVariable("CONTACTS_DIR"));
    Agent agent(&store, &link, &notifier, nullptr, endpoints->spool, nullptr, false);
    agent.setStatusPath(endpoints->status);
    agent.setNamer([&book](const QString &number) { return book.nameFor(number); });
    if (!agent.registerOnBus()) {
        qCritical("messages-agent: the messaging service is already running");
        return 1;
    }
    agent.start();
    return app.exec();
}
