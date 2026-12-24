#include "clocksclient.h"

#include "clockswire.h"

#include <QDateTime>
#include <QJSEngine>
#include <QPointer>
#include <QtQml/qqmlengine.h>

ClocksClient::ClocksClient(QObject *parent) : QObject(parent)
{
    connect(&m_socket, &QLocalSocket::connected, this, [this] {
        m_ready = true;
        m_socket.write(clocks::frame({{"op", "watch"}, {"id", 0}}));
        for (auto it = m_waiting.begin(); it != m_waiting.end(); ++it)
            if (!it->sent) { m_socket.write(clocks::frame(it->request)); it->sent = true; }
        emit connectedChanged();
    });
    connect(&m_socket, &QLocalSocket::readyRead, this, [this] {
        m_buffer += m_socket.readAll();
        if (!clocks::takeFrames(m_buffer, [this](const QJsonObject &o) { onFrame(o); })) m_socket.abort();
    });
    connect(&m_socket, &QLocalSocket::disconnected, this, [this] {
        if (m_sample) return;
        const bool was = m_ready;
        m_ready = false;
        m_buffer.clear();
        for (auto it = m_waiting.begin(); it != m_waiting.end(); ++it) it->sent = false;
        if (was) emit connectedChanged();
        m_retry.start(1000);
    });
    connect(&m_socket, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) {
        if (m_sample) return;
        if (m_socket.state() != QLocalSocket::ConnectedState) m_retry.start(2000);
    });
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &ClocksClient::connectNow);
    // Unanswered requests give up after 20 s; looked for only while there
    // are some (the shell and the lock screen keep this open all day)
    m_expire.setInterval(5000);
    connect(&m_expire, &QTimer::timeout, this, [this] {
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        QList<qint64> old;
        for (auto it = m_waiting.cbegin(); it != m_waiting.cend(); ++it)
            if (now - it->since > 20) old << it.key();
        for (qint64 id : old) {
            Waiting w = m_waiting.take(id);
            if (w.answer) w.answer({{"error", tr("Zirah Clocks’ alarm keeper isn’t answering.")}});
        }
        if (m_waiting.isEmpty()) m_expire.stop();
    });
    connectNow();
}

ClocksClient::~ClocksClient()
{
    // Nothing of ours runs while it goes (its callers may be gone already)
    m_socket.disconnect();
    m_socket.abort();
}

void ClocksClient::useSample(const QVariantMap &state)
{
    m_sample = true;
    m_retry.stop();
    m_socket.abort();
    m_state = state;
    m_ready = true;
    emit connectedChanged();
    emit stateChanged();
}

void ClocksClient::connectNow()
{
    if (m_sample) return;
    if (m_socket.state() == QLocalSocket::UnconnectedState) m_socket.connectToServer(clocks::socketPath());
}

void ClocksClient::ask(const QString &op, const QJsonObject &args, Answer answer)
{
    if (m_sample) { if (answer) answer({{"ok", true}}); return; }
    QJsonObject req = args;
    const qint64 id = m_nextId++;
    req["op"] = op;
    req["id"] = double(id);
    Waiting w;
    w.answer = std::move(answer);
    w.since = QDateTime::currentSecsSinceEpoch();
    w.request = req;
    if (m_ready) { m_socket.write(clocks::frame(req)); w.sent = true; }
    else connectNow();
    m_waiting.insert(id, w);
    if (!m_expire.isActive()) m_expire.start();
}

void ClocksClient::ask(const QString &op, const QVariantMap &args, const QJSValue &callback)
{
    QPointer<ClocksClient> self(this);
    QJSValue cb = callback;
    ask(op, QJsonObject::fromVariantMap(args), [self, cb](const QJsonObject &answer) mutable {
        if (!self) return;
        if (answer.contains("error")) emit self->problem(answer.value("error").toString());
        if (!cb.isCallable()) return;
        QJSEngine *engine = qjsEngine(self);
        if (!engine) return;
        cb.call({engine->toScriptValue(answer.toVariantMap())});
    });
}

void ClocksClient::onFrame(const QJsonObject &o)
{
    if (o.value("push").toString() == QLatin1String("state")) {
        m_state = o.toVariantMap();
        m_state.remove("push");
        emit stateChanged();
        return;
    }
    const qint64 id = qint64(o.value("id").toDouble());
    if (id == 0) {   // the watch's answer: the whole state
        m_state = o.toVariantMap();
        m_state.remove("id");
        emit stateChanged();
        return;
    }
    Waiting w = m_waiting.take(id);
    if (w.answer) w.answer(o);
    else if (o.contains("error")) emit problem(o.value("error").toString());
}
