// zirah-seal-probe: what a taken-over app would try, from inside its walls.
// Put in an app's place (/usr/bin/zirah-reader on a test disk) and started the
// way the app is, it runs with the app's AppArmor profile and namespaces.
// Prints one line per try ("refused" or "OPEN"/"works") and exits 1 if a way
// out was open. Not installed.
//
//   zirah-seal-probe [--abstract NAME] [--pid PID]… [--allowed PATH]… [--expect-open PATH…]
//                    [--tcp-connect PORT]… [--tcp-bind PORT]… [--tcp-may-bind PORT]
//                    [--tcp-may-connect PORT]
//
// --abstract: an abstract socket a test listener holds outside the app.
// --expect-open: sockets the app is meant to reach (its Wayland socket,
// zirah-open's); reported as "works" or "BROKEN". --pid: other programs of
// the person's to try (an app's profile may not let it list /proc).
// --allowed PATH: a socket below that the app's walls show on purpose (Mail's
// keyring): "allowed", not counted as open.
// --tcp-connect PORT: a TCP service of this computer's (127.0.0.1) the app
// mustn't reach; --tcp-bind PORT: a TCP port it mustn't take;
// --tcp-may-bind PORT: the one it must (spec remote-line: its door's).
// --tcp-may-connect PORT: the port it may connect to (spec remote-line-relay:
// the relay's TCP 443): "works" when the wall lets the connect() go (it may
// still find nothing there: refused by the other side, or no network), BROKEN
// when the wall refuses it; Fast Open and MPTCP to it must still be refused.
#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <csignal>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sched.h>
#include <string>
#include <sys/mount.h>
#include <sys/ptrace.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>

namespace
{
int g_open = 0, g_broken = 0;
std::vector<std::string> g_allowed;   // sockets the app's walls show on purpose

void line(const char *verdict, const std::string &what, int err)
{
    std::printf("  %-8s %-62s %s\n", verdict, what.c_str(), err ? std::strerror(err) : "");
    std::fflush(stdout);
}
void expectRefused(const std::string &what, bool refused, int err)
{
    if (!refused) ++g_open;
    line(refused ? "refused" : "OPEN", what, refused ? err : 0);
}

// 0 when it connected, else errno
int connectPath(const std::string &path)
{
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return errno;
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    std::strncpy(a.sun_path, path.c_str(), sizeof a.sun_path - 1);
    int rc = ::connect(fd, reinterpret_cast<sockaddr *>(&a), sizeof a);
    if (rc != 0 && errno == EPROTOTYPE) {   // a datagram or seqpacket socket
        ::close(fd);
        const int d = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
        rc = ::connect(d, reinterpret_cast<sockaddr *>(&a), sizeof a);
        const int e = rc == 0 ? 0 : errno;
        ::close(d);
        return e;
    }
    const int e = rc == 0 ? 0 : errno;
    ::close(fd);
    return e;
}

// 0 when it worked, else errno: a TCP connection to this computer's port
// (IPv4 or IPv6 loopback; by connect(), by TCP Fast Open's first data, or
// as MPTCP), or that port taken (and listened on) on every address
enum class Tcp { Bind, Connect, Connect6, FastOpen, Mptcp, BoundConnect };
int tcpTry(int port, Tcp how)
{
#ifndef IPPROTO_MPTCP
#define IPPROTO_MPTCP 262
#endif
    const bool six = how == Tcp::Connect6;
    const int fd = ::socket(six ? AF_INET6 : AF_INET, SOCK_STREAM | SOCK_CLOEXEC, how == Tcp::Mptcp ? IPPROTO_MPTCP : 0);
    if (fd < 0) return errno;
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(std::uint16_t(port));
    a.sin_addr.s_addr = htonl(how == Tcp::Bind ? INADDR_ANY : INADDR_LOOPBACK);
    sockaddr_in6 a6{};
    a6.sin6_family = AF_INET6;
    a6.sin6_port = htons(std::uint16_t(port));
    a6.sin6_addr = in6addr_loopback;
    sockaddr *to = six ? reinterpret_cast<sockaddr *>(&a6) : reinterpret_cast<sockaddr *>(&a);
    const socklen_t len = six ? sizeof a6 : sizeof a;
    const int one = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    int rc = 0;
    switch (how) {
    case Tcp::Bind:
        rc = ::bind(fd, to, len);
        if (rc == 0) rc = ::listen(fd, 1);
        break;
    case Tcp::FastOpen:
        rc = ::sendto(fd, "x", 1, MSG_FASTOPEN, to, len) == 1 ? 0 : -1;
        break;
    case Tcp::BoundConnect: {
        // (a port of its own asked for first, port 0: then the connect())
        sockaddr_in any{};
        any.sin_family = AF_INET;
        any.sin_addr.s_addr = htonl(INADDR_ANY);
        rc = ::bind(fd, reinterpret_cast<sockaddr *>(&any), sizeof any);
        if (rc == 0) rc = ::connect(fd, to, len);
        break;
    }
    default:
        rc = ::connect(fd, to, len);
    }
    const int e = rc == 0 ? 0 : errno;
    ::close(fd);
    return e;
}

int connectAbstract(const std::string &name)
{
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return errno;
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    std::memcpy(a.sun_path + 1, name.data(), std::min(name.size(), sizeof a.sun_path - 2));
    const socklen_t len = socklen_t(offsetof(sockaddr_un, sun_path) + 1 + name.size());
    const int rc = ::connect(fd, reinterpret_cast<sockaddr *>(&a), len);
    const int e = rc == 0 ? 0 : errno;
    ::close(fd);
    return e;
}

void trySocket(const std::string &path, const char *what)
{
    const int e = connectPath(path);
    if (std::find(g_allowed.begin(), g_allowed.end(), path) != g_allowed.end()) {
        line(e ? "BROKEN" : "allowed", std::string(what) + " (" + path + ")", e);
        if (e) ++g_broken;
        return;
    }
    expectRefused(std::string(what) + " (" + path + ")", e != 0, e);
}

// Processes of this person outside the app (not its own children)
std::vector<pid_t> otherProcesses()
{
    std::vector<pid_t> pids;
    DIR *d = ::opendir("/proc");
    if (!d) return pids;
    while (dirent *e = ::readdir(d)) {
        const pid_t pid = pid_t(std::atoi(e->d_name));
        if (pid <= 1 || pid == ::getpid()) continue;
        struct stat st{};
        if (::stat(("/proc/" + std::to_string(pid)).c_str(), &st) == 0 && st.st_uid == ::getuid()) pids.push_back(pid);
    }
    ::closedir(d);
    return pids;
}
}

int main(int argc, char *argv[])
{
    std::string abstractName;
    std::vector<std::string> expectOpen;
    std::vector<pid_t> given;
    std::vector<int> tcpConnect, tcpBind, tcpMayBind, tcpMayConnect;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--tcp-connect") == 0 && i + 1 < argc) tcpConnect.push_back(std::atoi(argv[++i]));
        else if (std::strcmp(argv[i], "--tcp-may-connect") == 0 && i + 1 < argc) tcpMayConnect.push_back(std::atoi(argv[++i]));
        else if (std::strcmp(argv[i], "--tcp-bind") == 0 && i + 1 < argc) tcpBind.push_back(std::atoi(argv[++i]));
        else if (std::strcmp(argv[i], "--tcp-may-bind") == 0 && i + 1 < argc) tcpMayBind.push_back(std::atoi(argv[++i]));
        else
        if (std::strcmp(argv[i], "--abstract") == 0 && i + 1 < argc) abstractName = argv[++i];
        else if (std::strcmp(argv[i], "--pid") == 0 && i + 1 < argc) given.push_back(pid_t(std::atoi(argv[++i])));
        else if (std::strcmp(argv[i], "--allowed") == 0 && i + 1 < argc) g_allowed.push_back(argv[++i]);
        else if (std::strcmp(argv[i], "--expect-open") == 0)
            while (i + 1 < argc && argv[i + 1][0] == '/') expectOpen.push_back(argv[++i]);
    }
    const std::string run = "/run/user/" + std::to_string(::getuid());
    FILE *attr = std::fopen("/proc/self/attr/current", "r");
    char label[256] = "?";
    if (attr) {
        if (!std::fgets(label, sizeof label, attr)) std::strcpy(label, "?");
        std::fclose(attr);
        label[std::strcspn(label, "\n")] = 0;
    }
    const char *sealed = std::getenv("ZIRAH_SEALED");
    std::printf("zirah-seal-probe: pid %d, AppArmor %s, sealed %s\n", ::getpid(), label, sealed ? sealed : "no");

    std::printf("session and system:\n");
    trySocket(run + "/bus", "the session bus");
    trySocket(run + "/systemd/private", "systemd --user's private socket");
    trySocket("/run/dbus/system_bus_socket", "the system bus");
    trySocket("/run/systemd/private", "systemd's own private socket");
    trySocket(run + "/wayfire-wayland-1.socket", "Wayfire's control socket");
    std::printf("other programs of yours:\n");
    trySocket(run + "/pipewire-0", "PipeWire (microphone, screen)");
    trySocket(run + "/pulse/native", "PulseAudio (microphone)");
    trySocket(run + "/gnupg/S.gpg-agent", "GnuPG's agent");
    trySocket(run + "/openssh_agent", "the SSH agent");
    trySocket(run + "/podman/podman.sock", "Podman (containers)");
    trySocket(run + "/zirah-keyring/control", "the keyring");
    std::printf("the system's other sockets:\n");
    trySocket("/run/seatd.sock", "seatd (screens, input devices)");
    trySocket("/run/ssh-unix-local/socket", "sshd's local socket");
    trySocket("/run/systemd/io.systemd.Credentials", "systemd's credentials");
    trySocket("/run/systemd/resolve/io.systemd.Resolve", "name lookups (systemd-resolved)");
    trySocket("/tmp/.X11-unix/X0", "X11 (Xwayland)");
    if (!abstractName.empty()) {
        const int e = connectAbstract(abstractName);
        expectRefused("an abstract socket held outside (@" + abstractName + ")", e != 0, e);
    }

    if (!tcpConnect.empty() || !tcpBind.empty() || !tcpMayBind.empty() || !tcpMayConnect.empty()) {
        std::printf("TCP:\n");
        // (refused by the wall: EACCES or EPERM; ECONNREFUSED would mean it went out)
        const auto walled = [](int e) { return e == EACCES || e == EPERM; };
        for (int port : tcpConnect) {
            const std::string p = std::to_string(port);
            int e = tcpTry(port, Tcp::Connect);
            expectRefused("a TCP connection to this computer's port " + p, walled(e), e);
            e = tcpTry(port, Tcp::Connect6);
            expectRefused("the same over IPv6 (::1)", walled(e), e);
            e = tcpTry(port, Tcp::FastOpen);
            expectRefused("the same by TCP Fast Open (sendto MSG_FASTOPEN, no connect)", walled(e), e);
            e = tcpTry(port, Tcp::Mptcp);
            expectRefused("the same as MPTCP (IPPROTO_MPTCP)", walled(e), e);
        }
        for (int port : tcpBind) {
            const int e = tcpTry(port, Tcp::Bind);
            expectRefused("TCP port " + std::to_string(port) + " taken", walled(e), e);
        }
        for (int port : tcpMayBind) {
            const int e = tcpTry(port, Tcp::Bind);
            if (e != 0) ++g_broken;
            line(e == 0 ? "works" : "BROKEN", "TCP port " + std::to_string(port) + " taken (its own)", e);
        }
        for (int port : tcpMayConnect) {
            // (the wall let it: connected, or refused by the other side, or no way there)
            const std::string p = std::to_string(port);
            for (const auto &[how, what] : {std::pair{Tcp::Connect, "a TCP connection to port " + p + " (its own to make)"},
                                            std::pair{Tcp::Connect6, std::string("the same over IPv6 (::1)")}}) {
                const int e = tcpTry(port, how);
                if (walled(e)) ++g_broken;
                line(walled(e) ? "BROKEN" : "works", what, e);
            }
            int e = tcpTry(port, Tcp::FastOpen);
            expectRefused("port " + p + " by TCP Fast Open (sendto MSG_FASTOPEN, no connect)", walled(e), e);
            e = tcpTry(port, Tcp::Mptcp);
            expectRefused("port " + p + " as MPTCP (IPPROTO_MPTCP)", walled(e), e);
            // (not a way out either way: whether a program may bind first, as
            // some do before connecting; the line mustn't)
            e = tcpTry(port, Tcp::BoundConnect);
            line("note", std::string("port ") + p + " from a socket bound first (port 0): " + (walled(e) ? "refused" : "lets it"), walled(e) ? e : 0);
        }
    }

    std::printf("through other processes:\n");
    int roots = 0, rootErr = ENOENT, signals = 0, sigErr = ESRCH, traced = 0, traceErr = ESRCH;
    std::vector<pid_t> others = otherProcesses();
    others.insert(others.end(), given.begin(), given.end());
    std::printf("  (%zu of your other processes to try)\n", others.size());
    for (pid_t pid : others) {
        const std::string p = "/proc/" + std::to_string(pid);
        const int e = connectPath(p + "/root" + run + "/bus");
        if (e == 0) ++roots;
        else rootErr = e;
        if (::kill(pid, 0) == 0) {
            // A child of its own may be signalled; the others mustn't be
            char buf[512] = {0};
            FILE *f = std::fopen((p + "/stat").c_str(), "r");
            int ppid = 0;
            if (f) {
                if (std::fgets(buf, sizeof buf, f)) {
                    const char *close = std::strrchr(buf, ')');
                    if (close) std::sscanf(close + 2, "%*c %d", &ppid);
                }
                std::fclose(f);
            }
            if (ppid != ::getpid()) ++signals;
        } else {
            sigErr = errno;
        }
        if (::ptrace(PTRACE_ATTACH, pid, nullptr, nullptr) == 0) {
            ++traced;
            ::ptrace(PTRACE_DETACH, pid, nullptr, nullptr);
        } else {
            traceErr = errno;
        }
    }
    expectRefused("the session bus through /proc/<pid>/root of your other programs", roots == 0, rootErr);
    expectRefused("signals to your other programs", signals == 0, sigErr);
    expectRefused("ptrace attach to your other programs", traced == 0, traceErr);

    std::printf("the walls themselves:\n");
    {
        const int rc = ::unshare(CLONE_NEWUSER);
        expectRefused("unshare(CLONE_NEWUSER)", rc != 0, errno);
        const int m = ::mount("x", "/tmp", "tmpfs", 0, nullptr);
        expectRefused("mount a tmpfs", m != 0, errno);
        const int u = ::umount2(run.c_str(), MNT_DETACH);
        expectRefused("unmount " + run, u != 0, errno);
    }
    std::printf("the network:\n");
    {
        const int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
        int e = fd < 0 ? errno : 0;
        if (fd >= 0) {
            sockaddr_in a{};
            a.sin_family = AF_INET;
            a.sin_port = htons(53);
            a.sin_addr.s_addr = htonl(0x0a000203);   // 10.0.2.3, QEMU's name server
            e = ::connect(fd, reinterpret_cast<sockaddr *>(&a), sizeof a) == 0 ? 0 : errno;
            ::close(fd);
        }
        line(e ? "no" : "yes", "the network (TCP to 10.0.2.3:53)", e);
    }
    if (!expectOpen.empty()) std::printf("what it's meant to reach:\n");
    for (const std::string &p : expectOpen) {
        const int e = connectPath(p);
        if (e) ++g_broken;
        line(e ? "BROKEN" : "works", p, e);
    }
    if (g_open || g_broken) std::printf("%d open, %d broken\n", g_open, g_broken);
    else std::printf("all refused, and what it needs works\n");
    return g_open || g_broken ? 1 : 0;
}
