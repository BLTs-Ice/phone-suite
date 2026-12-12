// camera — a camera for photos and video, made for a phone held upright.

#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QKeySequence>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>

#include <cstdio>

#include "backend.h"
#include "previewitem.h"
#include "theme.h"
#include "translator.h"

// Whether OpenGL here is Mesa drawing on the processor rather than a GPU.
static bool openGlIsSoftware() {
    QOpenGLContext context;
    if (!context.create())
        return true;
    QOffscreenSurface surface;
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface))
        return true;
    const QByteArray renderer(reinterpret_cast<const char *>(context.functions()->glGetString(GL_RENDERER)));
    context.doneCurrent();
    return renderer.contains("llvmpipe") || renderer.contains("softpipe") || renderer.contains("swrast");
}

static const char version[] = "0.1.0";

static const char usage[] =
    "Usage: camera [--help] [--version]\n"
    "\n"
    "A camera for photos and video. It opens a window; there is nothing to\n"
    "drive from the command line. Photos go to ~/Pictures/Camera and videos to\n"
    "~/Videos/Camera.\n";

int main(int argc, char *argv[]) {
    // Answered before the application is made: without a display it would
    // abort in its constructor, before it had seen what was asked.
    for (int i = 1; i < argc; ++i) {
        const QByteArray argument(argv[i]);
        if (argument == "--help" || argument == "-h") {
            fputs(usage, stdout);
            return 0;
        }
        if (argument == "--version" || argument == "-v") {
            printf("camera %s\n", version);
            return 0;
        }
        fprintf(stderr, "camera: unknown argument %s\n\n%s", argv[i], usage);
        return 1;
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName("camera");
    app.setApplicationVersion(version);

    // Matches the window to camera.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon. The compiled-in copy covers
    // a run from build/, and needs qt6-svg's icon engine.
    app.setDesktopFileName("camera");
    app.setWindowIcon(QIcon::fromTheme("camera", QIcon(":/camera.svg")));

    QQuickStyle::setStyle("Material");

    // A phone without a GPU driver gets OpenGL emulated on every core, which
    // costs far more than the little this window draws, and on a phone with
    // no thermal throttling is enough to overheat it. Qt Quick's own
    // software renderer draws the same window for a fraction of that.
    if (!qEnvironmentVariableIsSet("QT_QUICK_BACKEND") && app.platformName() != "offscreen" && openGlIsSoftware())
        QQuickWindow::setSceneGraphBackend("software");

    qmlRegisterType<PreviewItem>("Camera", 1, 0, "Preview");
    qmlRegisterUncreatableType<Backend>("Camera", 1, 0, "Backend", "The backend is made in C++.");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    // Looked at offscreen with a picture to show (see below), the window
    // keeps away from this machine's own cameras.
    Places places;
    QTemporaryDir nowhere;
    if (qEnvironmentVariableIsSet("OMARCHY_LOOK_SCREENSHOT") && qEnvironmentVariableIsSet("CAMERA_LOOK_PICTURE")) {
        places.devices = nowhere.path();
        // It shows a phone's three lenses instead.
        for (const char *name : {"Rear camera", "Telephoto camera", "Front camera"}) {
            CameraInfo camera;
            camera.name = QString::fromLatin1(name);
            camera.front = camera.name.startsWith("Front");
            camera.largest = QSize(4032, 3024);
            places.standIns << camera;
        }
        places.probe = false;
        places.encoder = nowhere.path() + "/encoder";
        places.sensor = false;
    }
    Backend backend(places);
    // Looked at offscreen, CAMERA_LOOK_TURN says how the device is held.
    if (qEnvironmentVariableIsSet("OMARCHY_LOOK_SCREENSHOT") && qEnvironmentVariableIsSet("CAMERA_LOOK_TURN"))
        backend.setDeviceTurn(qEnvironmentVariableIntValue("CAMERA_LOOK_TURN"));

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        // There is no camera to look through offscreen: CAMERA_LOOK_PICTURE
        // names a picture to show in the viewfinder instead.
        if (const QImage picture(qEnvironmentVariable("CAMERA_LOOK_PICTURE")); !picture.isNull())
            QTimer::singleShot(600, &app, [&backend, picture] { emit backend.preview(picture); });
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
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
