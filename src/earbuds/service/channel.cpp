#include "channel.h"

#include <QPointer>
#include <QSocketNotifier>
#include <QTimer>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

// The kernel's Bluetooth addresses (bluetooth/bluetooth.h and l2cap.h, which
// would need BlueZ's development files for these few lines)
namespace
{
constexpr int kFamily = 31;            // AF_BLUETOOTH
constexpr int kL2cap = 0;              // BTPROTO_L2CAP
constexpr int kSolBluetooth = 274;     // SOL_BLUETOOTH
constexpr int kSecurity = 4;           // BT_SECURITY
struct BtSecurity { uint8_t level, keySize; };
constexpr uint8_t kMedium = 2;         // BT_SECURITY_MEDIUM: encrypted
struct __attribute__((packed)) L2capAddress {
    sa_family_t family;
    uint16_t psm;                      // little-endian, as Zirah's computers are
    uint8_t address[6];
    uint16_t cid;
    uint8_t type;
};

QString reason(int e) { return QString::fromLocal8Bit(std::strerror(e)); }
bool nonBlocking(int fd) { return ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL, 0) | O_NONBLOCK) == 0 && ::fcntl(fd, F_SETFD, FD_CLOEXEC) == 0; }
}

namespace earbuds
{
#ifdef ZIRAH_EARBUDS_TESTING
int (*Channel::testLine)(const QString &) = nullptr;
#endif

Channel::Channel(QObject *parent) : QObject(parent) {}
Channel::~Channel() { close(); }

void Channel::openApple(const QString &address, int psm)
{
    close();
#ifdef ZIRAH_EARBUDS_TESTING
    if (testLine) {
        const int fd = testLine(address);
        if (fd < 0) fail(QStringLiteral("no answer"));
        else take(fd);
        return;
    }
#endif
    L2capAddress a{};
    a.family = kFamily;
    a.psm = uint16_t(psm);
    const QStringList parts = address.split(QLatin1Char(':'));
    if (parts.size() != 6) { fail(QStringLiteral("not an address")); return; }
    for (int i = 0; i < 6; ++i) a.address[5 - i] = uint8_t(parts.at(i).toUInt(nullptr, 16));
    m_fd = ::socket(kFamily, SOCK_SEQPACKET, kL2cap);
    if (m_fd < 0) { fail(reason(errno)); return; }
    const BtSecurity security{kMedium, 0};
    ::setsockopt(m_fd, kSolBluetooth, kSecurity, &security, sizeof security);
    if (!nonBlocking(m_fd)) { fail(reason(errno)); return; }
    if (::connect(m_fd, reinterpret_cast<sockaddr *>(&a), sizeof a) == 0) {
        watch();
        QTimer::singleShot(0, this, &Channel::opened);
        return;
    }
    if (errno != EINPROGRESS && errno != EAGAIN) { fail(reason(errno)); return; }
    m_connecting = true;
    m_out = new QSocketNotifier(m_fd, QSocketNotifier::Write, this);
    connect(m_out, &QSocketNotifier::activated, this, &Channel::writable);
    // The kernel gives up by itself, but late
    QTimer::singleShot(12000, m_out, [this] { if (m_connecting) fail(QStringLiteral("no answer")); });
}

void Channel::take(int fd)
{
    close();
    m_fd = fd;
    if (!nonBlocking(fd)) { fail(reason(errno)); return; }
    watch();
    QTimer::singleShot(0, this, &Channel::opened);
}

void Channel::watch()
{
    m_in = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
    connect(m_in, &QSocketNotifier::activated, this, &Channel::readable);
}

void Channel::readable()
{
    // A few at a time, so a chatty pair can't hold everything else up
    const QPointer<Channel> alive(this);
    for (int i = 0; i < 16; ++i) {
        uint8_t buffer[4096];
        const ssize_t n = ::recv(m_fd, buffer, sizeof buffer, 0);
        if (n > 0) {
            emit received(std::vector<uint8_t>(buffer, buffer + n));
            if (!alive || m_fd < 0) return;
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return;
        fail(n == 0 ? QStringLiteral("hung up") : reason(errno));
        return;
    }
}

void Channel::writable()
{
    if (m_connecting) {
        int e = 0;
        socklen_t len = sizeof e;
        ::getsockopt(m_fd, SOL_SOCKET, SO_ERROR, &e, &len);
        if (e != 0) { fail(reason(e)); return; }
        m_connecting = false;
        m_out->setEnabled(false);
        m_out->deleteLater();
        m_out = nullptr;
        watch();
        emit opened();
        return;
    }
    while (!m_waiting.isEmpty()) {
        const std::vector<uint8_t> b = m_waiting.first();
        const ssize_t n = ::send(m_fd, b.data(), b.size(), MSG_NOSIGNAL);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return;
        if (n < 0) { fail(reason(errno)); return; }
        if (size_t(n) < b.size()) { m_waiting.first() = std::vector<uint8_t>(b.begin() + n, b.end()); return; }   // (a serial channel may take part of it)
        m_waiting.removeFirst();
    }
    if (m_out) { m_out->setEnabled(false); m_out->deleteLater(); m_out = nullptr; }
}

void Channel::send(const std::vector<uint8_t> &bytes)
{
    if (!isOpen() || bytes.empty()) return;
    if (m_waiting.size() > 200) { fail(QStringLiteral("it takes nothing any more")); return; }
    m_waiting.append(bytes);
    if (!m_out) {
        m_out = new QSocketNotifier(m_fd, QSocketNotifier::Write, this);
        connect(m_out, &QSocketNotifier::activated, this, &Channel::writable);
    }
}

void Channel::close()
{
    for (QSocketNotifier **n : {&m_in, &m_out}) if (*n) { (*n)->setEnabled(false); (*n)->deleteLater(); *n = nullptr; }
    if (m_fd >= 0) ::close(m_fd);
    m_fd = -1;
    m_connecting = false;
    m_waiting.clear();
}

void Channel::fail(const QString &why)
{
    close();
    QTimer::singleShot(0, this, [this, why] { emit closed(why); });
}
}
