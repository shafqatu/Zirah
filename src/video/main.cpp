// zirah-video: Zirah's video player (canvas board VideoPlayer). One copy
// runs, as the D-Bus service org.zirah.Video; a second start hands its files
// to the running copy and ends.
//
//   zirah-video                          the window, with what was watched lately
//   zirah-video FILE|ADDRESS…             play the first; the folder becomes the playlist
//   zirah-video --selftest DIR           checks without a screen (sample media made in DIR with ffmpeg)
//   zirah-video --screenshot OUT.png --theme NAME [--dark] --step STEP [--sample FILE]
//                                         the window as a step of the design shows it, offscreen
//   zirah-video --thumbnail VIDEO OUT.png [--at SECONDS] [--width PIXELS]
//                                         a picture from inside a video, for Files (made inside
//                                         Zirah Video's AppArmor walls, not in Files); exit 0 when made
#include "app.h"
#include "appactivation.h"
#include "activation.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "mpris.h"
#include "seal.h"
#include "selftest.h"
#include "thumbnailer.h"

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QTimer>
#include <QUrl>
#include <cstdio>

namespace
{
QString localPath(const QString &arg)
{
    if (arg.contains(QLatin1String("://")) && !arg.startsWith(QLatin1String("file:"))) return arg;
    return arg.startsWith(QLatin1String("file:")) ? QUrl(arg).toLocalFile() : QFileInfo(arg).absoluteFilePath();
}
}

int main(int argc, char *argv[])
{
    bool headless = false, shot = false, preview = false;
    for (int i = 1; i < argc; ++i) {
        const QByteArray a(argv[i]);
        if (a == "--selftest" || a == "--screenshot" || a == "--thumbnail") headless = true;
        if (a == "--screenshot") shot = true;
        if (a == "--thumbnail") preview = true;
    }
    // Files' video frames: behind zirah-seal's walls (src/common/seal.h), with
    // no screen, no network and nothing of the session but the preview's folder
    if (preview) zirah::seal("video-preview", argc, argv);
    if (headless) {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
        // Screenshots draw like a computer without a GPU (the VMs) unless asked otherwise
        if (shot && !qEnvironmentVariableIsSet("QT_QUICK_BACKEND") && !qEnvironmentVariableIsSet("ZIRAH_VIDEO_GL")) qputenv("QT_QUICK_BACKEND", "software");
        qputenv("ZIRAH_VIDEO_NO_AUDIO", "1");
    }
    zirah::prepareRendering();
    // mpv draws with OpenGL when there's a GPU; Qt Quick has to use it too
    if (qEnvironmentVariable("QT_QUICK_BACKEND") != QLatin1String("software"))
        QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-video"));
    app.setOrganizationName(QStringLiteral("Zirah"));
    app.setApplicationDisplayName(QObject::tr("Zirah Video"));
    // The app id Wayfire sees: the frame plugin gives org.zirah.* windows
    // the theme's outline, shadow and resize margin around their own title area.
    app.setDesktopFileName(QStringLiteral("org.zirah.Video"));
    QIcon::setFallbackThemeName(QStringLiteral("Adwaita"));
    QIcon::setThemeName(QStringLiteral("Papirus"));
    // What it opens through zirah-open (Files, Paint, a link) comes forward
    zirah::useActivationTokens();

    QCommandLineParser parser;
    parser.setApplicationDescription(QObject::tr("Zirah Video"));
    parser.addHelpOption();
    const QCommandLineOption testOpt(QStringLiteral("selftest"), QObject::tr("Check the player without a screen, making sample media in a folder"), QStringLiteral("folder"));
    const QCommandLineOption shotOpt(QStringLiteral("screenshot"), QObject::tr("Draw the window as a step of the design to a PNG, offscreen"), QStringLiteral("file"));
    const QCommandLineOption themeOpt(QStringLiteral("theme"), QObject::tr("With --screenshot: the theme (Frosted, Glass, Gel, Unix Classic, Gray Classic, Mono)"), QStringLiteral("name"), QStringLiteral("Frosted"));
    const QCommandLineOption darkOpt(QStringLiteral("dark"), QObject::tr("With --screenshot: the theme's dark version"));
    const QCommandLineOption stepOpt(QStringLiteral("step"), QObject::tr("With --screenshot: Playing, Subtitles, Sound, Up next, Loop & frames, Picture, On top, What plays, Empty"), QStringLiteral("step"), QStringLiteral("Playing"));
    const QCommandLineOption sampleOpt(QStringLiteral("sample"), QObject::tr("With --screenshot: the video to show"), QStringLiteral("file"));
    const QCommandLineOption thumbOpt(QStringLiteral("thumbnail"), QObject::tr("Save a picture from inside a video as PNG: VIDEO OUT.png"));
    const QCommandLineOption atOpt(QStringLiteral("at"), QObject::tr("With --thumbnail: the time in seconds (default: a tenth of the way in)"), QStringLiteral("seconds"));
    const QCommandLineOption widthOpt(QStringLiteral("width"), QObject::tr("With --thumbnail: the width in pixels (default 256)"), QStringLiteral("pixels"), QStringLiteral("256"));
    parser.addOptions({testOpt, shotOpt, themeOpt, darkOpt, stepOpt, sampleOpt, thumbOpt, atOpt, widthOpt});
    parser.addPositionalArgument(QStringLiteral("files"), QObject::tr("Videos, music or web addresses to play"), QStringLiteral("[files…]"));
    parser.process(app);

    if (parser.isSet(testOpt)) {
        Video::VideoApp::setPersist(false);
        return Video::runSelfTest(parser.value(testOpt));
    }

    if (parser.isSet(thumbOpt)) {
        const QStringList args = parser.positionalArguments();
        if (args.size() != 2) { std::fprintf(stderr, "zirah-video --thumbnail VIDEO OUT.png\n"); return 2; }
        const QString in = localPath(args[0]);
        if (in.contains(QLatin1String("://")) || !Video::isMediaFile(in)) return 1;
        double at = parser.value(atOpt).toDouble();
        if (!parser.isSet(atOpt)) at = std::min(60.0, Video::Thumbnailer::instance()->duration(in) * 0.1);
        const QImage img = Video::Thumbnailer::instance()->frame(in, at, std::clamp(parser.value(widthOpt).toInt(), 32, 1024));
        return !img.isNull() && img.save(args[1], "PNG") ? 0 : 1;
    }

    QStringList paths;
    for (const QString &arg : parser.positionalArguments()) paths << localPath(arg);

    // A copy is running: hand it the files
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!shot && bus.isConnected() && bus.interface()->isServiceRegistered(QStringLiteral("org.zirah.Video"))) {
        // The token from the person's click brings the open window forward
        zirah::activateRunning(QStringLiteral("org.zirah.Video"), QStringLiteral("/org/zirah/Video"));
        QDBusInterface running(QStringLiteral("org.zirah.Video"), QStringLiteral("/org/zirah/Video"), QStringLiteral("org.zirah.Video"), bus);
        if (paths.isEmpty()) {
            running.call(QStringLiteral("Activate"));
            return 0;
        }
        return QDBusReply<bool>(running.call(QStringLiteral("Open"), paths)).value() ? 0 : 1;
    }

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.addImageProvider(QStringLiteral("videothumb"), new Video::ThumbProvider);
    Video::VideoApp *video = Video::VideoApp::instance();
    if (shot) {
        Video::VideoApp::setPersist(false);
        video->setDemo({{"theme", parser.value(themeOpt)}, {"dark", parser.isSet(darkOpt)}, {"step", parser.value(stepOpt)}});
    } else {
        auto *service = new Video::Service(video);
        if (bus.isConnected() && !service->registerOnBus())
            std::fprintf(stderr, "zirah-video: couldn't take org.zirah.Video on the session bus\n");
        if (bus.isConnected()) video->mpris()->registerOnBus();
    }
    engine.loadFromModule("Zirah.Video", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    // The picture-in-picture window too, whenever it shows (once per window)
    QObject::connect(video, &Video::VideoApp::pipChanged, &app, [] { zirah::paintWholeFramesForAllWindows(); });

    if (shot) {
        const QString out = parser.value(shotOpt);
        const QString step = parser.value(stepOpt);
        QString sample = parser.value(sampleOpt);
        if (sample.isEmpty()) sample = qEnvironmentVariable("ZIRAH_VIDEO_SAMPLE");
        if (step != QLatin1String("Empty")) video->setUpDemo(step, sample);
        int delay = qEnvironmentVariableIntValue("ZIRAH_VIDEO_SHOT_DELAY") > 0 ? qEnvironmentVariableIntValue("ZIRAH_VIDEO_SHOT_DELAY") : 2500;
        // Up next shows many pictures from inside other files: give them time
        if (step == QLatin1String("Up next")) delay = std::max(delay, 8000);
        QTimer::singleShot(delay, &app, [out, step, video] {
            if (qEnvironmentVariableIsSet("ZIRAH_VIDEO_DEBUG"))
                std::fprintf(stderr, "zirah-video: software=%d awake-works=%d keeping-awake=%d position=%.2f video=%s\n", video->softwareRender(),
                             video->awakeWorks(), video->keepingAwake(), video->player()->position(),
                             qPrintable(video->player()->video().value("codec").toString()));
            int rc = 1;
            // The picture-in-picture step is the small window itself
            const QString wanted = step == QLatin1String("On top") ? QStringLiteral("pip") : QStringLiteral("main");
            for (QWindow *w : QGuiApplication::topLevelWindows()) {
                auto *qw = qobject_cast<QQuickWindow *>(w);
                if (!qw || !qw->isVisible() || qw->objectName() != wanted) continue;
                rc = qw->grabWindow().save(out) ? 0 : 1;
                break;
            }
            if (rc) std::fprintf(stderr, "zirah-video: couldn't save %s\n", qPrintable(out));
            QCoreApplication::exit(rc);
        });
    } else {
        video->start(paths);
    }
    zirah::snapshotIfAsked();
    return app.exec();
}
