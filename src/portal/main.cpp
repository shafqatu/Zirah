// xdg-desktop-portal-zirah: Zirah's backend for xdg-desktop-portal (see
// portal.h for what it answers on the bus, CMakeLists.txt for the files).
//
//   xdg-desktop-portal-zirah                       as D-Bus activation starts it
//   xdg-desktop-portal-zirah --demo screencast     the card with a sample app asking
//   xdg-desktop-portal-zirah --demo screenshot       (snapshots: ZIRAH_SNAPSHOT=…)
#include "capture.h"
#include "capturegrabber.h"
#include "desktopgone.h"
#include "zirahapp.h"
#include "portal.h"
#include "sharecard.h"
#include "sources.h"
#include "themeicon.h"
#include "thumbnails.h"

#include <LayerShellQt/Shell>
#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QSocketNotifier>

#include <csignal>
#include <cstdio>
#include <cstring>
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

}

int main(int argc, char *argv[])
{
    // Before anything else: this is one of Zirah's capture programs, started
    // setgid zirah-capture. It connects to the compositor (finding its socket
    // if D-Bus started us before the session told the service manager), then
    // gives the group up (src/capture/capture.h, "Starting a capture program").
    ZirahCapture::startProgram(argc, argv);

    QString demo;
    for (int i = 1; i + 1 < argc; ++i)
        if (std::strcmp(argv[i], "--demo") == 0) demo = QString::fromLocal8Bit(argv[i + 1]);

    const QByteArray platform = qgetenv("QT_QPA_PLATFORM");
    const bool wayland = platform.startsWith("wayland") || (platform.isEmpty() && qEnvironmentVariableIsSet("WAYLAND_DISPLAY"));
    if (!wayland && platform.isEmpty()) qputenv("QT_QPA_PLATFORM", "offscreen");   // no display at all: answer "no"
    if (zirah::desktopGone()) {
        std::fprintf(stderr, "The desktop isn't there any more.\n");
        return zirah::kDesktopGoneExit;
    }
    // and leaving cleanly, not as a failure, when it goes while this runs (log-out)
    zirah::endCleanlyWhenTheDesktopGoes();
    // Before the application object: Qt's Wayland windows go on the layer shell.
    if (wayland) LayerShellQt::Shell::useLayerShell();
    zirah::prepareRendering();

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("xdg-desktop-portal-zirah"));
    app.setOrganizationName(QStringLiteral("Zirah"));
    app.setQuitOnLastWindowClosed(false);
    QIcon::setFallbackThemeName(QStringLiteral("Adwaita"));
    QIcon::setThemeName(QStringLiteral("Papirus"));

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.addImageProvider(QStringLiteral("themeicon"), new zirah::ThemeIconProvider);
    auto *thumbs = new portal::ThumbnailProvider;   // the engine owns it
    engine.addImageProvider(QStringLiteral("portalthumb"), thumbs);
    const portal::GrabberFactory grabbers = [] { return portal::makeCaptureGrabber(); };
    portal::ShareCard card(&engine, grabbers, thumbs, !demo.isEmpty());

    if (!demo.isEmpty()) {
        card.showDemo(demo);
        QObject::connect(&card, &portal::ShareCard::demoAnswered, &app, &QCoreApplication::quit);
        zirah::snapshotIfAsked();
        return app.exec();
    }

    portal::DesktopSources sources(ZirahCapture::takeIpcSocket());
    portal::PortalContext ctx;
    ctx.grabbers = grabbers;
    ctx.sources = &sources;
    // Without a display nothing can be asked (or seen): every request is refused
    ctx.asker = wayland ? &card : nullptr;
    ctx.frontendExe = QStringLiteral(PORTAL_FRONTEND);
    ctx.screenshotExe = QStringLiteral(SCREENSHOT_EXE);
    portal::PortalService service(ctx);
    QString error;
    if (!service.registerOnBus(&error)) {
        std::fprintf(stderr, "xdg-desktop-portal-zirah: %s\n", qPrintable(error));
        return 1;
    }

    // Logging out or stopping the unit: end the shares cleanly (apps hear Closed)
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sigFd) == 0) {
        auto *notifier = new QSocketNotifier(sigFd[1], QSocketNotifier::Read, &app);
        QObject::connect(notifier, &QSocketNotifier::activated, &app, [] { QGuiApplication::quit(); });
        std::signal(SIGTERM, onSignal);
        std::signal(SIGINT, onSignal);
        std::signal(SIGHUP, onSignal);
    }
    return app.exec();
}
