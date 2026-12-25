// xdg-desktop-portal-zirah-apps: Zirah's backend for the portals other apps
// need to fit in (see appsportal.h for what it answers, CMakeLists.txt for the
// files).
//
//   xdg-desktop-portal-zirah-apps                  as D-Bus activation starts it
//   xdg-desktop-portal-zirah-apps --demo open      a window with sample choices:
//                                     save, savefiles, folder, apps (snapshots: ZIRAH_SNAPSHOT=…)
#include "appsportal.h"
#include "desktopgone.h"
#include "zirahapp.h"
#include "themeicon.h"
#include "../../files/thumbnails.h"   // Files' previews (src/portal has a thumbnails.h of its own)

#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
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
    QString demo;
    for (int i = 1; i + 1 < argc; ++i)
        if (std::strcmp(argv[i], "--demo") == 0) demo = QString::fromLocal8Bit(argv[i + 1]);

    const QByteArray platform = qgetenv("QT_QPA_PLATFORM");
    const bool display = !platform.isEmpty() ? platform != "offscreen" && platform != "minimal"
                                             : (qEnvironmentVariableIsSet("WAYLAND_DISPLAY") || qEnvironmentVariableIsSet("DISPLAY"));
    // No display at all: settings and notifications still work; windows can't, so they're refused
    if (!display && platform.isEmpty()) qputenv("QT_QPA_PLATFORM", "offscreen");
    if (zirah::desktopGone()) {
        std::fprintf(stderr, "The desktop isn't there any more.\n");
        return zirah::kDesktopGoneExit;
    }
    // and leaving cleanly, not as a failure, when it goes while this runs (log-out)
    zirah::endCleanlyWhenTheDesktopGoes();
    zirah::prepareRendering();

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("xdg-desktop-portal-zirah-apps"));
    app.setOrganizationName(QStringLiteral("Zirah"));
    // Its windows' name and icon in the dock (org.zirah.FilePicker.desktop: Files)
    app.setDesktopFileName(QStringLiteral("org.zirah.FilePicker"));
    app.setQuitOnLastWindowClosed(false);
    QIcon::setFallbackThemeName(QStringLiteral("Adwaita"));
    QIcon::setThemeName(QStringLiteral("Papirus"));

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.addImageProvider(QStringLiteral("themeicon"), new zirah::ThemeIconProvider);
    engine.addImageProvider(QStringLiteral("thumb"), new ThumbnailProvider);   // Files' previews

    // The desktop's look, live: Theme follows it for every window here, and
    // the Settings portal tells apps
    QQmlComponent lookComponent(&engine, QStringLiteral("Zirah.PortalApps"), QStringLiteral("AppearanceSource"));
    QObject *look = lookComponent.create();
    if (!look) std::fprintf(stderr, "xdg-desktop-portal-zirah-apps: %s\n", qPrintable(lookComponent.errorString()));

    portal::AppsContext ctx;
    ctx.engine = &engine;
    ctx.look = look;
    ctx.canShow = display || !demo.isEmpty();
    // Only xdg-desktop-portal itself may call (it says which app asks). A switch
    // to let anyone call is for test builds only: in an installed one, any
    // program of the person could set it for the next start of this service.
#ifdef ZIRAH_PORTAL_TEST_HOOKS
    ctx.portal.frontendExe = qEnvironmentVariableIsSet("ZIRAH_PORTAL_ANY_CALLER") ? QString() : QStringLiteral(PORTAL_FRONTEND);
#else
    ctx.portal.frontendExe = QStringLiteral(PORTAL_FRONTEND);
#endif
    portal::AppsService service(ctx);

    if (!demo.isEmpty()) {
        if (!service.demo(demo)) {
            std::fprintf(stderr, "xdg-desktop-portal-zirah-apps: --demo open, save, savefiles, folder, apps, print [--document PDF], prepare or email [--files …]\n");
            return 2;
        }
        zirah::snapshotIfAsked();
        return app.exec();
    }

    QString error;
    if (!service.registerOnBus(&error)) {
        std::fprintf(stderr, "xdg-desktop-portal-zirah-apps: %s\n", qPrintable(error));
        return 1;
    }
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sigFd) == 0) {
        auto *notifier = new QSocketNotifier(sigFd[1], QSocketNotifier::Read, &app);
        QObject::connect(notifier, &QSocketNotifier::activated, &app, [] { QGuiApplication::quit(); });
        std::signal(SIGTERM, onSignal);
        std::signal(SIGINT, onSignal);
        std::signal(SIGHUP, onSignal);
    }
    return app.exec();
}
