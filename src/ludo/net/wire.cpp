// SPDX-License-Identifier: GPL-3.0-or-later
#include "wire.h"

#include <QJsonDocument>
#include <QRandomGenerator>
#include <QUrlQuery>
#include <QtEndian>

namespace ludo
{
namespace
{
constexpr qsizetype kHeadBytes = 8 * 1024;
constexpr int kHeaderLines = 40;
constexpr qint64 kBodyBytes = 4096;

const char *reasonOf(int status)
{
    switch (status) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 411: return "Length Required";
    case 413: return "Content Too Large";
    case 429: return "Too Many Requests";
    case 431: return "Request Header Fields Too Large";
    case 503: return "Service Unavailable";
    default: return "Error";
    }
}

bool tokenChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c && strchr("!#$%&'*+-.^_`|~", c));
}
} // namespace

QByteArray frame(const QJsonObject &message)
{
    const QByteArray body = QJsonDocument(message).toJson(QJsonDocument::Compact);
    QByteArray out(4, '\0');
    qToBigEndian<quint32>(quint32(body.size()), out.data());
    return out + body;
}

QList<QJsonObject> FrameReader::feed(const QByteArray &bytes)
{
    QList<QJsonObject> out;
    if (m_failed) return out;
    m_buffer += bytes;
    while (m_buffer.size() >= 4) {
        const quint32 n = qFromBigEndian<quint32>(m_buffer.constData());
        if (n == 0 || n > quint32(kMaxFrame)) {
            m_failed = true;
            m_buffer.clear();
            return out;
        }
        if (m_buffer.size() < qsizetype(4 + n)) break;
        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(m_buffer.mid(4, n), &err);
        m_buffer.remove(0, 4 + n);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) {
            m_failed = true;
            m_buffer.clear();
            return out;
        }
        out.append(doc.object());
    }
    if (m_buffer.size() > kMaxFrame + 4) m_failed = true;
    return out;
}

QByteArray HttpRequest::param(const QByteArray &name) const
{
    const QUrlQuery q(QString::fromLatin1(query));
    return q.queryItemValue(QString::fromLatin1(name), QUrl::FullyDecoded).toUtf8();
}

HttpReader::State HttpReader::feed(const QByteArray &bytes)
{
    if (m_state != More) return m_state;
    m_buffer += bytes;
    if (m_length < 0) {
        const qsizetype end = m_buffer.indexOf("\r\n\r\n");
        if (end < 0) return m_buffer.size() > kHeadBytes ? fail(431) : More;
        if (end > kHeadBytes) return fail(431);
        const QList<QByteArray> lines = m_buffer.left(end).split('\n');
        if (lines.size() > kHeaderLines) return fail(431);
        const QList<QByteArray> first = lines.first().trimmed().split(' ');
        if (first.size() != 3 || !first.at(2).startsWith("HTTP/1.")) return fail(400);
        m_request.method = first.at(0);
        for (char c : m_request.method) if (!tokenChar(c)) return fail(400);
        const QByteArray target = first.at(1);
        if (!target.startsWith('/')) return fail(400);
        const qsizetype q = target.indexOf('?');
        m_request.path = q < 0 ? target : target.left(q);
        m_request.query = q < 0 ? QByteArray() : target.mid(q + 1);
        for (qsizetype i = 1; i < lines.size(); ++i) {
            const QByteArray line = lines.at(i).trimmed();
            const qsizetype colon = line.indexOf(':');
            if (colon <= 0) return fail(400);
            const QByteArray name = line.left(colon).trimmed().toLower();
            for (char c : name) if (!tokenChar(c)) return fail(400);
            if (m_request.headers.contains(name) && (name == "content-length" || name == "host")) return fail(400);
            m_request.headers.insert(name, line.mid(colon + 1).trimmed());
        }
        if (m_request.headers.contains("transfer-encoding")) return fail(411);
        const QByteArray len = m_request.headers.value("content-length", "0");
        bool ok = false;
        const qint64 n = len.toLongLong(&ok);
        if (!ok || n < 0) return fail(400);
        if (n > kBodyBytes) return fail(413);
        m_length = n;
        m_buffer.remove(0, end + 4);
    }
    if (m_buffer.size() > m_length) return fail(400);   // one request per connection
    if (m_buffer.size() < m_length) return More;
    m_request.body = m_buffer;
    m_buffer.clear();
    return m_state = Done;
}

QByteArray httpResponse(int status, const QByteArray &type, const QByteArray &body)
{
    // The browser keeps nothing; only the page's own files may load, run or
    // be fetched; it can't be put in a frame and tells no other site its address
    static const QByteArray headers =
        "Cache-Control: no-store\r\n"
        "Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self'; "
        "connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n"
        "X-Content-Type-Options: nosniff\r\n"
        "Referrer-Policy: no-referrer\r\n"
        "X-Frame-Options: DENY\r\n"
        "Cross-Origin-Opener-Policy: same-origin\r\n"
        "Cross-Origin-Resource-Policy: same-origin\r\n"
        "Connection: close\r\n";
    QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reasonOf(status) + "\r\n" + headers;
    if (!type.isEmpty()) out += "Content-Type: " + type + "\r\n";
    out += "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n";
    return out + body;
}

QString newCodeWord()
{
    static const char letters[] = "ABCDEFGHJKLMNPRSTUVWXYZ";   // no I, O or Q
    QString out;
    for (int i = 0; i < 4; ++i) out += QLatin1Char(letters[QRandomGenerator::system()->bounded(int(sizeof letters - 1))]);
    return out;
}

bool sameText(const QString &a, const QString &b)
{
    const QByteArray x = a.trimmed().toUpper().toUtf8(), y = b.trimmed().toUpper().toUtf8();
    if (x.size() != y.size()) return false;
    unsigned char diff = 0;
    for (qsizetype i = 0; i < x.size(); ++i) diff |= static_cast<unsigned char>(x[i] ^ y[i]);
    return diff == 0;
}

QString cleanName(const QString &name)
{
    QString out;
    for (const QChar ch : name.simplified()) {
        if (!ch.isPrint() || ch.category() == QChar::Other_Format) continue;
        out += ch;
    }
    out = out.trimmed();
    if (out.size() > 24) out = out.left(24).trimmed();
    return out;
}

bool isReaction(const QString &r)
{
    return r == QLatin1String("nice") || r == QLatin1String("luck") || r == QLatin1String("oops") || r == QLatin1String("played");
}
} // namespace ludo
