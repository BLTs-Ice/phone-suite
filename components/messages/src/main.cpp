// messages: text messages (SMS) through the phone agent.

#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include "appservice.h"
#include "backend.h"
#include "contactbook.h"
#include "messagestore.h"
#include "phoneclient.h"
#include "theme.h"
#include "translator.h"

int main(int argc, char *argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("messages");
    app.setApplicationVersion("0.1.0");

    // Matches the window to messages.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon. The compiled-in copy covers
    // a run from build/, and needs qt6-svg's icon engine.
    app.setDesktopFileName("messages");
    app.setWindowIcon(QIcon::fromTheme("messages", QIcon(":/messages.svg")));

    QQuickStyle::setStyle("Material");
    // Letters drawn by the CPU. On the iPhone 8 Plus, Qt's own way loses the
    // right edge of bold ones on their way to the GPU.
    QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the language changes.
    Translator translator;
    translator.followPhone(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/phone/settings.json");
    app.installTranslator(&translator);

    // One window: a second start shows the first.
    AppService service;
    const QString startNumber = AppService::numberFrom(app.arguments().mid(1));
    if (!qEnvironmentVariableIsSet("OMARCHY_LOOK_SCREENSHOT") && !service.claim(startNumber))
        return 0;

    Theme theme;
    // The phone agent's store; MESSAGES_STORE points elsewhere (the demo
    // store for screenshots).
    MessageStore store(qEnvironmentVariable("MESSAGES_STORE",
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/phone/phone.sqlite"));
    DBusPhoneClient client;
    client.radio.setTablet(QFileInfo::exists(QCoreApplication::applicationDirPath() + "/../lib/phone-suite/messages-agent"));
    Backend backend(&store, &client);
    ContactBook book(qEnvironmentVariable("CONTACTS_DIR"));
    backend.setContactBook(&book);

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;
    QObject *root = engine.rootObjects().constFirst();
    const auto openConversation = [root](const QString &number) {
        QMetaObject::invokeMethod(root, "openConversation", Q_ARG(QVariant, number));
    };
    if (!startNumber.isEmpty())
        openConversation(startNumber);
    QObject::connect(&service, &AppService::openRequested, root, openConversation);
    // Asked to show: as the phone app does it, a window not already in front
    // is mapped again, so the compositor puts it on top, maximised.
    QElapsedTimer started;
    started.start();
    QObject::connect(&service, &AppService::showRequested, root, [root, &started] {
        auto *window = qobject_cast<QQuickWindow *>(root);
        if (!window || started.elapsed() < 3000 || (window->isVisible() && window->isActive()))
            return;
        window->setVisible(false);
        window->setVisible(true);
        window->requestActivate();
    });

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (shortcut->inherits("QQuickShortcut")
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
