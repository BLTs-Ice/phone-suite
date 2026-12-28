// Phone window and per-user telephony agent.

#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include "agent.h"
#include "appservice.h"
#include "callrecorder.h"
#include "callstore.h"
#include "keytones.h"
#include "phoneclient.h"
#include "backend.h"
#include "contactbook.h"
#include "earscreen.h"
#include "modem/cellularlink.h"
#include "modem/endpoints.h"
#include "notifier.h"
#include "proximity.h"
#include "recordingrules.h"
#include "recordings.h"
#include "ringtonepicker.h"
#include "settingsfile.h"
#include "simsecurity.h"
#include "sleepguard.h"
#include "store.h"
#include "theme.h"
#include "translator.h"
#include "updates.h"

namespace {

// `phone agent`: no window. It runs as the user's phone-agent.service, which
// has no display, so Qt draws (nothing) offscreen.
int runAgent(QGuiApplication &app) {
    Translator translator;
    translator.followSettings(SettingsFile::path());
    app.installTranslator(&translator);

    const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/phone";
    Store store(qEnvironmentVariable("PHONE_STORE", data + "/phone.sqlite"));
    QString error;
    if (!store.open(&error)) {
        qCritical("phone-agent: cannot open the store: %s", qPrintable(error));
        return 1;
    }
    const auto endpoints = ModemEndpoints::load(&error);
    if (!endpoints) {
        qCritical("phone-agent: %s", qPrintable(error));
        return 1;
    }
    CellularLink link(endpoints->control, endpoints->events);
    Notifier notifier;
    Ringer ringer;
    Agent agent(&store, &link, &notifier, &ringer, endpoints->spool);
    agent.setStatusPath(endpoints->status);
    agent.setScreenLight([] {
        QProcess wake;
        wake.setProgram("/usr/libexec/omarchy-powerctl");
        wake.setArguments({"wake"});
        wake.setStandardOutputFile(QProcess::nullDevice());
        if (QFileInfo(wake.program()).isExecutable())
            wake.startDetached();
    });
    ContactBook book(qEnvironmentVariable("CONTACTS_DIR"));
    agent.setNamer([&book](const QString &number) { return book.nameFor(number); });
    CallRecorder recorder(&store, CallRecorder::directoryFor(store.path()), CallRecorder::installedProgram());
    recorder.setKeepAwake([] { return std::make_shared<SleepGuard>("A call is being recorded"); });
    recorder.repair();
    agent.setRecorder(&recorder, [&book](const QString &number) {
        return RecordingRules::load(SettingsFile::path()).covers(number, book);
    });
    if (!agent.registerOnBus()) {
        qCritical("phone-agent: org.omarchy.Phone is taken; is another agent running?");
        return 1;
    }
    agent.start();
    Updates updates;
    updates.tellWhenNew([&notifier](const QString &version) {
        notifier.show("update", Notifier::Update, Updates::tr("Phone Suite %1 is available").arg(version),
                      Updates::tr("Install it in Phone: Settings, then Update."));
    });
    qInfo("phone-agent: started");
    return app.exec();
}

} // namespace

int main(int argc, char *argv[]) {
    const bool agentMode = argc > 1 && qstrcmp(argv[1], "agent") == 0;
    if (agentMode)
        qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    app.setApplicationName("phone");
    app.setApplicationVersion("0.1.0");

    // Matches the window to phone.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon. The compiled-in copy covers
    // a run from build/, and needs qt6-svg's icon engine.
    app.setDesktopFileName("phone");
    app.setWindowIcon(QIcon::fromTheme("org.omarchy.Phone", QIcon(":/phone.svg")));

    if (agentMode)
        return runAgent(app);

    QQuickStyle::setStyle("Material");
    // Letters drawn by the CPU. On the iPhone 8 Plus, Qt's own way loses the
    // right edge of bold ones on their way to the GPU.
    QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    translator.followSettings(SettingsFile::path());
    app.installTranslator(&translator);

    // One window: a second start shows the first.
    AppService service;
    const QString startNumber = AppService::numberFrom(app.arguments().mid(1));
    const bool startSim = app.arguments().contains("--sim");
    if (!qEnvironmentVariableIsSet("OMARCHY_LOOK_SCREENSHOT") && !service.claim(startNumber, startSim))
        return 0;

    Theme theme;
    CallStore store(qEnvironmentVariable("PHONE_STORE",
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/phone/phone.sqlite"));
    DBusPhoneClient client;
    KeyTones keyTones;
    Backend backend(&store, &client, &keyTones);
    ContactBook book(qEnvironmentVariable("CONTACTS_DIR"));
    backend.setContactBook(&book);
    Recordings recordings(&store, &client, &backend);
    recordings.setContactBook(&book);
    recordings.transcript()->setKeepAwake([] { return std::make_shared<SleepGuard>("Transcribing a recording"); });
    recordings.setKeepAwake([] { return std::make_shared<SleepGuard>("A recording is playing"); });
    RingtonePicker ringtones;
    // Nothing plays over a call.
    QObject::connect(&backend, &Backend::callChanged, &ringtones, [&] {
        if (backend.inCall())
            ringtones.stop();
    });
    QString error;
    const auto endpoints = ModemEndpoints::load(&error);
    if (!endpoints)
        qWarning("phone: %s", qPrintable(error));
    SimSecurity sim(endpoints ? endpoints->control : QString(), endpoints ? endpoints->status : QString());
    Updates updates;
    updates.setLanguage(translator.language());
    QObject::connect(&translator, &Translator::changed, &updates, [&] { updates.setLanguage(translator.language()); });
    // The new program takes this one's place once its name on the bus is free.
    QObject::connect(&updates, &Updates::restartRequested, &app, [] {
        QProcess::startDetached("/bin/sh", {"-c", "sleep 1; exec phone"});
        QCoreApplication::quit();
    });
    Proximity proximity;
    EarScreen earScreen(&proximity);

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("ringtones", &ringtones);
    engine.rootContext()->setContextProperty("recordings", &recordings);
    engine.rootContext()->setContextProperty("sim", &sim);
    engine.rootContext()->setContextProperty("proximity", &proximity);
    engine.rootContext()->setContextProperty("updates", &updates);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;
    // Asked to show (a second start, or the agent for an incoming call).
    // QWindow::show() would turn a maximised window back into a normal one,
    // and a minimised Wayland window can't bring itself back. So a window not
    // already in front is mapped again, as a new window: the compositor puts
    // it on top, maximised like any new one. A window this start has just
    // opened is already that.
    QElapsedTimer started;
    started.start();
    backend.setEntry(startNumber);
    QObject::connect(&service, &AppService::simRequested, &sim, &SimSecurity::request);
    if (startSim)
        sim.request();
    QObject::connect(&service, &AppService::dialRequested, &backend, &Backend::setEntry);
    QObject::connect(&service, &AppService::recordingsRequested, &recordings, &Recordings::showNumbers);
    QObject::connect(&service, &AppService::callRequested, &backend, [&backend](const QString &number) {
        backend.call(number);
    });
    QObject::connect(&service, &AppService::showRequested, &engine, [&engine, &started] {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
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
                    // inherits(): a Shortcut declared through a QML component (DigitShortcut) is a subclass.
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
