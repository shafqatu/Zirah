#include "unixhttp.h"

#include <QUrl>

namespace lockers
{
// Before the members go: a socket that is still open closes as it is destroyed,
// and its "disconnected" would run our handler on members already freed (Notes
// stopped with SIGSEGV on quit through SpellClient, 24 Dec 2026). So the socket
// is let go first, while everything is still here.
UnixHttp::~UnixHttp()
{
    m_socket.disconnect();
    m_socket.abort();
}

UnixHttp::UnixHttp(const QString &socketPath, QObject *parent)
    : QObject(parent)
{
    m_socket.setServerName(socketPath);
    connect(&m_socket, &QLocalSocket::connected, this, [this] { m_socket.write(m_request); });
    connect(&m_socket, &QLocalSocket::readyRead, this, &UnixHttp::readMore);
    connect(&m_socket, &QLocalSocket::disconnected, this, [this] {
        readMore();
        if (m_finished) return;
        if (m_headersDone && !m_chunked && m_length < 0) { done(); return; }   // body up to the close
        m_finished = true;
        emit failed(m_headersDone ? QStringLiteral("The answer stopped early") : QStringLiteral("No answer"));
        if (autoDelete) deleteLater();
    });
    connect(&m_socket, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) {
        if (m_finished || m_socket.state() == QLocalSocket::ConnectedState) return;
        m_finished = true;
        emit failed(m_socket.errorString());
        if (autoDelete) deleteLater();
    });
}

void UnixHttp::send(const QByteArray &method, const QString &path, const QByteArray &body)
{
    m_request = method + ' ' + QUrl(path).toEncoded() + " HTTP/1.1\r\nHost: d\r\nUser-Agent: zirah-lockers\r\n";
    if (method == "POST") {
        m_request += "Content-Type: application/json\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n";
    }
    m_request += "Connection: close\r\n\r\n" + body;
    m_socket.connectToServer(QIODevice::ReadWrite);
}

void UnixHttp::abort()
{
    m_finished = true;
    m_socket.abort();
    if (autoDelete) deleteLater();
}

void UnixHttp::readMore()
{
    if (m_finished) return;
    m_buffer += m_socket.readAll();
    if (!m_headersDone) {
        const int end = m_buffer.indexOf("\r\n\r\n");
        if (end < 0) return;
        const QList<QByteArray> lines = m_buffer.left(end).split('\n');
        m_buffer.remove(0, end + 4);
        const QList<QByteArray> statusLine = lines.value(0).trimmed().split(' ');
        m_status = statusLine.value(1).toInt();
        for (int i = 1; i < lines.size(); ++i) {
            const QByteArray l = lines[i].trimmed();
            const int colon = l.indexOf(':');
            if (colon < 0) continue;
            const QByteArray key = l.left(colon).trimmed().toLower(), value = l.mid(colon + 1).trimmed();
            if (key == "transfer-encoding" && value.toLower().contains("chunked")) m_chunked = true;
            if (key == "content-length") m_length = value.toLongLong();
        }
        m_headersDone = true;
    }
    if (!m_chunked) {
        const QByteArray bytes = m_buffer;
        m_buffer.clear();
        feedBody(bytes);
        if (m_length >= 0 && m_body.size() >= m_length) done();
        return;
    }
    // Chunked: a size line, that many bytes, CRLF … a zero size ends it
    for (;;) {
        if (m_chunkState == SizeLine) {
            const int eol = m_buffer.indexOf("\r\n");
            if (eol < 0) return;
            bool ok = false;
            const qint64 size = m_buffer.left(eol).split(';').value(0).trimmed().toLongLong(&ok, 16);
            m_buffer.remove(0, eol + 2);
            if (!ok || size == 0) { done(); return; }
            m_chunkLeft = size;
            m_chunkState = Data;
        }
        if (m_chunkState == Data) {
            if (m_buffer.isEmpty()) return;
            const qint64 take = qMin<qint64>(m_chunkLeft, m_buffer.size());
            feedBody(m_buffer.left(take));
            if (m_finished) return;
            m_buffer.remove(0, take);
            m_chunkLeft -= take;
            if (m_chunkLeft > 0) return;
            m_chunkState = DataEnd;
        }
        if (m_chunkState == DataEnd) {
            if (m_buffer.size() < 2) return;
            m_buffer.remove(0, 2);
            m_chunkState = SizeLine;
        }
    }
}

void UnixHttp::feedBody(const QByteArray &bytes)
{
    if (bytes.isEmpty()) return;
    m_body += bytes;
    m_lineBuf += bytes;
    int nl;
    while ((nl = m_lineBuf.indexOf('\n')) >= 0) {
        const QByteArray l = m_lineBuf.left(nl).trimmed();
        m_lineBuf.remove(0, nl + 1);
        if (!l.isEmpty()) emit line(l);
        if (m_finished) return;
    }
    // Streams keep the whole body small: only what isn't a line yet stays
    if (m_body.size() > (8 << 20)) m_body = m_lineBuf;
}

void UnixHttp::done()
{
    if (m_finished) return;
    m_finished = true;
    const QByteArray rest = m_lineBuf.trimmed();
    if (!rest.isEmpty()) emit line(rest);
    emit finished(m_status, m_body);
    m_socket.abort();
    if (autoDelete) deleteLater();
}
}
