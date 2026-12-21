// SPDX-License-Identifier: GPL-3.0-or-later
#include "embedclient.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QTimer>

#include <memory>

namespace zirah::meaning
{
namespace
{
constexpr qint64 kMostReply = 8 * 1024 * 1024;

// The body of a whole HTTP/1.1 reply: Content-Length, chunked, or up to the close
QByteArray bodyOf(const QByteArray &raw, int *status)
{
    *status = 0;
    const qsizetype end = raw.indexOf("\r\n\r\n");
    if (end < 0 || !raw.startsWith("HTTP/1.")) return {};
    const QList<QByteArray> lines = raw.left(end).split('\n');
    *status = lines.value(0).split(' ').value(1).toInt();
    bool chunked = false;
    for (const QByteArray &l : lines.mid(1)) {
        const QByteArray low = l.trimmed().toLower();
        if (low.startsWith("transfer-encoding:") && low.contains("chunked")) chunked = true;
    }
    const QByteArray body = raw.mid(end + 4);
    if (!chunked) return body;
    QByteArray out;
    for (qsizetype at = 0; at < body.size();) {
        const qsizetype eol = body.indexOf("\r\n", at);
        if (eol < 0) break;
        bool ok = false;
        const qint64 n = body.mid(at, eol - at).split(';').value(0).trimmed().toLongLong(&ok, 16);
        if (!ok || n <= 0 || n > kMostReply) break;
        out += body.mid(eol + 2, n);
        at = eol + 2 + n + 2;
    }
    return out;
}
}

EmbedClient::EmbedClient(const QString &socketPath, QObject *parent) : QObject(parent), m_path(socketPath) {}

void EmbedClient::ready(const std::function<void(bool)> &then)
{
    send("GET", "/health", {}, 5000, [then](int status, const QByteArray &) { then(status == 200); });
}

void EmbedClient::embed(const QJsonArray &items, const std::function<void(int, const QList<QList<float>> &)> &then)
{
    QJsonArray content;
    for (const QJsonValue &v : items) {
        if (v.isString()) {
            content.append(v);
            continue;
        }
        const QJsonObject o = v.toObject();
        const QString words = o.value(QLatin1String("words")).toString();
        content.append(QJsonObject{{"prompt_string", words.isEmpty() ? QString::fromLatin1(kMarker) : QString::fromLatin1(kMarker) + QLatin1Char(' ') + words},
                                   {"multimodal_data", QJsonArray{o.value(QLatin1String("jpeg"))}}});
    }
    const qsizetype count = content.size();
    send("POST", "/embeddings", QJsonDocument(QJsonObject{{"content", content}}).toJson(QJsonDocument::Compact), 180 * 1000,
         [then, count](int status, const QByteArray &body) {
             QList<QList<float>> out(count);
             if (status == 200)
                 for (const QJsonValue &v : QJsonDocument::fromJson(body).array()) {
                     const QJsonObject o = v.toObject();
                     const int i = o.value(QLatin1String("index")).toInt(-1);
                     QJsonArray e = o.value(QLatin1String("embedding")).toArray();
                     if (!e.isEmpty() && e.first().isArray()) e = e.first().toArray();
                     if (i < 0 || i >= count || e.size() > 8192) continue;
                     out[i].reserve(e.size());
                     for (const QJsonValue &x : std::as_const(e)) out[i].append(float(x.toDouble()));
                 }
             then(status, out);
         });
}

void EmbedClient::abort()
{
    QLocalSocket *s = m_out;
    m_out = nullptr;
    if (!s) return;
    s->disconnect();
    s->abort();
    s->deleteLater();
}

void EmbedClient::send(const QByteArray &method, const QByteArray &path, const QByteArray &body, int limitMs,
                       const std::function<void(int, const QByteArray &)> &then)
{
    abort();
    auto *s = new QLocalSocket(this);
    auto raw = std::make_shared<QByteArray>();
    m_out = s;
    // Exactly one answer a request: the reply, or 0 for none
    auto end = [this, s, raw, then](bool whole) {
        if (m_out != s) return;
        m_out = nullptr;
        if (whole) *raw += s->readAll();
        s->disconnect();
        s->abort();
        s->deleteLater();
        int status = 0;
        const QByteArray b = whole ? bodyOf(*raw, &status) : QByteArray();
        then(status, b);
    };
    auto *timer = new QTimer(s);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, s, [end] { end(false); });
    connect(s, &QLocalSocket::readyRead, s, [s, raw, end] {
        *raw += s->readAll();
        if (raw->size() > kMostReply) end(false);
    });
    connect(s, &QLocalSocket::disconnected, s, [end] { end(true); });
    connect(s, &QLocalSocket::errorOccurred, s, [end](QLocalSocket::LocalSocketError e) {
        if (e != QLocalSocket::PeerClosedError) end(false);   // closed: the whole answer, "disconnected" follows
    });
    connect(s, &QLocalSocket::connected, s, [s, method, path, body] {
        s->write(method + ' ' + path + " HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: "
                 + QByteArray::number(body.size()) + "\r\n\r\n" + body);
    });
    timer->start(limitMs);
    s->connectToServer(m_path);
}
}
