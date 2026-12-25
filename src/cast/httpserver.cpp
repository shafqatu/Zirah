#include "httpserver.h"

#include "livestream.h"
#include "pipereader.h"

#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTcpSocket>
#include <QTimer>

#include <memory>

namespace
{
constexpr qsizetype kMaxHead = 8192;
constexpr qint64 kChunk = 256 * 1024;
constexpr qint64 kHighWater = 4 * 1024 * 1024;   // stop reading the source while this much waits to go out

quint32 v4(const QHostAddress &a)
{
    bool ok = false;
    const quint32 x = a.toIPv4Address(&ok);
    return ok ? x : 0;
}

QString reason(int code)
{
    switch (code) {
    case 200: return QStringLiteral("OK");
    case 206: return QStringLiteral("Partial Content");
    case 400: return QStringLiteral("Bad Request");
    case 403: return QStringLiteral("Forbidden");
    case 404: return QStringLiteral("Not Found");
    case 405: return QStringLiteral("Method Not Allowed");
    case 416: return QStringLiteral("Range Not Satisfiable");
    default: return QStringLiteral("Internal Server Error");
    }
}

// Sends a file in chunks as the socket drains, so a 4 GB film never sits in memory
class FileSender : public QObject
{
  public:
    FileSender(QTcpSocket *socket, const QString &path, qint64 from, qint64 length, qint64 *counter)
        : QObject(socket), m_socket(socket), m_file(path), m_left(length), m_counter(counter)
    {
        if (!m_file.open(QIODevice::ReadOnly) || !m_file.seek(from)) {
            socket->disconnectFromHost();
            return;
        }
        connect(socket, &QTcpSocket::bytesWritten, this, &FileSender::pump);
        pump();
    }

  private:
    void pump()
    {
        while (m_left > 0 && m_socket->bytesToWrite() < kHighWater) {
            const QByteArray chunk = m_file.read(qMin(kChunk, m_left));
            if (chunk.isEmpty()) break;
            m_left -= chunk.size();
            *m_counter += chunk.size();
            m_socket->write(chunk);
        }
        if (m_left <= 0 || m_file.atEnd()) {
            disconnect(m_socket, &QTcpSocket::bytesWritten, this, &FileSender::pump);
            m_socket->disconnectFromHost();
        }
    }
    QTcpSocket *m_socket;
    QFile m_file;
    qint64 m_left;
    qint64 *m_counter;
};
}

MediaServer::TestRoute MediaServer::testRoute;

MediaServer::MediaServer(QObject *parent)
    : QObject(parent)
{
    connect(&m_server, &QTcpServer::newConnection, this, &MediaServer::onConnection);
}

MediaServer::~MediaServer()
{
    close();
}

bool MediaServer::listen(const QHostAddress &local)
{
    if (m_server.isListening()) {
        if (m_server.serverAddress() == local) return true;
        m_server.close();
    }
    if (testRoute.listenPort) {
        if (!testRoute.forwarder.isNull()) allow(testRoute.forwarder);
        return m_server.listen(QHostAddress::AnyIPv4, testRoute.listenPort);
    }
    return m_server.listen(local, 0);
}

void MediaServer::close()
{
    m_server.close();
    unpublishAll();
}

void MediaServer::allow(const QHostAddress &peer)
{
    if (const quint32 a = v4(peer)) m_allowed.insert(a);
}

void MediaServer::clearAllowed()
{
    m_allowed.clear();
    if (!testRoute.forwarder.isNull()) allow(testRoute.forwarder);
}

QString MediaServer::makePath(const QString &name)
{
    // 128 random bits: nobody guesses it, and it dies with the cast
    QByteArray token(16, Qt::Uninitialized);
    QRandomGenerator::system()->generate(reinterpret_cast<quint32 *>(token.data()), reinterpret_cast<quint32 *>(token.data() + 16));
    QString safe = name;
    safe.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._-]")), QStringLiteral("_"));
    if (safe.isEmpty()) safe = QStringLiteral("media");
    return QStringLiteral("/cast/%1/%2").arg(QString::fromLatin1(token.toHex()), safe.left(80));
}

QString MediaServer::publishFile(const QString &path, const QString &mime)
{
    const QString p = makePath(QFileInfo(path).fileName());
    Item it;
    it.kind = Item::File;
    it.file = path;
    it.mime = mime;
    m_items.insert(p, it);
    return p;
}

QString MediaServer::publishBytes(const QByteArray &data, const QString &mime, const QString &name)
{
    const QString p = makePath(name);
    Item it;
    it.kind = Item::Bytes;
    it.bytes = data;
    it.mime = mime;
    m_items.insert(p, it);
    return p;
}

QString MediaServer::publishProcess(const QString &program, const QStringList &args, const QString &mime, const QString &name)
{
    const QString p = makePath(name);
    Item it;
    it.kind = Item::Process;
    it.program = program;
    it.args = args;
    it.mime = mime;
    m_items.insert(p, it);
    return p;
}

QString MediaServer::publishLive(LiveStream *stream, const QString &mime, const QString &name)
{
    const QString p = makePath(name);
    Item it;
    it.kind = Item::Live;
    it.live = stream;
    it.mime = mime;
    m_items.insert(p, it);
    return p;
}

void MediaServer::unpublish(const QString &path)
{
    m_items.remove(path);
}

void MediaServer::unpublishAll()
{
    m_items.clear();
}

QUrl MediaServer::url(const QString &path) const
{
    QUrl u;
    u.setScheme(QStringLiteral("http"));
    u.setHost(testRoute.host.isEmpty() ? m_server.serverAddress().toString() : testRoute.host);
    u.setPort(testRoute.host.isEmpty() ? m_server.serverPort() : testRoute.port);
    u.setPath(path);
    return u;
}

QByteArray MediaServer::headers(int code, const QString &mime, const QList<QPair<QByteArray, QByteArray>> &extra)
{
    QByteArray h = "HTTP/1.1 " + QByteArray::number(code) + ' ' + reason(code).toLatin1() + "\r\n";
    if (!mime.isEmpty()) h += "Content-Type: " + mime.toLatin1() + "\r\n";
    // The TV's player fetches subtitles with CORS; nothing here is secret beyond the path
    h += "Access-Control-Allow-Origin: *\r\n";
    h += "Cache-Control: no-store\r\nConnection: close\r\nServer: Zirah Cast\r\n";
    for (const auto &kv : extra) h += kv.first + ": " + kv.second + "\r\n";
    return h + "\r\n";
}

void MediaServer::onConnection()
{
    while (QTcpSocket *socket = m_server.nextPendingConnection()) {
        const QHostAddress peer = socket->peerAddress();
        if (!m_allowed.contains(v4(peer))) {
            emit refused(peer, QStringLiteral("connection"));
            socket->abort();
            socket->deleteLater();
            continue;
        }
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        // A request must arrive soon and be short
        auto *timer = new QTimer(socket);
        timer->setSingleShot(true);
        connect(timer, &QTimer::timeout, socket, [socket] { socket->abort(); });
        timer->start(10000);
        auto buffer = std::make_shared<QByteArray>();
        connect(socket, &QTcpSocket::readyRead, socket, [this, socket, buffer, timer] {
            if (!timer->isActive()) return;   // already answered
            *buffer += socket->readAll();
            const qsizetype end = buffer->indexOf("\r\n\r\n");
            if (end < 0) {
                if (buffer->size() > kMaxHead) socket->abort();
                return;
            }
            timer->stop();
            onRequest(socket, buffer->left(end));
        });
    }
}

void MediaServer::onRequest(QTcpSocket *socket, const QByteArray &head)
{
    const QList<QByteArray> lines = head.split('\n');
    const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
    if (first.size() < 3) {
        socket->write(headers(400, {}, {}));
        socket->disconnectFromHost();
        return;
    }
    const QByteArray method = first.at(0);
    const QString path = QUrl::fromPercentEncoding(first.at(1).split('?').value(0));
    const bool isHead = method == "HEAD";
    if (method == "OPTIONS") {   // a CORS pre-flight
        socket->write(headers(200, {}, {{"Access-Control-Allow-Methods", "GET, HEAD"}, {"Access-Control-Allow-Headers", "Range"}, {"Content-Length", "0"}}));
        socket->disconnectFromHost();
        return;
    }
    if (method != "GET" && !isHead) {
        socket->write(headers(405, {}, {{"Content-Length", "0"}}));
        socket->disconnectFromHost();
        return;
    }
    auto it = m_items.find(path);
    if (it == m_items.end()) {
        emit refused(socket->peerAddress(), path);
        socket->write(headers(404, {}, {{"Content-Length", "0"}}));
        socket->disconnectFromHost();
        return;
    }
    QByteArray range;
    for (const QByteArray &l : lines) {
        const QByteArray t = l.trimmed();
        if (t.toLower().startsWith("range:")) range = t.mid(6).trimmed();
    }
    if (!it->fetched) {
        it->fetched = true;
        emit fetched(path);
    }
    const Item item = *it;
    switch (item.kind) {
    case Item::File:
        serveFile(socket, item, range, isHead);
        break;
    case Item::Bytes: {
        socket->write(headers(200, item.mime, {{"Content-Length", QByteArray::number(item.bytes.size())}}));
        if (!isHead) {
            socket->write(item.bytes);
            m_sent += item.bytes.size();
        }
        socket->disconnectFromHost();
        break;
    }
    case Item::Process:
        serveProcess(socket, path, item, isHead);
        break;
    case Item::Live:
        if (!item.live || item.live->isEnded()) {
            socket->write(headers(404, {}, {{"Content-Length", "0"}}));
            socket->disconnectFromHost();
            break;
        }
        // No length and no ranges: the player treats it as a stream it can't seek
        socket->write(headers(200, item.mime, {}));
        if (isHead) {
            socket->disconnectFromHost();
            break;
        }
        disconnect(socket, &QTcpSocket::readyRead, nullptr, nullptr);
        item.live->addClient(socket);
        break;
    }
}

void MediaServer::serveFile(QTcpSocket *socket, const Item &item, const QByteArray &range, bool head)
{
    const qint64 size = QFileInfo(item.file).size();
    qint64 from = 0, to = size - 1;
    bool partial = false;
    // One range only ("bytes=a-b", "bytes=a-", "bytes=-n"): all a player sends
    if (range.startsWith("bytes=") && !range.contains(',')) {
        const QByteArray spec = range.mid(6);
        const qsizetype dash = spec.indexOf('-');
        if (dash >= 0) {
            const QByteArray a = spec.left(dash).trimmed(), b = spec.mid(dash + 1).trimmed();
            bool okA = true, okB = true;
            if (a.isEmpty()) {
                const qint64 n = b.toLongLong(&okB);
                // A last-n-bytes count is never below 0 (they got "Not
                // satisfiable" anyway): "bytes=--9223372036854775808" made
                // size - n overflow (fuzz-cast-media, 25 Dec 2026)
                if (n < 0) okB = false;
                from = okB ? qMax<qint64>(0, size - n) : 0;
            } else {
                from = a.toLongLong(&okA);
                if (!b.isEmpty()) to = qMin(size - 1, b.toLongLong(&okB));
            }
            if (!okA || !okB || from >= size || from > to) {
                socket->write(headers(416, {}, {{"Content-Range", "bytes */" + QByteArray::number(size)}, {"Content-Length", "0"}}));
                socket->disconnectFromHost();
                return;
            }
            partial = true;
        }
    }
    const qint64 length = size > 0 ? to - from + 1 : 0;
    QList<QPair<QByteArray, QByteArray>> extra{{"Accept-Ranges", "bytes"}, {"Content-Length", QByteArray::number(length)}};
    if (partial) extra.append({"Content-Range", "bytes " + QByteArray::number(from) + '-' + QByteArray::number(to) + '/' + QByteArray::number(size)});
    socket->write(headers(partial ? 206 : 200, item.mime, extra));
    if (head || length == 0) {
        socket->disconnectFromHost();
        return;
    }
    new FileSender(socket, item.file, from, length, &m_sent);
}

void MediaServer::serveProcess(QTcpSocket *socket, const QString &path, const Item &item, bool head)
{
    if (head) {
        socket->write(headers(200, item.mime, {}));
        socket->disconnectFromHost();
        return;
    }
    auto *proc = new PipedProcess(socket);
    QString error;
    if (!proc->start(item.program, item.args, &error)) {
        emit itemFailed(path, error);
        socket->write(headers(500, {}, {{"Content-Length", "0"}}));
        socket->disconnectFromHost();
        return;
    }
    auto sentAny = std::make_shared<bool>(false);
    socket->write(headers(200, item.mime, {}));
    PipeReader *out = proc->output();
    out->onData = [this, socket, out, sentAny](const QByteArray &d) {
        *sentAny = true;
        m_sent += d.size();
        socket->write(d);
        if (socket->bytesToWrite() > kHighWater) out->pause();
    };
    connect(socket, &QTcpSocket::bytesWritten, out, [socket, out] {
        if (socket->bytesToWrite() < kHighWater / 2) out->resume();
    });
    connect(proc, &PipedProcess::finished, socket, [this, socket, path, sentAny](int code, const QByteArray &errors) {
        if (code != 0 && !*sentAny) {
            const QString why = QString::fromLocal8Bit(errors).trimmed().section(QLatin1Char('\n'), -3);
            qWarning("cast: ffmpeg failed for %s: %s", qPrintable(path), qPrintable(why));
            emit itemFailed(path, why);
        }
        socket->disconnectFromHost();
    });
    // The TV hung up (a seek, or stop): the program ends with the socket
    connect(socket, &QTcpSocket::disconnected, proc, &PipedProcess::stop);
}
