#include "linkdoor.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMimeDatabase>
#include <QTcpServer>
#include <QTcpSocket>

#include <qrencode.h>
#include <sodium.h>

namespace
{
qint64 now() { return QDateTime::currentSecsSinceEpoch(); }

QByteArray htmlEscape(const QString &s)
{
    return s.toHtmlEscaped().toUtf8();
}

void reply(QTcpSocket *s, int status, const QByteArray &type, const QByteArray &body)
{
    static const QHash<int, QByteArray> reasons{{200, "OK"}, {400, "Bad Request"}, {403, "Forbidden"}, {404, "Not Found"}, {405, "Method Not Allowed"}};
    QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reasons.value(status, "Status") + "\r\n";
    out += "Content-Type: " + type + "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n";
    // Nothing kept, nothing fetched from elsewhere, nothing inline
    out += "Cache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nX-Content-Type-Options: nosniff\r\n"
           "Content-Security-Policy: default-src 'self'; img-src 'self' blob:; object-src 'none'; frame-ancestors 'none'; base-uri 'none'\r\n"
           "Connection: close\r\n\r\n";
    s->write(out);
    s->write(body);
    s->disconnectFromHost();
}
}

LinkDoor::LinkDoor(QObject *parent) : QObject(parent)
{
    m_expire.setSingleShot(true);
    connect(&m_expire, &QTimer::timeout, this, &LinkDoor::close);
}

// Quietly: a "changed" from here reached the engine while it was being
// destroyed (this door is its member), and its handler used the engine's
// timers, already gone (fuzz-nearby-engine, 25 Dec 2026)
LinkDoor::~LinkDoor()
{
    blockSignals(true);
    close();
}

QString LinkDoor::open(const QHostAddress &address, const QStringList &paths, const QString &computerName, int seconds)
{
    close();
    if (sodium_init() < 0) return QStringLiteral("The encryption library didn’t start.");
    if (address.isNull()) return QStringLiteral("This computer has no address on this network.");
    QStringList files;
    for (const QString &p : paths) if (QFileInfo(p).isFile()) files << QFileInfo(p).absoluteFilePath();
    if (files.isEmpty()) return QStringLiteral("Pick files to share first (folders go with LocalSend).");
    m_server = new QTcpServer(this);
    m_server->setMaxPendingConnections(16);
    if (!m_server->listen(address, kPort)) {
        const QString why = m_server->errorString();
        delete m_server;
        m_server = nullptr;
        return QStringLiteral("Port %1 is taken: %2").arg(kPort).arg(why);
    }
    connect(m_server, &QTcpServer::newConnection, this, &LinkDoor::onConnection);
    m_address = address;
    m_paths = files;
    m_name = computerName;
    m_key = QByteArray(crypto_secretbox_KEYBYTES, Qt::Uninitialized);
    randombytes_buf(m_key.data(), size_t(m_key.size()));
    QByteArray token(16, Qt::Uninitialized);
    randombytes_buf(token.data(), size_t(token.size()));
    m_token = token.toHex();
    m_until = now() + seconds;
    m_fetched = 0;
    m_misses.clear();
    m_expire.start(seconds * 1000);
    emit changed();
    return {};
}

void LinkDoor::close()
{
    if (m_server) {
        m_server->close();
        m_server->deleteLater();
        m_server = nullptr;
    }
    if (!m_key.isEmpty()) sodium_memzero(m_key.data(), size_t(m_key.size()));
    m_key.clear();
    m_token.clear();
    m_paths.clear();
    m_until = 0;
    m_expire.stop();
    emit changed();
}

QJsonObject LinkDoor::state() const
{
    if (!m_server) return {{"open", false}};
    const QString url = QStringLiteral("http://%1:%2/l/%3/#k=%4").arg(m_address.toString()).arg(kPort)
                            .arg(QString::fromLatin1(m_token))
                            .arg(QString::fromLatin1(m_key.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)));
    QJsonArray rows;
    if (QRcode *qr = QRcode_encodeString(url.toUtf8().constData(), 0, QR_ECLEVEL_M, QR_MODE_8, 1)) {
        for (int y = 0; y < qr->width; ++y) {
            QString row;
            for (int x = 0; x < qr->width; ++x) row += (qr->data[y * qr->width + x] & 1) ? u'1' : u'0';
            rows.append(row);
        }
        QRcode_free(qr);
    }
    QJsonArray files;
    for (const QString &p : m_paths) files.append(QJsonObject{{"name", QFileInfo(p).fileName()}, {"size", QFileInfo(p).size()}, {"path", p}});
    return {{"open", true}, {"url", url}, {"qr", rows}, {"until", m_until}, {"files", files}, {"fetched", m_fetched},
            {"address", m_address.toString()}};
}

void LinkDoor::onConnection()
{
    while (m_server && m_server->hasPendingConnections()) {
        QTcpSocket *s = m_server->nextPendingConnection();
        const QString from = s->peerAddress().toString();
        if (m_misses.value(from) >= 20) { s->abort(); s->deleteLater(); continue; }
        connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
        auto *buf = new QByteArray;
        connect(s, &QObject::destroyed, this, [buf] { delete buf; });
        QTimer::singleShot(15000, s, [s] { s->abort(); });
        connect(s, &QTcpSocket::readyRead, this, [this, s, buf] {
            *buf += s->read(8192 - buf->size());
            const qsizetype end = buf->indexOf("\r\n\r\n");
            if (end < 0) {
                if (buf->size() >= 8192) reply(s, 400, "text/plain", {});
                return;
            }
            const QList<QByteArray> first = buf->left(buf->indexOf("\r\n")).split(' ');
            disconnect(s, &QTcpSocket::readyRead, this, nullptr);
            if (first.size() < 3) { reply(s, 400, "text/plain", {}); return; }
            serve(s, first.at(0), QString::fromUtf8(QByteArray::fromPercentEncoding(first.at(1).split('?').first())));
        });
    }
}

QByteArray LinkDoor::seal(const QByteArray &plain) const
{
    QByteArray out(crypto_secretbox_NONCEBYTES + crypto_secretbox_MACBYTES + plain.size(), Qt::Uninitialized);
    auto *nonce = reinterpret_cast<unsigned char *>(out.data());
    randombytes_buf(nonce, crypto_secretbox_NONCEBYTES);
    crypto_secretbox_easy(nonce + crypto_secretbox_NONCEBYTES, reinterpret_cast<const unsigned char *>(plain.constData()),
                          quint64(plain.size()), nonce, reinterpret_cast<const unsigned char *>(m_key.constData()));
    return out;
}

QByteArray LinkDoor::asset(const QString &name) const
{
    QFile f(QStringLiteral(":/nearby-link/") + name);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

void LinkDoor::serve(QTcpSocket *s, const QByteArray &method, const QString &path)
{
    if (method != "GET") { reply(s, 405, "text/plain", {}); return; }
    const QString base = QStringLiteral("/l/") + QString::fromLatin1(m_token);
    if (m_token.isEmpty() || !path.startsWith(base + u'/')) {
        m_misses[s->peerAddress().toString()] += 1;
        reply(s, 404, "text/plain", "Not found");
        return;
    }
    const QString what = path.mid(base.size() + 1);
    if (what.isEmpty()) {
        QByteArray page = asset(QStringLiteral("index.html"));
        page.replace("__BASE__", base.toUtf8());
        page.replace("__NAME__", htmlEscape(m_name));
        reply(s, 200, "text/html; charset=utf-8", page);
        return;
    }
    if (what == QLatin1String("page.css")) { reply(s, 200, "text/css; charset=utf-8", asset(what)); return; }
    if (what == QLatin1String("page.js") || what == QLatin1String("nacl-fast.min.js")) { reply(s, 200, "text/javascript; charset=utf-8", asset(what)); return; }
    if (what == QLatin1String("mark.svg")) { reply(s, 200, "image/svg+xml", asset(what)); return; }
    if (what == QLatin1String("list")) {
        QJsonArray files;
        QMimeDatabase mimes;
        for (int i = 0; i < m_paths.size(); ++i) {
            const QFileInfo fi(m_paths.at(i));
            files.append(QJsonObject{{"i", i}, {"name", fi.fileName()}, {"size", fi.size()}, {"mime", mimes.mimeTypeForFile(fi).name()},
                                     {"chunks", int(qMax<qint64>(1, (fi.size() + kChunk - 1) / kChunk))}});
        }
        reply(s, 200, "application/octet-stream", seal(QJsonDocument(QJsonObject{{"name", m_name}, {"files", files}}).toJson(QJsonDocument::Compact)));
        return;
    }
    // f/<file>/<piece>
    const QStringList parts = what.split(u'/');
    bool ok1 = false, ok2 = false;
    const int i = parts.size() == 3 && parts.at(0) == QLatin1String("f") ? parts.at(1).toInt(&ok1) : -1;
    const qint64 c = parts.size() == 3 ? parts.at(2).toLongLong(&ok2) : -1;
    if (!ok1 || !ok2 || i < 0 || i >= m_paths.size() || c < 0) { reply(s, 404, "text/plain", "Not found"); return; }
    QFile f(m_paths.at(i));
    if (!f.open(QIODevice::ReadOnly) || c * kChunk > qMax<qint64>(0, f.size() - (f.size() > 0 ? 1 : 0))) {
        if (!(c == 0 && f.size() == 0)) { reply(s, 404, "text/plain", "Not found"); return; }
    }
    f.seek(c * kChunk);
    const QByteArray piece = f.read(kChunk);
    if (c == 0) { ++m_fetched; emit changed(); }
    reply(s, 200, "application/octet-stream", seal(piece));
}
