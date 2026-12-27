// zirah-screenshot: Zirah's screenshots, and the hand-over to recording.
//
//   zirah-screenshot [--bar|--area|--window|--screen|--colour|--text|--record|--stop
//                      |--edit FILE|--pin FILE] [--copy]
//   (--copy alone, or with --bar: the bar with "copy only"; with --area, --window,
//    --screen: that, copied and not saved)
//   zirah-screenshot --background     what D-Bus activation starts: wait for requests
//
// --window and --screen don't wait for anyone to choose, so from a command
// line (a terminal, an app) the person is asked first: Zirah's card names the
// program that ran it. Print Screen and its friends go through the shell,
// which calls the service itself and is the one caller let straight through
// (callers.h).
//
// One copy runs, as the D-Bus service org.zirah.Screenshot (see service.h).
// A command line passes its request to that copy (starting it through D-Bus
// activation when it isn't running) and exits, so a shortcut only waits for
// the request to arrive. Without an activation file (a build tree) the
// command line becomes the service itself.
//
// The running copy keeps its overlays mapped (see Overlay.qml) and quits on its
// own after a few minutes with nothing to do.
#include "app.h"
#include "callers.h"
#include "desktopgone.h"
#ifdef ZIRAH_HAVE_CAPTURE
#include "capture.h"
#endif
#include "zirahapp.h"
#include "fullframes.h"
#include "images.h"
#ifdef ZIRAH_SCREENSHOT_SELFTEST
#include "selftest.h"
#endif
#include "service.h"
#include "settings.h"
#include "themeicon.h"

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QSocketNotifier>
#include <QTimer>

#include <csignal>
#include <cstdio>
#include <sys/socket.h>
#include <unistd.h>

namespace
{
int sigFd[2] = {-1, -1};

void onSignal(int)
{
    const char c = 1;
    [[maybe_unused]] const ssize_t n = ::write(sigFd[0], &c, 1);
}

struct Request {
    QString method;          // D-Bus method; "" = none (--background)
    QVariantList args;
};

int forward(const Request &r)
{
    if (r.method.isEmpty()) return 0;
    QDBusInterface running(QStringLiteral("org.zirah.Screenshot"), QStringLiteral("/org/zirah/Screenshot"),
                           QStringLiteral("org.zirah.Screenshot"), QDBusConnection::sessionBus());
    running.setTimeout(10000);
    const QDBusMessage reply = running.callWithArgumentList(QDBus::Block, r.method, r.args);
    if (reply.type() == QDBusMessage::ErrorMessage) {
        qWarning("zirah-screenshot: %s", qPrintable(reply.errorMessage()));
        return 1;
    }
    return 0;
}

// This process became the service with a request of its own command line.
// The shell never asks that way, so a picture taken at once is asked first,
// naming whoever ran it (callers.h).
void perform(ScreenshotApp *app, const Request &r)
{
    const bool copy = !r.args.isEmpty() && r.args.first().typeId() == QMetaType::Bool && r.args.first().toBool();
    if (r.method == QLatin1String("Bar")) app->bar();
    else if (r.method == QLatin1String("Open")) app->bar(r.args.value(0).toString(), r.args.value(1).toBool());
    else if (r.method == QLatin1String("Area")) app->bar(QStringLiteral("area"), copy);
    else if (r.method == QLatin1String("Window")) app->askFirst(QStringLiteral("window"), copy, callers::describe(int(::getppid())));
    else if (r.method == QLatin1String("Screen")) app->askFirst(QStringLiteral("screen"), copy, callers::describe(int(::getppid())));
    else if (r.method == QLatin1String("Colour")) app->bar(QStringLiteral("colour"));
    else if (r.method == QLatin1String("Text")) app->bar(QStringLiteral("text"));
    else if (r.method == QLatin1String("Record")) app->bar(QStringLiteral("record"));
    else if (r.method == QLatin1String("StopRecording")) app->stopRecording();
    else if (r.method == QLatin1String("Edit")) app->edit(r.args.value(0).toString());
    else if (r.method == QLatin1String("Pin")) app->pin(r.args.value(0).toString());
}
}

int main(int argc, char *argv[])
{
    // Before anything else: this is one of Zirah's capture programs, started
    // setgid zirah-capture. It connects to the compositor and Wayfire's IPC
    // socket (finding them if D-Bus started us before the session told the
    // service manager), then gives the group up for good (src/capture/
    // capture.h, "Starting a capture program"). No app can attach to it,
    // not even one that started it.
#ifdef ZIRAH_HAVE_CAPTURE
    ZirahCapture::startProgram(argc, argv);
#endif
    // The desktop it was started for has gone (a log out): a clean stop, not
    // a failure its unit starts again every 2 s with no display (it did, four
    // times: the release candidate's check of 0.9.10), and the same when the
    // desktop goes while this runs (src/common/desktopgone.h)
    const QByteArray platform = qgetenv("QT_QPA_PLATFORM");
    const bool noDisplay = (platform.isEmpty() || platform.startsWith("wayland")) && !qEnvironmentVariableIsSet("WAYLAND_SOCKET")
        && qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY");
    if (noDisplay || zirah::desktopGone()) {
        std::fprintf(stderr, "The desktop isn't there any more.\n");
        return zirah::kDesktopGoneExit;
    }
    zirah::endCleanlyWhenTheDesktopGoes();
    zirah::prepareRendering();
    // Without a GPU, llvmpipe must finish each frame on the calling thread
    // (docs/design.md, "Drawing without a GPU"); the session sets this, but a
    // D-Bus-activated service may not have inherited it
    if (!zirah::gpuAccelerated() && !qEnvironmentVariableIsSet("LP_NUM_THREADS")) qputenv("LP_NUM_THREADS", "0");
    // Layer surfaces and the editor share one process: never useLayerShell() here (see layer.h)

    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-screenshot");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Screenshot"));
    app.setDesktopFileName("org.zirah.Screenshot");
    app.setQuitOnLastWindowClosed(false);
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");

    QCommandLineParser parser;
    parser.setApplicationDescription(QObject::tr("Zirah screenshots: an area, a window or the screen; scrolling, text and colours"));
    parser.addHelpOption();
    const QCommandLineOption barOpt("bar", "Open the capture bar (the default)");
    const QCommandLineOption areaOpt("area", "Pick an area");
    const QCommandLineOption windowOpt("window", "Take the window in use, at once");
    const QCommandLineOption screenOpt("screen", "Take the screen in use, at once");
    const QCommandLineOption colourOpt(QStringList{"colour", "color"}, "Pick a colour from the screen");
    const QCommandLineOption textOpt("text", "Copy the text in an area");
    const QCommandLineOption recordOpt("record", "Record the screen (the bar, on Record)");
    const QCommandLineOption stopOpt("stop", "Stop recording");
    const QCommandLineOption editOpt("edit", "Open a picture in the editor", "file");
    const QCommandLineOption pinOpt("pin", "Pin a picture on top of the windows", "file");
    const QCommandLineOption copyOpt("copy", "Copy only: put the picture on the clipboard without saving it");
    const QCommandLineOption backgroundOpt("background", "Run as the D-Bus service and wait for requests");
    parser.addOptions({barOpt, areaOpt, windowOpt, screenOpt, colourOpt, textOpt, recordOpt, stopOpt, editOpt, pinOpt, copyOpt, backgroundOpt});
    parser.process(app);

    const bool copy = parser.isSet(copyOpt);
    const bool background = parser.isSet(backgroundOpt);
    auto absolute = [](const QString &f) { return QFileInfo(f).absoluteFilePath(); };
    Request request;
    if (parser.isSet(areaOpt)) request = {"Area", {copy}};
    else if (parser.isSet(windowOpt)) request = {"Window", {copy}};
    else if (parser.isSet(screenOpt)) request = {"Screen", {copy}};
    else if (parser.isSet(colourOpt)) request = {"Colour", {}};
    else if (parser.isSet(textOpt)) request = {"Text", {}};
    else if (parser.isSet(recordOpt)) request = {"Record", {}};
    else if (parser.isSet(stopOpt)) request = {"StopRecording", {}};
    else if (parser.isSet(editOpt)) request = {"Edit", {absolute(parser.value(editOpt))}};
    else if (parser.isSet(pinOpt)) request = {"Pin", {absolute(parser.value(pinOpt))}};
    else if (!background) request = copy ? Request{"Open", {QString(), true}} : Request{"Bar", {}};

    // Already running: hand the request over
    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString name = QStringLiteral("org.zirah.Screenshot");
    if (bus.interface() && bus.interface()->isServiceRegistered(name)) return background ? 0 : forward(request);
    // Not running: start the service the usual way, so it runs as the session's
    // service with its log in the journal, rather than as a child of the shortcut
    if (!background && bus.interface() && bus.interface()->startService(name).isValid()
        && bus.interface()->isServiceRegistered(name))
        return forward(request);

    ShotSettings settings{QString()};
    ScreenshotApp shots(&settings);
    Service service(&shots);
    if (!service.registerOnBus()) {
        // Lost a race with another copy starting at the same moment
        return background ? 0 : forward(request);
    }

    // Stopped by the session ending: go quietly
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sigFd) == 0) {
        auto *notifier = new QSocketNotifier(sigFd[1], QSocketNotifier::Read, &app);
        QObject::connect(notifier, &QSocketNotifier::activated, &app, [] { QGuiApplication::quit(); });
        std::signal(SIGTERM, onSignal);
        std::signal(SIGINT, onSignal);
        std::signal(SIGHUP, onSignal);
    }

    QQmlApplicationEngine qml;
    zirah::registerAppTypes(qml);
    qml.addImageProvider(QStringLiteral("shot"), new ShotImages);
    // Apps' icons, for the card that asks the person (AppIcon)
    qml.addImageProvider(QStringLiteral("themeicon"), new zirah::ThemeIconProvider);
    shots.setEngine(&qml);
    qml.loadFromModule("Zirah.Screenshot", "Main");
    if (qml.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    // Tests only (ZIRAH_SNAPSHOT, with --edit): a picture of the editor (zirahapp.h picks the window with a command list)
    zirah::snapshotIfAsked();

    // The overlays were only just mapped: give them a moment to get their size
    if (!request.method.isEmpty())
        QTimer::singleShot(150, &shots, [&shots, request] { perform(&shots, request); });

    // Development builds only: a scripted session with pictures of the windows (selftest.h)
#ifdef ZIRAH_SCREENSHOT_SELFTEST
    const bool scripted = selftest::start(&shots);
#else
    const bool scripted = false;
#endif

    // Nothing to do for a few minutes: go (D-Bus starts it again when needed)
    QTimer idle;
    idle.setInterval(20000);
    int quietTicks = 0;
    QObject::connect(&idle, &QTimer::timeout, &app, [&] {
        quietTicks = shots.busy() ? 0 : quietTicks + 1;
        if (quietTicks >= 9) QGuiApplication::quit();
    });
    if (!scripted) idle.start();

    return app.exec();
}
