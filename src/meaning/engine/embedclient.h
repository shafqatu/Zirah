#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// The meaning engine's door: HTTP over the unix socket Debian's llama-server
// listens on (/run/zirah-ai-meaning/engine.sock), inside its walls
// (zirah-ai-meaning.service). Only zirah-aid (root) can open it. One request
// at a time: texts and pictures go in, numbers come out, nothing else.
#include <QByteArray>
#include <QJsonArray>
#include <QJsonValue>
#include <QList>
#include <QObject>
#include <QPointer>

#include <functional>

class QLocalSocket;

namespace zirah::meaning
{
class EmbedClient : public QObject
{
    Q_OBJECT
  public:
    explicit EmbedClient(const QString &socketPath, QObject *parent = nullptr);

    /** Is it there, with its model read? */
    void ready(const std::function<void(bool)> &then);
    /** items: a text, or {"jpeg": base64, "words": text beside it}. Answers with each item's numbers
     *  (empty for one it couldn't take); status: the HTTP status, 0 for no answer at all */
    void embed(const QJsonArray &items, const std::function<void(int status, const QList<QList<float>> &)> &then);
    bool busy() const { return !m_out.isNull(); }
    /** Let go of the request that's out: its answer never comes, and the engine stops working on it */
    void abort();

    static constexpr const char *kMarker = "<__media__>";   // where a picture goes in a text (zirah-ai-meaning.service sets it)

  private:
    void send(const QByteArray &method, const QByteArray &path, const QByteArray &body, int limitMs,
              const std::function<void(int, const QByteArray &)> &then);
    QString m_path;
    QPointer<QLocalSocket> m_out;
};
}
