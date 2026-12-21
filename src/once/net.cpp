// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-once-net PID: the name lookup inside one once-locker's network
// (CONTRACT.md). Started by its keeper, outside the walls, as the person; it
// joins the user and network namespaces of PID, the locker's first process.
//
// A once-locker's network is empty: nothing in it reaches any other computer.
// What a program in it tries is still worth knowing ("It tried 2 sites"), and
// programs ask for a site's address by name first. So this answers on
// 127.0.0.53:53, where /etc/resolv.conf points, and notes every name:
//
//   off (how it starts)   the name isn't found, and nothing is asked of anyone
//   on                    asked of pasta's own address for this computer's
//                         lookup (169.254.1.53), which the keeper has started
//
//   standard input    "on" or "off", a line each; its end ends this program
//   standard output   "ready", then "N 0|1 NAME" for each name (1: it went out)
//
// Some go straight to an address instead. So while it's off the locker has one
// way out, "once0", that ends right here: each packet is read for where it wanted
// to go ("N 0 203.0.113.7"), and answered with "you can't get there", so programs
// know at once. It goes away while the locker is online.
//
// What arrives comes from the locker's program, so it's read as a stranger's:
// one question per packet, its name's letters checked, sizes and the number
// of lookups under way limited.
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <arpa/inet.h>
#include <fcntl.h>
#include <net/if.h>
#include <net/route.h>
#include <netinet/in.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <linux/if_tun.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace
{
constexpr const char *kHere = "127.0.0.53";
constexpr const char *kUpstream = "169.254.1.53";

std::atomic<bool> g_on{false};
std::atomic<int> g_connections{0};
std::mutex g_out;

[[noreturn]] void fail(const std::string &what)
{
    std::fprintf(stderr, "zirah-once-net: %s: %s\n", what.c_str(), std::strerror(errno));
    std::_Exit(1);
}

void join(const std::string &pid, const char *which, int kind)
{
    const std::string path = "/proc/" + pid + "/ns/" + which;
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) fail("can't open " + path);
    if (::setns(fd, kind) != 0) fail("can't join " + path);
    ::close(fd);
}

void loopbackUp()
{
    const int s = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (s < 0) fail("can't make a socket");
    ifreq r{};
    std::strncpy(r.ifr_name, "lo", IFNAMSIZ - 1);
    if (::ioctl(s, SIOCGIFFLAGS, &r) != 0) fail("there's no loopback");
    r.ifr_flags = short(r.ifr_flags | IFF_UP | IFF_RUNNING);
    if (::ioctl(s, SIOCSIFFLAGS, &r) != 0) fail("can't start the loopback");
    ::close(s);
}

sockaddr_in address(const char *ip)
{
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(53);
    ::inet_pton(AF_INET, ip, &a.sin_addr);
    return a;
}

// The name a question asks for, or "" when it isn't one plain question
std::string nameOf(const uint8_t *p, size_t n)
{
    if (n < 17 || (p[2] & 0xf8) != 0 || p[4] != 0 || p[5] != 1) return {};
    std::string name;
    size_t at = 12;
    while (at < n) {
        const size_t len = p[at++];
        if (len == 0) return at + 4 <= n && !name.empty() ? name : std::string();
        if (len > 63 || at + len >= n || name.size() + len > 253) return {};
        if (!name.empty()) name += '.';
        for (size_t i = 0; i < len; ++i) {
            const unsigned char c = p[at + i];
            name += std::isalnum(c) || c == '-' || c == '_' ? char(std::tolower(c)) : '?';
        }
        at += len;
    }
    return {};
}

void note(const std::string &name, bool out)
{
    // This computer's own names and lookups backwards say nothing about where it wants to go
    auto ends = [&name](const char *tail) {
        const size_t n = std::strlen(tail);
        return name.size() >= n && name.compare(name.size() - n, n, tail) == 0;
    };
    if (name.find_first_of(".:") == std::string::npos || ends(".arpa") || ends(".local") || ends(".localdomain") || name.rfind("wpad.", 0) == 0) return;
    const std::lock_guard<std::mutex> hold(g_out);
    std::printf("N %d %s\n", out ? 1 : 0, name.c_str());
    std::fflush(stdout);
}

// "There's no such name", for the question as it came
std::vector<uint8_t> notFound(const uint8_t *p, size_t n)
{
    size_t end = 12;
    while (end < n && p[end] != 0) end += size_t(p[end]) + 1;
    end = std::min(n, end + 5);
    std::vector<uint8_t> a(p, p + end);
    a[2] = uint8_t(0x80 | (p[2] & 0x79));   // an answer, recursion as asked
    a[3] = 0x83;                            // recursion available, no such name
    for (size_t i = 6; i < 12; ++i) a[i] = 0;
    return a;
}

struct Under   // a lookup under way outside
{
    int fd;
    sockaddr_in who;
    uint16_t id;
    time_t since;
};

bool readAll(int fd, uint8_t *to, size_t n)
{
    for (size_t got = 0; got < n;) {
        const ssize_t r = ::recv(fd, to + got, n - got, 0);
        if (r <= 0) return false;
        got += size_t(r);
    }
    return true;
}

// A question over TCP (a long answer): one, then the connection closes
void overTcp(int fd)
{
    timeval limit{6, 0};
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
    uint8_t size[2];
    std::vector<uint8_t> q(4096);
    if (readAll(fd, size, 2)) {
        const size_t n = size_t(size[0]) << 8 | size[1];
        if (n >= 17 && n <= q.size() && readAll(fd, q.data(), n)) {
            const std::string name = nameOf(q.data(), n);
            const bool on = g_on;
            if (!name.empty()) note(name, on);
            std::vector<uint8_t> a;
            if (!on || name.empty()) a = notFound(q.data(), n);
            else if (const int up = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0); up >= 0) {
                const sockaddr_in to = address(kUpstream);
                ::setsockopt(up, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
                ::setsockopt(up, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
                if (::connect(up, reinterpret_cast<const sockaddr *>(&to), sizeof to) == 0 && ::send(up, size, 2, MSG_NOSIGNAL) == 2
                    && ::send(up, q.data(), n, MSG_NOSIGNAL) == ssize_t(n) && readAll(up, size, 2)) {
                    a.resize(size_t(size[0]) << 8 | size[1]);
                    if (!readAll(up, a.data(), a.size())) a.clear();
                }
                ::close(up);
            }
            if (!a.empty()) {
                const uint8_t head[2] = {uint8_t(a.size() >> 8), uint8_t(a.size() & 0xff)};
                if (::send(fd, head, 2, MSG_NOSIGNAL) == 2) (void)!::send(fd, a.data(), a.size(), MSG_NOSIGNAL);
            }
        }
    }
    ::close(fd);
    --g_connections;
}
}

// ---- the way out that ends here ---------------------------------------------------------

int makeDeadEnd()
{
    const int fd = ::open("/dev/net/tun", O_RDWR | O_CLOEXEC | O_NONBLOCK);
    ifreq r{};
    std::strncpy(r.ifr_name, "once0", IFNAMSIZ - 1);
    r.ifr_flags = IFF_TUN | IFF_NO_PI;
    if (fd >= 0 && ::ioctl(fd, TUNSETIFF, &r) == 0) return fd;
    std::fprintf(stderr, "zirah-once-net: no once0 (addresses tried aren't noted): %s\n", std::strerror(errno));
    if (fd >= 0) ::close(fd);
    return -1;
}

// Off means off, whatever became of the program that carried it (pasta)
void othersDown()
{
    const int s = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    struct if_nameindex *all = ::if_nameindex();
    for (struct if_nameindex *i = all; s >= 0 && i && i->if_name; ++i) {
        const std::string name = i->if_name;
        if (name == "lo" || name == "once0") continue;
        ifreq r{};
        std::strncpy(r.ifr_name, i->if_name, IFNAMSIZ - 1);
        if (::ioctl(s, SIOCGIFFLAGS, &r) != 0) continue;
        r.ifr_flags = short(r.ifr_flags & ~IFF_UP);
        ::ioctl(s, SIOCSIFFLAGS, &r);
    }
    if (all) ::if_freenameindex(all);
    if (s >= 0) ::close(s);
}

void deadEnd(bool up)
{
    const int s4 = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0), s6 = ::socket(AF_INET6, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (s4 < 0) return;
    ifreq r{};
    std::strncpy(r.ifr_name, "once0", IFNAMSIZ - 1);
    // 192.0.2.0/24 and 2001:db8::/32 are nobody's (kept for examples)
    auto set = [&r](const char *ip) {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        ::inet_pton(AF_INET, ip, &a.sin_addr);
        std::memcpy(&r.ifr_addr, &a, sizeof a);
    };
    if (up) {
        set("192.0.2.2");
        ::ioctl(s4, SIOCSIFADDR, &r);
        set("255.255.255.255");
        ::ioctl(s4, SIOCSIFNETMASK, &r);
    }
    if (::ioctl(s4, SIOCGIFFLAGS, &r) == 0) {
        r.ifr_flags = short(up ? r.ifr_flags | IFF_UP | IFF_RUNNING : r.ifr_flags & ~IFF_UP);
        ::ioctl(s4, SIOCSIFFLAGS, &r);
    }
    if (up) {
        char name[] = "once0";
        rtentry route{};
        sockaddr_in any{};
        any.sin_family = AF_INET;
        std::memcpy(&route.rt_dst, &any, sizeof any);
        std::memcpy(&route.rt_genmask, &any, sizeof any);
        route.rt_flags = RTF_UP;
        route.rt_metric = 5001;   // (one more than it is) after any other
        route.rt_dev = name;
        ::ioctl(s4, SIOCADDRT, &route);
        if (s6 >= 0 && ::ioctl(s4, SIOCGIFINDEX, &r) == 0) {
            struct { in6_addr address; uint32_t prefix; int index; } a6{};
            ::inet_pton(AF_INET6, "2001:db8::2", &a6.address);
            a6.prefix = 128;
            a6.index = r.ifr_ifindex;
            ::ioctl(s6, SIOCSIFADDR, &a6);
            in6_rtmsg r6{};
            r6.rtmsg_metric = 5000;
            r6.rtmsg_flags = RTF_UP;
            r6.rtmsg_ifindex = r.ifr_ifindex;
            ::ioctl(s6, SIOCADDRT, &r6);
        }
    }
    ::close(s4);
    if (s6 >= 0) ::close(s6);
}

uint32_t sum(const uint8_t *p, size_t n, uint32_t s = 0)
{
    for (size_t i = 0; i + 1 < n; i += 2) s += uint32_t(p[i] << 8 | p[i + 1]);
    if (n & 1) s += uint32_t(p[n - 1] << 8);
    return s;
}
void put(uint8_t *at, uint32_t s)
{
    while (s >> 16) s = (s & 0xffff) + (s >> 16);
    s = ~s & 0xffff;
    at[0] = uint8_t(s >> 8), at[1] = uint8_t(s);
}

// One packet of the locker's: where it wanted to go, and the answer that it can't
void turnBack(int fd, const uint8_t *p, size_t n)
{
    const bool six = n > 0 && p[0] >> 4 == 6;
    const size_t head = six ? 40 : n > 0 ? size_t(p[0] & 15) * 4 : 0;
    if ((!six && (n == 0 || p[0] >> 4 != 4)) || head < 20 || n < head + 8) return;
    const uint8_t kind = six ? p[6] : p[9], *to = six ? p + 24 : p + 16;
    const uint8_t *in = p + head;
    if (!six && ((p[6] & 0x1f) || p[7])) return;                                       // a later piece of one
    if (six ? to[0] == 0xff || (to[0] == 0xfe && (to[1] & 0xc0) == 0x80) : to[0] >= 224 || (to[0] == 169 && to[1] == 254)) return;   // to everyone near, or nobody
    const bool starts = kind == IPPROTO_TCP ? n >= head + 20 && (in[13] & 0x12) == 0x02 : kind == IPPROTO_UDP || in[0] == (six ? 128 : 8);
    if (!starts) return;

    // A site's name when it asked some other name server for it, else the address; each noted once a minute
    std::string where;
    if (kind == IPPROTO_UDP && in[2] == 0 && in[3] == 53) where = nameOf(in + 8, n - head - 8);
    if (where.empty()) {
        char text[INET6_ADDRSTRLEN] = "";
        ::inet_ntop(six ? AF_INET6 : AF_INET, to, text, sizeof text);
        where = text;
    }
    static std::map<std::string, time_t> seen;
    const time_t now = ::time(nullptr);
    for (auto i = seen.begin(); i != seen.end();) i = now - i->second >= 60 ? seen.erase(i) : std::next(i);
    if (!where.empty() && seen.size() < 200 && seen.emplace(where, now).second) note(where, false);

    uint8_t out[1280] = {};
    if (six) {
        const size_t kept = std::min<size_t>(n, sizeof out - 48);
        out[0] = 0x60, out[6] = IPPROTO_ICMPV6, out[7] = 64;
        out[4] = uint8_t((kept + 8) >> 8), out[5] = uint8_t(kept + 8);
        std::memcpy(out + 8, to, 16), std::memcpy(out + 24, p + 8, 16);
        out[40] = 1;   // there's no way there
        std::memcpy(out + 48, p, kept);
        put(out + 42, sum(out + 40, kept + 8, sum(out + 8, 32, uint32_t(kept + 8) + IPPROTO_ICMPV6)));
        (void)!::write(fd, out, kept + 48);
    } else {
        const size_t kept = head + 8, all = 28 + kept;
        out[0] = 0x45, out[2] = uint8_t(all >> 8), out[3] = uint8_t(all), out[8] = 64, out[9] = IPPROTO_ICMP;
        std::memcpy(out + 12, to, 4), std::memcpy(out + 16, p + 12, 4);
        put(out + 10, sum(out, 20));
        out[20] = 3, out[21] = 13;   // it isn't allowed there
        std::memcpy(out + 28, p, kept);
        put(out + 22, sum(out + 20, kept + 8));
        (void)!::write(fd, out, all);
    }
}

int main(int argc, char *argv[])
{
    if (argc != 2 || std::string(argv[1]).find_first_not_of("0123456789") != std::string::npos) {
        std::fprintf(stderr, "usage: zirah-once-net PID   (started by zirah-once)\n");
        return 2;
    }
    ::prctl(PR_SET_PDEATHSIG, SIGTERM);
    ::signal(SIGPIPE, SIG_IGN);
    const std::string pid = argv[1];
    // The person owns the locker's user namespace, so this holds every right in it
    join(pid, "user", CLONE_NEWUSER);
    join(pid, "net", CLONE_NEWNET);
    loopbackUp();
    const int tun = makeDeadEnd();
    if (tun >= 0) deadEnd(true);

    const sockaddr_in here = address(kHere);
    const int udp = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    const int tcp = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    const int one = 1;
    if (tcp >= 0) ::setsockopt(tcp, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (udp < 0 || tcp < 0 || ::bind(udp, reinterpret_cast<const sockaddr *>(&here), sizeof here) != 0
        || ::bind(tcp, reinterpret_cast<const sockaddr *>(&here), sizeof here) != 0 || ::listen(tcp, 16) != 0)
        fail("can't answer name lookups");
    std::printf("ready\n");
    std::fflush(stdout);

    std::vector<Under> under;
    std::string line;
    uint8_t buf[4096];
    for (;;) {
        std::vector<pollfd> w{{STDIN_FILENO, POLLIN, 0}, {udp, POLLIN, 0}, {tcp, POLLIN, 0}, {tun, POLLIN, 0}};
        for (const Under &u : under) w.push_back({u.fd, POLLIN, 0});
        if (::poll(w.data(), w.size(), under.empty() ? -1 : 1000) < 0 && errno != EINTR) fail("can't wait");
        const time_t now = ::time(nullptr);

        if (w[0].revents) {
            const ssize_t n = ::read(STDIN_FILENO, buf, sizeof buf);
            if (n <= 0) return 0;   // the keeper has gone
            for (ssize_t i = 0; i < n; ++i) {
                if (buf[i] != '\n') { if (line.size() < 16) line += char(buf[i]); continue; }
                if (line == "on" || line == "off") {
                    g_on = line == "on";
                    if (!g_on) othersDown();
                    if (tun >= 0) deadEnd(!g_on);
                }
                line.clear();
            }
        }
        for (size_t i = 4; i < w.size(); ++i) {
            if (!w[i].revents) continue;
            auto u = std::find_if(under.begin(), under.end(), [&](const Under &x) { return x.fd == w[i].fd; });
            if (u == under.end()) continue;
            const ssize_t n = ::recv(u->fd, buf, sizeof buf, 0);
            if (n >= 12) {
                buf[0] = uint8_t(u->id >> 8), buf[1] = uint8_t(u->id & 0xff);
                ::sendto(udp, buf, size_t(n), MSG_NOSIGNAL, reinterpret_cast<const sockaddr *>(&u->who), sizeof u->who);
            }
            ::close(u->fd);
            under.erase(u);
        }
        under.erase(std::remove_if(under.begin(), under.end(), [now](const Under &u) {
                        if (now - u.since < 6) return false;
                        ::close(u.fd);
                        return true;
                    }), under.end());
        for (int k = 0; k < 64 && (w[1].revents & POLLIN); ++k) {
            sockaddr_in who{};
            socklen_t size = sizeof who;
            const ssize_t n = ::recvfrom(udp, buf, sizeof buf, 0, reinterpret_cast<sockaddr *>(&who), &size);
            if (n < 0) break;
            if (n < 17 || (buf[2] & 0x80)) continue;
            const std::string name = nameOf(buf, size_t(n));
            const bool on = g_on;
            if (!name.empty()) note(name, on);
            if (!on || name.empty() || under.size() >= 200) {
                const std::vector<uint8_t> a = notFound(buf, size_t(n));
                ::sendto(udp, a.data(), a.size(), MSG_NOSIGNAL, reinterpret_cast<const sockaddr *>(&who), size);
                continue;
            }
            const int fd = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
            const sockaddr_in up = address(kUpstream);
            if (fd < 0 || ::connect(fd, reinterpret_cast<const sockaddr *>(&up), sizeof up) != 0 || ::send(fd, buf, size_t(n), MSG_NOSIGNAL) != n) {
                if (fd >= 0) ::close(fd);
                const std::vector<uint8_t> a = notFound(buf, size_t(n));
                ::sendto(udp, a.data(), a.size(), MSG_NOSIGNAL, reinterpret_cast<const sockaddr *>(&who), size);
                continue;
            }
            under.push_back({fd, who, uint16_t(buf[0] << 8 | buf[1]), now});
        }
        for (int k = 0; k < 256 && (w[3].revents & POLLIN); ++k) {
            const ssize_t n = ::read(tun, buf, sizeof buf);
            if (n <= 0) break;
            if (!g_on) turnBack(tun, buf, size_t(n));
        }
        if (w[2].revents & POLLIN) {
            const int c = ::accept4(tcp, nullptr, nullptr, SOCK_CLOEXEC);
            if (c >= 0) {
                if (++g_connections > 32) { --g_connections; ::close(c); }
                else std::thread(overTcp, c).detach();
            }
        }
    }
}
