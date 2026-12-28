// zirah-audio: Zirah's music player. One copy runs, as the D-Bus service
// org.zirah.Audio; a second start hands its files to the running copy and
// ends.
//
//   zirah-audio                        the window, with the queue as it was left
//   zirah-audio FILE…                  play these at once as the queue (the library stays as it is)
//   zirah-audio --selftest DIR         checks without a screen (sample files made in DIR with ffmpeg)
//   zirah-audio --screenshot OUT.png --theme NAME [--dark] --step STEP
//                                       the window as a step of the AudioPlayer board shows it, drawn
//                                       offscreen with sample data (demo.cpp). Steps: Library, Album,
//                                       Now playing, Queue, Sound, Tags, Mini, What plays
#include "artcache.h"
#include "audioapp.h"
#include "appactivation.h"
#include "activation.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "mpris.h"
#include "pulsecookie.h"
#include "selftest.h"

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <cstdio>

namespace
{
QString localPath(const QString &arg)
{
    return arg.startsWith(QLatin1String("file:")) ? QUrl(arg).toLocalFile() : QFileInfo(arg).absoluteFilePath();
}
}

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
        if (shot && !qEnvironmentVariableIsSet("QT_QUICK_BACKEND")) qputenv("QT_QUICK_BACKEND", "software");
        // No sound card needed: mpv plays into nothing, at the real pace
        qputenv("ZIRAH_AUDIO_NO_AUDIO", "1");
    }
    if (!headless) zirah::pulseCookieIn(QStringLiteral("audio"));   // no "Failed to load cookie file" (pulsecookie.h)
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-audio"));
    app.setOrganizationName(QStringLiteral("Zirah"));
    app.setApplicationDisplayName(QObject::tr("Zirah Audio"));
    // The app id Wayfire sees: the frame plugin gives org.zirah.* windows their outline and shadow
    app.setDesktopFileName(QStringLiteral("org.zirah.Audio"));
    QIcon::setFallbackThemeName(QStringLiteral("Adwaita"));
    QIcon::setThemeName(QStringLiteral("Papirus"));
    // What it opens through zirah-open (Files, Paint, a link) comes forward
    zirah::useActivationTokens();

    QCommandLineParser parser;
    parser.setApplicationDescription(QObject::tr("Zirah Audio"));
    parser.addHelpOption();
    const QCommandLineOption testOpt(QStringLiteral("selftest"), QObject::tr("Check the player without a screen, making sample files in a folder"), QStringLiteral("folder"));
    const QCommandLineOption shotOpt(QStringLiteral("screenshot"), QObject::tr("Draw the window as a step of the design to a PNG, offscreen"), QStringLiteral("file"));
    const QCommandLineOption themeOpt(QStringLiteral("theme"), QObject::tr("With --screenshot: the theme (Frosted, Glass, Gel, Unix Classic, Gray Classic, Mono)"), QStringLiteral("name"), QStringLiteral("Frosted"));
    const QCommandLineOption darkOpt(QStringLiteral("dark"), QObject::tr("With --screenshot: the theme's dark version"));
    const QCommandLineOption stepOpt(QStringLiteral("step"), QObject::tr("With --screenshot: Library, Album, Now playing, Queue, Sound, Tags, Mini, What plays"), QStringLiteral("step"), QStringLiteral("Library"));
    parser.addOptions({testOpt, shotOpt, themeOpt, darkOpt, stepOpt});
    parser.addPositionalArgument(QStringLiteral("files"), QObject::tr("Songs or playlists to play"), QStringLiteral("[files…]"));
    parser.process(app);

    if (parser.isSet(testOpt)) return Audio::runSelfTest(parser.value(testOpt));

    QStringList paths;
    for (const QString &arg : parser.positionalArguments()) paths << localPath(arg);

    // A copy is running: hand it the files
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!shot && bus.isConnected() && bus.interface()->isServiceRegistered(QStringLiteral("org.zirah.Audio"))) {
        // The token from the person's click brings the open window forward
        zirah::activateRunning(QStringLiteral("org.zirah.Audio"), QStringLiteral("/org/zirah/Audio"));
        QDBusInterface running(QStringLiteral("org.zirah.Audio"), QStringLiteral("/org/zirah/Audio"), QStringLiteral("org.zirah.Audio"), bus);
        if (paths.isEmpty()) {
            running.call(QStringLiteral("Activate"));
            return 0;
        }
        return QDBusReply<bool>(running.call(QStringLiteral("Open"), paths)).value() ? 0 : 1;
    }

    // --screenshot: a throwaway home for the sample library, its covers and its playlists
    QTemporaryDir demoHome;
    if (shot) {
        const QByteArray h = QFile::encodeName(demoHome.path());
        qputenv("HOME", h);
        qputenv("XDG_CONFIG_HOME", h + "/.config");
        qputenv("XDG_DATA_HOME", h + "/.local/share");
        qputenv("XDG_CACHE_HOME", h + "/.cache");
        qputenv("XDG_STATE_HOME", h + "/.local/state");
    } else {
        // Closing the window keeps the music playing (Quit, or MPRIS's, ends it)
        app.setQuitOnLastWindowClosed(false);
    }

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.addImageProvider(QStringLiteral("audioart"), new Audio::ArtProvider);
    if (shot) Audio::AudioApp::setPersist(false);
    Audio::AudioApp *audio = Audio::AudioApp::instance();
    const QString step = parser.value(stepOpt);
    if (shot) {
        audio->setDemo({{"theme", parser.value(themeOpt)}, {"dark", parser.isSet(darkOpt)}, {"step", step}});
        audio->setUpDemo(step);
    } else {
        auto *service = new Audio::Service(audio);
        if (bus.isConnected() && !service->registerOnBus())
            std::fprintf(stderr, "zirah-audio: couldn't take org.zirah.Audio on the session bus\n");
        if (bus.isConnected()) audio->mpris()->registerOnBus();
    }
    engine.loadFromModule("Zirah.Audio", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();

    if (shot) {
        const QString out = parser.value(shotOpt);
        const int delay = qEnvironmentVariableIntValue("ZIRAH_AUDIO_SHOT_DELAY") > 0 ? qEnvironmentVariableIntValue("ZIRAH_AUDIO_SHOT_DELAY") : 1500;
        // The mini player's step is the small window itself
        const QString wanted = step == QLatin1String("Mini") ? QStringLiteral("mini") : QStringLiteral("main");
        QTimer::singleShot(delay, &app, [out, wanted] {
            int rc = 1;
            for (QWindow *w : QGuiApplication::topLevelWindows()) {
                auto *qw = qobject_cast<QQuickWindow *>(w);
                if (!qw || !qw->isVisible() || qw->objectName() != wanted) continue;
                rc = qw->grabWindow().save(out) ? 0 : 1;
                break;
            }
            if (rc) std::fprintf(stderr, "zirah-audio: couldn't save %s\n", qPrintable(out));
            QCoreApplication::exit(rc);
        });
    } else {
        audio->start(paths);
    }
    zirah::snapshotIfAsked();
    return app.exec();
}
