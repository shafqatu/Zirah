#include "framelink.h"

#include <QJsonDocument>
#include <QSocketNotifier>

#include <cerrno>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace zirah::widgetnet
{
namespace
{
constexpr qsizetype kMaxHead = 64 * 1024;
constexpr qsizetype kMaxQueued = 32 * 1024 * 1024;   // the far end stopped reading

void putBe32(QByteArray &out, quint32 v)
{
    out.append(char(v >> 24)).append(char(v >> 16)).append(char(v >> 8)).append(char(v));
}
quint32 be32(const QByteArray &b, qsizetype at)
{
    const auto *p = reinterpret_cast<const uchar *>(b.constData() + at);
    return (quint32(p[0]) << 24) | (quint32(p[1]) << 16) | (quint32(p[2]) << 8) | quint32(p[3]);
}
}

QByteArray FrameReader::frame(const QJsonObject &head, const QByteArray &body)
{
    QJsonObject h = head;
    h.insert(QStringLiteral("size"), double(body.size()));
    const QByteArray json = QJsonDocument(h).toJson(QJsonDocument::Compact);
    QByteArray out;
    out.reserve(json.size() + body.size() + 8);
    putBe32(out, quint32(json.size()));
    out += json;
    if (!body.isEmpty()) {
        putBe32(out, quint32(body.size()));
        out += body;
    }
    return out;
}

bool FrameReader::append(const QByteArray &more)
{
    m_buffer += more;
    return parse();
}

bool FrameReader::parse()
{
    for (;;) {
        if (m_buffer.size() < 4) return true;
        const quint32 len = be32(m_buffer, 0);
        if (!m_haveHead) {
            if (len == 0 || qsizetype(len) > kMaxHead) return false;
            if (m_buffer.size() < 4 + qsizetype(len)) return true;
            QJsonParseError e{};
            const QJsonDocument d = QJsonDocument::fromJson(m_buffer.mid(4, len), &e);
            m_buffer.remove(0, 4 + qsizetype(len));
            if (e.error != QJsonParseError::NoError || !d.isObject()) return false;
            const QJsonObject head = d.object();
            const double size = head.value(QLatin1StringView("size")).toDouble(0);
            if (size < 0 || size > double(m_maxBody) || size != double(qint64(size))) return false;
            if (size == 0) {
                m_done.append({head, QByteArray()});
                continue;
            }
            m_head = head;
            m_haveHead = true;
            continue;
        }
        // The body: as long as its head said
        if (double(len) != m_head.value(QLatin1StringView("size")).toDouble()) return false;
        if (m_buffer.size() < 4 + qsizetype(len)) return true;
        m_done.append({m_head, m_buffer.mid(4, len)});
        m_buffer.remove(0, 4 + qsizetype(len));
        m_head = {};
        m_haveHead = false;
    }
}

bool FrameReader::next(QJsonObject *head, QByteArray *body)
{
    if (m_done.isEmpty()) return false;
    auto m = m_done.takeFirst();
    *head = m.first;
    *body = m.second;
    return true;
}

Link::Link(int fd, qsizetype maxBody, QObject *parent) : QObject(parent), m_fd(fd), m_reader(maxBody)
{
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    m_read = new QSocketNotifier(fd, QSocketNotifier::Read, this);
    connect(m_read, &QSocketNotifier::activated, this, &Link::readSome);
    m_write = new QSocketNotifier(fd, QSocketNotifier::Write, this);
    m_write->setEnabled(false);
    connect(m_write, &QSocketNotifier::activated, this, &Link::writeSome);
}

Link::~Link()
{
    if (m_fd >= 0) ::close(m_fd);
}

void Link::close()
{
    if (m_fd < 0) return;
    m_read->setEnabled(false);
    m_write->setEnabled(false);
    ::close(m_fd);
    m_fd = -1;
    m_out.clear();
    emit closed();
}

void Link::send(const QJsonObject &head, const QByteArray &body)
{
    if (m_fd < 0) return;
    m_out += FrameReader::frame(head, body);
    if (m_out.size() > kMaxQueued) return close();
    writeSome();
}

void Link::writeSome()
{
    while (m_fd >= 0 && !m_out.isEmpty()) {
        const ssize_t n = ::send(m_fd, m_out.constData(), size_t(m_out.size()), MSG_NOSIGNAL | MSG_DONTWAIT);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        if (n <= 0) return close();
        m_out.remove(0, n);
    }
    if (m_fd >= 0) m_write->setEnabled(!m_out.isEmpty());
}

void Link::readSome()
{
    for (;;) {
        char buf[65536];
        // (read(), not recvmsg(): descriptors the far end might pass along are dropped by the kernel)
        const ssize_t n = ::read(m_fd, buf, sizeof buf);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        if (n <= 0) return close();
        if (!m_reader.append(QByteArray(buf, n))) return close();
        if (n < qsizetype(sizeof buf)) break;
    }
    QJsonObject head;
    QByteArray body;
    while (m_fd >= 0 && m_reader.next(&head, &body)) emit message(head, body);
}
}
