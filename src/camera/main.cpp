// zirah-camera: Zirah Camera (canvas board "Zirah Camera"). One window
// runs; a second start brings it forward and ends. Sealed (src/seal): no
// network, no session bus; the cameras and microphones through PipeWire.
//
//   zirah-camera                          the window
//   zirah-camera --take [--for NAME]      Contacts' "Take one…": one picture, its path on stdout
//   zirah-camera --selftest DIR           checks without a camera (codes, a photo, a film)
//   zirah-camera --screenshot OUT.png --theme NAME [--dark] --step STEP
//                                          the window as a step of the design shows it, offscreen
#include "app.h"
#include "activation.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "instancesocket.h"
#include "seal.h"
#include "selftest.h"
#include "shots.h"

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>
#include <cstring>

int main(int argc, char *argv[])
{
    bool headless = false, shot = false, take = false;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--selftest") || !std::strcmp(argv[i], "--screenshot")) headless = true;
        if (!std::strcmp(argv[i], "--screenshot")) shot = true;
        if (!std::strcmp(argv[i], "--take")) take = true;
    }
    // Behind its walls first, before anything is read (not for the offscreen pictures and checks)
    if (!headless) zirah::seal("camera", argc, argv);
    if (headless) {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
        if (shot && !qEnvironmentVariableIsSet("QT_QUICK_BACKEND")) qputenv("QT_QUICK_BACKEND", "software");
        qputenv("ZIRAH_CAMERA_NO_PIPEWIRE", "1");
    }
    std::unique_ptr<QTemporaryDir> scratch;
    if (shot) {
        scratch = std::make_unique<QTemporaryDir>();
        qputenv("ZIRAH_CAMERA_PICTURES", (scratch->path() + "/Pictures/Camera").toLocal8Bit());
        qputenv("ZIRAH_CAMERA_VIDEOS", (scratch->path() + "/Videos/Camera").toLocal8Bit());
        qputenv("ZIRAH_CAMERA_CACHE", (scratch->path() + "/cache").toLocal8Bit());
        qputenv("XDG_CONFIG_HOME", (scratch->path() + "/config").toLocal8Bit());
    }
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-camera"));
    app.setOrganizationName(QStringLiteral("Zirah"));
    app.setApplicationDisplayName(QObject::tr("Zirah Camera"));
    app.setDesktopFileName(QStringLiteral("org.zirah.Camera"));
    QIcon::setFallbackThemeName(QStringLiteral("Adwaita"));
    QIcon::setThemeName(QStringLiteral("Papirus"));
    zirah::useActivationTokens();

    QCommandLineParser parser;
    parser.setApplicationDescription(QObject::tr("Zirah Camera"));
    parser.addHelpOption();
    const QCommandLineOption takeOpt(QStringLiteral("take"), QObject::tr("Take one picture for another app and print where it is"));
    const QCommandLineOption forOpt(QStringLiteral("for"), QObject::tr("With --take: whose picture it is"), QStringLiteral("name"));
    const QCommandLineOption testOpt(QStringLiteral("selftest"), QObject::tr("Check codes, photos and films without a camera, in a folder"), QStringLiteral("folder"));
    const QCommandLineOption shotOpt(QStringLiteral("screenshot"), QObject::tr("Draw the window as a step of the design to a PNG, offscreen"), QStringLiteral("file"));
    const QCommandLineOption themeOpt(QStringLiteral("theme"), QObject::tr("With --screenshot: the theme"), QStringLiteral("name"), QStringLiteral("Frosted"));
    const QCommandLineOption darkOpt(QStringLiteral("dark"), QObject::tr("With --screenshot: the theme's dark version"));
    const QCommandLineOption stepOpt(QStringLiteral("step"), QObject::tr("With --screenshot: %1").arg(Cam::CameraApp::steps().join(QStringLiteral(", "))),
                                     QStringLiteral("step"), QStringLiteral("Photo"));
    parser.addOptions({takeOpt, forOpt, testOpt, shotOpt, themeOpt, darkOpt, stepOpt});
    parser.process(app);

    if (parser.isSet(testOpt)) return Cam::runSelfTest(parser.value(testOpt));

    // One window: a second start brings the first forward (Contacts' sheet is its own)
    zirah::InstanceSocket instance(QStringLiteral("zirah-camera"));
    QQmlApplicationEngine *enginePtr = nullptr;
    if (!shot && !take && instance.handOverOrListen(parser.positionalArguments(), [&enginePtr](const QStringList &) {
            if (!enginePtr) return;
            for (QObject *o : enginePtr->rootObjects())
                if (auto *w = qobject_cast<QWindow *>(o)) {
                    w->show();
                    w->raise();
                    w->requestActivate();
                }
        }))
        return 0;

    QQmlApplicationEngine engine;
    enginePtr = &engine;
    zirah::registerAppTypes(engine);
    engine.addImageProvider(QStringLiteral("shots"), new Cam::ShotPictures);
    Cam::CameraApp *camApp = Cam::CameraApp::instance();
    if (take) camApp->setTakeFor(parser.value(forOpt).isEmpty() ? QObject::tr("a contact") : parser.value(forOpt).left(80));
    if (shot) camApp->setDemo({{"theme", parser.value(themeOpt)}, {"dark", parser.isSet(darkOpt)}, {"step", parser.value(stepOpt)}});
    else camApp->startCamera();
    engine.loadFromModule("Zirah.Camera", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();

    if (shot) {
        const QString out = parser.value(shotOpt);
        QTimer::singleShot(1500, &app, [out] {
            int rc = 1;
            for (QWindow *w : QGuiApplication::topLevelWindows()) {
                auto *qw = qobject_cast<QQuickWindow *>(w);
                if (!qw || !qw->isVisible() || qw->objectName() != QLatin1String("main")) continue;
                rc = qw->grabWindow().save(out) ? 0 : 1;
                break;
            }
            if (rc) std::fprintf(stderr, "zirah-camera: couldn't save %s\n", qPrintable(out));
            QCoreApplication::exit(rc);
        });
    }
    zirah::snapshotIfAsked();
    return app.exec();
}
