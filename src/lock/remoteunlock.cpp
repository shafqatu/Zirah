#include "remoteunlock.h"
#include "lockscreen.h"
#include "../capture/trust.hpp"

#include <QPointer>
#include <QSocketNotifier>
#include <QTimer>

#include <cerrno>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace
{
constexpr int kMostPacket = 4096;   // "unlock " and a password
constexpr int kAskMs = 3000;        // the password comes right after connecting
constexpr int kGoMs = 5000;         // the shell's go, once PAM said yes

void wipe(QByteArray &b)
{
    b.fill('\0');
    b.clear();
}
}   // namespace

RemoteUnlock::RemoteUnlock(LockScreen *lock, QObject *parent) : QObject(parent), m_lock(lock)
{
    m_wait = new QTimer(this);
    m_wait->setSingleShot(true);
    connect(m_wait, &QTimer::timeout, this, [this] {
        // No go in time: nothing given back (remoteGo); no password in time: nothing tried
        if (m_stage == Stage::Answered) m_lock->remoteGo(false, {}, {});
        if (m_stage != Stage::Trying && m_stage != Stage::Going) hangUp();
    });
}

RemoteUnlock::~RemoteUnlock()
{
    hangUp();
    if (m_fd >= 0) {
        ::close(m_fd);
        ::unlink(m_path.constData());
    }
}

bool RemoteUnlock::listen()
{
    const QByteArray runtime = qgetenv("XDG_RUNTIME_DIR");
    if (runtime.isEmpty()) return false;
    m_path = runtime + "/zirah-lock-remote.sock";
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (size_t(m_path.size()) >= sizeof addr.sun_path) return false;
    std::memcpy(addr.sun_path, m_path.constData(), size_t(m_path.size()));
    // Listened on while the group is held, so the shell knows it's this lock
    // screen's (peer_held_group); never without it (a build tree)
    if (!zirah_trust::hold_group(zirah_trust::protected_program::lock, true)) {
        qInfo("zirah-lock: not the protected lock screen: no door for Zirah Remote's covered screen");
        return false;
    }
    // This lock holds zirah-lock.lock (main.cpp): the name is its own; one an
    // earlier lock left behind goes
    ::unlink(m_path.constData());
    const int fd = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    const mode_t old = ::umask(0077);
    const bool ok = fd >= 0 && ::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) == 0 && ::listen(fd, 2) == 0;
    const int err = errno;
    ::umask(old);
    if (!zirah_trust::hold_group(zirah_trust::protected_program::lock, false)) {
        qWarning("zirah-lock: couldn't give the group back after listening");
        ::_exit(1);
    }
    if (!ok) {
        qWarning("zirah-lock: no door for Zirah Remote's covered screen: %s", std::strerror(err));
        if (fd >= 0) ::close(fd);
        return false;
    }
    m_fd = fd;
    m_notifier = new QSocketNotifier(qintptr(fd), QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &RemoteUnlock::accept);
    return true;
}

void RemoteUnlock::accept()
{
    for (;;) {
        const int cfd = ::accept4(m_fd, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
        if (cfd < 0) return;
        if (!zirah_trust::peer_held_group(cfd, zirah_trust::protected_program::shell)) {
            qWarning("zirah-lock: a program that isn't the protected shell knocked at the covered screen's door");
            ::close(cfd);
            continue;
        }
        if (m_peer >= 0) {   // (one try at a time)
            (void)!::send(cfd, "busy", 4, MSG_NOSIGNAL | MSG_DONTWAIT);
            ::close(cfd);
            continue;
        }
        m_peer = cfd;
        m_stage = Stage::Asked;
        m_peerNotifier = new QSocketNotifier(qintptr(cfd), QSocketNotifier::Read, this);
        connect(m_peerNotifier, &QSocketNotifier::activated, this, &RemoteUnlock::readable);
        m_wait->start(kAskMs);
    }
}

bool RemoteUnlock::open() const
{
    if (m_peer < 0) return false;
    pollfd p{m_peer, POLLIN, 0};
    if (::poll(&p, 1, 0) < 0) return false;
    if (p.revents & (POLLHUP | POLLERR | POLLNVAL)) return false;
    char c;
    // (something more, or the end of it: neither is a shell still waiting)
    return !(p.revents & POLLIN) || ::recv(m_peer, &c, 1, MSG_PEEK | MSG_DONTWAIT) < 0;
}

void RemoteUnlock::hangUp()
{
    m_wait->stop();
    if (m_peerNotifier) {
        m_peerNotifier->setEnabled(false);
        m_peerNotifier->deleteLater();
        m_peerNotifier = nullptr;
    }
    if (m_peer >= 0) ::close(m_peer);
    m_peer = -1;
    m_stage = Stage::Asked;
}

void RemoteUnlock::readable()
{
    if (m_peer < 0) return;
    QByteArray packet(kMostPacket, '\0');
    const ssize_t got = ::recv(m_peer, packet.data(), size_t(packet.size()), MSG_DONTWAIT);
    if (got < 0 && (errno == EAGAIN || errno == EINTR)) {
        wipe(packet);
        return;
    }
    if (got <= 0) {
        // The shell went (or gave up): nothing given back
        wipe(packet);
        if (m_stage == Stage::Answered) m_lock->remoteGo(false, {}, {});
        if (m_stage == Stage::Trying || m_stage == Stage::Going) {
            // (PAM's answer, or the giving back, finds it closed: open() says so)
            m_peerNotifier->setEnabled(false);
            return;
        }
        hangUp();
        return;
    }
    packet.truncate(int(got));
    static const QByteArray kUnlock("unlock ");
    if (m_stage == Stage::Asked) {
        m_wait->stop();
        if (!packet.startsWith(kUnlock) || got >= kMostPacket) {
            wipe(packet);
            (void)!::send(m_peer, "no", 2, MSG_NOSIGNAL | MSG_DONTWAIT);
            hangUp();
            return;
        }
        QByteArray password = packet.mid(kUnlock.size());
        wipe(packet);
        qInfo("zirah-lock: trying the password of someone signing in from a paired computer (Zirah Remote; its screen is covered)");
        m_stage = Stage::Trying;
        const bool trying = m_lock->tryForRemote(password, [this, me = QPointer<RemoteUnlock>(this)](bool ok) {
            if (!me || m_stage != Stage::Trying) return;
            if (!ok || !open()) {
                if (ok) m_lock->remoteGo(false, {}, {});   // (the shell went meanwhile)
                (void)!::send(m_peer, "no", 2, MSG_NOSIGNAL | MSG_DONTWAIT);
                hangUp();
                return;
            }
            m_stage = Stage::Answered;
            (void)!::send(m_peer, "ok", 2, MSG_NOSIGNAL | MSG_DONTWAIT);
            m_wait->start(kGoMs);
        });
        wipe(password);
        if (!trying) {
            (void)!::send(m_peer, "busy", 4, MSG_NOSIGNAL | MSG_DONTWAIT);
            hangUp();
        }
        return;
    }
    if (m_stage == Stage::Answered && packet == "go") {
        m_wait->stop();
        m_stage = Stage::Going;
        // Given back only if the shell is still there when it's done (the
        // keyring may take a while): if it went, it may have uncovered
        m_lock->remoteGo(
            true, [this, me = QPointer<RemoteUnlock>(this)] { return me && open(); },
            [this, me = QPointer<RemoteUnlock>(this)](bool given) {
                if (!me || m_peer < 0) return;
                (void)!::send(m_peer, given ? "given" : "no", given ? 5 : 2, MSG_NOSIGNAL | MSG_DONTWAIT);
                hangUp();
            });
        return;
    }
    // Anything else: not this
    wipe(packet);
    if (m_stage == Stage::Answered) m_lock->remoteGo(false, {}, {});
    if (m_stage != Stage::Trying && m_stage != Stage::Going) hangUp();
}
