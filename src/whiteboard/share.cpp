#include "share.h"

#include <QClipboard>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QSysInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkInterface>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSslCipher>
#include <QSslConfiguration>
#include <QSslPreSharedKeyAuthenticator>
#include <QSslServer>
#include <QSslSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QtEndian>
#include <climits>
#include <cmath>
#if __has_include(<pwd.h>)
#include <pwd.h>
#include <unistd.h>
#endif

namespace Wb
{
namespace
{
constexpr auto kScheme = "zirah-whiteboard";
constexpr qint64 kMaxFrame = 160LL * 1024 * 1024;   // a board with its pictures
constexpr int kMaxPeople = 64;
constexpr qint64 kPingAfter = 10000, kLostAfter = 35000;   // ms

QSslConfiguration tls()
{
    QSslConfiguration c = QSslConfiguration::defaultConfiguration();
    c.setProtocol(QSsl::TlsV1_2);
    QList<QSslCipher> ciphers;
    for (const char *name : {"ECDHE-PSK-CHACHA20-POLY1305", "ECDHE-PSK-AES256-CBC-SHA384"}) {
        const QSslCipher cipher(QString::fromLatin1(name));
        if (!cipher.isNull()) ciphers << cipher;
    }
    c.setCiphers(ciphers);
    c.setPeerVerifyMode(QSslSocket::VerifyNone);   // the key proves both sides
    return c;
}

// This computer's addresses that others can reach: the office network first,
// then a VPN's (Tailscale's 100.64/10), then the rest
QStringList ownAddresses()
{
    QList<std::pair<int, QString>> found;
    for (const QNetworkInterface &nic : QNetworkInterface::allInterfaces()) {
        const auto f = nic.flags();
        if (!(f & QNetworkInterface::IsUp) || !(f & QNetworkInterface::IsRunning) || (f & QNetworkInterface::IsLoopBack)) continue;
        for (const QNetworkAddressEntry &entry : nic.addressEntries()) {
            const QHostAddress a = entry.ip();
            if (a.isLoopback() || a.isLinkLocal() || a.isMulticast()) continue;
            int rank = 3;
            if (a.protocol() == QAbstractSocket::IPv4Protocol) {
                const quint32 v = a.toIPv4Address();
                if (a.isPrivateUse()) rank = 0;
                else if ((v & 0xffc00000u) == 0x64400000u) rank = 1;   // 100.64.0.0/10
                else rank = 2;
            } else if (a.isUniqueLocalUnicast() || a.isPrivateUse()) {
                rank = 3;
            } else if (a.isGlobal()) {
                rank = 4;
            } else {
                continue;
            }
            found << std::pair{rank, a.toString()};
        }
    }
    std::stable_sort(found.begin(), found.end(), [](const auto &x, const auto &y) { return x.first < y.first; });
    QStringList out;
    for (const auto &[rank, address] : found)
        if (!out.contains(address)) out << address;
    return out;
}

// Pre-shared keys need OpenSSL's backend (Qt's others have none): chosen before
// anything asks which is active, which would settle it
void useOpenSsl()
{
    static const bool once = [] {
        if (QSslSocket::availableBackends().contains(QLatin1String("openssl"))) QSslSocket::setActiveBackend(QStringLiteral("openssl"));
        return true;
    }();
    Q_UNUSED(once);
}

QJsonObject without(QJsonObject o, const char *key)
{
    o.remove(QLatin1String(key));
    return o;
}

QString cleanPersonName(const QString &name)
{
    QString n = name.simplified();
    n.remove(QRegularExpression(QStringLiteral("[\\x{0}-\\x{1f}\\x{7f}]")));
    return n.left(40);
}
}

Share::Share(Board *board, QObject *parent) : QObject(parent), m_board(board)
{
    useOpenSsl();
    m_clock.start();
    m_ticker = new QTimer(this);
    m_ticker->setInterval(5000);
    connect(m_ticker, &QTimer::timeout, this, &Share::tick);
    m_connectTimer = new QTimer(this);
    m_connectTimer->setSingleShot(true);
    m_connectTimer->setInterval(4000);
    connect(m_connectTimer, &QTimer::timeout, this, [this] {
        if (QSslSocket *s = m_socket) {
            m_socket = nullptr;
            s->disconnect(this);
            s->abort();
            s->deleteLater();
        }
        tryNextAddress();
    });
    m_liveTimer = new QTimer(this);
    m_liveTimer->setSingleShot(true);
    m_liveTimer->setInterval(50);
    connect(m_liveTimer, &QTimer::timeout, this, &Share::flushLive);
    m_endTimer = new QTimer(this);
    m_endTimer->setSingleShot(true);
    connect(m_endTimer, &QTimer::timeout, this, [this] {
        if (!hosting()) return;
        const int minutes = Policy::instance()->sharingTimeLimit();
        stopBecause(QStringLiteral("time"));
        emit notice(minutes == 1 ? tr("Sharing stopped after a minute, as your organization sets.")
                                 : tr("Sharing stopped after %1 minutes, as your organization sets.").arg(minutes));
    });
    m_warnTimer = new QTimer(this);
    m_warnTimer->setSingleShot(true);
    connect(m_warnTimer, &QTimer::timeout, this, [this] {
        if (hosting()) emit notice(tr("Sharing stops in a minute, as your organization sets."));
    });
    connect(Policy::instance(), &Policy::changed, this, &Share::policyChanged);
    connect(m_board, &Board::stepped, this, &Share::localStep);
    connect(m_board, &Board::stepEnded, this, &Share::flushQueue);
}

Share::~Share()
{
    // Whiteboard is closing: say so, as far as the moment allows
    const QJsonObject bye = hosting() ? QJsonObject{{"t", "end"}, {"why", "closed"}} : QJsonObject{{"t", "bye"}};
    QList<QSslSocket *> sockets;
    if (hosting())
        for (const Peer &p : std::as_const(m_peers))
            if (p.socket) sockets << p.socket;
    if (m_socket && m_joined) sockets << m_socket;
    for (QSslSocket *s : sockets) {
        send(s, bye);
        s->flush();
        s->waitForBytesWritten(300);
        s->disconnect(this);
    }
}

bool Share::supported()
{
    useOpenSsl();
    return QSslSocket::supportsSsl() && QSslSocket::isFeatureSupported(QSsl::SupportedFeature::Psk);
}

void Share::setState(const QString &state, const QString &why)
{
    m_state = state;
    m_why = why;
    // Pings and the watch for a lost connection, only while there is one
    active() ? m_ticker->start() : m_ticker->stop();
    emit stateChanged();
    emit leaderChanged();   // who may lead
}

QString Share::defaultName()
{
#if __has_include(<pwd.h>)
    if (const passwd *pw = getpwuid(getuid())) {
        const QString full = QString::fromLocal8Bit(pw->pw_gecos).section(QLatin1Char(','), 0, 0).trimmed();
        if (!full.isEmpty()) return cleanPersonName(full);
    }
#endif
    QString user = qEnvironmentVariable("USER", qEnvironmentVariable("USERNAME"));
    if (!user.isEmpty()) user[0] = user[0].toUpper();
    return cleanPersonName(user);
}

// ---- frames ----------------------------------------------------------------------

QSslSocket *Share::makeSocket()
{
    auto *s = new QSslSocket(this);
    s->setSslConfiguration(tls());
    s->setProperty("heard", m_clock.elapsed());
    s->setProperty("sent", m_clock.elapsed());
    return s;
}

void Share::send(QSslSocket *socket, const QJsonObject &message)
{
    if (!socket || socket->state() != QAbstractSocket::ConnectedState) return;
    const QByteArray json = QJsonDocument(message).toJson(QJsonDocument::Compact);
    char length[4];
    qToBigEndian(quint32(json.size()), length);
    socket->write(length, 4);
    socket->write(json);
    socket->setProperty("sent", m_clock.elapsed());
}

// Each whole frame that has come in, to `handle`; a frame too big or not
// JSON ends the connection
void Share::watch(QSslSocket *socket, const std::function<void(const QJsonObject &)> &handle)
{
    connect(socket, &QSslSocket::readyRead, this, [this, socket, handle] {
        QPointer<QSslSocket> guard(socket);
        socket->setProperty("heard", m_clock.elapsed());
        QByteArray inbox = socket->property("inbox").toByteArray() + socket->readAll();
        QList<QJsonObject> messages;
        qsizetype at = 0;
        bool bad = false;
        while (inbox.size() - at >= 4) {
            const quint32 length = qFromBigEndian<quint32>(inbox.constData() + at);
            if (length > kMaxFrame) {
                bad = true;
                break;
            }
            if (inbox.size() - at - 4 < qsizetype(length)) break;
            QJsonParseError error;
            const QJsonDocument doc = QJsonDocument::fromJson(inbox.mid(at + 4, length), &error);
            if (!doc.isObject()) {
                bad = true;
                break;
            }
            messages << doc.object();
            at += 4 + length;
        }
        socket->setProperty("inbox", bad ? QByteArray() : inbox.mid(at));
        if (bad) {
            socket->abort();
            return;
        }
        for (const QJsonObject &m : messages) {
            if (!guard || guard->state() != QAbstractSocket::ConnectedState) break;
            handle(m);
        }
    });
}

// Every few seconds: a ping where nothing was said for a while, and the end of
// a connection that has gone quiet (a laptop shut, a network gone)
void Share::tick()
{
    const qint64 now = m_clock.elapsed();
    auto check = [&](QSslSocket *s) {
        if (!s || s->state() != QAbstractSocket::ConnectedState || !s->isEncrypted()) return true;
        if (now - s->property("sent").toLongLong() > kPingAfter) send(s, {{"t", "ping"}});
        return now - s->property("heard").toLongLong() < kLostAfter;
    };
    if (hosting()) {
        const QList<int> peers = m_peers.keys();
        for (int p : peers)
            if (m_peers.contains(p) && !check(m_peers[p].socket)) dropPeer(p);
    } else if (m_socket && (m_joined || m_waitingForHost) && !check(m_socket)) {
        endAsGuest(tr("The connection to %1 was lost.").arg(m_hostName.isEmpty() ? tr("the board") : m_hostName));
    }
}

// ---- the host --------------------------------------------------------------------

bool Share::start(const QString &myName, const QStringList &addresses)
{
    if (active()) return false;
    m_copy.clear();
    const Policy *policy = Policy::instance();
    if (!policy->allowSharing()) {
        setState(QStringLiteral("off"), tr("Your organization has turned off sharing on this computer."));
        return false;
    }
    if (!supported()) {
        setState(QStringLiteral("off"), tr("Sharing needs OpenSSL, which this Whiteboard can't find."));
        return false;
    }
    QStringList at = addresses.isEmpty() ? ownAddresses() : addresses;
    if (policy->networksLimited() && !at.isEmpty()) {
        at = policy->allowedOf(at);
        if (at.isEmpty()) {
            setState(QStringLiteral("off"), tr("This computer isn't on a network your organization allows sharing on."));
            return false;
        }
    }
    at = at.mid(0, 5);
    if (at.isEmpty()) {
        setState(QStringLiteral("off"), tr("This computer isn't on a network, so no one could join."));
        return false;
    }
    m_server = new QSslServer(this);
    m_server->setSslConfiguration(tls());
    m_server->setHandshakeTimeout(8000);
    connect(m_server, &QSslServer::preSharedKeyAuthenticationRequired, this,
            [this](QSslSocket *, QSslPreSharedKeyAuthenticator *a) {
                // A wrong session gets no key, and the handshake fails
                if (a->identity() == m_session) a->setPreSharedKey(m_key);
            });
    connect(m_server, &QSslServer::pendingConnectionAvailable, this, &Share::accepted);
    // Someone from a network the organization doesn't allow: not even the handshake
    connect(m_server, &QSslServer::startedEncryptionHandshake, this, [](QSslSocket *s) {
        if (!Policy::instance()->allows(s->peerAddress())) s->abort();
    });
    // Only this computer's own address given (the tests): only it listens, and no firewall asks
    const bool loopback = std::all_of(at.begin(), at.end(), [](const QString &a) { return QHostAddress(a).isLoopback(); });
    if (!m_server->listen(loopback ? QHostAddress::LocalHost : QHostAddress::Any, 0)) {
        const QString error = m_server->errorString();
        delete m_server;
        m_server = nullptr;
        setState(QStringLiteral("off"), tr("Sharing couldn't start: %1").arg(error));
        return false;
    }
    QByteArray session(8, Qt::Uninitialized), key(32, Qt::Uninitialized);
    QRandomGenerator::system()->generate(reinterpret_cast<quint32 *>(session.data()),
                                         reinterpret_cast<quint32 *>(session.data() + session.size()));
    QRandomGenerator::system()->generate(reinterpret_cast<quint32 *>(key.data()), reinterpret_cast<quint32 *>(key.data() + key.size()));
    m_session = session.toHex();
    m_key = key;
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("at"), at.join(QLatin1Char(',')));
    q.addQueryItem(QStringLiteral("port"), QString::number(m_server->serverPort()));
    q.addQueryItem(QStringLiteral("s"), QString::fromLatin1(m_session));
    q.addQueryItem(QStringLiteral("k"), QString::fromLatin1(m_key.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)));
    QUrl url;
    url.setScheme(QString::fromLatin1(kScheme));
    url.setHost(QStringLiteral("join"));
    url.setQuery(q);
    m_link = url.toString(QUrl::FullyEncoded);
    // Each guest's new ids in a block of their own, above everything there is
    // and with room for the host's own
    m_idBase = (m_board->nextId() / kIdBlock + 2) * kIdBlock;
    m_groupBase = (m_board->nextGroup() / kIdBlock + 2) * kIdBlock;
    m_myName = cleanPersonName(policy->useAccountName() ? defaultName() : myName);
    if (m_myName.isEmpty()) m_myName = tr("The host");
    if (policy->guestsEditFixed()) m_guestsEdit = policy->guestsCanEdit();
    if (policy->guestsKeepFixed()) m_guestsKeep = policy->guestsCanKeepCopy();
    m_endsAt = QDateTime();
    if (const int minutes = policy->sharingTimeLimit()) {
        const qint64 ms = minutes * policy->minuteMs();
        m_endsAt = QDateTime::currentDateTime().addMSecs(ms);
        m_endTimer->start(int(std::min<qint64>(ms, INT_MAX)));
        if (minutes > 1) m_warnTimer->start(int(std::min<qint64>(ms - policy->minuteMs(), INT_MAX)));
    }
    m_nextPeer = 1;
    m_board->setShared(true);
    setState(QStringLiteral("hosting"));
    emit peopleChanged();
    return true;
}

void Share::stop()
{
    stopBecause(QStringLiteral("stopped"));
}

void Share::stopBecause(const QString &why)
{
    if (!hosting()) return;
    m_endTimer->stop();
    m_warnTimer->stop();
    m_endsAt = QDateTime();
    const QList<int> peers = m_peers.keys();
    for (int p : peers) dropPeer(p, {{"t", "end"}, {"why", why}});
    m_peers.clear();
    m_toWelcome.clear();
    m_queue.clear();
    if (m_server) {
        m_server->close();
        m_server->deleteLater();
        m_server = nullptr;
    }
    m_link.clear();
    m_session.clear();
    m_key.clear();
    clearLive();
    m_board->setShared(false);
    m_board->setNextIdsAfterAll();
    setState(QStringLiteral("off"));
    emit peopleChanged();
}

void Share::accepted()
{
    while (m_server && m_server->hasPendingConnections()) {
        auto *s = qobject_cast<QSslSocket *>(m_server->nextPendingConnection());
        if (!s) continue;
        if (!Policy::instance()->allows(s->peerAddress())) {
            s->abort();
            s->deleteLater();
            continue;
        }
        const qint64 peerLimit = (qint64(INT_MAX) - std::max(m_idBase, m_groupBase)) / kIdBlock - 1;
        if (m_peers.size() >= kMaxPeople || m_nextPeer >= peerLimit) {
            s->abort();
            s->deleteLater();
            continue;
        }
        s->setParent(this);
        s->setProperty("heard", m_clock.elapsed());
        s->setProperty("sent", m_clock.elapsed());
        const int number = m_nextPeer++;
        Peer peer;
        peer.socket = s;
        m_peers.insert(number, peer);
        watch(s, [this, number](const QJsonObject &m) { fromGuest(number, m); });
        connect(s, &QSslSocket::disconnected, this, [this, number] { dropPeer(number); });
    }
}

void Share::fromGuest(int number, const QJsonObject &m)
{
    if (!m_peers.contains(number)) return;
    Peer &peer = m_peers[number];
    const QString t = m.value("t").toString();
    if (t == QLatin1String("hello")) {
        if (peer.greeted || !peer.nonce.isEmpty()) return;
        if (m.value("v").toInt() != kProtocol) {
            dropPeer(number, {{"t", "refused"}, {"why", "version"}});
            return;
        }
        const int most = Policy::instance()->maxGuests();
        if (most > 0 && joinedCount() >= most) {
            dropPeer(number, {{"t", "refused"}, {"why", "full"}});
            return;
        }
        // Who they say they are, and where from; they prove the computer next
        peer.typed = cleanPersonName(m.value("name").toString());
        if (peer.typed.isEmpty()) peer.typed = tr("Someone");
        peer.computer = cleanPersonName(m.value("computer").toString()).left(64);
        if (peer.socket) {
            const QHostAddress a = peer.socket->peerAddress();
            bool v4 = false;
            const quint32 ip4 = a.toIPv4Address(&v4);
            peer.address = v4 ? QHostAddress(ip4).toString() : a.toString();
        }
        peer.key = QByteArray::fromBase64(m.value("key").toString().toLatin1());
        peer.nonce.resize(32);
        QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(peer.nonce.data()), 8);
        QJsonArray cas;
        for (const QSslCertificate &c : Policy::instance()->trustedAuthorities()) cas.append(QString::fromLatin1(c.toDer().toBase64()));
        send(peer.socket, {{"t", "wait"}, {"host", m_myName}, {"nonce", QString::fromLatin1(peer.nonce.toBase64())}, {"cas", cas}});
    } else if (t == QLatin1String("proof")) {
        if (!peer.greeted && !peer.nonce.isEmpty()) prove(number, m);
    } else if (t == QLatin1String("bye")) {
        dropPeer(number);
    } else if (t == QLatin1String("change")) {
        // From a guest who may change the board, in the order it came
        if (!peer.greeted || peer.waiting || !m_guestsEdit) return;
        if (m_board->inStep() || !m_queue.isEmpty()) m_queue << std::pair{number, m};
        else hostApply(number, m);
    } else if (!peer.greeted || peer.waiting) {
        return;
    } else if (t == QLatin1String("pointer")) {
        const QPointF at(m.value("x").toDouble(), m.value("y").toDouble());
        if (m.value("gone").toBool() || !std::isfinite(at.x()) || !std::isfinite(at.y())) m_pointers.remove(number);
        else m_pointers.insert(number, {at, pageIn(m)});
        m_movedPointers.insert(number);
        soon();
    } else if (t == QLatin1String("bot")) {
        // A guest's AI app at work: shown here and passed on
        QJsonObject out = m;
        out.insert("from", number);
        if (m.value("gone").toBool()) {
            m_bots.remove(number);
        } else {
            m_bots.insert(number, out);
        }
        emit botsChanged();
        for (auto it = m_peers.cbegin(); it != m_peers.cend(); ++it)
            if (it.key() != number && !it->waiting && it->greeted) send(it->socket, out);
    } else if (t == QLatin1String("lead")) {
        // A guest leads only if they may change the board, and no one else leads
        if (m.value("on").toBool()) {
            if (m_guestsEdit && (m_leader < 0 || m_leader == number)) setLeader(number, peer.name);
        } else if (m_leader == number) {
            setLeader(-1);
        }
    } else if (t == QLatin1String("view")) {
        const QRectF r = areaOf(m);
        if (number != m_leader || r.isEmpty()) return;
        m_leaderView = r;
        m_leaderPage = pageIn(m);
        emit leaderViewChanged();
        QJsonObject out = area(r);
        out.insert("t", "view");
        out.insert("from", number);
        out.insert("page", m_leaderPage);
        broadcast(out);
    }
}

void Share::allow(int number)
{
    if (!hosting() || !m_peers.contains(number) || !m_peers[number].greeted || !m_peers[number].waiting) return;
    const int most = Policy::instance()->maxGuests();
    if (most > 0 && joinedCount() + int(m_toWelcome.size()) >= most) {
        dropPeer(number, {{"t", "refused"}, {"why", "full"}});
        emit notice(most == 1 ? tr("The board is full: your organization allows one person on it at a time.")
                              : tr("The board is full: your organization allows %1 people on it at a time.").arg(most));
        return;
    }
    // The board as it stands after a step, never in the middle of one
    if (m_board->inStep()) {
        if (!m_toWelcome.contains(number)) m_toWelcome << number;
        return;
    }
    welcome(number);
}

void Share::welcome(int number)
{
    if (!m_peers.contains(number)) return;
    Peer &peer = m_peers[number];
    peer.waiting = false;
    send(peer.socket, {{"t", "welcome"},
                       {"peer", number},
                       {"ids", m_idBase + (number - 1) * kIdBlock},
                       {"groups", m_groupBase + (number - 1) * kIdBlock},
                       {"edit", m_guestsEdit},
                       {"keep", m_guestsKeep},
                       {"watermark", guestsWatermark()},
                       {"name", peer.name},
                       {"host", m_myName},
                       {"board", QJsonDocument::fromJson(m_board->toJson()).object()}});
    rememberGuest(peer);
    sendPeople();
    // Where everyone points, and who leads with what they see
    QJsonArray list;
    for (auto it = m_pointers.cbegin(); it != m_pointers.cend(); ++it)
        list.append(QJsonObject{{"from", it.key()}, {"x", it->at.x()}, {"y", it->at.y()}, {"page", it->page}});
    if (!list.isEmpty()) send(peer.socket, {{"t", "pointers"}, {"list", list}});
    if (m_leader >= 0) {
        send(peer.socket, {{"t", "lead"}, {"from", m_leader}, {"name", m_leaderName}});
        const QRectF r = m_leader == 0 ? m_myView : m_leaderView;
        if (!r.isEmpty()) {
            QJsonObject v = area(r);
            v.insert("t", "view");
            v.insert("from", m_leader);
            v.insert("page", m_leader == 0 ? m_myPage : m_leaderPage);
            send(peer.socket, v);
        }
    }
    emit peopleChanged();
}

void Share::turnAway(int number)
{
    if (!m_peers.contains(number)) return;
    dropPeer(number, m_peers[number].waiting ? QJsonObject{{"t", "refused"}, {"why", "host"}} : QJsonObject{{"t", "end"}, {"why", "removed"}});
}

void Share::dropPeer(int number, const QJsonObject &goodbye)
{
    if (!m_peers.contains(number)) return;
    const Peer peer = m_peers.take(number);
    m_toWelcome.removeAll(number);
    if (QSslSocket *s = peer.socket) {
        s->disconnect(this);
        if (!goodbye.isEmpty() && s->state() == QAbstractSocket::ConnectedState) {
            send(s, goodbye);
            s->flush();
            // Closes once the goodbye is out; gone in any case after a few seconds
            connect(s, &QSslSocket::disconnected, s, &QObject::deleteLater);
            s->disconnectFromHost();
            QTimer::singleShot(4000, s, [s] {
                s->abort();
                s->deleteLater();
            });
        } else {
            s->abort();
            s->deleteLater();
        }
    }
    if (hosting() && !peer.waiting) sendPeople();
    if (m_pointers.remove(number)) {
        m_movedPointers.insert(number);
        soon();
    }
    if (hosting() && m_leader == number) setLeader(-1);
    if (m_bots.remove(number)) {
        emit botsChanged();
        if (hosting()) broadcast({{"t", "bot"}, {"from", number}, {"gone", true}});
    }
    emit peopleChanged();
}

void Share::hostApply(int number, const QJsonObject &m)
{
    const QJsonObject change = without(m.value("change").toObject(), "stamps");
    m_board->applyChange(change);
    QJsonObject out = change;
    if (out.contains("order")) {
        QJsonArray order;
        for (const Element &e : m_board->elements()) order.append(e.id);
        out.insert("order", order);
    }
    broadcast({{"t", "change"}, {"from", number}, {"seq", m.value("seq")}, {"change", out}});
}

void Share::broadcast(const QJsonObject &message)
{
    for (const Peer &p : std::as_const(m_peers))
        if (p.greeted && !p.waiting) send(p.socket, message);
}

void Share::sendPeople()
{
    QJsonArray list{QJsonObject{{"peer", 0}, {"name", m_myName}, {"host", true}}};
    for (auto it = m_peers.cbegin(); it != m_peers.cend(); ++it)
        if (it->greeted && !it->waiting) list.append(QJsonObject{{"peer", it.key()}, {"name", it->name}});
    broadcast({{"t", "people"}, {"list", list}});
}

void Share::setGuestsEdit(bool on)
{
    if (Policy::instance()->guestsEditFixed()) on = Policy::instance()->guestsCanEdit();
    if (m_guestsEdit == on) return;
    m_guestsEdit = on;
    if (hosting()) broadcast({{"t", "role"}, {"edit", m_guestsEdit}, {"keep", m_guestsKeep}, {"watermark", guestsWatermark()}});
    if (hosting() && !on && m_leader > 0) setLeader(-1);   // view-only guests don't lead
    emit stateChanged();
}

void Share::setGuestsKeep(bool on)
{
    if (Policy::instance()->guestsKeepFixed()) on = Policy::instance()->guestsCanKeepCopy();
    if (m_guestsKeep == on) return;
    m_guestsKeep = on;
    if (hosting()) broadcast({{"t", "role"}, {"edit", m_guestsEdit}, {"keep", m_guestsKeep}, {"watermark", guestsWatermark()}});
    emit stateChanged();
}

void Share::setGuestsWatermark(bool on)
{
    if (m_guestsWatermark == on) return;
    m_guestsWatermark = on;
    if (hosting()) broadcast({{"t", "role"}, {"edit", m_guestsEdit}, {"keep", m_guestsKeep}, {"watermark", guestsWatermark()}});
    emit stateChanged();
}

// A guest's proof (identity.h): the computer's key signed the host's challenge,
// and maybe the organization's certificate too. Only then does it knock.
void Share::prove(int number, const QJsonObject &m)
{
    Peer &peer = m_peers[number];
    const QByteArray message = Identity::challenge(peer.nonce, m_session, peer.key);
    if (peer.key.isEmpty() || !Identity::verifyDevice(peer.key, message, QByteArray::fromBase64(m.value("sig").toString().toLatin1()))) {
        dropPeer(number, {{"t", "refused"}, {"why", "proof"}});
        return;
    }
    const Policy *policy = Policy::instance();
    const QJsonArray chain = m.value("chain").toArray();
    if (!chain.isEmpty()) {
        QList<QByteArray> ders;
        for (const QJsonValue &c : chain) ders << QByteArray::fromBase64(c.toString().toLatin1());
        const Identity::Checked c = Identity::checkCertificate(ders, message, QByteArray::fromBase64(m.value("certSig").toString().toLatin1()),
                                                               policy->trustedAuthorities());
        peer.verified = c.ok;
        peer.verifiedName = cleanPersonName(c.name);
        peer.issuer = c.issuer;
        peer.notVerified = c.ok ? QString() : c.why;
    }
    if (policy->requireVerifiedGuests() && !peer.verified) {
        dropPeer(number, {{"t", "refused"}, {"why", "unverified"}});
        emit notice(tr("Someone without your organization's certificate tried to join, and was turned away."));
        return;
    }
    // Seen before? By this computer's key, else by the name they typed
    const QJsonObject known = knownGuests();
    const QString fp = QString::fromLatin1(Identity::fingerprint(peer.key).toHex());
    if (known.contains(fp)) {
        peer.device = QStringLiteral("same");
        peer.knownAs = known.value(fp).toObject().value("name").toString();
    } else {
        peer.device = QStringLiteral("new");
        for (auto it = known.begin(); it != known.end(); ++it)
            if (it.value().toObject().value("name").toString().compare(peer.typed, Qt::CaseInsensitive) == 0) {
                peer.device = QStringLiteral("other");
                peer.knownAs = it.value().toObject().value("name").toString();
            }
    }
    peer.code = Identity::shortCode(peer.nonce, m_session, peer.key);
    peer.name = peer.verified && !peer.verifiedName.isEmpty() ? peer.verifiedName
              : peer.device == QLatin1String("same") && !peer.knownAs.isEmpty() ? peer.knownAs : peer.typed;
    peer.greeted = true;
    emit peopleChanged();
    emit knocked(number, peer.name);
}

void Share::rename(int number, const QString &name)
{
    if (!hosting() || !m_peers.contains(number)) return;
    const QString n = cleanPersonName(name);
    Peer &peer = m_peers[number];
    if (n.isEmpty() || n == peer.name) return;
    peer.name = n;
    if (!peer.waiting) {
        send(peer.socket, {{"t", "name"}, {"name", n}});
        rememberGuest(peer);
        sendPeople();
        if (m_leader == number) setLeader(number, n);
    }
    emit peopleChanged();
}

namespace
{
QString guestsFile()
{
    const QString given = qEnvironmentVariable("WB_GUESTS_FILE");
    if (!given.isEmpty()) return given;
    QString base = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (base.isEmpty()) base = QDir::homePath() + QStringLiteral("/.config");
    return base + QStringLiteral("/zirah/whiteboard-guests.json");
}
}

// The computers guests came from, by their key: {fingerprint: {name, computer, seen}}
QJsonObject Share::knownGuests() const
{
    QFile f(guestsFile());
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

void Share::rememberGuest(const Peer &peer)
{
    if (peer.key.isEmpty()) return;
    QJsonObject known = knownGuests();
    known.insert(QString::fromLatin1(Identity::fingerprint(peer.key).toHex()),
                 QJsonObject{{"name", peer.name}, {"computer", peer.computer}, {"seen", QDate::currentDate().toString(Qt::ISODate)}});
    while (known.size() > 500) known.remove(known.begin().key());
    QDir().mkpath(QFileInfo(guestsFile()).absolutePath());
    QSaveFile f(guestsFile());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(known).toJson());
        f.commit();
    }
}

void Share::forgetGuests() { QFile::remove(guestsFile()); }

QVariantList Share::people() const
{
    if (hosting()) {
        QVariantList out;
        for (auto it = m_peers.cbegin(); it != m_peers.cend(); ++it)
            if (it->greeted)
                out << QVariantMap{{"peer", it.key()}, {"name", it->name}, {"waiting", it->waiting}, {"typed", it->typed},
                                   {"computer", it->computer}, {"address", it->address}, {"device", it->device}, {"knownAs", it->knownAs},
                                   {"verified", it->verified}, {"verifiedName", it->verifiedName}, {"issuer", it->issuer},
                                   {"notVerified", it->notVerified}, {"code", it->code}};
        return out;
    }
    QVariantList out;
    for (const QVariant &v : m_everyone) {
        QVariantMap p = v.toMap();
        p.insert("me", p.value("peer").toInt() == m_myPeer && !p.value("host").toBool());
        out << p;
    }
    return out;
}

int Share::waitingCount() const
{
    int n = 0;
    for (const Peer &p : m_peers) n += p.greeted && p.waiting;
    return n;
}

int Share::joinedCount() const
{
    if (!hosting()) return int(m_everyone.size());
    int n = 0;
    for (const Peer &p : m_peers) n += p.greeted && !p.waiting;
    return n;
}

void Share::copyLink() const
{
    if (!m_link.isEmpty()) QGuiApplication::clipboard()->setText(m_link);
}

// ---- a guest ---------------------------------------------------------------------

bool Share::isLink(const QString &text)
{
    const QUrl url(text.trimmed());
    const QUrlQuery q(url);
    return url.scheme() == QLatin1String(kScheme) && url.host() == QLatin1String("join") && q.hasQueryItem("at") && q.hasQueryItem("port")
           && q.hasQueryItem("s") && q.hasQueryItem("k");
}

QString Share::linkOnClipboard()
{
    const QString text = QGuiApplication::clipboard()->text().trimmed();
    return isLink(text) ? text : QString();
}

bool Share::join(const QString &link, const QString &myName)
{
    if (active()) return false;
    m_copy.clear();
    const Policy *policy = Policy::instance();
    if (!policy->allowJoining()) {
        setState(QStringLiteral("ended"), tr("Your organization has turned off joining shared boards on this computer."));
        return false;
    }
    if (!supported()) {
        setState(QStringLiteral("ended"), tr("Joining needs OpenSSL, which this Whiteboard can't find."));
        return false;
    }
    if (!isLink(link)) {
        setState(QStringLiteral("ended"), tr("That isn't a link to a shared board."));
        return false;
    }
    const QUrlQuery q(QUrl(link.trimmed()));
    m_addresses = q.queryItemValue("at").split(QLatin1Char(','), Qt::SkipEmptyParts);
    m_port = quint16(q.queryItemValue("port").toUInt());
    m_session = q.queryItemValue("s").toLatin1();
    m_key = QByteArray::fromBase64(q.queryItemValue("k").toLatin1(), QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    if (m_addresses.isEmpty() || !m_port || m_key.size() != 32) {
        setState(QStringLiteral("ended"), tr("That link is cut short. Ask for it again."));
        return false;
    }
    if (policy->networksLimited()) {
        m_addresses = policy->allowedOf(m_addresses);
        if (m_addresses.isEmpty()) {
            setState(QStringLiteral("ended"), tr("That board is on a network your organization doesn't allow joining from here."));
            return false;
        }
    }
    m_myName = cleanPersonName(policy->useAccountName() ? defaultName() : myName);
    m_hostName.clear();
    m_waitingForHost = false;
    m_joined = false;
    m_seq = 0;
    m_pending.clear();
    m_everyone.clear();
    setState(QStringLiteral("joining"));
    tryNextAddress();
    return true;
}

void Share::tryNextAddress()
{
    m_connectTimer->stop();
    if (m_state != QLatin1String("joining") || m_waitingForHost) return;
    if (m_addresses.isEmpty()) {
        endAsGuest(tr("The board couldn't be reached. Sharing may have stopped, or the computer sharing it is on another network."));
        return;
    }
    const QString address = m_addresses.takeFirst();
    QSslSocket *s = makeSocket();
    m_socket = s;
    connect(s, &QSslSocket::preSharedKeyAuthenticationRequired, this, [this](QSslPreSharedKeyAuthenticator *a) {
        a->setIdentity(m_session);
        a->setPreSharedKey(m_key);
    });
    connect(s, &QSslSocket::encrypted, this, [this, s] {
        m_connectTimer->stop();
        s->setProperty("heard", m_clock.elapsed());
        m_addresses.clear();
        m_waitingForHost = true;
        QString error;
        const QByteArray key = Identity::devicePublicKey(&error);
        if (key.isEmpty()) {
            endAsGuest(tr("This computer can't prove which it is (%1), so it can't join.").arg(error));
            return;
        }
        send(s, {{"t", "hello"}, {"v", kProtocol}, {"name", m_myName}, {"computer", QSysInfo::machineHostName()},
                 {"key", QString::fromLatin1(key.toBase64())}});
        emit stateChanged();
    });
    watch(s, [this](const QJsonObject &m) { fromHost(m); });
    auto failed = [this, s] {
        if (m_socket != s) return;
        m_socket = nullptr;
        s->disconnect(this);
        s->deleteLater();
        if (m_joined || m_waitingForHost) endAsGuest(tr("The connection to %1 was lost.").arg(m_hostName.isEmpty() ? tr("the board") : m_hostName));
        else tryNextAddress();
    };
    connect(s, &QSslSocket::errorOccurred, this, failed);
    connect(s, &QSslSocket::disconnected, this, failed);
    m_connectTimer->start();
    s->connectToHostEncrypted(address, m_port);
}

void Share::fromHost(const QJsonObject &m)
{
    const QString t = m.value("t").toString();
    if (t == QLatin1String("wait")) {
        m_hostName = cleanPersonName(m.value("host").toString());
        // The proof: this computer's key, and the organization's certificate if the host trusts its authority
        const QByteArray nonce = QByteArray::fromBase64(m.value("nonce").toString().toLatin1());
        QString error;
        const QByteArray key = Identity::devicePublicKey(&error);
        const QByteArray message = Identity::challenge(nonce, m_session, key);
        const QByteArray sig = Identity::signWithDevice(message, &error);
        if (nonce.size() < 16 || sig.isEmpty()) {
            endAsGuest(tr("This computer can't prove which it is (%1), so it can't join.").arg(error));
            return;
        }
        m_proofMessage = message;
        m_proofSig = sig;
        m_proofCas.clear();
        for (const QJsonValue &c : m.value("cas").toArray()) m_proofCas << QByteArray::fromBase64(c.toString().toLatin1());
        m_myCode = Identity::shortCode(nonce, m_session, key);
        const Identity::Signed cert = m_proofCas.isEmpty() ? Identity::Signed() : Identity::signWithCertificate(message, m_proofCas);
        if (!cert.needs.isEmpty()) askForCertificate(cert);   // its password or PIN first
        else sendProof(cert);
    } else if (t == QLatin1String("refused")) {
        const QString why = m.value("why").toString();
        endAsGuest(why == QLatin1String("version")    ? tr("%1 has a different Whiteboard. Both need the latest one.").arg(m_hostName)
                   : why == QLatin1String("full")     ? tr("%1's board is full. Ask them when someone leaves.").arg(m_hostName)
                   : why == QLatin1String("unverified") ? tr("%1's organization lets in only people with its certificate on their computer.").arg(m_hostName)
                   : why == QLatin1String("proof")    ? tr("This computer couldn't prove which it is to %1.").arg(m_hostName)
                                                      : tr("%1 didn't let you in.").arg(m_hostName));
    } else if (t == QLatin1String("welcome")) {
        if (m_joined) return;
        m_myPeer = m.value("peer").toInt();
        m_hostName = cleanPersonName(m.value("host").toString());
        m_canEdit = m.value("edit").toBool();
        m_canKeep = m.value("keep").toBool();
        m_watermarked = m.value("watermark").toBool();
        if (!m.value("name").toString().isEmpty()) m_myName = cleanPersonName(m.value("name").toString());
        emit joining();   // the app saves the board one had and sets it aside
        m_board->setGuest(true, m_canKeep);
        m_board->startNew();
        if (!m_board->fromJson(QJsonDocument(m.value("board").toObject()).toJson(QJsonDocument::Compact), nullptr)) {
            m_board->setGuest(false);
            m_joined = true;   // so endAsGuest puts one's own board back
            endAsGuest(tr("The board from %1 couldn't be read.").arg(m_hostName));
            return;
        }
        m_board->setNextIds(m.value("ids").toInt(), m.value("groups").toInt());
        m_board->setReadOnly(!m_canEdit);
        m_board->setShared(true);
        m_joined = true;
        m_waitingForHost = false;
        setState(QStringLiteral("guest"));
    } else if (!m_joined) {
        return;
    } else if (t == QLatin1String("change")) {
        if (m_board->inStep() || !m_queue.isEmpty()) m_queue << std::pair{0, m};
        else guestApply(m);
    } else if (t == QLatin1String("people")) {
        m_everyone = m.value("list").toArray().toVariantList();
        emit peopleChanged();
    } else if (t == QLatin1String("name")) {
        // The host decides one's name on the board
        const QString n = cleanPersonName(m.value("name").toString());
        if (!n.isEmpty()) m_myName = n;
        emit stateChanged();
        emit peopleChanged();
    } else if (t == QLatin1String("role")) {
        m_canEdit = m.value("edit").toBool();
        m_canKeep = m.value("keep").toBool();
        m_watermarked = m.value("watermark").toBool();
        m_board->setGuest(true, m_canKeep);
        m_board->setReadOnly(!m_canEdit);
        emit stateChanged();
        emit leaderChanged();   // who may lead
    } else if (t == QLatin1String("pointers")) {
        for (const QJsonValue &v : m.value("list").toArray()) {
            const QJsonObject p = v.toObject();
            const int from = p.value("from").toInt(-1);
            if (from < 0 || from == m_myPeer) continue;
            const QPointF at(p.value("x").toDouble(), p.value("y").toDouble());
            if (p.value("gone").toBool() || !std::isfinite(at.x()) || !std::isfinite(at.y())) m_pointers.remove(from);
            else m_pointers.insert(from, {at, pageIn(p)});
        }
        emit pointersChanged();
    } else if (t == QLatin1String("bot")) {
        const int from = m.value("from").toInt(-1);
        if (from < 0 || from == m_myPeer) return;
        if (m.value("gone").toBool()) {
            m_bots.remove(from);
        } else {
            m_bots.insert(from, m);
        }
        emit botsChanged();
    } else if (t == QLatin1String("lead")) {
        setLeader(m.value("from").toInt(-1), cleanPersonName(m.value("name").toString()));
    } else if (t == QLatin1String("view")) {
        const QRectF r = areaOf(m);
        if (m.value("from").toInt(-1) != m_leader || leading() || r.isEmpty()) return;
        m_leaderView = r;
        m_leaderPage = pageIn(m);
        emit leaderViewChanged();
    } else if (t == QLatin1String("end")) {
        const QString why = m.value("why").toString();
        endAsGuest(why == QLatin1String("removed") ? tr("%1 took you off the board.").arg(m_hostName)
                   : why == QLatin1String("closed") ? tr("%1 closed Whiteboard, so sharing stopped.").arg(m_hostName)
                   : why == QLatin1String("time")   ? tr("%1's sharing time ran out, as their organization sets.").arg(m_hostName)
                                                    : tr("%1 stopped sharing.").arg(m_hostName));
    }
}

// A change in the host's order. One's own comes back too: put again, it lands
// where the host has it, with the stamps it had, so undo still knows it.
// Whatever one's own changes still on the way touch is left alone; they come
// after it, and win.
void Share::guestApply(const QJsonObject &m)
{
    const QJsonObject change = m.value("change").toObject();
    const int seq = m.value("seq").toInt();
    const bool mine = m.value("from").toInt() == m_myPeer && m_pending.contains(seq);
    QHash<int, quint64> keep;
    QSet<int> skip;
    if (mine) keep = m_pending.take(seq).stamps;
    for (auto it = m_pending.cbegin(); it != m_pending.cend(); ++it)
        if (!mine || it.key() > seq) skip.unite(it->ids);
    if (skip.isEmpty()) {
        m_board->applyChange(change, keep);
        return;
    }
    QJsonObject c = change;
    QJsonArray set, remove;
    for (const QJsonValue &v : change.value("set").toArray())
        if (!skip.contains(v.toObject().value("id").toInt())) set.append(v);
    for (const QJsonValue &v : change.value("remove").toArray())
        if (!skip.contains(v.toInt())) remove.append(v);
    c.insert("set", set);
    c.insert("remove", remove);
    m_board->applyChange(c, keep);
}

void Share::leave()
{
    if (m_socket && (m_joined || m_waitingForHost)) {
        send(m_socket, {{"t", "bye"}});
        m_socket->flush();
    }
    endAsGuest(QString());
}

// The proof the host asked for: this computer's signature, and the certificate's if there is one
void Share::sendProof(const Identity::Signed &cert)
{
    QJsonObject proof{{"t", "proof"}, {"sig", QString::fromLatin1(m_proofSig.toBase64())}};
    if (!cert.chain.isEmpty()) {
        QJsonArray chain;
        for (const QByteArray &der : cert.chain) chain.append(QString::fromLatin1(der.toBase64()));
        proof.insert("chain", chain);
        proof.insert("certSig", QString::fromLatin1(cert.signature.toBase64()));
    }
    m_proofMessage.clear();
    m_proofSig.clear();
    m_proofCas.clear();
    m_certAsks.clear();
    m_certLabel.clear();
    m_certAuthority.clear();
    m_certProblem.clear();
    if (m_socket) send(m_socket, proof);
    emit stateChanged();
}

// The certificate needs its password or PIN: the Join sheet asks, while the connection waits
void Share::askForCertificate(const Identity::Signed &cert)
{
    m_certAsks = cert.needs;
    m_certLabel = cert.what;
    for (const QByteArray &der : std::as_const(m_proofCas)) {
        const QSslCertificate ca(der, QSsl::Der);
        m_certAuthority = ca.subjectInfo(QSslCertificate::CommonName).value(0);
        if (m_certAuthority.isEmpty()) m_certAuthority = ca.subjectInfo(QSslCertificate::Organization).value(0);
        if (!m_certAuthority.isEmpty()) break;
    }
    const bool pin = cert.needs == QLatin1String("pin");
    const bool last = cert.warning == QLatin1String("last"), low = cert.warning == QLatin1String("low");
    m_certProblem = last ? (cert.wrong ? tr("That PIN isn't right. One more wrong PIN locks the card.") : tr("One more wrong PIN locks the card."))
                  : low  ? (cert.wrong ? tr("That PIN isn't right, and few tries are left before the card locks.")
                                       : tr("Few tries are left before the card locks."))
                  : cert.wrong ? (pin ? tr("That PIN isn't right.") : tr("That password isn't right."))
                               : QString();
    emit stateChanged();
}

void Share::unlockCertificate(const QString &secret)
{
    if (m_certAsks.isEmpty() || !m_socket) return;
    QByteArray typed = secret.toUtf8();
    const Identity::Signed cert = Identity::signWithCertificate(m_proofMessage, m_proofCas, typed);
    typed.fill('\0');   // used for that signature, never kept
    if (!cert.needs.isEmpty()) {
        askForCertificate(cert);
    } else if (cert.chain.isEmpty() && !cert.error.isEmpty()) {
        // (a locked card, say) the person decides: try again, or join without it
        m_certProblem = tr("Your certificate can't be used: %1.").arg(cert.error);
        emit stateChanged();
    } else {
        sendProof(cert);
    }
}

void Share::joinWithoutCertificate()
{
    if (m_certAsks.isEmpty() || !m_socket) return;
    sendProof({});
}

void Share::endAsGuest(const QString &why)
{
    m_connectTimer->stop();
    if (QSslSocket *s = m_socket) {
        m_socket = nullptr;
        s->disconnect(this);
        connect(s, &QSslSocket::disconnected, s, &QObject::deleteLater);
        s->disconnectFromHost();
        QTimer::singleShot(3000, s, [s] {
            s->abort();
            s->deleteLater();
        });
    }
    m_queue.clear();
    m_pending.clear();
    m_everyone.clear();
    m_addresses.clear();
    m_waitingForHost = false;
    const bool wasJoined = m_joined;
    m_joined = false;
    if (wasJoined) {
        // The board leaves this computer: only a copy the host allowed stays, until dismissed
        m_copy = m_canKeep ? m_board->toJson() : QByteArray();
        m_board->setShared(false);
        m_board->setReadOnly(false);
        m_board->startNew();
        m_board->setGuest(false);
    }
    m_canEdit = m_canKeep = false;
    m_watermarked = false;
    m_myCode.clear();
    m_proofMessage.clear();
    m_proofSig.clear();
    m_proofCas.clear();
    m_certAsks.clear();
    m_certLabel.clear();
    m_certAuthority.clear();
    m_certProblem.clear();
    m_key.clear();
    m_session.clear();
    clearLive();
    setState(why.isEmpty() ? QStringLiteral("off") : QStringLiteral("ended"), why);
    emit peopleChanged();
    if (wasJoined) emit left();
}

QString Share::keepCopy()
{
    if (m_copy.isEmpty()) return {};
    Board copy;
    if (!copy.fromJson(m_copy, nullptr)) return {};
    const QString name = tr("%1 (from %2)").arg(copy.name(), m_hostName);
    QDir().mkpath(Board::boardsFolder());
    const QString path = Board::uniquePath(Board::boardsFolder(), name, Board::extension());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(m_copy) < 0 || !f.commit()) return {};
    m_copy.clear();
    emit stateChanged();
    return path;
}

void Share::dismiss()
{
    m_copy.clear();
    if (m_state == QLatin1String("ended") || (!active() && !m_why.isEmpty())) setState(QStringLiteral("off"));
}

// ---- both ------------------------------------------------------------------------

// A step of one's own (Board::stepped): the host sends it to everyone; a guest
// to the host, which sends it back in its place among everyone's
void Share::localStep(const QJsonObject &change)
{
    if (hosting()) {
        broadcast({{"t", "change"}, {"from", 0}, {"change", without(change, "stamps")}});
    } else if (m_joined && m_canEdit && m_socket) {
        Pending p;
        const QJsonObject stamps = change.value("stamps").toObject();
        for (auto it = stamps.begin(); it != stamps.end(); ++it) {
            p.stamps.insert(it.key().toInt(), it.value().toString().toULongLong());
            p.ids.insert(it.key().toInt());
        }
        for (const QJsonValue &v : change.value("remove").toArray()) p.ids.insert(v.toInt());
        const int seq = ++m_seq;
        m_pending.insert(seq, p);
        send(m_socket, {{"t", "change"}, {"seq", seq}, {"change", without(change, "stamps")}});
    }
}

// The step is over: what came in meanwhile, and whoever was let in meanwhile
void Share::flushQueue()
{
    while (!m_queue.isEmpty() && !m_board->inStep()) {
        const auto [from, m] = m_queue.takeFirst();
        if (hosting()) {
            if (m_peers.contains(from)) hostApply(from, m);
        } else if (m_joined) {
            guestApply(m);
        }
    }
    while (!m_toWelcome.isEmpty() && !m_board->inStep()) welcome(m_toWelcome.takeFirst());
}

// ---- pointers and Follow me ------------------------------------------------------

QString Share::colourOf(int peer)
{
    // Dark enough for white words on them, and apart from one another
    static const char *const colours[] = {"#2563EB", "#DC2626", "#15803D", "#B45309", "#7C3AED", "#0E7490", "#BE185D", "#4D7C0F"};
    return QString::fromLatin1(colours[std::abs(peer) % 8]);
}

QVariantList Share::present() const
{
    QVariantList out;
    if (hosting()) {
        out << QVariantMap{{"peer", 0}, {"name", m_myName}, {"colour", colourOf(0)}, {"host", true}, {"me", true}};
        for (auto it = m_peers.cbegin(); it != m_peers.cend(); ++it)
            if (it->greeted && !it->waiting)
                out << QVariantMap{{"peer", it.key()}, {"name", it->name}, {"colour", colourOf(it.key())}, {"host", false}, {"me", false}};
    } else if (isGuest()) {
        for (const QVariant &v : m_everyone) {
            QVariantMap p = v.toMap();
            const bool host = p.value("host").toBool();
            const int peer = host ? 0 : p.value("peer").toInt();
            p.insert("peer", peer);
            p.insert("host", host);
            p.insert("me", !host && peer == m_myPeer);
            p.insert("colour", colourOf(peer));
            out << p;
        }
    }
    return out;
}

QVariantMap Share::pointers() const
{
    QVariantMap out;
    const int me = myPeer();
    for (auto it = m_pointers.cbegin(); it != m_pointers.cend(); ++it)
        if (it.key() != me) out.insert(QString::number(it.key()), QVariantMap{{"x", it->at.x()}, {"y", it->at.y()}, {"page", it->page}});
    return out;
}

QString Share::leaderName() const
{
    return m_leader < 0 ? QString() : m_leaderName;
}

void Share::movePointer(qreal x, qreal y)
{
    if (!hosting() && !isGuest()) return;
    if (!std::isfinite(x) || !std::isfinite(y)) return;
    const Spot at{QPointF(std::round(x * 10) / 10, std::round(y * 10) / 10), m_board->page()};
    if (hosting()) {
        if (const auto it = m_pointers.constFind(0); it != m_pointers.cend() && *it == at) return;
        m_pointers.insert(0, at);
        m_movedPointers.insert(0);
    } else {
        if (m_myPointerShown && m_myPointer == at) return;
        m_myPointer = at;
        m_myPointerShown = true;
        m_myPointerMoved = true;
    }
    soon();
}

void Share::hidePointer()
{
    if (hosting()) {
        if (!m_pointers.remove(0)) return;
        m_movedPointers.insert(0);
    } else if (isGuest()) {
        if (!m_myPointerShown) return;
        m_myPointerShown = false;
        m_myPointerMoved = true;
    } else {
        return;
    }
    soon();
}

void Share::moveView(const QRectF &a)
{
    if (a.isEmpty() || !std::isfinite(a.x()) || !std::isfinite(a.y()) || !std::isfinite(a.width()) || !std::isfinite(a.height())) return;
    if (a == m_myView && m_board->page() == m_myPage) return;
    m_myView = a;
    m_myPage = m_board->page();
    if (leading()) {
        m_viewMoved = true;
        soon();
    }
}

void Share::lead()
{
    if (!mayLead() || leading()) return;
    if (hosting()) setLeader(0, m_myName);
    else if (m_socket) send(m_socket, {{"t", "lead"}, {"on", true}});
}

void Share::stopLeading()
{
    if (hosting()) {
        if (m_leader >= 0) setLeader(-1);
    } else if (leading() && m_socket) {
        send(m_socket, {{"t", "lead"}, {"on", false}});
    }
}

void Share::setFollowing(bool on)
{
    if (on && (m_leader < 0 || leading())) return;
    if (m_following == on) return;
    m_following = on;
    emit leaderChanged();
}

// Someone leads (the host decides, and tells everyone), or no one
void Share::setLeader(int peer, const QString &name)
{
    if (peer < 0) peer = -1;
    const bool changed = peer != m_leader;
    m_leader = peer;
    m_leaderName = peer < 0 ? QString() : name;
    if (changed) {
        m_leaderView = QRectF();
        m_leaderPage = 0;
        m_following = peer >= 0 && peer != myPeer();   // when someone starts leading, everyone follows
    }
    if (hosting()) broadcast({{"t", "lead"}, {"from", peer}, {"name", m_leaderName}});
    if (leading() && !m_myView.isEmpty()) {
        m_viewMoved = true;   // the followers see what one sees, straight away
        soon();
    }
    emit leaderChanged();
    if (changed) emit leaderViewChanged();
}

void Share::soon()
{
    if (!m_liveTimer->isActive()) m_liveTimer->start();
}

void Share::flushLive()
{
    if (hosting()) {
        if (!m_movedPointers.isEmpty()) {
            QJsonArray list;
            for (int p : std::as_const(m_movedPointers)) {
                const auto it = m_pointers.constFind(p);
                if (it == m_pointers.cend()) list.append(QJsonObject{{"from", p}, {"gone", true}});
                else list.append(QJsonObject{{"from", p}, {"x", it->at.x()}, {"y", it->at.y()}, {"page", it->page}});
            }
            m_movedPointers.clear();
            broadcast({{"t", "pointers"}, {"list", list}});
            emit pointersChanged();
        }
        if (m_viewMoved && leading()) {
            QJsonObject v = area(m_myView);
            v.insert("t", "view");
            v.insert("from", 0);
            v.insert("page", m_myPage);
            broadcast(v);
        }
    } else if (m_joined && m_socket) {
        if (m_myPointerMoved)
            send(m_socket, m_myPointerShown ? QJsonObject{{"t", "pointer"}, {"x", m_myPointer.at.x()}, {"y", m_myPointer.at.y()}, {"page", m_myPointer.page}}
                                            : QJsonObject{{"t", "pointer"}, {"gone", true}});
        if (m_viewMoved && leading()) {
            QJsonObject v = area(m_myView);
            v.insert("t", "view");
            v.insert("page", m_myPage);
            send(m_socket, v);
        }
    }
    m_myPointerMoved = false;
    m_viewMoved = false;
}

QVariantMap Share::bots() const
{
    QVariantMap out;
    for (auto it = m_bots.cbegin(); it != m_bots.cend(); ++it) {
        const QJsonObject &b = it.value();
        out.insert(QString::number(it.key()), QVariantMap{{"name", cleanPersonName(b.value("name").toString()).left(40)},
                                                          {"x", b.value("x").toDouble()}, {"y", b.value("y").toDouble()},
                                                          {"page", pageIn(b)}, {"ids", b.value("ids").toArray().toVariantList()},
                                                          {"colour", colourOf(it.key())}});
    }
    return out;
}

void Share::showBot(const QVariantMap &bot)
{
    if (!active() || (!hosting() && !isGuest())) return;
    QJsonObject m = bot.isEmpty() ? QJsonObject{{"t", "bot"}, {"gone", true}} : QJsonObject::fromVariantMap(bot);
    m.insert("t", "bot");
    if (hosting()) {
        m.insert("from", 0);
        broadcast(m);
    } else if (m_socket) {
        send(m_socket, m);
    }
}

void Share::clearLive()
{
    m_liveTimer->stop();
    if (!m_bots.isEmpty()) {
        m_bots.clear();
        emit botsChanged();
    }
    m_pointers.clear();
    m_movedPointers.clear();
    m_myPointerShown = m_myPointerMoved = false;
    m_leader = -1;
    m_leaderName.clear();
    m_following = false;
    m_leaderView = m_myView = QRectF();
    m_leaderPage = m_myPage = 0;
    m_viewMoved = false;
    emit pointersChanged();
    emit leaderChanged();
    emit leaderViewChanged();
}

QJsonObject Share::area(const QRectF &r)
{
    auto round = [](qreal v) { return std::round(v * 10) / 10; };
    return {{"x", round(r.x())}, {"y", round(r.y())}, {"w", round(r.width())}, {"h", round(r.height())}};
}

int Share::pageIn(const QJsonObject &m)
{
    return std::max(0, m.value("page").toInt());
}

QRectF Share::areaOf(const QJsonObject &m)
{
    const qreal x = m.value("x").toDouble(), y = m.value("y").toDouble(), w = m.value("w").toDouble(), h = m.value("h").toDouble();
    constexpr qreal far = 1e8;
    if (!std::isfinite(x) || !std::isfinite(y) || !(w > 0.01) || !(h > 0.01) || std::abs(x) > far || std::abs(y) > far || w > far || h > far) return {};
    return QRectF(x, y, w, h);
}

// ---- the organization's settings ---------------------------------------------------

// They changed (a new profile, a changed file) while sharing: what they no
// longer allow stops now
void Share::policyChanged()
{
    const Policy *policy = Policy::instance();
    if (hosting()) {
        if (!policy->allowSharing()) {
            stopBecause(QStringLiteral("stopped"));
            emit notice(tr("Your organization turned off sharing, so it stopped."));
            return;
        }
        if (policy->guestsEditFixed()) setGuestsEdit(policy->guestsCanEdit());
        if (policy->guestsKeepFixed()) setGuestsKeep(policy->guestsCanKeepCopy());
        // A forced watermark, now on for everyone there
        broadcast({{"t", "role"}, {"edit", m_guestsEdit}, {"keep", m_guestsKeep}, {"watermark", guestsWatermark()}});
        const QList<int> peers = m_peers.keys();
        for (int p : peers) {
            const QSslSocket *s = m_peers.value(p).socket;
            if (s && !policy->allows(s->peerAddress())) dropPeer(p, {{"t", "end"}, {"why", "removed"}});
        }
    } else if (active() && !policy->allowJoining()) {
        const QString host = m_hostName;
        leave();
        emit notice(host.isEmpty() ? tr("Your organization turned off joining shared boards.")
                                   : tr("Your organization turned off joining shared boards, so you left %1's board.").arg(host));
        return;
    }
    emit stateChanged();
}
}
