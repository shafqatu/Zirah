// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine.h"

#include <QJsonArray>
#include <QJsonDocument>

namespace {
constexpr int kHealthMs = 10 * 1000;
constexpr int kFirstWordMs = 10 * 60 * 1000;   // an 8,192-piece question on a slow processor
constexpr int kNextWordMs = 2 * 60 * 1000;
}

Engine::Engine(const QString &socketPath, QObject *parent)
    : QObject(parent), m_path(socketPath)
{
    m_watch.setSingleShot(true);
    connect(&m_watch, &QTimer::timeout, this, &Engine::silent);
}

void Engine::health(const std::function<void(bool)> &then)
{
    if (m_sock) { then(false); return; }
    m_propsThen = nullptr;
    m_healthThen = then;
    m_stream = false;
    send("GET", "/health", QByteArray());
}

void Engine::props(const std::function<void(const QJsonObject &)> &then)
{
    if (m_sock) { then({}); return; }
    m_healthThen = nullptr;
    m_propsThen = then;
    m_stream = false;
    send("GET", "/props", QByteArray());
}

QJsonArray Engine::toolCalls() const
{
    QJsonArray out;
    for (int i = 0; i < m_calls.size(); ++i) {
        const ToolCall &c = m_calls[i];
        if (c.name.isEmpty()) continue;
        out.append(QJsonObject{{"id", c.id.isEmpty() ? QStringLiteral("call_%1").arg(i) : c.id},
                               {"type", "function"},
                               {"function", QJsonObject{{"name", c.name}, {"arguments", QString::fromUtf8(c.arguments)}}}});
    }
    return out;
}

void Engine::chat(const QJsonObject &body, bool stream, int firstWordMs, double readTps)
{
    if (m_sock) { emit failed(QStringLiteral("The engine is busy.")); return; }
    m_healthThen = nullptr;
    m_propsThen = nullptr;
    m_firstWordMs = firstWordMs > 0 ? firstWordMs : kFirstWordMs;
    m_readTps = qMax(0.0, readTps);
    m_stream = stream;
    QJsonObject b = body;
    b.insert(QStringLiteral("stream"), stream);
    send("POST", "/v1/chat/completions", QJsonDocument(b).toJson(QJsonDocument::Compact));
}

void Engine::cancel()
{
    if (!m_sock) return;
    m_watch.stop();
    // Closing the connection makes llama-server stop generating
    m_finished = true;
    QLocalSocket *s = m_sock;
    m_sock = nullptr;
    s->disconnect(this);
    s->abort();
    s->deleteLater();
}

void Engine::send(const QByteArray &method, const QByteArray &path, const QByteArray &body)
{
    m_headersDone = m_chunked = m_finished = m_sawEnd = m_gotData = m_timedOut = false;
    m_streamError.clear();
    m_status = 0;
    m_watch.start(m_healthThen || m_propsThen ? kHealthMs : m_firstWordMs);
    m_in.clear();
    m_body.clear();
    m_events.clear();
    m_chunkLeft = -1;
    m_last = {};
    m_calls.clear();
    m_sock = new QLocalSocket(this);
    QByteArray req = method + ' ' + path + " HTTP/1.1\r\nHost: engine\r\nConnection: close\r\n";
    if (!body.isEmpty())
        req += "Content-Type: application/json\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n";
    req += "\r\n" + body;
    connect(m_sock, &QLocalSocket::connected, this, [this, req] { if (m_sock) m_sock->write(req); });
    connect(m_sock, &QLocalSocket::readyRead, this, &Engine::onRead);
    connect(m_sock, &QLocalSocket::disconnected, this, &Engine::onClosed);
    connect(m_sock, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError e) {
        if (e != QLocalSocket::PeerClosedError) onClosed();
    });
    m_sock->connectToServer(m_path);
}

void Engine::onRead()
{
    if (!m_sock) return;
    m_in += m_sock->readAll();
    if (!m_headersDone) {
        const qsizetype end = m_in.indexOf("\r\n\r\n");
        if (end < 0) return;
        const QList<QByteArray> lines = m_in.left(end).split('\n');
        const QList<QByteArray> status = lines.value(0).trimmed().split(' ');
        m_status = status.value(1).toInt();
        for (const QByteArray &l : lines) {
            const QByteArray low = l.trimmed().toLower();
            if (low.startsWith("transfer-encoding:") && low.contains("chunked")) m_chunked = true;
        }
        m_headersDone = true;
        m_in.remove(0, end + 4);
    }
    if (!m_chunked) {
        feedBody(m_in);
        m_in.clear();
        return;
    }
    // Chunked: size line, data, CRLF; a zero size ends it
    for (;;) {
        if (m_chunkLeft == -1) {
            const qsizetype nl = m_in.indexOf("\r\n");
            if (nl < 0) return;
            bool ok = false;
            const qint64 size = m_in.left(nl).split(';').value(0).trimmed().toLongLong(&ok, 16);
            m_in.remove(0, nl + 2);
            if (!ok) { m_in.clear(); return; }
            if (size == 0) { m_in.clear(); onClosed(); return; }
            m_chunkLeft = size;
        }
        if (m_chunkLeft == -2) {
            if (m_in.size() < 2) return;
            m_in.remove(0, 2);
            m_chunkLeft = -1;
            continue;
        }
        if (m_in.isEmpty()) return;
        const qint64 take = qMin<qint64>(m_chunkLeft, m_in.size());
        feedBody(m_in.left(take));
        m_in.remove(0, take);
        m_chunkLeft -= take;
        if (m_chunkLeft == 0) m_chunkLeft = -2;
        if (!m_sock) return;
    }
}

void Engine::feedBody(const QByteArray &bytes)
{
    if (m_stream && m_status == 200) {
        feedEvents(bytes);
        return;
    }
    m_body += bytes;
    if (!m_healthThen && !m_propsThen && !bytes.isEmpty()) alive();
}

// Words are coming: the next must follow within the shorter limit. Only real
// events count: llama-server sends a keep-alive (":") every 30 s from its
// other thread even when the model itself is stuck
void Engine::alive()
{
    m_gotData = true;
    m_watch.start(kNextWordMs);
}

void Engine::feedEvents(const QByteArray &bytes)
{
    m_events += bytes;
    for (;;) {
        const qsizetype nl = m_events.indexOf('\n');
        if (nl < 0) return;
        const QByteArray line = m_events.left(nl).trimmed();
        m_events.remove(0, nl + 1);
        if (line.startsWith("error:")) {     // another form of the same
            alive();
            const QJsonObject e = QJsonDocument::fromJson(line.mid(6).trimmed()).object();
            m_streamError = e.value(QLatin1String("message")).toString(QString::fromUtf8(line.mid(6).trimmed()));
            continue;
        }
        if (!line.startsWith("data:")) continue;     // ":" keep-alives and empty lines
        const QByteArray data = line.mid(5).trimmed();
        if (data == "[DONE]") { alive(); m_sawEnd = true; onClosed(); return; }
        const QJsonObject o = QJsonDocument::fromJson(data).object();
        if (o.isEmpty()) { alive(); continue; }
        // How far it has read the question: alive, though no word has come.
        // It may stay quiet for a few batches' time at the pace seen (0.9.12:
        // the first report used to start the two minutes between words, and a
        // slow processor reading a long question was cut off in its first batch)
        if (const QJsonObject p = o.value(QLatin1String("prompt_progress")).toObject(); !p.isEmpty()) {
            const int processed = p.value(QLatin1String("processed")).toInt(), total = p.value(QLatin1String("total")).toInt();
            const int cache = p.value(QLatin1String("cache")).toInt();
            const qint64 ms = p.value(QLatin1String("time_ms")).toInteger();
            if (const double now = aipace::readSpeed(processed, cache, ms); now > 0) m_readTps = now;
            m_watch.start(aipace::readingLimitMs(m_readTps));
            emit reading(processed, total, cache, ms);
            if (!m_sock) return;
            continue;
        }
        alive();
        // An error inside the stream (the question too long for its context, say)
        if (o.contains(QLatin1String("error"))) {
            const QJsonValue e = o.value(QLatin1String("error"));
            m_streamError = e.isObject() ? e.toObject().value(QLatin1String("message")).toString() : e.toString();
            if (m_streamError.isEmpty()) m_streamError = QStringLiteral("The engine couldn't answer.");
            continue;
        }
        m_last = o;
        const QJsonObject choice = o.value(QLatin1String("choices")).toArray().at(0).toObject();
        if (!choice.value(QLatin1String("finish_reason")).toString().isEmpty()) m_sawEnd = true;
        const QJsonObject delta = choice.value(QLatin1String("delta")).toObject();
        const QString t = delta.value(QLatin1String("content")).toString();
        if (!t.isEmpty()) emit token(t);
        // A model that reasons first (gpt-oss; Qwen3 with Think it through): counted, and
        // shown when the person asked for it
        else if (const QString r = delta.value(QLatin1String("reasoning_content")).toString(); !r.isEmpty()) emit thinking(r);
        // A tool called (Ask Professor's Calculator), in pieces: its name, then its arguments bit by bit
        for (const QJsonValue &v : delta.value(QLatin1String("tool_calls")).toArray()) {
            const QJsonObject tc = v.toObject();
            const int i = tc.value(QLatin1String("index")).toInt(-1);
            if (i < 0 || i >= 8) continue;
            while (m_calls.size() <= i) m_calls.append(ToolCall{});
            ToolCall &c = m_calls[i];
            if (const QString id = tc.value(QLatin1String("id")).toString(); !id.isEmpty()) c.id = id.left(64);
            const QJsonObject fn = tc.value(QLatin1String("function")).toObject();
            if (const QString n = fn.value(QLatin1String("name")).toString(); !n.isEmpty() && c.name.size() < 64) c.name += n.left(64);
            if (c.arguments.size() < 16 * 1024) c.arguments += fn.value(QLatin1String("arguments")).toString().toUtf8().left(16 * 1024);
        }
        if (!m_sock) return;
    }
}

void Engine::onClosed()
{
    if (m_finished || !m_sock) return;
    m_watch.stop();
    m_finished = true;
    QLocalSocket *s = m_sock;
    m_sock = nullptr;
    s->disconnect(this);
    s->abort();
    s->deleteLater();
    if (m_healthThen) {
        auto then = std::move(m_healthThen);
        m_healthThen = nullptr;
        then(m_status == 200);
        return;
    }
    if (m_propsThen) {
        auto then = std::move(m_propsThen);
        m_propsThen = nullptr;
        then(m_status == 200 ? QJsonDocument::fromJson(m_body).object() : QJsonObject());
        return;
    }
    // Streamed answers end with "[DONE]"; without it the engine went away mid-answer
    if (m_status == 200 && m_streamError.isEmpty() && (!m_stream || m_sawEnd)) {
        if (m_stream) emit done(m_last);
        else emit done(QJsonDocument::fromJson(m_body).object());
        return;
    }
    QString why;
    const QJsonObject err = QJsonDocument::fromJson(m_body).object().value(QLatin1String("error")).toObject();
    if (!m_streamError.isEmpty()) why = m_streamError;
    else if (m_status == 0 || m_status == 200) why = QStringLiteral("The engine stopped answering.");
    else why = err.value(QLatin1String("message")).toString(QStringLiteral("The engine couldn't answer (%1).").arg(m_status));
    emit failed(why);
}

// No word within the limit: give up on this request, as if the engine had
// gone away; zirah-aid sees timedOut() and starts the engine afresh
void Engine::silent()
{
    if (!m_sock) return;
    if (!m_healthThen && !m_propsThen) qWarning("zirah-aid: the engine sent nothing for %d s", m_watch.interval() / 1000);
    // Set before onClosed(): whoever hears `failed` asks timedOut() at once
    m_timedOut = !m_healthThen && !m_propsThen;
    m_status = 0;
    m_streamError.clear();
    onClosed();
}
