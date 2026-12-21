#pragma once
// Has the desktop this program was started for gone? systemd starts the
// portals again when the compositor closes on them, also at log-out, and then
// nobody listens on the socket WAYLAND_DISPLAY still names: Qt would abort
// ("no Qt platform plugin could be initialized") and leave a crash record each
// time. Asked before the QGuiApplication; the caller ends with an error, so
// systemd tries again as before (the next log-in, or the desktop's return).
#include <QByteArray>

#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace zirah
{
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
