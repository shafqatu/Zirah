#pragma once
// What the network fuzz programs share (src/fuzz/nearby, cast, phone): a
// network of their own, the event loop turned by hand, an input written in
// pieces the way a network delivers it, and a folder for their files.
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QString>
#include <QTimer>

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <net/if.h>
#include <sched.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace fuzznet
{
inline bool writeProc(const char *path, const char *text)
{
    const int fd = ::open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return false;
    const bool ok = ::write(fd, text, std::strlen(text)) == ssize_t(std::strlen(text));
    ::close(fd);
    return ok;
}

// A user and network namespace of our own with only "lo" up: what the code
// under test listens on (some of it on every address) can't be reached from
// the VM's network, no port is shared with another program, and a
// connection it makes to an address it was sent stays inside. Must run
// before any thread starts (LLVMFuzzerInitialize, before Qt).
inline bool isolate()
{
    const uid_t uid = ::getuid();
    const gid_t gid = ::getgid();
    if (::unshare(CLONE_NEWUSER | CLONE_NEWNET) != 0) {
        std::perror("fuzz: unshare (running on the VM's own network)");
        return false;
    }
    char map[64];
    writeProc("/proc/self/setgroups", "deny");
    std::snprintf(map, sizeof map, "%u %u 1\n", unsigned(uid), unsigned(uid));
    writeProc("/proc/self/uid_map", map);
    std::snprintf(map, sizeof map, "%u %u 1\n", unsigned(gid), unsigned(gid));
    writeProc("/proc/self/gid_map", map);
    const int s = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    ifreq ifr{};
    std::strncpy(ifr.ifr_name, "lo", IFNAMSIZ - 1);
    bool up = s >= 0 && ::ioctl(s, SIOCGIFFLAGS, &ifr) == 0;
    ifr.ifr_flags |= IFF_UP | IFF_RUNNING;
    up = up && ::ioctl(s, SIOCSIFFLAGS, &ifr) == 0;
    if (s >= 0) ::close(s);
    if (!up) std::perror("fuzz: lo up");
    return up;
}

// One QCoreApplication for the whole run
inline QCoreApplication *app()
{
    static int argc = 1;
    static char name[] = "fuzz";
    static char *argv[] = {name, nullptr};
    static QCoreApplication *a = new QCoreApplication(argc, argv);
    ::signal(SIGPIPE, SIG_IGN);
    return a;
}

// Everything due now: sockets that can be read, zero timers, objects given to deleteLater()
inline void settle(int rounds = 3)
{
    for (int i = 0; i < rounds; ++i) {
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
}

// Turns the event loop until done() or ms have passed
template <typename F>
bool pumpUntil(F &&done, int ms)
{
    // Most of what's waited for is already due (all of it is on this machine)
    for (int i = 0; i < 64; ++i) {
        if (done()) return true;
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
    QElapsedTimer t;
    t.start();
    QTimer tick;   // wakes the wait below at least every millisecond
    tick.setInterval(1);
    tick.start();
    while (!done()) {
        if (t.elapsed() >= ms) return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
    return true;
}

// With ZIRAH_FUZZ_SHOW set (running one input by hand): what came back, to
// see that an input reaches what it's meant to
inline void show(const char *what, const QByteArray &bytes)
{
    static const bool on = qEnvironmentVariableIsSet("ZIRAH_FUZZ_SHOW");
    if (on) std::fprintf(stderr, "==fuzz== %s (%lld bytes): %s\n", what, (long long)bytes.size(), bytes.left(2000).toPercentEncoding(" {}[]\":,/=?&;-_.+*'()<>|#@!$^~`\\").constData());
}

// Lengths to cut an input into, as TCP delivers it, from one seed byte:
// 0 all at once; odd seeds small pieces (1–32 bytes), even ones bigger (up to 2 KB)
class Pieces
{
public:
    explicit Pieces(uint8_t seed) : m_seed(seed), m_state(0x9e3779b9u ^ (uint32_t(seed) * 0x85ebca6bu)) {}
    size_t next(size_t left)
    {
        if (m_seed == 0 || left == 0) return left;
        m_state ^= m_state << 13;
        m_state ^= m_state >> 17;
        m_state ^= m_state << 5;
        const size_t max = (m_seed & 1) ? 1 + (m_seed >> 1) % 32 : size_t(64) << ((m_seed >> 1) % 6);
        const size_t n = 1 + m_state % max;
        return n < left ? n : left;
    }

private:
    uint8_t m_seed;
    uint32_t m_state;
};

// A folder for this run's files under the temporary folder, emptied and
// removed at exit; ones left by runs that stopped (a fault) are removed first
inline QString tempDir(const char *name)
{
    const QString prefix = QStringLiteral("zirah-fuzz-%1-").arg(QLatin1String(name));
    QDir tmp(QDir::tempPath());
    for (const QString &d : tmp.entryList({prefix + u'*'}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        const pid_t pid = pid_t(d.mid(prefix.size()).toInt());
        if (pid > 0 && pid != ::getpid() && ::kill(pid, 0) != 0 && errno == ESRCH) QDir(tmp.filePath(d)).removeRecursively();
    }
    static QString dir;
    dir = tmp.filePath(prefix + QString::number(::getpid()));
    QDir(dir).removeRecursively();
    QDir().mkpath(dir);
    std::atexit([] { QDir(dir).removeRecursively(); });
    return dir;
}
}
