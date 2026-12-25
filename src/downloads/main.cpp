// zirah-downloads: Zirah's download manager.
//
//   zirah-downloads [LINK...]   the window (links go into the Add sheet, nothing starts by itself)
//   zirah-downloads --background
//                                no window: what D-Bus activation starts (the Firefox add-on's
//                                hand-over, or Resume at login); quits when there's nothing to do
//   zirah-downloads --resume    at login (the session's autostart): if downloads were left
//                                unfinished, start the background service; otherwise do nothing
//
// The background service is also started by zirah-downloads-others.path when
// an app in a Linux box, or a store app, saved a big file into Downloads
// (otherapps.h): it lists it, checks its checksum, and goes.
//
// One copy runs at a time: a second one hands its window request to the first over D-Bus.
#include "appactivation.h"
#include "app.h"
#include "conditions.h"
#include "engine.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "otherapps.h"
#include "service.h"
#include "settings.h"
#include "themeicon.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QSocketNotifier>
#include <QTimer>
#include <QUrl>

#include <csignal>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace
{
int sigFd[2] = {-1, -1};

void onSignal(int)
{
    const char c = 1;
    [[maybe_unused]] const ssize_t n = ::write(sigFd[0], &c, 1);
}

// Can a Wayland client connect to the display named by WAYLAND_DISPLAY? (a name
// in XDG_RUNTIME_DIR, or a whole path)
bool displayReachable()
{
    QByteArray name = qgetenv("WAYLAND_DISPLAY");
    if (name.isEmpty()) return false;
    if (!name.startsWith('/')) {
        const QByteArray runtime = qgetenv("XDG_RUNTIME_DIR");
        if (runtime.isEmpty()) return false;
        name = runtime + '/' + name;
    }
    sockaddr_un addr{};
    if (size_t(name.size()) >= sizeof addr.sun_path) return false;
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, name.constData(), size_t(name.size()));
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    const bool ok = ::connect(fd, reinterpret_cast<const sockaddr *>(&addr), sizeof addr) == 0;
    ::close(fd);
    return ok;
}

int resumeAtLogin(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (!Engine::hasUnfinishedWork()) return 0;
    // The service is started by D-Bus activation; make sure it sees this
    // session's display (the session's own import may not have run yet)
    QProcess::execute(QStringLiteral("dbus-update-activation-environment"),
                      {QStringLiteral("--systemd"), QStringLiteral("WAYLAND_DISPLAY"), QStringLiteral("WAYFIRE_SOCKET"),
                       QStringLiteral("XDG_CURRENT_DESKTOP"), QStringLiteral("XDG_SESSION_TYPE"), QStringLiteral("QT_QPA_PLATFORM"),
                       QStringLiteral("XCURSOR_THEME"), QStringLiteral("XCURSOR_SIZE")});
    QDBusInterface downloads(QStringLiteral("org.zirah.Downloads"), QStringLiteral("/org/zirah/Downloads"),
                             QStringLiteral("org.zirah.Downloads"), QDBusConnection::sessionBus());
    downloads.setTimeout(30000);
    const QDBusMessage reply = downloads.call(QStringLiteral("Resume"), true);
    if (reply.type() == QDBusMessage::ErrorMessage) {
        qWarning("zirah-downloads: couldn't carry on: %s", qPrintable(reply.errorMessage()));
        return 1;
    }
    return 0;
}
}

int main(int argc, char *argv[])
{
    bool background = false;
    for (int i = 1; i < argc; ++i) {
        const QByteArray a(argv[i]);
        if (a == "--resume") return resumeAtLogin(argc, argv);
        if (a == "--background") background = true;
    }

    // Started by D-Bus before the session told the service manager its display:
    // find the Wayland socket, so the window can show later
    if (qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
        const QStringList sockets = runtime.isEmpty() ? QStringList()
            : QDir(runtime).entryList({QStringLiteral("wayland-*")}, QDir::System | QDir::Files, QDir::Time);
        QString found;
        for (const QString &s : sockets)
            if (!s.endsWith(QLatin1String(".lock"))) { found = s; break; }
        if (!found.isEmpty()) qputenv("WAYLAND_DISPLAY", found.toLocal8Bit());
    }
    // In the background with no display it can reach (none at all, or one already gone, as
    // the login screen's when someone signs in): work on without a window. Qt would abort
    // on a display it can't connect to (25 Dec 2026, three core dumps on 0.9.7)
    const QByteArray platform = qgetenv("QT_QPA_PLATFORM");
    if (background && (platform.isEmpty() || platform.startsWith("wayland")) && !displayReachable())
        qputenv("QT_QPA_PLATFORM", "offscreen");
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-downloads");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Downloads"));
    app.setDesktopFileName("org.zirah.Downloads");
    app.setQuitOnLastWindowClosed(false);
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");

    QStringList links;
    for (const QString &arg : app.arguments().mid(1)) {
        if (arg == QLatin1String("--add")) links << QString();   // the Add sheet, empty
        if (arg.startsWith(QLatin1String("--"))) continue;
        links << arg;
    }

    // Already running: it shows its window (with these links), and this copy is done
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.interface() && bus.interface()->isServiceRegistered(QStringLiteral("org.zirah.Downloads"))) {
        if (background) return 0;
        // The token from the person's click brings the open window forward
        zirah::activateRunning(QStringLiteral("org.zirah.Downloads"), QStringLiteral("/org/zirah/Downloads"));
        QDBusInterface running(QStringLiteral("org.zirah.Downloads"), QStringLiteral("/org/zirah/Downloads"),
                               QStringLiteral("org.zirah.Downloads"), bus);
        running.call(QStringLiteral("ShowLinks"), links);
        return 0;
    }

    DownloadSettings settings;
    Conditions conditions(&settings);
    Engine engine(&settings, &conditions);
    App downloads(&engine, &settings, &conditions);
    Service service(&downloads, &engine, &settings);
    if (!service.registerOnBus()) {
        // Lost a race with another copy starting at the same moment
        QDBusInterface running(QStringLiteral("org.zirah.Downloads"), QStringLiteral("/org/zirah/Downloads"),
                               QStringLiteral("org.zirah.Downloads"), bus);
        if (!background) running.call(QStringLiteral("ShowLinks"), links);
        return 0;
    }
    engine.load();
    // Other apps' big downloads, as the security service saw them
    OtherApps others(&engine);
    others.readNotes();

    // Stopped by the session ending, or a shutdown: save first (the engine does, as it goes)
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sigFd) == 0) {
        auto *notifier = new QSocketNotifier(sigFd[1], QSocketNotifier::Read, &app);
        QObject::connect(notifier, &QSocketNotifier::activated, &app, [] { QGuiApplication::quit(); });
        std::signal(SIGTERM, onSignal);
        std::signal(SIGINT, onSignal);
        std::signal(SIGHUP, onSignal);
    }

    // The window is made only when it's first shown: started in the background
    // (Firefox's hand-over, the security service's notes, Resume at login),
    // Downloads answers on D-Bus at once instead of after building a window
    // nobody sees, which took most of 27 s on a slow computer
    QQmlApplicationEngine qml;
    zirah::registerAppTypes(qml);
    qml.addImageProvider(QStringLiteral("themeicon"), new zirah::ThemeIconProvider);   // other apps' icons
    bool windowMade = false;
    auto makeWindow = [&] {
        if (windowMade) return;
        windowMade = true;
        qml.loadFromModule("Zirah.Downloads", "Main");
        if (qml.rootObjects().isEmpty()) {
            qWarning("zirah-downloads: its window couldn't be made");
            QGuiApplication::exit(1);
            return;
        }
        zirah::paintWholeFramesForAllWindows();
    };
    QObject::connect(&downloads, &App::windowShownChanged, &app, [&] {
        if (downloads.windowShown()) makeWindow();
    });
    if (!background) {
        makeWindow();
        if (qml.rootObjects().isEmpty()) return 1;
        downloads.show(links);
        zirah::snapshotIfAsked();
    }

    // Without a window and with nothing left to do, it goes (and the dock's icon with it)
    QTimer idle;
    idle.setInterval(5000);
    int quietTicks = 0;
    QObject::connect(&idle, &QTimer::timeout, &app, [&] {
        const bool busy = downloads.windowShown() || engine.anyWork() || service.pendingRequests() > 0;
        quietTicks = busy ? 0 : quietTicks + 1;
        if (quietTicks >= 2) QGuiApplication::quit();
    });
    idle.start();

    return app.exec();
}
