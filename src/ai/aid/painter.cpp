// SPDX-License-Identifier: GPL-3.0-or-later
#include "painter.h"

#include <QJsonDocument>
#include <QLocalSocket>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>

namespace {
constexpr int kShortMs = 10 * 1000;
// A finished job's reply carries the picture (about 600 KB of base64)
constexpr qint64 kMaxReply = 16 * 1024 * 1024;

// The body of a whole HTTP/1.1 reply: Content-Length, chunked, or up to the close
QByteArray bodyOf(const QByteArray &raw, int *status)
{
    *status = 0;
    const int end = raw.indexOf("\r\n\r\n");
    if (end < 0 || !raw.startsWith("HTTP/1.")) return {};
    const QList<QByteArray> lines = raw.left(end).split('\n');
    *status = lines.value(0).split(' ').value(1).toInt();
    bool chunked = false;
    qint64 length = -1;
    for (const QByteArray &l : lines.mid(1)) {
        const QByteArray low = l.trimmed().toLower();
        if (low.startsWith("transfer-encoding:") && low.contains("chunked")) chunked = true;
        else if (low.startsWith("content-length:")) length = low.mid(15).trimmed().toLongLong();
    }
    QByteArray body = raw.mid(end + 4);
    if (chunked) {
        // (0.9.8, found by clang-tidy: a chunk size past what came, fffffff4
        // say, wrapped the int position back to the same line, and the loop
        // added the rest again and again until memory ran out. A chunk can't
        // be longer than the reply: one that says so ends it, like
        // embedclient.cpp's.)
        QByteArray out;
        qsizetype at = 0;
        while (at < body.size()) {
            const qsizetype eol = body.indexOf("\r\n", at);
            if (eol < 0) break;
            bool ok = false;
            const qint64 n = body.mid(at, eol - at).split(';').value(0).trimmed().toLongLong(&ok, 16);
            if (!ok || n <= 0) break;
            out += body.mid(eol + 2, qsizetype(std::min<qint64>(n, body.size())));
            if (n > body.size() - (eol + 2)) break;
            at = eol + 2 + qsizetype(n) + 2;
        }
        return out;
    }
    if (length >= 0 && length < body.size()) body.truncate(qsizetype(length));
    return body;
}
}   // namespace

Painter::Painter(const QString &socketPath, QObject *parent)
    : QObject(parent), m_path(socketPath)
{
}

void Painter::ready(const Reply &then)
{
    send("GET", "/sdcpp/v1/models/status", {}, kShortMs, then);
}

void Painter::submit(const QJsonObject &body, const Reply &then)
{
    send("POST", "/sdcpp/v1/img_gen", QJsonDocument(body).toJson(QJsonDocument::Compact), kShortMs, then);
}

void Painter::job(const QString &id, const Reply &then)
{
    // Only the job ids the server gives (letters, digits, _) go into the path
    static const QRegularExpression ok(QStringLiteral("^[A-Za-z0-9_]{1,64}$"));
    if (!ok.match(id).hasMatch()) { then(0, {}); return; }
    send("GET", "/sdcpp/v1/jobs/" + id.toLatin1(), {}, 30 * 1000, then);
}

void Painter::cancel(const QString &id, const Reply &then)
{
    static const QRegularExpression ok(QStringLiteral("^[A-Za-z0-9_]{1,64}$"));
    if (!ok.match(id).hasMatch()) { if (then) then(0, {}); return; }
    send("POST", "/sdcpp/v1/jobs/" + id.toLatin1() + "/cancel", {}, kShortMs, then ? then : Reply([](int, const QJsonObject &) {}));
}

void Painter::abort()
{
    const QList<QLocalSocket *> out = std::exchange(m_out, {});
    for (QLocalSocket *s : out) {
        s->disconnect(this);
        s->abort();
        s->deleteLater();
    }
}

void Painter::send(const QByteArray &method, const QByteArray &path, const QByteArray &body, int limitMs, const Reply &then)
{
    auto *s = new QLocalSocket(this);
    auto *raw = new QByteArray;
    auto *timer = new QTimer(s);
    timer->setSingleShot(true);
    m_out.append(s);
    // Exactly one answer per request: the reply, or 0 for none
    auto end = [this, s, raw, then](int status, const QJsonObject &json) {
        if (!m_out.removeOne(s)) return;
        s->disconnect(this);
        s->abort();
        s->deleteLater();
        delete raw;
        then(status, json);
    };
    connect(timer, &QTimer::timeout, this, [end] { end(0, {}); });
    connect(s, &QLocalSocket::errorOccurred, this, [s, end, raw](QLocalSocket::LocalSocketError e) {
        if (e == QLocalSocket::PeerClosedError) {
            *raw += s->readAll();
            int status = 0;
            const QByteArray b = bodyOf(*raw, &status);
            end(status, QJsonDocument::fromJson(b).object());
            return;
        }
        end(0, {});
    });
    connect(s, &QLocalSocket::readyRead, this, [s, raw, end] {
        *raw += s->readAll();
        if (raw->size() > kMaxReply) end(0, {});
    });
    connect(s, &QLocalSocket::disconnected, this, [s, raw, end] {
        *raw += s->readAll();
        int status = 0;
        const QByteArray b = bodyOf(*raw, &status);
        end(status, QJsonDocument::fromJson(b).object());
    });
    connect(s, &QLocalSocket::connected, this, [s, method, path, body] {
        QByteArray req = method + ' ' + path + " HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n";
        if (!body.isEmpty()) req += "Content-Type: application/json\r\n";
        req += "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body;
        s->write(req);
    });
    timer->start(limitMs);
    s->connectToServer(m_path);
}
