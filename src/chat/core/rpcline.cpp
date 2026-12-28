// SPDX-License-Identifier: GPL-3.0-or-later
#include "rpcline.h"

#include <QIODevice>
#include <QJsonDocument>

namespace chat {

RpcLine::RpcLine(QIODevice *device, QObject *parent)
    : QObject(parent), m_device(device)
{
    connect(device, &QIODevice::readyRead, this, &RpcLine::readLines);
    connect(device, &QIODevice::aboutToClose, this, [this] { failAll(QStringLiteral("gone")); });
}

qint64 RpcLine::call(const QString &method, const QJsonValue &params, RpcCallback cb)
{
    const qint64 id = m_next++;
    QJsonObject o{{"jsonrpc", "2.0"}, {"id", id}, {"method", method}};
    if (!params.isUndefined() && !params.isNull()) o.insert("params", params);
    if (cb) m_waiting.insert(id, std::move(cb));
    if (!m_device || !m_device->isOpen()) {
        if (auto it = m_waiting.find(id); it != m_waiting.end()) {
            auto f = std::move(it.value());
            m_waiting.erase(it);
            f(QJsonValue(), RpcError{-32000, QStringLiteral("gone")});
        }
        return id;
    }
    sendRaw(o);
    return id;
}

void RpcLine::notice(const QString &method, const QJsonValue &params)
{
    QJsonObject o{{"jsonrpc", "2.0"}, {"method", method}};
    if (!params.isUndefined() && !params.isNull()) o.insert("params", params);
    sendRaw(o);
}

void RpcLine::sendRaw(const QJsonObject &message)
{
    if (!m_device || !m_device->isOpen()) return;
    QByteArray line = QJsonDocument(message).toJson(QJsonDocument::Compact);
    line.append('\n');
    m_device->write(line);
}

void RpcLine::failAll(const QString &why)
{
    auto waiting = std::move(m_waiting);
    m_waiting.clear();
    for (auto &cb : waiting) cb(QJsonValue(), RpcError{-32000, why});
}

void RpcLine::readLines()
{
    if (!m_device) return;
    m_buffer.append(m_device->readAll());
    qsizetype nl;
    while ((nl = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(nl).trimmed();
        m_buffer.remove(0, nl + 1);
        if (!line.isEmpty()) handle(line);
    }
    if (m_buffer.size() > kMaxLine) {
        m_buffer.clear();
        emit broken(QStringLiteral("a line too long"));
        m_device->close();
    }
}

void RpcLine::handle(const QByteArray &line)
{
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(line, &err);
    if (!doc.isObject()) return;   // not ours: the core writes only objects
    const QJsonObject o = doc.object();
    const bool hasId = o.contains("id") && !o.value("id").isNull();
    if (o.contains("method")) {
        if (hasId) emit requested(o);
        else emit noticed(o.value("method").toString(), o.value("params"));
        return;
    }
    if (!hasId) return;
    const qint64 id = qint64(o.value("id").toDouble());
    auto it = m_waiting.find(id);
    if (it == m_waiting.end()) {
        emit answered(o);
        return;
    }
    auto cb = std::move(it.value());
    m_waiting.erase(it);
    RpcError e;
    if (o.contains("error")) {
        const QJsonObject eo = o.value("error").toObject();
        e.code = eo.value("code").toInt(-1);
        e.message = eo.value("message").toString();
        if (e.message.isEmpty()) e.message = QStringLiteral("error");
    }
    cb(o.value("result"), e);
}

QJsonValue field(const QJsonObject &o, const char *camel)
{
    const QString c = QString::fromLatin1(camel);
    if (o.contains(c)) return o.value(c);
    // snake_case spelling of the same name
    QString s;
    for (QChar ch : c) {
        if (ch.isUpper()) { s.append('_'); s.append(ch.toLower()); }
        else s.append(ch);
    }
    return o.value(s);
}

} // namespace chat
