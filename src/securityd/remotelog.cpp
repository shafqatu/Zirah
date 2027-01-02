// SPDX-License-Identifier: GPL-3.0-or-later
#include "remotelog.h"

#include "remoterules.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkInterface>
#include <QSysInfo>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>

namespace {
qint64 now() { return QDateTime::currentSecsSinceEpoch(); }
// Lines given to the sender and not yet sent, at most (each under 2 KB: well
// inside the socket's buffer, so a send never waits)
constexpr int kWindow = 32;
// RFC 5425: every receiver takes 2048 octets; the line is kept to that
constexpr int kMostLine = 2048;
}   // namespace

RemoteLog::RemoteLog(QObject *parent) : QObject(parent) {}

RemoteLog::~RemoteLog()
{
    if (m_fd >= 0) ::close(m_fd);
}

QString RemoteLog::hostName()
{
    QString out;
    for (const QChar c : QSysInfo::machineHostName())
        if (c.unicode() >= 33 && c.unicode() <= 126) out += c;
    return out.left(255);
}

QByteArray RemoteLog::line(int pri, const QDateTime &when, const QString &hostName, const QString &kind, const QString &text, const QString &from)
{
    QString software;
    for (const QChar c : from)
        if ((c >= u'a' && c <= u'z') || c == u'-') software += c;
    const QByteArray sd = software.isEmpty() ? QByteArray("-") : "[origin software=\"" + software.left(48).toLatin1() + "\"]";
    QString id;
    for (const QChar c : kind)
        if ((c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'-') id += c;
    id = id.left(32);
    QString host;
    for (const QChar c : hostName)
        if (c.unicode() >= 33 && c.unicode() <= 126) host += c;
    QByteArray head = '<' + QByteArray::number(std::clamp(pri, 0, 191)) + ">1 "
                    + when.toUTC().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzzZ")).toLatin1() + ' '
                    + (host.isEmpty() ? QByteArray("-") : host.left(255).toLatin1()) + " zirah-remote - "
                    + (id.isEmpty() ? QByteArray("-") : id.toLatin1()) + ' ' + sd + " \xEF\xBB\xBF";
    // (on one line, no control characters, cut on a whole letter)
    QString words = text;
    for (QChar &c : words)
        if (c.category() == QChar::Other_Control || c.category() == QChar::Other_Format || c == QChar::LineSeparator || c == QChar::ParagraphSeparator) c = u' ';
    QByteArray msg = words.simplified().toUtf8();
    const qsizetype room = kMostLine - head.size();
    if (msg.size() > room) {
        qsizetype cut = room;
        while (cut > 0 && (uchar(msg[cut]) & 0xc0) == 0x80) --cut;
        msg.truncate(cut);
    }
    return head + msg;
}

void RemoteLog::setTo(const QString &host, int port)
{
    if (host == m_host && port == m_port) return;
    closeFeed(QStringLiteral("moved"));
    m_host = host;
    m_port = port;
    m_ips.clear();
    m_found.clear();
    m_ask = 0;
    m_nextLook = 0;
    m_nextFeed = 0;
    m_feedTries = 0;
    // (lines waiting for the old server don't go to another)
    m_lines.clear();
    m_given = 0;
    m_dropped = 0;
    if (m_host.isEmpty()) {
        setState(QStringLiteral("off"));
    } else {
        // An address as typed needs no lookup
        const QHostAddress a = remoterules::plainAddress(remoterules::literal(m_host));
        if (!a.isNull()) {
            m_ips = {a};
            m_found = QStringLiteral("yes");
        }
        setState(m_ips.isEmpty() ? QStringLiteral("looking") : QStringLiteral("connecting"));
    }
    emit changed();
    emit addressesChanged();
    tick();
}

void RemoteLog::add(const QString &kind, const QString &text, int pri, const QString &from)
{
    if (m_host.isEmpty() || text.isEmpty()) return;
    if (m_lines.size() >= kMost) {
        // (the oldest goes; how many went is said once lines go again)
        m_lines.removeFirst();
        if (m_given > 0) --m_given;
        if (m_dropped++ == 0 && m_state != QLatin1String("off"))
            emit logged(QStringLiteral("remote"), QStringLiteral("Zirah Remote's log: %1 lines are waiting for %2; older ones are dropped until it can be reached").arg(kMost).arg(m_host));
        ++m_droppedAll;
    }
    m_lines.append(Line{m_next++, line(pri, QDateTime::currentDateTimeUtc(), hostName(), kind, text, from)});
    pump();
    if (m_state != QLatin1String("up")) emit changed();
}

QStringList RemoteLog::ips() const
{
    QStringList out;
    if (m_host.isEmpty()) return out;
    for (const QHostAddress &a : m_ips) out << a.toString();
    return out;
}

QJsonObject RemoteLog::status() const
{
    return QJsonObject{{"state", m_state}, {"why", m_why}, {"held", qint64(m_lines.size())}, {"dropped", m_droppedAll},
                       {"address", m_address}, {"addresses", QJsonArray::fromStringList(ips())}};
}

void RemoteLog::setState(const QString &state, const QString &why)
{
    if (state == m_state && why == m_why) return;
    const bool wasUp = m_state == QLatin1String("up");
    m_state = state;
    m_why = why;
    if (state == QLatin1String("up")) {
        if (m_toldDown) emit logged(QStringLiteral("remote"), QStringLiteral("Zirah Remote's log reaches %1 again").arg(m_host));
        m_toldDown = 0;
    } else if ((state == QLatin1String("down") || state == QLatin1String("none")) && (wasUp || now() - m_toldDown > 3600)) {
        m_toldDown = now();
        emit logged(QStringLiteral("remote"), state == QLatin1String("none") ? QStringLiteral("Zirah Remote's log: %1 has no address; its lines wait here").arg(m_host)
                                                                           : QStringLiteral("Zirah Remote's log can't reach %1 (%2); its lines wait here").arg(m_host, why));
    }
    emit changed();
}

void RemoteLog::tick()
{
    if (m_host.isEmpty()) return;
    const qint64 t = now();
    const bool literal = !remoterules::plainAddress(remoterules::literal(m_host)).isNull();
    if (!literal && (m_ask == 0 || t - m_askedAt > 30) && t >= m_nextLook) {
        m_ask = ++m_asks;
        m_askedAt = t;
        emit lookUp(m_ask, m_host);
    }
    if (m_fd < 0 && !m_ips.isEmpty() && t >= m_nextFeed) openFeed();
}

void RemoteLog::lookedUp(quint64 ask, const QList<QHostAddress> &found, const QString &error)
{
    if (ask != m_ask || m_host.isEmpty()) return;
    m_ask = 0;
    // Where another computer can be, none of this one's own, each once, four at most
    QList<QHostAddress> own;
    for (const QHostAddress &a : QNetworkInterface::allAddresses()) own << remoterules::plainAddress(a);
    QList<QHostAddress> ips;
    for (const QHostAddress &f : found) {
        const QHostAddress a = remoterules::plainAddress(f);
        if (a.isNull() || remoterules::odd(a) || own.contains(a) || ips.contains(a)) continue;
        // (those it had first, so a name server turning them round changes nothing)
        ips << a;
    }
    std::stable_sort(ips.begin(), ips.end(), [this](const QHostAddress &a, const QHostAddress &b) { return m_ips.contains(a) && !m_ips.contains(b); });
    ips = ips.mid(0, 4);
    m_nextLook = now() + (ips.isEmpty() ? kLookAgain : kLookEvery);
    if (ips.isEmpty()) {
        // (a failed lookup keeps what it had: the network may be gone a moment)
        if (!error.isEmpty() && error != QLatin1String("none") && !m_ips.isEmpty()) return;
        m_found = error.isEmpty() || error == QLatin1String("none") ? QStringLiteral("no") : QStringLiteral("failed");
        if (!m_ips.isEmpty()) {
            m_ips.clear();
            closeFeed(QStringLiteral("none"));
            emit addressesChanged();
        }
        setState(QStringLiteral("none"), m_found);
        return;
    }
    m_found = QStringLiteral("yes");
    if (ips == m_ips) return;
    m_ips = ips;
    // (to the new addresses: the firewall first, then the sender)
    emit addressesChanged();
    emit changed();
    if (m_fd >= 0) sendTo();
    else if (m_state == QLatin1String("looking") || m_state == QLatin1String("none")) setState(QStringLiteral("connecting"));
    tick();
}

void RemoteLog::openFeed()
{
    m_fd = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    sockaddr_un sa{};
    sa.sun_family = AF_UNIX;
    const QByteArray path = feedPath.toLocal8Bit();
    if (m_fd < 0 || size_t(path.size()) >= sizeof sa.sun_path) {
        closeFeed(QStringLiteral("sender"));
        return;
    }
    std::memcpy(sa.sun_path, path.constData(), size_t(path.size()));
    if (::connect(m_fd, reinterpret_cast<sockaddr *>(&sa), sizeof sa) != 0) {
        closeFeed(QStringLiteral("sender"));
        return;
    }
    m_read = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
    connect(m_read, &QSocketNotifier::activated, this, &RemoteLog::readFeed);
    setState(QStringLiteral("connecting"));
    sendTo();
}

void RemoteLog::sendTo()
{
    m_up = false;
    m_given = 0;
    if (!sendPacket("to", QJsonObject{{"host", m_host}, {"port", m_port}, {"addresses", QJsonArray::fromStringList(ips())}}))
        closeFeed(QStringLiteral("sender"));
}

void RemoteLog::closeFeed(const QString &why)
{
    if (m_read) {
        m_read->setEnabled(false);
        m_read->deleteLater();
        m_read = nullptr;
    }
    if (m_fd >= 0) ::close(m_fd);
    m_fd = -1;
    m_up = false;
    m_given = 0;
    m_address.clear();
    if (why == QLatin1String("moved") || m_host.isEmpty()) return;
    // Again in 10 s, then 20, 40… 5 minutes at most
    m_nextFeed = now() + std::min(300, 10 << std::min(m_feedTries, 5));
    ++m_feedTries;
    if (why != QLatin1String("none")) setState(QStringLiteral("down"), why);
}

bool RemoteLog::sendPacket(const char *kind, const QJsonObject &body)
{
    if (m_fd < 0) return false;
    const QByteArray p = QByteArray(kind) + ' ' + QJsonDocument(body).toJson(QJsonDocument::Compact);
    const ssize_t n = ::send(m_fd, p.constData(), size_t(p.size()), MSG_NOSIGNAL | MSG_DONTWAIT);
    return n == p.size();
}

void RemoteLog::readFeed()
{
    char buf[4096];
    // (at most so many each time it wakes this service: the notifier comes
    // again for the rest, so a sender that talks without end can't hold it)
    for (int packets = 0; packets < kMostPerWake; ++packets) {
        const ssize_t n = ::recv(m_fd, buf, sizeof buf, MSG_DONTWAIT);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return;
        if (n <= 0) {
            closeFeed(m_up ? QStringLiteral("closed") : m_why.isEmpty() ? QStringLiteral("sender") : m_why);
            return;
        }
        // Only its three words, each "kind {JSON}": anything else and the
        // sender isn't one to keep talking to (review L3)
        const QByteArray p(buf, n);
        const qsizetype sp = p.indexOf(' ');
        const QByteArray kind = sp < 0 ? p : p.left(sp);
        QJsonParseError bad{};
        const QJsonDocument doc = QJsonDocument::fromJson(sp < 0 ? QByteArray() : p.mid(sp + 1), &bad);
        if ((kind != "up" && kind != "sent" && kind != "down") || bad.error != QJsonParseError::NoError || !doc.isObject()) {
            closeFeed(QStringLiteral("sender"));
            return;
        }
        const QJsonObject v = doc.object();
        if (kind == "up") {
            m_up = true;
            m_feedTries = 0;
            const QHostAddress a(v.value(QLatin1String("address")).toString());
            m_address = m_ips.contains(a) ? a.toString() : QString();
            if (m_dropped > 0 && m_given == 0) {
                // (said first, with this time: the lines after it are the newer ones)
                m_lines.prepend(Line{m_next++, line(kWarning, QDateTime::currentDateTimeUtc(), hostName(), QStringLiteral("dropped"),
                                             QStringLiteral("%1 older lines were dropped while %2 couldn't be reached").arg(m_dropped).arg(m_host),
                                             QStringLiteral("zirah-securityd"))});
                m_dropped = 0;
            }
            setState(QStringLiteral("up"));
            pump();
        } else if (kind == "sent") {
            // (that one and those before it, of those given)
            const quint64 upTo = quint64(v.value(QLatin1String("n")).toInteger(-1));
            for (int i = 0; i < m_given && i < m_lines.size(); ++i) {
                if (m_lines.at(i).n != upTo) continue;
                m_lines.remove(0, i + 1);
                m_given -= i + 1;
                break;
            }
            pump();
        } else if (kind == "down") {
            static const QStringList whys = {QStringLiteral("refused"), QStringLiteral("unreachable"), QStringLiteral("certificate"),
                                             QStringLiteral("time"), QStringLiteral("closed"), QStringLiteral("tls")};
            const QString why = v.value(QLatin1String("why")).toString();
            m_up = false;
            m_given = 0;
            m_address.clear();
            // (the sender stays; it's asked again later)
            m_nextFeed = 0;
            closeFeed(whys.contains(why) ? why : QStringLiteral("closed"));
            return;
        }
    }
}

void RemoteLog::pump()
{
    if (!m_up || m_fd < 0) return;
    while (m_given < m_lines.size() && m_given < kWindow) {
        const Line &l = m_lines.at(m_given);
        if (!sendPacket("line", QJsonObject{{"n", qint64(l.n)}, {"msg", QString::fromUtf8(l.msg)}})) {
            closeFeed(QStringLiteral("sender"));
            return;
        }
        ++m_given;
    }
}
