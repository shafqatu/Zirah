// SPDX-License-Identifier: GPL-3.0-or-later
#include "phonedoor.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrlQuery>

namespace {

constexpr qsizetype kHeadBytes = 16 * 1024;   // request line and headers
constexpr int kHeaderLines = 64;
constexpr qint64 kSmallBody = 4096;           // anything but a page
constexpr qint64 kLocked = 24 + 16;           // a locked page: the nonce in front, the lock's tag
constexpr qint64 kChunk = 256 * 1024;

qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

const char *reasonOf(int status)
{
    switch (status) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 411: return "Length Required";
    case 413: return "Content Too Large";
    case 429: return "Too Many Requests";
    case 431: return "Request Header Fields Too Large";
    case 503: return "Service Unavailable";
    case 507: return "Insufficient Storage";
    default: return "Error";
    }
}

// On every answer: the browser keeps nothing; only this page's own files may
// load, run or be fetched (no inline script, nothing from elsewhere); it can't
// be put in a frame; and it never tells another site its address (the token
// is in it).
const QByteArray kHeaders =
    "Cache-Control: no-store\r\n"
    "Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' blob:; "
    "connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n"
    "X-Content-Type-Options: nosniff\r\n"
    "Referrer-Policy: no-referrer\r\n"
    "X-Frame-Options: DENY\r\n"
    "Cross-Origin-Opener-Policy: same-origin\r\n"
    "Cross-Origin-Resource-Policy: same-origin\r\n"
    "Connection: close\r\n";

// Takes as long whatever matches, so the token can't be found a letter at a time
bool sameBytes(QByteArrayView a, QByteArrayView b)
{
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (qsizetype i = 0; i < a.size(); ++i) diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    return diff == 0;
}

bool tokenChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c && strchr("!#$%&'*+-.^_`|~", c));
}

QByteArray json(const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }

struct Served { const char *file, *type; };
const QHash<QByteArray, Served> &servedFiles()
{
    static const QHash<QByteArray, Served> files{
        {"/phone.js", {"phone.js", "text/javascript; charset=utf-8"}},
        {"/phone.css", {"phone.css", "text/css; charset=utf-8"}},
        {"/nacl-fast.min.js", {"nacl-fast.min.js", "text/javascript; charset=utf-8"}},
        {"/mark.svg", {"mark.svg", "image/svg+xml"}},
    };
    return files;
}

}   // namespace

struct PhoneDoor::Conn
{
    quint64 id = 0;
    QTcpSocket *socket = nullptr;
    QHostAddress peer;
    enum Stage { Head, Body, Poll, Done } stage = Head;
    QByteArray head, method, path, query;
    QHash<QByteArray, QByteArray> headers;   // names in lower case
    qint64 length = 0, got = 0;
    enum Want { Nothing, Hello, Page } want = Nothing;
    QByteArray body;
    QFile *file = nullptr;                   // a page coming in
    int again = 0, after = 0;
    QTimer idle, whole, poll;
};

PhoneDoor::PhoneDoor(QObject *parent) : QObject(parent)
{
    m_expiry.setSingleShot(true);
    connect(&m_expiry, &QTimer::timeout, this, [this] { close(QStringLiteral("time")); });
}

PhoneDoor::~PhoneDoor()
{
    const QSignalBlocker quiet(this);
    close(QString());
    for (quint64 id : m_conns.keys()) drop(id);
}

QString PhoneDoor::url() const
{
    return m_server ? QStringLiteral("http://%1%2").arg(QString::fromLatin1(m_host), QString::fromLatin1(m_base)) : QString();
}

QByteArray PhoneDoor::file(const QString &name) const
{
    QFile f(QStringLiteral(":/phone/") + name);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QString PhoneDoor::open(const QHostAddress &address, const QString &dir, const QString &computerName)
{
    if (m_server) close(QStringLiteral("new"));
    if (address.isNull()) return QStringLiteral("This computer has no address on that network.");
    if (!QFileInfo(dir).isDir()) return QStringLiteral("There’s no folder for the pages.");

    // A random high port: nothing else on the network learns it except from the code
    auto *server = new QTcpServer(this);
    server->setMaxPendingConnections(m_limits.connections);
    quint16 port = 0;
    for (int tries = 0; tries < 32 && !port; ++tries) {
        const auto p = quint16(QRandomGenerator::system()->bounded(40000, 60000));
        if (server->listen(address, p)) port = p;
    }
    if (!port) {
        const QString why = server->errorString();
        delete server;
        return QStringLiteral("Phone scanning couldn’t open a port: %1").arg(why);
    }

    quint32 raw[4];
    QRandomGenerator::system()->fillRange(raw);
    m_token = QByteArray(reinterpret_cast<const char *>(raw), sizeof raw)
                  .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    m_base = "/p/" + m_token;
    const QByteArray host = address.toString().toLatin1();
    m_host = (address.protocol() == QAbstractSocket::IPv6Protocol ? '[' + host + ']' : host) + ':' + QByteArray::number(port);
    m_address = address;
    m_port = port;
    m_dir = dir;
    m_name = computerName;
    m_pages = m_uploading = 0;
    m_notes.clear();
    m_recent.clear();
    m_misses.clear();
    m_shut.clear();
    m_joined.clear();
    m_server = server;
    connect(server, &QTcpServer::newConnection, this, &PhoneDoor::accept);
    m_expires = QDateTime::currentSecsSinceEpoch() + m_limits.openSeconds;
    m_expiry.start(m_limits.openSeconds * 1000);
    return {};
}

void PhoneDoor::close(const QString &why)
{
    if (!m_server) return;
    m_server->close();
    m_server->deleteLater();
    m_server = nullptr;
    m_expiry.stop();
    for (quint64 id : m_conns.keys()) {
        Conn *c = m_conns.value(id);
        if (c->stage == Conn::Poll) sendNotes(c);   // the phone hears it's over
        else if (c->stage != Conn::Done) drop(id);  // and a page half in is dropped
    }
    QDir d(m_dir);
    for (const QString &f : d.entryList({QStringLiteral(".in-*.part")}, QDir::Files | QDir::Hidden)) d.remove(f);
    emit closed(why);
}

void PhoneDoor::accept()
{
    while (m_server && m_server->hasPendingConnections()) {
        QTcpSocket *s = m_server->nextPendingConnection();
        s->setParent(this);   // outlives the server for a moment, to say goodbye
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
        s->setReadBufferSize(kChunk);
        const quint64 id = c->id;
        for (QTimer *t : {&c->idle, &c->whole, &c->poll}) t->setSingleShot(true);
        // Queued: a connection is never deleted from inside its own signal
        connect(&c->idle, &QTimer::timeout, this, [this, id] { drop(id); }, Qt::QueuedConnection);
        connect(&c->whole, &QTimer::timeout, this, [this, id] { drop(id); }, Qt::QueuedConnection);
        connect(&c->poll, &QTimer::timeout, this, [this, id] { if (Conn *c = m_conns.value(id)) sendNotes(c); });
        connect(s, &QTcpSocket::readyRead, this, [this, id] { if (Conn *c = m_conns.value(id)) readFrom(c); });
        connect(s, &QTcpSocket::disconnected, this, [this, id] { drop(id); }, Qt::QueuedConnection);
        c->idle.start(m_limits.idleMs);
        c->whole.start(m_limits.requestMs);
        m_conns.insert(id, c);
        if (s->bytesAvailable()) readFrom(c);
    }
}

void PhoneDoor::drop(quint64 id)
{
    Conn *c = m_conns.take(id);
    if (!c) return;
    if (c->file) {
        c->file->remove();
        delete c->file;
        --m_uploading;
    }
    c->socket->disconnect(this);
    c->socket->abort();
    c->socket->deleteLater();
    delete c;
}

void PhoneDoor::readFrom(Conn *c)
{
    QTcpSocket *s = c->socket;
    switch (c->stage) {
    case Conn::Head: {
        c->idle.start(m_limits.idleMs);
        c->head += s->read(kHeadBytes + 4 - c->head.size());
        const qsizetype end = c->head.indexOf("\r\n\r\n");
        if (end < 0) {
            if (c->head.size() >= kHeadBytes + 4) fail(c, 431, "The request’s headers are too long.");
            return;
        }
        const QByteArray rest = c->head.mid(end + 4);
        c->head.truncate(end);
        readHead(c, rest);
        return;
    }
    case Conn::Body:
        c->idle.start(m_limits.idleMs);
        readBody(c, {});
        return;
    case Conn::Poll:
    case Conn::Done:
        s->skip(s->bytesAvailable());   // nothing more is wanted from it
        return;
    }
}

void PhoneDoor::readHead(Conn *c, const QByteArray &rest)
{
    // Lines end in CRLF and nothing else; no folded headers, no NULs
    QList<QByteArray> lines = c->head.split('\n');
    for (qsizetype i = 0; i < lines.size(); ++i) {
        QByteArray &l = lines[i];
        if (i + 1 < lines.size()) {
            if (!l.endsWith('\r')) return fail(c, 400, "Bad request.");
            l.chop(1);
        }
        if (l.contains('\r') || l.contains('\0')) return fail(c, 400, "Bad request.");
    }
    const QList<QByteArray> first = lines.first().split(' ');
    if (first.size() != 3 || (first[2] != "HTTP/1.1" && first[2] != "HTTP/1.0") || !first[1].startsWith('/'))
        return fail(c, 400, "Bad request.");
    if (lines.size() - 1 > kHeaderLines) return fail(c, 431, "Too many headers.");
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const QByteArray &l = lines[i];
        const qsizetype colon = l.indexOf(':');
        if (colon <= 0) return fail(c, 400, "Bad request.");
        const QByteArray name = l.left(colon).toLower();
        for (char ch : name) if (!tokenChar(ch)) return fail(c, 400, "Bad request.");
        if ((name == "content-length" || name == "host" || name == "transfer-encoding") && c->headers.contains(name))
            return fail(c, 400, "Bad request.");
        c->headers.insert(name, l.mid(colon + 1).trimmed());
    }
    // A body must say its length up front, so a page that's too big is
    // refused before any of it is read
    if (c->headers.contains("transfer-encoding")) return fail(c, 411, "Send it with its length.");
    if (c->headers.contains("content-length")) {
        const QByteArray v = c->headers.value("content-length");
        bool ok = !v.isEmpty() && v.size() <= 15;
        for (char ch : v) ok = ok && ch >= '0' && ch <= '9';
        if (!ok) return fail(c, 400, "Bad request.");
        c->length = v.toLongLong();
    }
    // Only for this address: a web page elsewhere that points a name at this
    // computer (DNS rebinding) is turned away
    if (c->headers.value("host").toLower() != m_host.toLower()) return fail(c, 400, "Wrong address.");
    c->method = first[0];
    const QByteArray target = first[1];
    const qsizetype q = target.indexOf('?');
    c->path = q < 0 ? target : target.left(q);
    c->query = q < 0 ? QByteArray() : target.mid(q + 1);
    if (tooMany(c->peer)) return fail(c, 429, "Too many requests. Wait a moment.", "Retry-After: 10\r\n");
    route(c, rest);
}

bool PhoneDoor::tooMany(const QHostAddress &peer)
{
    QList<qint64> &times = m_recent[peer];
    const qint64 t = nowMs();
    while (!times.isEmpty() && t - times.first() > 60000) times.removeFirst();
    if (times.size() >= m_limits.perMinute) return true;
    times.append(t);
    return false;
}

void PhoneDoor::route(Conn *c, const QByteArray &rest)
{
    // /p/<token>[/…]; the token is compared as a whole, in the same time
    // whatever it is, and nothing in the path is decoded or looked up on disk
    const qsizetype n = m_token.size();
    if (!c->path.startsWith("/p/") || c->path.size() < 3 + n || !sameBytes(QByteArrayView(c->path).sliced(3, n), m_token)
        || (c->path.size() > 3 + n && c->path.at(3 + n) != '/'))
        return miss(c);
    const QByteArray sub = c->path.mid(3 + n);
    const bool get = c->method == "GET", post = c->method == "POST";
    if (post) {
        // Only the page itself sends these
        const QByteArray origin = c->headers.value("origin"), site = c->headers.value("sec-fetch-site");
        if ((!origin.isEmpty() && origin != "http://" + m_host) || (!site.isEmpty() && site != "same-origin"))
            return fail(c, 403, "Not from this page.");
    }
    if (get && c->length > 0) return fail(c, 400, "Bad request.");

    if (sub.isEmpty() || sub == "/") {
        if (!get) return fail(c, 405, "Not like that.", "Allow: GET\r\n");
        QByteArray page = file(QStringLiteral("index.html"));
        page.replace("__BASE__", m_base);
        page.replace("__NAME__", m_name.toHtmlEscaped().toUtf8());
        return respond(c, 200, "text/html; charset=utf-8", page);
    }
    if (const auto it = servedFiles().constFind(sub); it != servedFiles().constEnd()) {
        if (!get) return fail(c, 405, "Not like that.", "Allow: GET\r\n");
        return respond(c, 200, it->type, file(QString::fromLatin1(it->file)));
    }
    if (sub == "/notes") {
        if (!get) return fail(c, 405, "Not like that.", "Allow: GET\r\n");
        c->after = QUrlQuery(QString::fromLatin1(c->query)).queryItemValue(QStringLiteral("after")).toInt();
        bool any = false;
        for (const Note &note : std::as_const(m_notes)) any |= note.id > c->after;
        int waiting = 0;
        for (const Conn *o : std::as_const(m_conns)) waiting += o->stage == Conn::Poll;
        if (any || waiting >= m_limits.pollers || !isOpen()) return sendNotes(c);
        c->stage = Conn::Poll;
        c->idle.stop();
        c->whole.stop();
        c->poll.start(m_limits.pollMs);
        return;
    }
    if (sub == "/hello") {
        if (!post) return fail(c, 405, "Not like that.", "Allow: POST\r\n");
        if (c->length > kSmallBody) return fail(c, 413, "Too big.");
        c->want = Conn::Hello;
        c->stage = Conn::Body;
        return readBody(c, rest);
    }
    if (sub == "/page") {
        if (!post) return fail(c, 405, "Not like that.", "Allow: POST\r\n");
        return startPage(c, rest);
    }
    miss(c);
}

void PhoneDoor::startPage(Conn *c, const QByteArray &rest)
{
    if (!c->headers.contains("content-length")) return fail(c, 411, "Send it with its length.");
    if (c->length > m_limits.pageBytes) return fail(c, 413, "That page is too big.");
    if (c->length <= kLocked) return fail(c, 400, "That isn’t a locked page.");
    if (m_pages >= m_limits.pages) return respond(c, 429, "application/json", json({{"error", "That’s as many pages as one code takes."}, {"full", true}}));
    if (m_uploading >= m_limits.uploads) return fail(c, 503, "Busy. Try again in a moment.", "Retry-After: 2\r\n");
    c->again = qBound(0, QUrlQuery(QString::fromLatin1(c->query)).queryItemValue(QStringLiteral("again")).toInt(), 1000000);
    // Straight to a file as it comes (umask 077: only this account can read it)
    c->file = new QFile(QStringLiteral("%1/.in-%2.part").arg(m_dir).arg(++m_serial));
    if (!c->file->open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        delete c->file;
        c->file = nullptr;
        return fail(c, 507, "There’s no room for the page on the computer.");
    }
    c->file->setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    ++m_uploading;
    c->want = Conn::Page;
    c->stage = Conn::Body;
    // Some senders (not browsers) wait to hear the page is welcome before
    // sending it; only now, after its size has been checked
    if (c->headers.value("expect").toLower() == "100-continue" && rest.isEmpty()) c->socket->write("HTTP/1.1 100 Continue\r\n\r\n");
    readBody(c, rest);
}

void PhoneDoor::readBody(Conn *c, QByteArray data)
{
    for (;;) {
        if (data.size() > c->length - c->got) data.truncate(c->length - c->got);
        if (!data.isEmpty()) {
            if (c->want == Conn::Page) {
                if (c->file->write(data) != data.size()) return fail(c, 507, "There’s no room for the page on the computer.");
            } else {
                c->body += data;
            }
            c->got += data.size();
        }
        if (c->got == c->length) return finishBody(c);
        if (!c->socket->bytesAvailable()) return;
        data = c->socket->read(qMin(kChunk, c->length - c->got));
    }
}

void PhoneDoor::finishBody(Conn *c)
{
    if (c->want == Conn::Hello) {
        if (!m_joined.contains(c->peer)) {
            m_joined.insert(c->peer);
            emit joined(deviceName(c->headers.value("user-agent")));
        }
        return respond(c, 200, "application/json",
                       json({{"name", m_name}, {"pages", m_pages}, {"maxBytes", m_limits.pageBytes - kLocked}, {"open", isOpen()}}));
    }
    if (m_pages >= m_limits.pages) return respond(c, 429, "application/json", json({{"error", "That’s as many pages as one code takes."}, {"full", true}}));
    const bool written = c->file->flush() && c->file->error() == QFileDevice::NoError;
    c->file->close();
    const int n = m_pages + 1;
    const QString target = QStringLiteral("%1/page-%2.locked").arg(m_dir).arg(n);
    QFile::remove(target);   // left from an earlier code
    if (!written || !c->file->rename(target)) return fail(c, 507, "There’s no room for the page on the computer.");
    delete c->file;
    c->file = nullptr;
    --m_uploading;
    m_pages = n;
    keepOpen();
    respond(c, 200, "application/json", json({{"n", n}, {"pages", n}}));
    emit page(n, target, c->again);
}

void PhoneDoor::keepOpen()
{
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    m_expires = qMax(m_expires, now + m_limits.openSeconds);
    m_expiry.start(int(m_expires - now) * 1000);
    emit expiresChanged(m_expires);
}

void PhoneDoor::askAgain(int page, const QString &label)
{
    m_notes.append(Note{++m_noteSerial, page, label.isEmpty() ? QStringLiteral("Page %1").arg(page) : label.left(60)});
    while (m_notes.size() > 50) m_notes.removeFirst();
    for (quint64 id : m_conns.keys())
        if (Conn *c = m_conns.value(id); c && c->stage == Conn::Poll) sendNotes(c);
}

void PhoneDoor::sendNotes(Conn *c)
{
    QJsonArray notes;
    for (const Note &n : std::as_const(m_notes))
        if (n.id > c->after) notes.append(QJsonObject{{"id", n.id}, {"page", n.page}, {"label", n.label}});
    respond(c, 200, "application/json", json({{"open", isOpen()}, {"notes", notes}, {"pages", m_pages}}));
}

void PhoneDoor::miss(Conn *c)
{
    // Guessing: an address that keeps asking for paths that aren't here is shut out
    if (++m_misses[c->peer] >= m_limits.misses) m_shut.insert(c->peer);
    fail(c, 404, "Not found.");
}

void PhoneDoor::fail(Conn *c, int status, const char *why, const QByteArray &extra)
{
    respond(c, status, "application/json", json({{"error", QString::fromUtf8(why)}}), extra);
}

void PhoneDoor::respond(Conn *c, int status, const QByteArray &type, const QByteArray &body, const QByteArray &extra)
{
    if (c->stage == Conn::Done) return;
    if (c->file) {   // a page that didn't make it
        c->file->remove();
        delete c->file;
        c->file = nullptr;
        --m_uploading;
    }
    c->stage = Conn::Done;
    c->idle.stop();
    c->poll.stop();
    c->whole.start(10000);   // time for the phone to read the answer
    QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reasonOf(status) + "\r\n" + kHeaders;
    out += "Content-Type: " + type + "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n" + extra + "\r\n";
    out += body;
    c->socket->write(out);
    c->socket->disconnectFromHost();
}

QString PhoneDoor::deviceName(const QByteArray &userAgent)
{
    const QString ua = QString::fromLatin1(userAgent.left(512));
    // "(Linux; Android 14; Pixel 8 Build/…)", "(Linux; Android 14; SAMSUNG SM-S918B)":
    // the model, where the browser still gives it (most now say just "K")
    static const QRegularExpression android(QStringLiteral("Android [0-9.]+; ([^;)]+?)(?: Build/[^;)]*)?\\)"));
    static const QRegularExpression plain(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9 ._+()-]{1,39}$"));
    const QRegularExpressionMatch m = android.match(ua);
    if (m.hasMatch()) {
        const QString model = m.captured(1).trimmed();
        if (model != QLatin1String("K") && plain.match(model).hasMatch()) return model;
    }
    // Tablets: Android without "Mobile", and those that say they're a desktop
    const bool tablet = ua.contains(QLatin1String("iPad")) || ua.contains(QLatin1String("Tablet")) || ua.contains(QLatin1String("Macintosh"))
                        || (ua.contains(QLatin1String("Android")) && !ua.contains(QLatin1String("Mobile")));
    return tablet ? QStringLiteral("A tablet") : QStringLiteral("A phone");
}
