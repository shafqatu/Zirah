// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// One JSON-RPC 2.0 line: a request or answer per line of JSON, both ways, over
// any QIODevice. Zirah Chat speaks it twice: zirah-chatd to Delta Chat's core
// (deltachat-rpc-server's standard input and output) and the window to
// zirah-chatd (its socket). Requests carry a number; the answer with the same
// number calls the callback given with the request. A line with a "method" and
// no "id" is a notice (the service's "event"), passed on as noticed().
#include <QHash>
#include <QIODevice>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QPointer>
#include <functional>


namespace chat {

struct RpcError
{
    int code = 0;
    QString message;
    bool isError() const { return code != 0 || !message.isEmpty(); }
};

using RpcCallback = std::function<void(const QJsonValue &result, const RpcError &error)>;

class RpcLine : public QObject
{
    Q_OBJECT
  public:
    // A line longer than this is refused and the device closed (the core's
    // biggest answers, a chat's message list, stay far below it)
    static constexpr qint64 kMaxLine = 32 * 1024 * 1024;

    explicit RpcLine(QIODevice *device, QObject *parent = nullptr);
    QIODevice *device() const { return m_device; }

    // Sends a request; cb (may be empty) gets its answer, or an error with
    // code -32000 "gone" when the line closes first
    qint64 call(const QString &method, const QJsonValue &params, RpcCallback cb = {});
    void notice(const QString &method, const QJsonValue &params);
    // Writes one ready object as a line (requests whose numbers someone else keeps)
    void sendRaw(const QJsonObject &message);
    // Fails every waiting request (when the far end has gone)
    void failAll(const QString &why);
    int waiting() const { return int(m_waiting.size()); }

  signals:
    void noticed(const QString &method, const QJsonValue &params);
    // A request from the far end (zirah-chatd gets these from windows)
    void requested(const QJsonObject &request);
    // An answer no callback waits for (zirah-chatd forwards these)
    void answered(const QJsonObject &answer);
    void broken(const QString &why);

  private:
    void readLines();
    void handle(const QByteArray &line);

    QPointer<QIODevice> m_device;
    QByteArray m_buffer;
    qint64 m_next = 1;
    QHash<qint64, RpcCallback> m_waiting;
};

// Reads a field the core spells in camelCase ("chatId") whichever way it comes
QJsonValue field(const QJsonObject &o, const char *camel);

} // namespace chat
