// zirah-recorder: Zirah's sound recorder (canvas board "Recorder"). One
// window runs; a second start brings it forward and ends.
//
//   zirah-recorder                         the window
//   zirah-recorder --selftest DIR          checks without a microphone (sample sound made in DIR)
//   zirah-recorder --screenshot OUT.png --theme NAME [--dark] --step STEP
//                                           the window as a step of the design shows it, offscreen
#include "app.h"
#include "activation.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "instancesocket.h"
#include "recorder.h"
#include "selftest.h"

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>

int main(int argc, char *argv[])
{
    bool headless = false, shot = false;
    for (int i = 1; i < argc; ++i) {
        const QByteArray a(argv[i]);
        if (a == "--selftest" || a == "--screenshot") headless = true;
        if (a == "--screenshot") shot = true;
    }
    if (headless) {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
        // Screenshots draw like a computer without a GPU (the VMs)
        if (shot && !qEnvironmentVariableIsSet("QT_QUICK_BACKEND")) qputenv("QT_QUICK_BACKEND", "software");
        qputenv("ZIRAH_RECORDER_NO_AUDIO", "1");
    }
    // Screenshots touch none of the person's files: their folders are made-up ones
    std::unique_ptr<QTemporaryDir> scratch;
    if (shot) {
        scratch = std::make_unique<QTemporaryDir>();
        qputenv("ZIRAH_RECORDER_DIR", (scratch->path() + "/Recordings").toLocal8Bit());
        qputenv("ZIRAH_RECORDER_DATA", (scratch->path() + "/data").toLocal8Bit());
        qputenv("ZIRAH_RECORDER_CACHE", (scratch->path() + "/cache").toLocal8Bit());
    }
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-recorder"));
    app.setOrganizationName(QStringLiteral("Zirah"));
    app.setApplicationDisplayName(QObject::tr("Zirah Recorder"));
    // The app id Wayfire sees: the frame plugin gives org.zirah.* windows their outline and shadow
    app.setDesktopFileName(QStringLiteral("org.zirah.Recorder"));
    QIcon::setFallbackThemeName(QStringLiteral("Adwaita"));
    QIcon::setThemeName(QStringLiteral("Papirus"));
    // Links and files it opens through zirah-open come forward (src/common/activation.h)
    zirah::useActivationTokens();

    QCommandLineParser parser;
    parser.setApplicationDescription(QObject::tr("Zirah Recorder"));
    parser.addHelpOption();
    const QCommandLineOption testOpt(QStringLiteral("selftest"), QObject::tr("Check the recorder without a microphone, making sample sound in a folder"), QStringLiteral("folder"));
    const QCommandLineOption shotOpt(QStringLiteral("screenshot"), QObject::tr("Draw the window as a step of the design to a PNG, offscreen"), QStringLiteral("file"));
    const QCommandLineOption themeOpt(QStringLiteral("theme"), QObject::tr("With --screenshot: the theme (Frosted, Glass, Gel, Unix Classic, Gray Classic, Mono)"), QStringLiteral("name"), QStringLiteral("Frosted"));
    const QCommandLineOption darkOpt(QStringLiteral("dark"), QObject::tr("With --screenshot: the theme's dark version"));
    const QCommandLineOption stepOpt(QStringLiteral("step"), QObject::tr("With --screenshot: %1").arg(Rec::RecorderApp::steps().join(QStringLiteral(", "))), QStringLiteral("step"), QStringLiteral("Recording"));
    parser.addOptions({testOpt, shotOpt, themeOpt, darkOpt, stepOpt});
    parser.process(app);

    if (parser.isSet(testOpt)) return Rec::runSelfTest(parser.value(testOpt));

    // One window: a second start brings the first forward
    zirah::InstanceSocket instance(QStringLiteral("zirah-recorder"));
    QQmlApplicationEngine *enginePtr = nullptr;
    if (!shot && instance.handOverOrListen(parser.positionalArguments(), [&enginePtr](const QStringList &) {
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
    Rec::RecorderApp *recApp = Rec::RecorderApp::instance();
    if (shot) {
        recApp->setDemo({{"theme", parser.value(themeOpt)}, {"dark", parser.isSet(darkOpt)}, {"step", parser.value(stepOpt)}});
        recApp->setUpDemo(parser.value(stepOpt));
    }
    engine.loadFromModule("Zirah.Recorder", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();

    if (shot) {
        const QString out = parser.value(shotOpt);
        const int delay = qEnvironmentVariableIntValue("ZIRAH_RECORDER_SHOT_DELAY") > 0 ? qEnvironmentVariableIntValue("ZIRAH_RECORDER_SHOT_DELAY") : 1500;
        QTimer::singleShot(delay, &app, [out] {
            int rc = 1;
            for (QWindow *w : QGuiApplication::topLevelWindows()) {
                auto *qw = qobject_cast<QQuickWindow *>(w);
                if (!qw || !qw->isVisible() || qw->objectName() != QLatin1String("main")) continue;
                rc = qw->grabWindow().save(out) ? 0 : 1;
                break;
            }
            if (rc) std::fprintf(stderr, "zirah-recorder: couldn't save %s\n", qPrintable(out));
            QCoreApplication::exit(rc);
        });
    } else {
        Rec::Recorder::instance();   // looks for recordings a crash left
    }
    zirah::snapshotIfAsked();
    return app.exec();
}
