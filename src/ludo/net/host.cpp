// SPDX-License-Identifier: GPL-3.0-or-later
#include "host.h"
#include "../engine/match.h"
#include "identity.h"

#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QSslSocket>

namespace ludo
{
namespace
{
qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }
constexpr int kLinks = 8;            // Zirah computers linked at once
constexpr int kLinkQuietMs = 15000;  // a link that says nothing this long has dropped
constexpr int kHandshakeMs = 10000;
constexpr int kSaysKept = 8;

QByteArray token()
{
    quint32 raw[4];
    QRandomGenerator::system()->fillRange(raw);
    return QByteArray(reinterpret_cast<const char *>(raw), sizeof raw).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

QString idText()
{
    quint32 raw[2];
    QRandomGenerator::system()->fillRange(raw);
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(raw), sizeof raw).toHex());
}

bool running(const Match *m) { return m->phase() == QLatin1String("roll") || m->phase() == QLatin1String("move") || m->phase() == QLatin1String("pass"); }
} // namespace

class Host::Listener : public QTcpServer
{
public:
    using QTcpServer::QTcpServer;

protected:
    void incomingConnection(qintptr fd) override
    {
        auto *s = new QSslSocket(this);
        if (s->setSocketDescriptor(fd)) addPendingConnection(s);
        else delete s;
    }
};

struct Host::Conn
{
    quint64 id = 0;
    QSslSocket *socket = nullptr;
    QHostAddress peer;
    enum Kind { Sniff, Tls, Link, Http, Poll, Done } kind = Sniff;
    HttpReader http;
    FrameReader frames;
    quint64 visitor = 0;
    qint64 deadline = 0;     // dropped (or a poll answered) by then
    qint64 heard = 0;        // a link's last message
    QList<qint64> messages;  // a link's recent messages
};

Host::Host(Match *match, Identity *identity, QObject *parent)
    : QObject(parent)
    , m_match(match)
    , m_identity(identity)
{
    m_code = newCodeWord();
    m_gameId = idText();
    m_push.setSingleShot(true);
    connect(&m_push, &QTimer::timeout, this, &Host::push);
    connect(m_match, &Match::changed, this, &Host::pushSoon);
    connect(&m_phones, &QTimer::timeout, this, &Host::checkPhones);
    m_phones.start(1000);
}

Host::~Host()
{
    const QSignalBlocker quiet(this);
    close();
}

QString Host::open(const QHostAddress &address, quint16 port)
{
    if (m_server) {
        if (m_server->isListening()) return {};
        delete m_server;
        m_server = nullptr;
    }
    auto *server = new Listener(this);
    server->setMaxPendingConnections(m_limits.connections);
    if (!server->listen(address, port)) {
        const QString why = server->errorString();
        delete server;
        return why;
    }
    m_server = server;
    m_address = address;
    m_port = server->serverPort();
    const QByteArray host = address.toString().toLatin1();
    m_host = (address.protocol() == QAbstractSocket::IPv6Protocol ? '[' + host + ']' : host) + ':' + QByteArray::number(m_port);
    connect(server, &QTcpServer::pendingConnectionAvailable, this, &Host::accept);
    return {};
}

bool Host::listening() const { return m_server && m_server->isListening(); }

void Host::shut()
{
    if (!m_server) return;
    m_server->close();
    m_server->deleteLater();
    m_server = nullptr;
    answerPolls(true);   // phones hear it now; their next ask finds the door shut
}

void Host::close()
{
    shut();
    for (Conn *c : m_conns.values()) {
        if (c->kind == Conn::Link) {
            c->socket->write(frame({{"t", "closed"}}));
            c->socket->disconnectFromHost();
            c->kind = Conn::Done;
            c->deadline = nowMs() + 2000;
        } else {
            drop(c);
        }
    }
    if (!m_visitors.isEmpty()) {
        m_visitors.clear();
        emit visitorsChanged();
    }
}

void Host::setLetting(bool on)
{
    if (m_letting == on) return;
    m_letting = on;
    pushSoon();
}

QString Host::address() const { return QString::fromLatin1(m_host); }
QString Host::pageUrl() const { return m_host.isEmpty() ? QString() : QStringLiteral("http://%1/#%2").arg(QString::fromLatin1(m_host), m_code); }
QString Host::fingerprint() const { return m_identity ? m_identity->fingerprint() : QString(); }

bool Host::pickable(int colour) const
{
    if (colour < 0 || colour >= kColours || m_match->phase() != QLatin1String("waiting")) return false;
    const Seat s = m_match->seat(colour);
    if (!((s.nearby() && !s.filled) || s.computer())) return false;
    for (const Visitor &v : m_visitors)
        if (v.status == QLatin1String("asking") && v.wants == colour) return false;
    return true;
}

QString Host::seatState(int colour) const
{
    const Seat s = m_match->seat(colour);
    if (!s.playing()) return QStringLiteral("empty");
    if (s.computer()) return m_match->phase() == QLatin1String("waiting") && pickable(colour) ? QStringLiteral("computer") : QStringLiteral("cpu");
    if (s.nearby() && !s.filled) {
        for (const Visitor &v : m_visitors)
            if (v.status == QLatin1String("asking") && v.wants == colour) return QStringLiteral("asked");
        return QStringLiteral("free");
    }
    return QStringLiteral("taken");
}

QJsonObject Host::game() const
{
    int open = 0;
    for (int c = 0; c < kColours; ++c) open += pickable(c) && m_match->seat(c).nearby();
    return {{"id", m_gameId}, {"name", m_hostName}, {"device", m_device}, {"kind", kindName(m_match->rules())}, {"open", open},
            {"started", m_match->phase() != QLatin1String("waiting")}, {"port", m_port}, {"fp", fingerprint()}};
}

QJsonObject Host::room() const
{
    QJsonArray seats;
    for (int c = 0; c < kColours; ++c) {
        const Seat s = m_match->seat(c);
        seats.append(QJsonObject{{"state", seatState(c)}, {"name", s.filled || s.kind == QLatin1String("you") || s.kind == QLatin1String("here") ? s.name : QString()}});
    }
    return {{"name", m_hostName}, {"device", m_device}, {"rules", rulesJson(m_match->rules())}, {"seats", seats},
            {"started", m_match->phase() != QLatin1String("waiting")}, {"letting", m_letting && listening()}};
}

QList<Visitor> Host::visitors() const
{
    QList<Visitor> out = m_visitors.values();
    std::sort(out.begin(), out.end(), [](const Visitor &a, const Visitor &b) { return a.id < b.id; });
    return out;
}

int Host::phonesIn() const
{
    int n = 0;
    for (const Visitor &v : m_visitors) n += v.via == QLatin1String("phone") && v.status == QLatin1String("in");
    return n;
}

Visitor *Host::byKey(const QByteArray &key, const QString &via)
{
    if (key.isEmpty()) return nullptr;
    for (Visitor &v : m_visitors)
        if (v.via == via && v.key == key) return &v;
    return nullptr;
}

// ---- connections ---------------------------------------------------------------

bool Host::tooMany(const QHostAddress &peer)
{
    const qint64 now = nowMs();
    QList<qint64> &times = m_recent[peer];
    while (!times.isEmpty() && now - times.first() > 60000) times.removeFirst();
    times.append(now);
    return times.size() > m_limits.perMinute;
}

void Host::miss(const QHostAddress &peer)
{
    if (++m_misses[peer] >= m_limits.misses) m_shut.insert(peer);
}

void Host::accept()
{
    while (m_server && m_server->hasPendingConnections()) {
        auto *s = qobject_cast<QSslSocket *>(m_server->nextPendingConnection());
        if (!s) continue;
        s->setParent(this);
        const QHostAddress peer = s->peerAddress();
        int fromPeer = 0;
        for (const Conn *c : std::as_const(m_conns)) fromPeer += c->peer == peer;
        if (m_shut.contains(peer) || m_conns.size() >= m_limits.connections || fromPeer >= m_limits.perAddress) {
            s->abort();
            s->deleteLater();
            continue;
        }
        auto *c = new Conn;
        c->id = m_nextConn++;
        c->socket = s;
        c->peer = peer;
        c->deadline = nowMs() + m_limits.idleMs;
        m_conns.insert(c->id, c);
        const quint64 id = c->id;
        connect(s, &QSslSocket::readyRead, this, [this, id] {
            Conn *c = m_conns.value(id);
            if (!c) return;
            switch (c->kind) {
            case Conn::Sniff: sniff(c); break;
            case Conn::Link: readTls(c); break;
            case Conn::Http: readHttp(c); break;
            default: c->socket->readAll(); break;   // a phone's poll says nothing more
            }
        });
        connect(s, &QSslSocket::disconnected, this, [this, id] {
            if (Conn *c = m_conns.value(id)) drop(c);
        });
        connect(s, &QSslSocket::errorOccurred, this, [this, id](QAbstractSocket::SocketError e) {
            Conn *c = m_conns.value(id);
            if (c && e != QAbstractSocket::RemoteHostClosedError) drop(c);
        });
        if (s->bytesAvailable()) sniff(c);
    }
}

// TLS starts with a handshake record (22); anything else is a browser
void Host::sniff(Conn *c)
{
    char first = 0;
    if (c->socket->peek(&first, 1) != 1) return;
    if (first == 0x16) startTls(c);
    else {
        c->kind = Conn::Http;
        readHttp(c);
    }
}

void Host::startTls(Conn *c)
{
    int links = 0;
    for (const Conn *o : std::as_const(m_conns)) links += o->kind == Conn::Tls || o->kind == Conn::Link;
    if (links >= kLinks || !m_identity) {
        drop(c);
        return;
    }
    c->kind = Conn::Tls;
    c->deadline = nowMs() + kHandshakeMs;
    const quint64 id = c->id;
    connect(c->socket, &QSslSocket::encrypted, this, [this, id] {
        Conn *c = m_conns.value(id);
        if (!c) return;
        c->kind = Conn::Link;
        c->heard = nowMs();
        c->deadline = 0;
        c->socket->write(frame({{"t", "room"}, {"room", room()}, {"v", kVersion}}));
        if (c->socket->bytesAvailable()) readTls(c);
    });
    c->socket->setSslConfiguration(m_identity->serverConfig());
    c->socket->startServerEncryption();
}

void Host::readTls(Conn *c)
{
    const quint64 id = c->id;
    const QList<QJsonObject> messages = c->frames.feed(c->socket->readAll());
    if (c->frames.failed()) {
        drop(c);
        return;
    }
    const qint64 now = nowMs();
    for (const QJsonObject &m : messages) {
        c = m_conns.value(id);
        if (!c) return;
        c->heard = now;
        while (!c->messages.isEmpty() && now - c->messages.first() > 10000) c->messages.removeFirst();
        c->messages.append(now);
        if (c->messages.size() > 60) {   // nobody plays that fast
            drop(c);
            return;
        }
        handle(c, m);
    }
}

void Host::handle(Conn *c, const QJsonObject &m)
{
    const QString t = m.value(QLatin1String("t")).toString();
    if (t == QLatin1String("ping") || t == QLatin1String("pong")) return;
    if (t == QLatin1String("hello")) {
        if (c->visitor) return;   // once per link
        const QString fp = Identity::fingerprintOf(c->socket->peerCertificate());
        Visitor *known = byKey(fp.toLatin1(), QStringLiteral("zirah"));
        Visitor fresh;
        Visitor *v = known ? known : &fresh;
        if (!known) {
            fresh.via = QStringLiteral("zirah");
            fresh.key = fp.isEmpty() ? token() : fp.toLatin1();
        }
        bool reclaimed = false;
        const QString why = hello(v, m, c->peer, &reclaimed);
        if (!why.isEmpty()) {
            if (why == QLatin1String("code")) miss(c->peer);
            c->socket->write(frame({{"t", "no"}, {"why", why}}));
            c->socket->disconnectFromHost();
            c->kind = Conn::Done;
            c->deadline = nowMs() + 2000;
            return;
        }
        if (!known) {
            fresh.id = m_nextVisitor++;
            m_visitors.insert(fresh.id, fresh);
            v = &m_visitors[fresh.id];
        }
        if (v->socket && v->socket != c->socket) v->socket->abort();   // an old link of the same computer
        v->socket = c->socket;
        c->visitor = v->id;
        if (v->status == QLatin1String("in")) {
            c->socket->write(frame({{"t", "in"}, {"you", v->colour}}));
            if (running(m_match)) m_match->setConnected(v->colour, true);
        } else {
            c->socket->write(frame({{"t", "asking"}}));
            emit asked(v->name, v->wants);
        }
        emit visitorsChanged();
        pushSoon();
        return;
    }
    Visitor *v = m_visitors.contains(c->visitor) ? &m_visitors[c->visitor] : nullptr;
    if (!v) return;
    if (t == QLatin1String("bye")) {
        act(v, QStringLiteral("leave"), -1, {});
        c->socket->disconnectFromHost();
        return;
    }
    act(v, t, m.value(QLatin1String("piece")).toInt(-1), m.value(QLatin1String("r")).toString(), m.value(QLatin1String("roll")).toInt(-1),
        m.value(QLatin1String("left")).toInt(-1));
}

// Someone asks for a seat (or comes back to theirs): "" or why not
QString Host::hello(Visitor *v, const QJsonObject &m, const QHostAddress &peer, bool *reclaimed)
{
    *reclaimed = false;
    if (v->status == QLatin1String("in")) {
        *reclaimed = true;   // the same computer or browser: its seat, pieces and all
        return {};
    }
    if (v->status == QLatin1String("asking")) return {};
    if (m_match->phase() != QLatin1String("waiting")) return QStringLiteral("started");
    if (!m_letting) return QStringLiteral("closed");
    const QString code = m.value(QLatin1String("code")).toString();
    if (v->via == QLatin1String("phone") || !code.isEmpty())
        if (!sameText(code, m_code)) return QStringLiteral("code");
    const QString name = cleanName(m.value(QLatin1String("name")).toString());
    if (name.isEmpty()) return QStringLiteral("name");
    const int seat = m.value(QLatin1String("seat")).toInt(-1);
    if (!pickable(seat)) return QStringLiteral("taken");
    int count = 0;
    for (const Visitor &o : std::as_const(m_visitors)) count += o.status != QLatin1String("no");
    if (count >= m_limits.visitors) return QStringLiteral("full");
    v->name = name;
    v->wants = seat;
    v->status = QStringLiteral("asking");
    v->why.clear();
    v->address = peer.toString();
    if (v->via == QLatin1String("zirah")) v->device = cleanName(m.value(QLatin1String("device")).toString());
    v->seen = nowMs();
    return {};
}

void Host::answer(quint64 id, bool yes)
{
    if (!m_visitors.contains(id)) return;
    Visitor &v = m_visitors[id];
    if (v.status != QLatin1String("asking")) return;
    const int c = v.wants;
    v.status.clear();   // (so pickable() doesn't count this ask against its own seat)
    if (yes && pickable(c)) {
        Seat s = m_match->seat(c);
        s.kind = QStringLiteral("nearby");
        s.filled = true;
        s.name = v.name;
        s.via = v.via;
        s.device = v.device;
        s.connected = true;
        v.status = QStringLiteral("in");
        v.colour = c;
        m_match->setSeat(c, s);
        if (v.socket) v.socket->write(frame({{"t", "in"}, {"you", c}}));
        // Anyone else who asked for that seat hears it's gone
        for (Visitor &o : m_visitors) {
            if (o.id == id || o.status != QLatin1String("asking") || o.wants != c) continue;
            o.status = QStringLiteral("no");
            o.why = QStringLiteral("taken");
            if (o.socket) {
                o.socket->write(frame({{"t", "no"}, {"why", "taken"}}));
                o.socket->disconnectFromHost();
            }
        }
    } else {
        v.status = QStringLiteral("no");
        v.why = yes ? QStringLiteral("taken") : QStringLiteral("host");
        if (v.socket) {
            v.socket->write(frame({{"t", "no"}, {"why", v.why}}));
            v.socket->disconnectFromHost();
        }
    }
    emit visitorsChanged();
    pushSoon();
}

void Host::act(Visitor *v, const QString &a, int piece, const QString &reaction, int roll, int left)
{
    if (v->status != QLatin1String("in") || v->colour < 0) {
        if (a == QLatin1String("leave") && v->status == QLatin1String("asking")) {
            m_visitors.remove(v->id);
            emit visitorsChanged();
            pushSoon();
        }
        return;
    }
    const int colour = v->colour;
    if (a == QLatin1String("back")) m_match->setHanded(colour, false);   // the computer played for them: theirs again
    else if (a == QLatin1String("roll")) m_match->roll(colour);
    else if (a == QLatin1String("move")) m_match->move(colour, piece, roll, left);
    else if (a == QLatin1String("say")) {
        const qint64 now = nowMs();
        if (now - v->lastSay < 1500 || !isReaction(reaction)) return;
        v->lastSay = now;
        say(colour, reaction);
    } else if (a == QLatin1String("leave")) {
        if (m_match->phase() == QLatin1String("waiting")) {
            Seat s = m_match->seat(colour);
            s.filled = false;
            s.name.clear();
            s.via.clear();
            s.device.clear();
            m_match->setSeat(colour, s);
            m_visitors.remove(v->id);
            emit visitorsChanged();
        } else if (running(m_match)) {
            m_match->setConnected(colour, false);
        }
        pushSoon();
    }
}

void Host::say(int colour, const QString &reaction)
{
    if (!isReaction(reaction) || colour < 0 || colour >= kColours) return;
    m_says.append(QJsonObject{{"c", colour}, {"r", reaction}, {"n", ++m_saySerial}, {"t", nowMs()}});
    while (m_says.size() > kSaysKept) m_says.removeFirst();
    emit said(colour, reaction);
    pushSoon();
}

void Host::pushSoon()
{
    ++m_version;
    if (!m_push.isActive()) m_push.start(0);
}

void Host::push()
{
    const QJsonObject state = m_match->state(), room = this->room();
    for (Conn *c : std::as_const(m_conns)) {
        if (c->kind != Conn::Link || !m_visitors.contains(c->visitor)) continue;
        const Visitor &v = m_visitors[c->visitor];
        if (v.status == QLatin1String("in"))
            c->socket->write(frame({{"t", "state"}, {"you", v.colour}, {"state", state}, {"says", m_says}, {"host", m_hostName}}));
        else if (v.status == QLatin1String("asking"))
            c->socket->write(frame({{"t", "room"}, {"room", room}, {"v", kVersion}}));
    }
    answerPolls(true);
}

// ---- the phone page --------------------------------------------------------------

void Host::readHttp(Conn *c)
{
    const HttpReader::State st = c->http.feed(c->socket->readAll());
    if (st == HttpReader::More) return;
    if (st == HttpReader::Failed) {
        reply(c, c->http.status(), "text/plain; charset=utf-8", QByteArray());
        return;
    }
    route(c);
}

QByteArray Host::file(const QString &name) const
{
    QFile f(QStringLiteral(":/ludo-phone/") + name);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QJsonObject Host::phoneView(const Visitor *v) const
{
    QJsonObject o{{"v", m_version}, {"status", listening() || v->status == QLatin1String("in") ? v->status : QStringLiteral("closed")},
                  {"why", v->why}, {"you", v->colour}, {"room", room()}, {"says", m_says}, {"host", m_hostName}};
    if (v->status == QLatin1String("in")) o.insert(QStringLiteral("state"), m_match->state());
    if (!listening()) o.insert(QStringLiteral("shut"), true);
    return o;
}

void Host::route(Conn *c)
{
    const HttpRequest &r = c->http.request();
    if (tooMany(c->peer)) {
        replyJson(c, 429, {{"why", "slow"}});
        return;
    }
    // Only a request for this very address: a web page elsewhere that makes
    // the browser call 192.168.x.x:8150 under another name is refused
    if (r.headers.value("host").toLower() != m_host.toLower()) {
        reply(c, 403, "text/plain; charset=utf-8", QByteArray());
        return;
    }
    const bool get = r.method == "GET", post = r.method == "POST";
    static const QHash<QByteArray, QPair<QString, QByteArray>> files{
        {"/", {QStringLiteral("index.html"), "text/html; charset=utf-8"}},
        {"/page.js", {QStringLiteral("page.js"), "text/javascript; charset=utf-8"}},
        {"/page.css", {QStringLiteral("page.css"), "text/css; charset=utf-8"}},
        {"/mark.svg", {QStringLiteral("mark.svg"), "image/svg+xml"}},
    };
    if (get && files.contains(r.path)) {
        const auto f = files.value(r.path);
        reply(c, 200, f.second, file(f.first));
        return;
    }
    if (get && r.path == "/api/room") {
        replyJson(c, 200, room());
        return;
    }
    if (get && r.path == "/api/words") {
        replyJson(c, 200, m_words);
        return;
    }
    const QJsonObject body = post ? QJsonDocument::fromJson(r.body).object() : QJsonObject();
    if (post && r.path == "/api/join") {
        const QByteArray key = body.value(QLatin1String("id")).toString().toLatin1();
        if (Visitor *v = byKey(key, QStringLiteral("phone")); v && v->status != QLatin1String("no")) {
            v->seen = nowMs();
            if (v->status == QLatin1String("in") && running(m_match)) m_match->setConnected(v->colour, true);
            replyJson(c, 200, {{"id", QString::fromLatin1(v->key)}});
            return;
        }
        if (!listening()) {
            replyJson(c, 403, {{"why", "closed"}});
            return;
        }
        Visitor v;
        v.via = QStringLiteral("phone");
        bool reclaimed = false;
        const QString why = hello(&v, body, c->peer, &reclaimed);
        if (!why.isEmpty()) {
            if (why == QLatin1String("code")) miss(c->peer);
            replyJson(c, why == QLatin1String("code") ? 403 : why == QLatin1String("full") ? 429 : 409, {{"why", why}});
            return;
        }
        const QByteArray agent = r.headers.value("user-agent");
        v.device = agent.contains("Mobile") || agent.contains("Android") || agent.contains("iPhone") || agent.contains("iPad") ? QStringLiteral("phone")
                                                                                                                              : QStringLiteral("browser");
        v.id = m_nextVisitor++;
        v.key = token();
        m_visitors.insert(v.id, v);
        replyJson(c, 200, {{"id", QString::fromLatin1(v.key)}});
        emit asked(v.name, v.wants);
        emit visitorsChanged();
        pushSoon();
        return;
    }
    if ((get && r.path == "/api/poll") || (post && r.path == "/api/act")) {
        const QByteArray key = get ? r.param("id") : body.value(QLatin1String("id")).toString().toLatin1();
        Visitor *v = byKey(key, QStringLiteral("phone"));
        if (!v) {
            miss(c->peer);
            replyJson(c, 404, {{"why", "gone"}});
            return;
        }
        v->seen = nowMs();
        if (v->status == QLatin1String("in") && running(m_match) && !m_match->seat(v->colour).connected) m_match->setConnected(v->colour, true);
        if (post) {
            const quint64 id = v->id;
            act(v, body.value(QLatin1String("a")).toString(), body.value(QLatin1String("piece")).toInt(-1), body.value(QLatin1String("r")).toString(),
                body.value(QLatin1String("roll")).toInt(-1), body.value(QLatin1String("left")).toInt(-1));
            replyJson(c, 200, m_visitors.contains(id) ? phoneView(&m_visitors[id]) : QJsonObject{{"status", "left"}});
            return;
        }
        int polls = 0;
        for (const Conn *o : std::as_const(m_conns)) polls += o->kind == Conn::Poll;
        const qint64 since = r.param("v").toLongLong();
        if (since < m_version || polls >= m_limits.pollers || !listening()) {
            replyJson(c, 200, phoneView(v));
            return;
        }
        c->kind = Conn::Poll;
        c->visitor = v->id;
        c->deadline = nowMs() + m_limits.pollMs;
        return;
    }
    miss(c->peer);
    reply(c, (get || post) ? 404 : 405, "text/plain; charset=utf-8", QByteArray());
}

void Host::answerPolls(bool all)
{
    const qint64 now = nowMs();
    for (Conn *c : m_conns.values()) {
        if (c->kind != Conn::Poll || (!all && c->deadline > now)) continue;
        if (m_visitors.contains(c->visitor)) replyJson(c, 200, phoneView(&m_visitors[c->visitor]));
        else replyJson(c, 200, {{"status", "left"}});
    }
}

void Host::reply(Conn *c, int status, const QByteArray &type, const QByteArray &body)
{
    // A phone whose "anything new?" is answered now was there all along (it
    // asked up to pollMs ago, longer than awayMs): it counts as seen now, so
    // the moment before its next ask doesn't look like it dropped off
    if (c->kind == Conn::Poll && m_visitors.contains(c->visitor)) m_visitors[c->visitor].seen = nowMs();
    c->kind = Conn::Done;
    c->deadline = nowMs() + 5000;
    c->socket->write(httpResponse(status, type, body));
    c->socket->disconnectFromHost();
}

void Host::replyJson(Conn *c, int status, const QJsonObject &o)
{
    reply(c, status, "application/json", QJsonDocument(o).toJson(QJsonDocument::Compact));
}

void Host::drop(Conn *c)
{
    if (!m_conns.remove(c->id)) return;
    if (c->kind == Conn::Link) linkGone(c);
    c->socket->disconnect(this);
    c->socket->abort();
    c->socket->deleteLater();
    delete c;
}

void Host::linkGone(Conn *c)
{
    if (!m_visitors.contains(c->visitor)) return;
    Visitor &v = m_visitors[c->visitor];
    if (v.socket != c->socket) return;   // it came back on another link already
    v.socket = nullptr;
    if (v.status == QLatin1String("in")) {
        if (running(m_match)) m_match->setConnected(v.colour, false);
    } else {
        m_visitors.remove(v.id);   // asked, then went: the ask goes too
        emit visitorsChanged();
        pushSoon();
    }
}

// Every second: answer polls that waited long enough, drop what's idle, ping
// the links, and see which phones went quiet
void Host::checkPhones()
{
    const qint64 now = nowMs();
    answerPolls(false);
    const bool ping = ++m_ticks % 4 == 0;   // a link hears the host every 4 s
    for (Conn *c : m_conns.values()) {
        if (c->kind == Conn::Link) {
            if (now - c->heard > kLinkQuietMs) drop(c);
            else if (ping) c->socket->write(frame({{"t", "ping"}}));
        } else if (c->kind != Conn::Poll && c->deadline && c->deadline < now) {
            drop(c);
        }
    }
    QSet<quint64> polling;
    for (const Conn *c : std::as_const(m_conns))
        if (c->kind == Conn::Poll) polling.insert(c->visitor);
    bool changed = false;
    for (auto it = m_visitors.begin(); it != m_visitors.end();) {
        Visitor &v = *it;
        if (v.via != QLatin1String("phone")) {
            if (v.status == QLatin1String("no") && !v.socket) {
                it = m_visitors.erase(it);
                changed = true;
                continue;
            }
            ++it;
            continue;
        }
        const bool here = polling.contains(v.id) || now - v.seen < m_limits.awayMs;
        if (v.status == QLatin1String("in")) {
            if (running(m_match) && m_match->seat(v.colour).connected != here) m_match->setConnected(v.colour, here);
        } else if (!here && now - v.seen > 60000) {   // asked (or was told no), then left
            it = m_visitors.erase(it);
            changed = true;
            continue;
        }
        ++it;
    }
    if (changed) {
        emit visitorsChanged();
        pushSoon();
    }
}
} // namespace ludo
