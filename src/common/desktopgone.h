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
#include <QByteArray>

#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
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
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    const bool gone = ::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0
        && (errno == ECONNREFUSED || errno == ENOENT);
    ::close(fd);
    return gone;
}
}   // namespace zirah
