#pragma once
// Has the desktop this program was started for gone? systemd starts the
// portals again when the compositor closes on them, also at log-out, and then
// nobody listens on the socket WAYLAND_DISPLAY still names: Qt would abort
// ("no Qt platform plugin could be initialized") and leave a crash record each
// time. Asked before the QGuiApplication; the caller then ends with
// kDesktopGoneExit, which its unit names in RestartPreventExitStatus=: it used
// to end with 1, and Restart=on-failure started it again every 2 seconds for as
// long as the person's service manager stayed (another login of theirs kept it:
// 36 times until the next sign-in, 24 Dec 2026). Losing a desktop that's there
// (a crash) still ends with an error and is started again; the next log-in's
// first question starts it anew (D-Bus activation).
//
// While it runs: when the compositor goes (log-out), Qt's Wayland part says
// "The Wayland connection broke" and ends the program with _exit(-1), 255,
// which its unit counted as a failure: it was started again, found the
// desktop gone and stayed "failed" (0.9.8, 25 Dec 2026: two failed units and
// two errors in the journal after every log-out). endCleanlyWhenTheDesktopGoes()
// ends it with kDesktopGoneExit there instead, which the unit counts as a
// clean stop (SuccessExitStatus=3); a broken connection to a compositor that
// is still there ends as Qt ends it, and the program is started again.
#include <QByteArray>
#include <QString>
#include <QtGlobal>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

namespace zirah
{
constexpr int kDesktopGoneExit = 3;

inline bool desktopGone()
{
    const QByteArray platform = qgetenv("QT_QPA_PLATFORM"), display = qgetenv("WAYLAND_DISPLAY");
    if (qEnvironmentVariableIsSet("WAYLAND_SOCKET") || display.isEmpty()) return false;   // (already connected; none named)
    if (!platform.isEmpty() && !platform.startsWith("wayland")) return false;
    const QByteArray path = display.startsWith('/') ? display : qgetenv("XDG_RUNTIME_DIR") + '/' + display;
    sockaddr_un addr{};
    if (size_t(path.size()) >= sizeof(addr.sun_path)) return false;
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, path.constData(), size_t(path.size()) + 1);
    // (without waiting: a compositor that's there but busy, its queue full, isn't gone)
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) return false;
    const bool gone = ::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0
        && (errno == ECONNREFUSED || errno == ENOENT);
    ::close(fd);
    return gone;
}

inline QtMessageHandler s_beforeDesktopGone = nullptr;
inline void desktopGoneHandler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    if (s_beforeDesktopGone) s_beforeDesktopGone(type, context, message);
    else std::fprintf(stderr, "%s\n", qPrintable(message));
    // (Qt's words before its _exit(-1): src/plugins/platforms/wayland/qwaylanddisplay.cpp)
    if (type != QtWarningMsg && type != QtCriticalMsg && type != QtFatalMsg) return;
    if (!message.startsWith(QLatin1String("The Wayland connection broke"))
        && !message.startsWith(QLatin1String("The Wayland connection experienced a fatal error"))) return;
    // The compositor may still be closing its socket as its clients go: a moment to be sure
    for (int i = 0; i < 15; ++i) {
        if (desktopGone()) {
            std::fprintf(stderr, "The desktop isn't there any more.\n");
            std::fflush(stderr);
            ::_exit(kDesktopGoneExit);
        }
        const timespec pause{0, 100 * 1000 * 1000};
        ::nanosleep(&pause, nullptr);
    }
}
/** Before the QGuiApplication (see above). */
inline void endCleanlyWhenTheDesktopGoes() { s_beforeDesktopGone = qInstallMessageHandler(desktopGoneHandler); }
}   // namespace zirah
