#include "hooks.h"

#include "flow.h"
#include "trust.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <algorithm>
#include <cstdio>

namespace wf
{
namespace
{
constexpr int kMaxRequest = 1024 * 1024 + 16 * 1024;   // 1 MB of text and its headers
constexpr int kPerMinute = 30;

// Compares without telling by its time how much of a secret was right
bool sameSecret(const QByteArray &a, const QByteArray &b)
{
    const QByteArray ha = QCryptographicHash::hash(a, QCryptographicHash::Sha256), hb = QCryptographicHash::hash(b, QCryptographicHash::Sha256);
    unsigned char d = 0;
    for (int i = 0; i < ha.size(); ++i) d |= static_cast<unsigned char>(ha[i] ^ hb[i]);
    return d == 0 && !b.isEmpty();
}

QByteArray message(const QString &why) { return QJsonDocument(QJsonObject{{"why", why}}).toJson(QJsonDocument::Compact); }
} // namespace

HookServer::HookServer(QObject *parent) : QObject(parent), m_port(kHookPort) {}

bool HookServer::listening() const { return m_server && m_server->isListening(); }

void HookServer::setFlows(const QStringList &ids)
{
    m_flows = ids;
    if (ids.isEmpty()) {
        if (m_server) { m_server->close(); m_server->deleteLater(); m_server = nullptr; }
        return;
    }
    if (listening()) return;
    if (!m_server) {
        m_server = new QTcpServer(this);
        m_server->setMaxPendingConnections(8);
        connect(m_server, &QTcpServer::newConnection, this, &HookServer::accept);
    }
    // 127.0.0.1 only: nothing from outside this computer reaches it
    if (!m_server->listen(QHostAddress::LocalHost, m_port))
        std::fprintf(stderr, "zirah-workflows-agent: the web hooks can't listen on 127.0.0.1:%u: %s\n", m_port, qPrintable(m_server->errorString()));
}

void HookServer::accept()
{
    while (QTcpSocket *s = m_server->nextPendingConnection()) {
        if (s->peerAddress() != QHostAddress::LocalHost) { s->abort(); s->deleteLater(); continue; }
        // 5 seconds for the whole request
        QTimer::singleShot(5000, s, [this, s] { if (s->state() == QAbstractSocket::ConnectedState && !s->property("done").toBool()) reply(s, 408, message(QStringLiteral("Too slow"))); });
        connect(s, &QTcpSocket::readyRead, this, [this, s] { read(s); });
        connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
    }
}

void HookServer::read(QTcpSocket *s)
{
    if (s->property("done").toBool()) { s->readAll(); return; }
    QByteArray buf = s->property("buf").toByteArray() + s->read(kMaxRequest + 1);
    if (buf.size() > kMaxRequest) { reply(s, 413, message(QStringLiteral("More than 1 MB"))); return; }
    s->setProperty("buf", buf);
    const int headEnd = buf.indexOf("\r\n\r\n");
    if (headEnd < 0) return;   // more to come
    const QList<QByteArray> lines = buf.left(headEnd).split('\n');
    const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
    QHash<QByteArray, QByteArray> head;
    for (int i = 1; i < lines.size(); ++i) {
        const int c = lines[i].indexOf(':');
        if (c > 0) head.insert(lines[i].left(c).trimmed().toLower(), lines[i].mid(c + 1).trimmed());
    }
    // Text sent in pieces (no Content-Length) would arrive empty: ask for it whole
    if (head.contains("transfer-encoding")) { reply(s, 411, message(QStringLiteral("Send it with a Content-Length"))); return; }
    const qint64 length = head.value("content-length", "0").toLongLong();
    if (length < 0 || length > 1024 * 1024) { reply(s, 413, message(QStringLiteral("More than 1 MB"))); return; }
    if (buf.size() - headEnd - 4 < length) return;   // more to come
    const QByteArray body = buf.mid(headEnd + 4, length);

    // A browser's page can't call it: no Origin, and our own Host only
    const QByteArray host = head.value("host");
    const QByteArray ours = QByteArray::number(m_port);
    if (head.contains("origin") || !(host == "127.0.0.1:" + ours || host == "localhost:" + ours)) {
        reply(s, 403, message(QStringLiteral("Only programs on this computer can call it")));
        return;
    }
    if (first.size() < 2 || first[0] != "POST") { reply(s, 405, message(QStringLiteral("Use POST /run/ID"))); return; }
    const QByteArray path = first[1];
    const QString id = path.startsWith("/run/") ? QString::fromLatin1(path.mid(5)) : QString();
    if (!validId(id) || !m_flows.contains(id)) { reply(s, 404, message(QStringLiteral("No workflow with a web hook there"))); return; }
    QByteArray secret = head.value("authorization");
    if (secret.startsWith("Bearer ")) secret = secret.mid(7).trimmed();
    if (!sameSecret(secret, hookSecret(id).toLatin1())) { reply(s, 401, message(QStringLiteral("Wrong secret"))); return; }
    // 30 runs a minute at most
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QList<qint64> &recent = m_recent[id];
    recent.erase(std::remove_if(recent.begin(), recent.end(), [now](qint64 t) { return now - t > 60000; }), recent.end());
    if (recent.size() >= kPerMinute) { reply(s, 429, message(QStringLiteral("More than 30 runs a minute"))); return; }
    recent.append(now);
    reply(s, 202, QJsonDocument(QJsonObject{{"started", true}}).toJson(QJsonDocument::Compact));
    emit hit(id, QString::fromUtf8(body));
}

void HookServer::reply(QTcpSocket *s, int status, const QByteArray &json)
{
    if (s->property("done").toBool()) return;
    s->setProperty("done", true);
    s->setProperty("buf", QByteArray());
    static const QHash<int, QByteArray> reasons{{202, "Accepted"}, {401, "Unauthorized"}, {403, "Forbidden"}, {404, "Not Found"},
                                                {405, "Method Not Allowed"}, {408, "Request Timeout"}, {411, "Length Required"}, {413, "Payload Too Large"}, {429, "Too Many Requests"}};
    QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reasons.value(status, "Error") + "\r\n"
                     "Content-Type: application/json\r\nContent-Length: " + QByteArray::number(json.size() + 1) + "\r\nConnection: close\r\n\r\n" + json + '\n';
    s->write(out);
    s->disconnectFromHost();
}
}
