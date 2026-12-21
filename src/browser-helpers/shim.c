/*
 * zirah-browser-shim: the native-messaging host a Flatpak browser starts for
 * Zirah's extensions (Zirah Passwords, Zirah Downloads). It runs inside the
 * browser's sandbox, where Zirah's own programs and libraries aren't, so it is
 * built static and does one thing: it connects to Zirah's browser socket
 * ($XDG_RUNTIME_DIR/zirah-bridges/browser.sock, shown to the browser by its
 * Flatpak override) and copies bytes both ways between it and the browser's
 * pipes, after one line saying which extension asked:
 *
 *     zirah-shim 1 chrome-extension://<32 letters a-p>/\n
 *
 * It decides nothing and holds nothing secret. Who is asking is decided on the
 * other side of the socket, by the kernel's word (SO_PEERCRED, the caller's own
 * /.flatpak-info): a browser that changed or replaced this program gains
 * nothing it couldn't do by talking to the socket itself. See README.md.
 *
 * Chrome-type browsers start a host with the extension's origin as its first
 * argument (and, on Windows only, a window handle); nothing is read from the
 * environment but XDG_RUNTIME_DIR. It writes nothing to stderr: browsers copy
 * a host's stderr into their own logs.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#define SOCKET_NAME "/zirah-bridges/browser.sock"
#define BUFFER (64 * 1024)

/* chrome-extension://<32 letters a-p>/ and nothing else */
static int valid_origin(const char *s)
{
    static const char prefix[] = "chrome-extension://";
    const size_t n = sizeof prefix - 1;
    if (strncmp(s, prefix, n) != 0) return 0;
    for (size_t i = 0; i < 32; ++i)
        if (s[n + i] < 'a' || s[n + i] > 'p') return 0;
    return s[n + 32] == '/' && s[n + 33] == '\0';
}

static int write_all(int fd, const char *p, size_t n)
{
    while (n > 0) {
        const ssize_t w = write(fd, p, n);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return -1;
        p += w;
        n -= (size_t)w;
    }
    return 0;
}

static int connect_socket(void)
{
    char path[sizeof(((struct sockaddr_un *)0)->sun_path)];
    const char *run = getenv("XDG_RUNTIME_DIR");
    int n;
    if (run && run[0] == '/')
        n = snprintf(path, sizeof path, "%s" SOCKET_NAME, run);
    else
        n = snprintf(path, sizeof path, "/run/user/%u" SOCKET_NAME, (unsigned)getuid());
    if (n < 0 || (size_t)n >= sizeof path) return -1;

    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct sockaddr_un a;
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    memcpy(a.sun_path, path, (size_t)n + 1);
    while (connect(fd, (struct sockaddr *)&a, sizeof a) != 0) {
        if (errno == EINTR) continue;
        close(fd);
        return -1;
    }
    return fd;
}

int main(int argc, char *argv[])
{
    if (argc < 2 || !valid_origin(argv[1])) return 2;
    if (isatty(0) || isatty(1)) return 2;
    signal(SIGPIPE, SIG_IGN);

    const int sock = connect_socket();
    if (sock < 0) return 1;   /* not set up for this browser, or Zirah's side isn't running */

    char line[96];
    const int len = snprintf(line, sizeof line, "zirah-shim 1 %s\n", argv[1]);
    if (len < 0 || (size_t)len >= sizeof line || write_all(sock, line, (size_t)len) != 0) return 1;

    static char up[BUFFER], down[BUFFER];
    int from_browser = 1;   /* the browser's pipe is still open */
    for (;;) {
        struct pollfd p[2] = {{from_browser ? 0 : -1, POLLIN, 0}, {sock, POLLIN, 0}};
        if (poll(p, 2, -1) < 0) {
            if (errno == EINTR) continue;
            return 1;
        }
        if (p[0].revents & (POLLIN | POLLHUP | POLLERR)) {
            const ssize_t r = read(0, up, sizeof up);
            if (r < 0 && (errno == EINTR || errno == EAGAIN)) continue;
            if (r <= 0) {
                /* The extension went away: Zirah's side sees the end and finishes */
                from_browser = 0;
                shutdown(sock, SHUT_WR);
            } else if (write_all(sock, up, (size_t)r) != 0) {
                return 1;
            }
        }
        if (p[1].revents & (POLLIN | POLLHUP | POLLERR)) {
            const ssize_t r = read(sock, down, sizeof down);
            if (r < 0 && (errno == EINTR || errno == EAGAIN)) continue;
            if (r <= 0) return 0;   /* Zirah's side finished (or said "off") */
            if (write_all(1, down, (size_t)r) != 0) return 1;
        }
    }
}
