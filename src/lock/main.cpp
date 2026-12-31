// zirah-lock: Zirah's own lock screen, drawn like the login screen, in
// swaylock's place (swayidle runs it on idle, before sleep, Super+L and the
// Lock button through "loginctl lock-session"). It holds the compositor's
// session lock (sessionlock.h): only its windows show and get input, and if it
// crashes or is killed the session stays locked. Unlocking is "password or
// finger" (lockscreen.h → zirah-lock-auth → PAM "zirah-lock").
//
//   zirah-lock          lock now; return when unlocked
//   zirah-lock -f       return as soon as the screen is locked (as swaylock -f),
//                        so swayidle can let the computer sleep
//   ZIRAH_LOCK_DEMO=waiting|missed|restart|misses ZIRAH_SNAPSHOT=/x.png zirah-lock
//                        a picture of the lock screen for the docs, no lock
//   ZIRAH_LOCK_DEMO=lend|lend-borrower ZIRAH_LEND_SAMPLE=/x/lend.json …
//                        Lend it safely's faces, from a status of one's own
#include "../capture/capture.h"
#include "lockscreen.h"
#include "remoteunlock.h"
#include "sessionlock.h"
#include "texturesheets.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QScreen>
#include <QTimer>

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>

namespace
{
int g_readyFd = -1;
int g_doneFd = -1;   // to the keeper: "U" once the session is given back
bool g_restarted = false;

// The keeper (9 Dec 2026). If the lock screen dies while the screen is
// locked (a crash, or Qt's Wayland connection failing), Wayfire keeps the
// screen locked but can show only a 💥 on black, and nothing could unlock
// it any more. A new lock may take over from a dead one, so this small
// parent (no Qt) runs the lock screen in a child and starts it again if it
// goes without giving the session back, up to 5 times. Its own ends (exit 0,
// or 1: refused, couldn't start) end it too; a crash, or Qt's exit on a
// broken Wayland connection (255), doesn't. Returns in the child.
void keepLocked()
{
    for (int round = 0;; ++round) {
        int done[2];
        if (::pipe2(done, O_CLOEXEC) != 0) return;   // no keeper: carry on alone
        const pid_t pid = ::fork();
        if (pid < 0) {
            ::close(done[0]);
            ::close(done[1]);
            return;
        }
        if (pid == 0) {
            ::close(done[0]);
            g_doneFd = done[1];
            g_restarted = round > 0;
            // A later round may still announce "locked" after the -f parent has gone
            ::signal(SIGPIPE, SIG_IGN);
            return;
        }
        ::close(done[1]);
        int status = 0;
        while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
        char c = 0;
        const bool unlocked = ::read(done[0], &c, 1) == 1 && c == 'U';
        ::close(done[0]);
        const bool ended = WIFEXITED(status) && WEXITSTATUS(status) <= 1;
        if (unlocked || ended || round >= 4) _exit(unlocked ? 0 : ended ? WEXITSTATUS(status) : 1);
        std::fprintf(stderr, "zirah-lock: the lock screen ended without unlocking (%s %d): starting it again\n",
                     WIFSIGNALED(status) ? "signal" : "exit", WIFSIGNALED(status) ? WTERMSIG(status) : WEXITSTATUS(status));
        ::sleep(1);
    }
}

// True when a real GPU driver is bound to the first DRM card (as the login
// screen decides): otherwise Qt Quick draws in software, which is faster and
// more reliable than OpenGL on a CPU rasterizer, and a lock screen must draw
bool gpuAccelerated()
{
    const QDir drm(QStringLiteral("/sys/class/drm"));
    for (const QString &card : drm.entryList({QStringLiteral("card*")}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (card.contains(u'-')) continue;
        const QString driver = QFileInfo(QFile::symLinkTarget(drm.filePath(card + QStringLiteral("/device/driver")))).fileName();
        if (driver.isEmpty()) continue;
        static const QStringList software{QStringLiteral("virtio_gpu"), QStringLiteral("virtio-pci"), QStringLiteral("bochs-drm"),
                                          QStringLiteral("bochs"), QStringLiteral("simpledrm"), QStringLiteral("simple-framebuffer"),
                                          QStringLiteral("vkms"), QStringLiteral("cirrus"), QStringLiteral("vboxvideo"), QStringLiteral("vmwgfx")};
        return !software.contains(driver);
    }
    return false;
}

// The lent account (uids 59000–59099, src/lend/CONTRACT.md) while it's lent, and no PIN set
bool borrowerWithoutPin()
{
    const uid_t uid = ::getuid();
    if (uid < 59000 || uid > 59099) return false;
    QFile f(QStringLiteral("/run/zirah/lend.json"));
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QJsonObject o = QJsonDocument::fromJson(f.read(1 << 16)).object();
    const QString state = o.value(QLatin1String("state")).toString();
    return (state == QLatin1String("lent") || state == QLatin1String("restarted")) && o.value(QLatin1String("uid")).toInteger(-1) == qint64(uid)
           && !o.value(QLatin1String("pin")).toBool();
}

// Tell the waiting parent (-f) that the screen is locked
void announceLocked()
{
    if (g_readyFd < 0) return;
    const char c = 'L';
    (void)!::write(g_readyFd, &c, 1);
    ::close(g_readyFd);
    g_readyFd = -1;
}
}   // namespace

int main(int argc, char *argv[])
{
    // Installed setgid zirah-lock (src/capture/capture.h, "Starting a
    // protected desktop program"): the code-loading variables go before
    // anything else; each lock screen the keeper starts connects to the
    // compositor itself and keeps the group only if that is the session's
    // own. The fingerprint service unlocks only for the protected lock screen.
    ZirahCapture::cleanStart(argc, argv);
    bool daemonize = false;
    for (int i = 1; i < argc; ++i)
        if (!std::strcmp(argv[i], "-f") || !std::strcmp(argv[i], "--daemonize")) daemonize = true;
    const QString demo = qEnvironmentVariable("ZIRAH_LOCK_DEMO");
    const bool picture = !demo.isEmpty() || qEnvironmentVariableIsSet("ZIRAH_SNAPSHOT");

    // Trying Zirah from the install stick (zirah-welcome-helper guest): the
    // guest has no password, so a lock screen could never be opened again.
    // Nothing to lock: what the guest makes is gone at power-off anyway.
    if (!picture && ::access("/run/zirah/guest", F_OK) == 0) {
        const passwd *pw = ::getpwuid(::getuid());
        if (pw && !std::strcmp(pw->pw_name, "zirah-guest")) return 0;
    }
    // Lend it safely: the status is zirah-lendd's own file, never one named by
    // whoever started this lock (a picture's sample only)
    if (!picture) qunsetenv("ZIRAH_LEND_SAMPLE");
    // A borrower without a PIN while it's lent: as for the guest, nothing to
    // lock (their space is theirs; the owner's things are walled off anyway).
    // When their time is up the lock does come up: only the owner's password
    // goes on from there.
    if (!picture && borrowerWithoutPin()) return 0;

    if (!picture) {
        // One lock at a time: if another zirah-lock holds the screen, it's locked already
        const QByteArray runtime = qgetenv("XDG_RUNTIME_DIR");
        const QByteArray path = (runtime.isEmpty() ? QByteArray("/tmp") : runtime) + "/zirah-lock.lock";
        const int fd = ::open(path.constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        if (fd >= 0 && ::flock(fd, LOCK_EX | LOCK_NB) != 0 && errno == EWOULDBLOCK) return 0;
        // -f: the parent waits for "locked", then returns; the child keeps the
        // lock (forked before Qt starts any thread)
        if (daemonize) {
            int pipeFds[2];
            if (::pipe2(pipeFds, O_CLOEXEC) == 0) {
                const pid_t pid = ::fork();
                if (pid > 0) {
                    ::close(pipeFds[1]);
                    pollfd p{pipeFds[0], POLLIN, 0};
                    char c = 0;
                    if (::poll(&p, 1, 15000) > 0) (void)!::read(pipeFds[0], &c, 1);
                    _exit(c == 'L' ? 0 : 1);
                }
                ::close(pipeFds[0]);
                if (pid == 0) {
                    ::setsid();
                    g_readyFd = pipeFds[1];
                }
            }
        }
        keepLocked();
    }
    // In the process that shows the lock (a picture shows none)
    if (picture) ZirahCapture::giveUpGroup();
    else ZirahCapture::connectProtected(ZirahCapture::Protected::Lock);

    if (!gpuAccelerated() && !qEnvironmentVariableIsSet("QT_QUICK_BACKEND")) qputenv("QT_QUICK_BACKEND", "software");
    zirah::smallTextureSheets();
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-lock"));
    app.setDesktopFileName(QStringLiteral("org.zirah.Lock"));
    app.setQuitOnLastWindowClosed(false);
    QIcon::setFallbackThemeName(QStringLiteral("Adwaita"));
    QIcon::setThemeName(QStringLiteral("Papirus"));

    LockScreen controller(nullptr);
    QQmlApplicationEngine engine;
    QQmlComponent component(&engine, QStringLiteral("Zirah.Lock"), QStringLiteral("Main"));
    auto makeWindow = [&](QScreen *screen, bool primary) -> QQuickWindow * {
        QObject *o = component.createWithInitialProperties({{QStringLiteral("primary"), primary}});
        auto *w = qobject_cast<QQuickWindow *>(o);
        if (!w) {
            qWarning("zirah-lock: %s", qPrintable(component.errorString()));
            delete o;
            return nullptr;
        }
        w->setScreen(screen);
        return w;
    };

    // A picture for the docs: an ordinary window, no lock
    if (picture) {
        controller.demo(demo);
        QQuickWindow *w = makeWindow(QGuiApplication::primaryScreen(), true);
        if (!w) return 1;
        // (ZIRAH_SNAPSHOT_SIZE=720x450: a small screen in points, 1440 × 900 at 200 %)
        const QStringList size = qEnvironmentVariable("ZIRAH_SNAPSHOT_SIZE").split(u'x');
        const int sw = size.size() == 2 ? size[0].toInt() : 0, sh = size.size() == 2 ? size[1].toInt() : 0;
        w->resize(sw >= 320 && sw <= 4000 && sh >= 240 && sh <= 3000 ? QSize(sw, sh) : QSize(1280, 800));
        // (ZIRAH_SNAPSHOT_LARGE=1: with the lock's own Large text on)
        if (qEnvironmentVariableIsSet("ZIRAH_SNAPSHOT_LARGE")) w->setProperty("largeText", true);
        w->show();
        const QString shot = qEnvironmentVariable("ZIRAH_SNAPSHOT");
        if (!shot.isEmpty())
            QTimer::singleShot(2500, [w, shot] {
                w->grabWindow().save(shot);
                QCoreApplication::quit();
            });
        return app.exec();
    }

    zirah_lock::SessionLock lock;
    QHash<QScreen *, QQuickWindow *> windows;
    // Connected before anything is asked: "locked" can come while the first
    // lock surface waits for its size (sessionlock.cpp)
    QObject::connect(&lock, &zirah_lock::SessionLock::locked, &app, [&] {
        announceLocked();
        // Started again by the keeper: nobody waits to repaint after us (swayidle
        // does the first time), and Wayfire 0.9 would keep the 💥 until the next change
        if (g_restarted) QProcess::startDetached(QStringLiteral("zirah-shell"), {QStringLiteral("--repaint")});
        // (out of the round trip it may arrive in)
        QMetaObject::invokeMethod(&controller, [&] { controller.begin(); }, Qt::QueuedConnection);
    });
    QObject::connect(&lock, &zirah_lock::SessionLock::finished, &app, [&] {
        // Refused (another locker holds it) or ended by the compositor
        if (!lock.isLocked()) qWarning("zirah-lock: the compositor refused the lock");
        QCoreApplication::exit(lock.isLocked() ? 0 : 1);
    });
    controller.onUnlocked = [&] {
        // Give the session back (the compositor has it before unlock() returns), and go
        qInfo("zirah-lock: giving the session back");
        lock.unlock();
        controller.afterUnlock();
        // The keeper must not start it again, whatever happens on the way out
        if (g_doneFd >= 0) {
            (void)!::write(g_doneFd, "U", 1);
            ::close(g_doneFd);
            g_doneFd = -1;
        }
        QCoreApplication::exit(0);
    };

    // Screens come and go while locked: a monitor unplugged, a screen woken,
    // a virtual machine's window resized (QEMU drops its output and brings it
    // back). Each real screen has a lock window of its own; Qt's stand-in
    // while there is no screen at all has none. The password card is on
    // exactly one of them: the primary screen's, else any. Until 9 Dec 2026
    // the window made for the stand-in took the card's place, so a screen
    // that came back had no card (no way to unlock), or the lock screen died
    // and Wayfire showed its 💥.
    auto cover = [&](QScreen *screen, QQuickWindow *w) {
        if (!w) return;
        // The compositor gives each lock surface its whole output: the first
        // frame must already have that size
        w->setGeometry(screen->geometry());
        if (!lock.attach(w)) {
            w->deleteLater();
            return;
        }
        windows.insert(screen, w);
        w->show();
    };
    auto settle = [&] {
        QQuickWindow *card = windows.value(QGuiApplication::primaryScreen());
        if (!card && !windows.isEmpty()) card = windows.cbegin().value();
        for (QQuickWindow *w : std::as_const(windows)) w->setProperty("primary", w == card);
        if (card) card->requestActivate();
    };

    const QList<QScreen *> screens = QGuiApplication::screens();
    if (screens.isEmpty()) return 1;
    QScreen *firstScreen = nullptr;
    for (QScreen *s : screens)
        if (zirah_lock::SessionLock::canCover(s)) {
            firstScreen = s;
            break;
        }
    QQuickWindow *first = makeWindow(firstScreen ? firstScreen : screens.first(), true);
    if (!first || !lock.lock(first)) {
        qWarning("zirah-lock: the compositor doesn't let this program lock the session");
        return 1;
    }
    // (with no screen at all, the first window only opened the lock: screens get theirs as they come)
    if (firstScreen) cover(firstScreen, first);
    else first->deleteLater();
    for (QScreen *s : screens)
        if (s != firstScreen && zirah_lock::SessionLock::canCover(s)) cover(s, makeWindow(s, false));
    settle();
    QObject::connect(&app, &QGuiApplication::screenAdded, &app, [&](QScreen *s) {
        if (zirah_lock::SessionLock::canCover(s) && !windows.contains(s)) cover(s, makeWindow(s, false));
        settle();
    });
    QObject::connect(&app, &QGuiApplication::screenRemoved, &app, [&](QScreen *s) {
        if (QQuickWindow *w = windows.take(s)) w->deleteLater();
        settle();
    });
    QObject::connect(&app, &QGuiApplication::primaryScreenChanged, &app, [&](QScreen *) { settle(); });
    // Zirah Remote's covered screen: the shell's door to try a password here (remoteunlock.h)
    RemoteUnlock remote(&controller);
    remote.listen();

    const int code = app.exec();
    // On the way out (the session already given back, or the lock ended): the
    // lock windows go while Qt's Wayland connection is still there, so each
    // takes its last frame's callback with it. Left to the connection's end,
    // that callback was still on Qt's frame queue when Qt destroyed the queue,
    // and libwayland said "queue destroyed while proxies still attached" at
    // every unlock. When and how the session is unlocked doesn't change.
    qDeleteAll(std::as_const(windows));
    windows.clear();
    return code;
}
