#pragma once
// The AI engine's door: HTTP over the unix socket Debian's llama-server
// listens on (/run/zirah-ai-engine/engine.sock), inside its walls
// (zirah-ai-engine.service). Only zirah-aid (root) can open that socket.
// One request at a time; answers stream back as Server-Sent Events.
#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <QTimer>

#include <functional>

#include "pace.h"
#include "trouble.h"

class Engine : public QObject
{
    Q_OBJECT
public:
    explicit Engine(const QString &socketPath, QObject *parent = nullptr);

    // GET /health: ok when the model is loaded
    void health(const std::function<void(bool)> &then);
    // GET /props: the loaded model's settings ({} when it couldn't say), e.g.
    // chat_template_caps.supports_tool_calls (can its chat format call tools?)
    void props(const std::function<void(const QJsonObject &)> &then);
    // POST /v1/chat/completions; stream: tokens through `token`, then `done`
    // firstWordMs: how long the engine may take before its first sign of life
    // (0: the default, for a long question on a slow processor); readTps: how
    // fast this model was seen reading here (pace.h; 0: not known), for how
    // long it may stay quiet while it reads
    void chat(const QJsonObject &body, bool stream, int firstWordMs = 0, double readTps = 0);
    void cancel();
    bool busy() const { return m_sock != nullptr; }
    // The last request failed because the engine went silent (no word within
    // the time limits below), not because it said no or went away
    bool timedOut() const { return m_timedOut; }
    // What a `failed` reason is (trouble.h): too long for the model, the model's
    // output unreadable in its own chat format (the engine is fine), a step the
    // engine couldn't work out on its device, or anything else. The reasons are
    // llama-server's own English, for the journal only.
    using Trouble = aitrouble::Trouble;
    static Trouble troubleOf(const QString &why) { return aitrouble::of(why); }
    // The tools the last streamed answer called ([{id, type, function: {name,
    // arguments}}], the arguments as the model wrote them), gathered from its
    // pieces; a few at most, each kept small
    QJsonArray toolCalls() const;

signals:
    void token(const QString &text);
    // a piece of a model's thinking (shown only when the person asked for it: Think it through)
    void thinking(const QString &piece);
    // the whole reply (non-streamed: the JSON; streamed: the last chunk's usage)
    void done(const QJsonObject &reply);
    void failed(const QString &why);
    // Reading the question (llama-server's prompt_progress, asked for with
    // return_progress): pieces read so far (kept ones included), of how many,
    // how many were kept from the last question, and the time so far. A sign
    // of life, not a word: the engine may then stay quiet for a few batches'
    // time at the pace seen (pace.h), never just the two minutes between words.
    void reading(int processed, int total, int cache, qint64 ms);

private:
    void send(const QByteArray &method, const QByteArray &path, const QByteArray &body);
    void onRead();
    void onClosed();
    void feedBody(const QByteArray &bytes);
    void feedEvents(const QByteArray &bytes);
    void silent();
    void alive();

    QString m_path;
    QLocalSocket *m_sock = nullptr;
    bool m_stream = false;
    bool m_headersDone = false;
    bool m_chunked = false;
    int m_status = 0;
    QByteArray m_in;        // raw bytes not yet parsed
    QByteArray m_body;      // decoded body (non-streamed)
    QByteArray m_events;    // decoded body not yet split into events
    qint64 m_chunkLeft = -1;
    QJsonObject m_last;
    bool m_finished = false;
    bool m_sawEnd = false;  // streamed: "[DONE]" came (a stream cut short is a failure)
    std::function<void(bool)> m_healthThen;
    std::function<void(const QJsonObject &)> m_propsThen;
    struct ToolCall { QString id, name; QByteArray arguments; };
    QList<ToolCall> m_calls;
    // Time limits: a health check 10 s; an answer's first word may take long
    // (reading a long question on a slow processor), then words keep coming
    QTimer m_watch;
    bool m_gotData = false;
    bool m_timedOut = false;
    int m_firstWordMs = 0;
    double m_readTps = 0;   // the reading pace: as measured now, else as known before
    QString m_streamError;  // an error the engine sent inside the stream
};
