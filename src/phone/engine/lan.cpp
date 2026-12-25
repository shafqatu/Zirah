#include "lan.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QNetworkProxy>
#include <QSaveFile>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslSocket>

#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>

namespace phone
{
namespace
{
constexpr int kHandshakeMs = 6000;
constexpr int kMaxHandshakes = 8;
constexpr int kPayloadIdleMs = 30000;

qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

// A phone that leaves without a word (Wi-Fi off) is noticed in about a minute
void keepAlive(QAbstractSocket *s)
{
    s->setSocketOption(QAbstractSocket::KeepAliveOption, 1);
    s->setSocketOption(QAbstractSocket::LowDelayOption, 1);
    const int fd = int(s->socketDescriptor());
    if (fd < 0) return;
    int idle = 30, intvl = 10, cnt = 3;
    unsigned int user = 60000;
    ::setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof idle);
    ::setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &intvl, sizeof intvl);
    ::setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &cnt, sizeof cnt);
    ::setsockopt(fd, IPPROTO_TCP, TCP_USER_TIMEOUT, &user, sizeof user);
}

QSslConfiguration tlsConfig(const Identity *me)
{
    QSslConfiguration c = QSslConfiguration::defaultConfiguration();
    c.setLocalCertificate(me->certificate());
    c.setPrivateKey(me->key());
    // Self-signed on both sides: asked for, never checked against authorities;
    // a linked phone's is compared with the one kept (below)
    c.setPeerVerifyMode(QSslSocket::QueryPeer);
    c.setProtocol(QSsl::TlsV1_2OrLater);
    c.setCaCertificates({});
    return c;
}

QString commonName(const QSslCertificate &c)
{
    const QStringList cn = c.subjectInfo(QSslCertificate::CommonName);
    return cn.isEmpty() ? QString() : cn.first();
}

QStringList strings(const QJsonValue &v, int max)
{
    QStringList out;
    for (const QJsonValue &x : v.toArray()) {
        const QString s = x.toString();
        if (!s.isEmpty() && s.size() < 80 && out.size() < max) out.append(s);
    }
    return out;
}
}

QByteArray identityLine(const QJsonObject &body) { return Packet(QStringLiteral("kdeconnect.identity"), body).serialize(); }

// ---- A linked connection ------------------------------------------------------

Link::Link(QSslSocket *socket, const PeerInfo &info, QObject *parent) : QObject(parent), m_socket(socket), m_info(info)
{
    socket->setParent(this);
    keepAlive(socket);
    connect(socket, &QSslSocket::readyRead, this, &Link::readMore);
    connect(socket, &QSslSocket::disconnected, this, &Link::closed);
    if (socket->bytesAvailable()) QMetaObject::invokeMethod(this, &Link::readMore, Qt::QueuedConnection);
}

Link::~Link()
{
    if (m_socket) m_socket->disconnect(this);
}

bool Link::send(const Packet &p)
{
    if (m_socket->state() != QAbstractSocket::ConnectedState || !m_socket->isEncrypted()) return false;
    return m_socket->write(p.serialize()) > 0;
}

void Link::close()
{
    m_socket->disconnectFromHost();
}

void Link::readMore()
{
    while (m_socket->canReadLine()) {
        const QByteArray line = m_socket->readLine(kMaxPacket + 1);
        Packet p;
        if (line.size() > kMaxPacket || !Packet::parse(line, &p)) continue;
        if (p.type == QLatin1String("kdeconnect.identity")) continue;   // only during the handshake
        emit packet(p);
    }
    if (m_socket->bytesAvailable() > kMaxPacket) {
        qWarning("zirah-phone-engine: %s sent a line too long; closing", qPrintable(m_info.id));
        m_socket->abort();
    }
}

void Link::fetchPayload(const Packet &p, const QString &path, qint64 max, std::function<void(bool)> done)
{
    const int port = p.transfer.value(QLatin1String("port")).toInt();
    const qint64 size = p.payloadSize;
    if (port < 1 || port > 65535 || size <= 0 || size > max) { done(false); return; }
    auto *s = new QSslSocket(this);
    s->setProxy(QNetworkProxy::NoProxy);
    QSslConfiguration c = m_socket->sslConfiguration();
    c.setPeerVerifyMode(QSslSocket::QueryPeer);
    s->setSslConfiguration(c);
    auto *file = new QSaveFile(path, s);
    auto *idle = new QTimer(s);
    idle->setSingleShot(true);
    idle->setInterval(kPayloadIdleMs);
    auto got = std::make_shared<qint64>(0);
    auto finished = std::make_shared<bool>(false);
    auto finish = [s, file, done, finished](bool ok) {
        if (*finished) return;
        *finished = true;
        if (ok) ok = file->commit();
        else file->cancelWriting();
        s->abort();
        s->deleteLater();
        done(ok);
    };
    connect(idle, &QTimer::timeout, s, [finish] { finish(false); });
    connect(s, &QSslSocket::sslErrors, s, [s] { s->ignoreSslErrors(); });
    connect(s, &QSslSocket::encrypted, s, [this, s, file, finish, idle] {
        // The same phone, by its certificate, or nothing is taken
        if (s->peerCertificate() != m_info.cert) { finish(false); return; }
        if (!file->open(QIODevice::WriteOnly)) { finish(false); return; }
        file->setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        idle->start();
    });
    connect(s, &QSslSocket::readyRead, s, [s, file, got, size, finish, idle] {
        if (!file->isOpen()) return;
        idle->start();
        const QByteArray b = s->read(qMin<qint64>(s->bytesAvailable(), size - *got));
        *got += b.size();
        if (file->write(b) != b.size()) { finish(false); return; }
        if (*got >= size) finish(true);
    });
    connect(s, &QSslSocket::disconnected, s, [finish] { finish(false); });
    connect(s, &QSslSocket::errorOccurred, s, [finish](QAbstractSocket::SocketError e) {
        if (e != QAbstractSocket::RemoteHostClosedError) finish(false);
    });
    idle->start();
    s->connectToHostEncrypted(m_info.address.toString(), quint16(port));
}

// ---- Finding phones and the handshake -------------------------------------------

LanProvider::LanProvider(const Identity *me, QObject *parent) : QObject(parent), m_me(me)
{
    m_server.take = [this](qintptr fd) { incoming(fd); };
    connect(&m_udp, &QUdpSocket::readyRead, this, &LanProvider::udpReady);
}

LanProvider::~LanProvider()
{
    stop();
    // Phones still in their handshake go first, while this object is whole:
    // a connected socket that is deleted says "disconnected", and the
    // handshake's handlers (give) count and unmark in this object's members,
    // which were already gone when QObject deleted the children (the engine
    // stopping while a phone connected; fuzz-phone-link, 25 Dec 2026)
    for (QSslSocket *s : findChildren<QSslSocket *>(Qt::FindDirectChildrenOnly)) {
        s->disconnect();
        delete s;
    }
}

bool LanProvider::start()
{
    if (m_server.isListening()) return true;
    for (quint16 port = kMinTcpPort; port <= kMaxTcpPort; ++port)
        if (m_server.listen(QHostAddress::AnyIPv4, port)) break;
    if (!m_server.isListening()) { qWarning("zirah-phone-engine: no free port in %u–%u", kMinTcpPort, kMaxTcpPort); return false; }
    if (!m_udp.bind(QHostAddress::AnyIPv4, kUdpPort, QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint))
        qWarning("zirah-phone-engine: can't listen on UDP %u (%s): phones must find this computer themselves", kUdpPort, qPrintable(m_udp.errorString()));
    return true;
}

void LanProvider::stop()
{
    m_server.close();
    m_udp.close();
}

QJsonObject LanProvider::smallIdentity() const
{
    return {{"deviceId", m_me->id()}, {"deviceName", cleanName(name).isEmpty() ? QStringLiteral("Zirah") : cleanName(name)}, {"protocolVersion", kProtocol}};
}

void LanProvider::announce(const QList<QHostAddress> &extra)
{
    if (!m_server.isListening()) return;
    QJsonObject body = smallIdentity();
    body.insert(QStringLiteral("tcpPort"), int(m_server.serverPort()));
    const QByteArray line = identityLine(body);
    QSet<QString> sent;
    for (const QNetworkInterface &i : QNetworkInterface::allInterfaces()) {
        const auto f = i.flags();
        if (!(f & QNetworkInterface::IsUp) || !(f & QNetworkInterface::IsRunning) || (f & QNetworkInterface::IsLoopBack) || !(f & QNetworkInterface::CanBroadcast)) continue;
        // Not into tunnels and containers' bridges
        if (i.type() == QNetworkInterface::Virtual || i.name().startsWith(QLatin1String("podman")) || i.name().startsWith(QLatin1String("veth"))) continue;
        for (const QNetworkAddressEntry &e : i.addressEntries()) {
            if (e.ip().protocol() != QAbstractSocket::IPv4Protocol || e.broadcast().isNull()) continue;
            if (sent.contains(e.broadcast().toString())) continue;
            sent.insert(e.broadcast().toString());
            m_udp.writeDatagram(line, e.broadcast(), kUdpPort);
        }
    }
    for (const QHostAddress &a : extra)
        if (!sent.contains(a.toString())) m_udp.writeDatagram(line, a, kUdpPort);
}

bool LanProvider::limit(const QHostAddress &a)
{
    bool v4 = false;
    const quint32 ip4 = a.toIPv4Address(&v4);
    const QString key = v4 ? QHostAddress(ip4).toString() : a.toString();
    const qint64 now = nowMs();
    if (m_lastTry.size() > 1000) m_lastTry.clear();
    if (now - m_lastTry.value(key, 0) < 1000) return false;
    m_lastTry.insert(key, now);
    return true;
}

void LanProvider::configure(QSslSocket *s)
{
    s->setProxy(QNetworkProxy::NoProxy);
    s->setSslConfiguration(tlsConfig(m_me));
    s->setReadBufferSize(0);
    connect(s, &QSslSocket::sslErrors, s, [s] { s->ignoreSslErrors(); });   // pinned below, not by authorities
}

void LanProvider::udpReady()
{
    while (m_udp.hasPendingDatagrams()) {
        const QNetworkDatagram d = m_udp.receiveDatagram(kMaxIdentity);
        Packet p;
        if (!Packet::parse(d.data(), &p) || p.type != QLatin1String("kdeconnect.identity")) continue;
        const QString id = p.body.value(QLatin1String("deviceId")).toString();
        if (!validDeviceId(id) || id == m_me->id()) continue;
        const int proto = p.body.value(QLatin1String("protocolVersion")).toInt();
        const int port = p.body.value(QLatin1String("tcpPort")).toInt();
        if (proto < kProtocol || port < kMinTcpPort || port > kMaxTcpPort) continue;
        const bool known = pinned && !pinned(id).isNull();
        if (!known && !m_looking) continue;   // unknown phones only while someone links one
        if (!known) emit heard(id, cleanName(p.body.value(QLatin1String("deviceName")).toString()), d.senderAddress());
        if (isLinked && isLinked(id)) continue;
        if (m_busy.contains(id) || m_handshakes >= kMaxHandshakes || !limit(d.senderAddress())) continue;
        bool v4 = false;
        const quint32 ip4 = d.senderAddress().toIPv4Address(&v4);
        connectTo(v4 ? QHostAddress(ip4) : d.senderAddress(), quint16(port), id);
    }
}

void LanProvider::connectTo(const QHostAddress &address, quint16 port, const QString &targetId)
{
    if (!validDeviceId(targetId) || m_busy.contains(targetId) || m_handshakes >= kMaxHandshakes) return;
    auto *s = new QSslSocket(this);
    configure(s);
    m_busy.insert(targetId);
    ++m_handshakes;
    auto *ctx = new QObject(s);
    auto *timer = new QTimer(ctx);
    timer->setSingleShot(true);
    // A phone that doesn't answer: abort() on a socket still connecting emits
    // nothing, so the slot, the phone's busy mark and the socket are given up
    // here too (they used to stay, and after 8 such phones nothing linked)
    auto give = [this, s, ctx, targetId] {
        delete ctx;
        --m_handshakes;
        m_busy.remove(targetId);
        s->abort();
        s->deleteLater();
    };
    connect(timer, &QTimer::timeout, ctx, give);
    timer->start(kHandshakeMs);
    connect(s, &QSslSocket::connected, ctx, [this, s, ctx, targetId] {
        delete ctx;
        --m_handshakes;
        m_busy.remove(targetId);
        outgoing(s, targetId);
    });
    connect(s, &QSslSocket::errorOccurred, ctx, give);
    s->connectToHost(address, port);
}

// We heard the phone and connected: we say who we are and whom we want, then
// we're TLS's server
void LanProvider::outgoing(QSslSocket *s, const QString &targetId)
{
    QJsonObject body = smallIdentity();
    body.insert(QStringLiteral("targetDeviceId"), targetId);
    body.insert(QStringLiteral("targetProtocolVersion"), kProtocol);
    s->write(identityLine(body));
    tls(s, true, targetId);
}

// The phone heard us and connected: it says who it is first; we're TLS's client
void LanProvider::incoming(qintptr fd)
{
    auto *s = new QSslSocket(this);
    if (!s->setSocketDescriptor(fd)) { s->deleteLater(); return; }
    configure(s);
    if (m_handshakes >= kMaxHandshakes || !limit(s->peerAddress())) { s->abort(); s->deleteLater(); return; }
    ++m_handshakes;
    auto *ctx = new QObject(s);
    auto *timer = new QTimer(ctx);
    timer->setSingleShot(true);
    timer->start(kHandshakeMs);
    auto give = [this, s, ctx] { delete ctx; --m_handshakes; s->abort(); s->deleteLater(); };
    connect(timer, &QTimer::timeout, ctx, give);
    connect(s, &QSslSocket::disconnected, ctx, give);
    connect(s, &QSslSocket::readyRead, ctx, [this, s, ctx, give] {
        if (!s->canReadLine()) { if (s->bytesAvailable() > kMaxIdentity) give(); return; }
        Packet p;
        const QByteArray line = s->readLine(kMaxIdentity + 1);
        if (!Packet::parse(line, &p) || p.type != QLatin1String("kdeconnect.identity")) { give(); return; }
        const QString id = p.body.value(QLatin1String("deviceId")).toString();
        const QString target = p.body.value(QLatin1String("targetDeviceId")).toString();
        const int targetProto = p.body.contains(QLatin1String("targetProtocolVersion")) ? p.body.value(QLatin1String("targetProtocolVersion")).toInt() : -1;
        const int proto = p.body.value(QLatin1String("protocolVersion")).toInt();
        const bool known = pinned && !pinned(id).isNull();
        if (!validDeviceId(id) || id == m_me->id() || (!target.isEmpty() && target != m_me->id()) || (targetProto != -1 && targetProto != kProtocol)
            || proto < kProtocol || (!known && !m_looking) || m_busy.contains(id) || (isLinked && isLinked(id) && !known)) {
            give();
            return;
        }
        delete ctx;
        --m_handshakes;
        tls(s, false, id);
    });
}

void LanProvider::tls(QSslSocket *s, bool server, const QString &expectId)
{
    ++m_handshakes;
    m_busy.insert(expectId);
    auto *ctx = new QObject(s);
    auto *timer = new QTimer(ctx);
    timer->setSingleShot(true);
    timer->start(kHandshakeMs);
    auto give = [this, s, ctx, expectId] {
        delete ctx;
        --m_handshakes;
        m_busy.remove(expectId);
        s->abort();
        s->deleteLater();
    };
    connect(timer, &QTimer::timeout, ctx, give);
    connect(s, &QSslSocket::disconnected, ctx, give);
    connect(s, &QSslSocket::errorOccurred, ctx, give);
    connect(s, &QSslSocket::encrypted, ctx, [this, s, expectId] {
        // Ours, inside TLS: the full identity, with what we take from this phone
        // (the real name goes inside TLS; the id and protocol are the ones said before it)
        QJsonObject body = identityFor ? identityFor(expectId) : QJsonObject();
        body.insert(QStringLiteral("deviceId"), m_me->id());
        body.insert(QStringLiteral("protocolVersion"), kProtocol);
        if (cleanName(body.value(QLatin1String("deviceName")).toString()).isEmpty()) body.insert(QStringLiteral("deviceName"), QStringLiteral("Zirah"));
        s->write(identityLine(body));
        s->flush();
    });
    connect(s, &QSslSocket::readyRead, ctx, [this, s, ctx, expectId, give] {
        if (!s->isEncrypted()) return;
        if (!s->canReadLine()) { if (s->bytesAvailable() > kMaxIdentity) give(); return; }
        Packet p;
        if (!Packet::parse(s->readLine(kMaxIdentity + 1), &p) || p.type != QLatin1String("kdeconnect.identity")) { give(); return; }
        const QSslCertificate cert = s->peerCertificate();
        PeerInfo info;
        info.id = p.body.value(QLatin1String("deviceId")).toString();
        info.name = cleanName(p.body.value(QLatin1String("deviceName")).toString());
        info.type = p.body.value(QLatin1String("deviceType")).toString().left(16);
        info.protocol = p.body.value(QLatin1String("protocolVersion")).toInt();
        info.incoming = strings(p.body.value(QLatin1String("incomingCapabilities")), 200);
        info.outgoing = strings(p.body.value(QLatin1String("outgoingCapabilities")), 200);
        info.cert = cert;
        bool v4 = false;
        const quint32 ip4 = s->peerAddress().toIPv4Address(&v4);
        info.address = v4 ? QHostAddress(ip4) : s->peerAddress();
        if (info.id != expectId || info.protocol < kProtocol || info.name.isEmpty() || cert.isNull() || commonName(cert) != info.id) {
            qWarning("zirah-phone-engine: %s didn't say who it is the way protocol 8 asks; closed", qPrintable(expectId));
            give();
            return;
        }
        const QSslCertificate kept = pinned ? pinned(info.id) : QSslCertificate();
        if (!kept.isNull() && kept != cert) {
            qWarning("zirah-phone-engine: %s came with another certificate than the one kept when it was linked; refused", qPrintable(info.id));
            give();
            return;
        }
        delete ctx;
        --m_handshakes;
        m_busy.remove(expectId);
        s->disconnect(this);
        auto *link = new Link(s, info, this);
        emit linked(link);
    });
    if (server) s->startServerEncryption();
    else s->startClientEncryption();
}
}
