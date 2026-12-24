#include "spellclient.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>

namespace
{
QString socketPath()
{
    const QString own = qEnvironmentVariable("ZIRAH_SPELL_SOCKET");
    if (!own.isEmpty()) return own;
    return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/zirah-spell/socket");
}
}   // namespace

SpellClient *SpellClient::instance()
{
    static SpellClient *client = new SpellClient(QCoreApplication::instance());
    return client;
}

// Before the members go: a socket that is still open closes as it is destroyed,
// and its "disconnected" would run our handler on members already freed (Notes
// stopped with SIGSEGV on quit through SpellClient, 24 Dec 2026). So the socket
// is let go first, while everything is still here.
SpellClient::~SpellClient()
{
    m_socket.disconnect();
    m_socket.abort();
}

SpellClient::SpellClient(QObject *parent) : QObject(parent)
{
    // The words of one moment go as one question
    m_batch.setSingleShot(true);
    m_batch.setInterval(30);
    connect(&m_batch, &QTimer::timeout, this, &SpellClient::askQueued);
    // A minute without questions: let go, so the service can end
    m_quiet.setSingleShot(true);
    m_quiet.setInterval(60000);
    connect(&m_quiet, &QTimer::timeout, this, [this] {
        if (m_waiting.isEmpty()) m_socket.disconnectFromServer();
    });
    // No service: try again now and then (it may come with an update)
    m_retry.setSingleShot(true);
    m_retry.setInterval(30000);
    connect(&m_retry, &QTimer::timeout, this, [this] { m_unavailable = false; });
    connect(&m_socket, &QLocalSocket::readyRead, this, &SpellClient::onReadyRead);
    connect(&m_socket, &QLocalSocket::disconnected, this, [this] {
        // Questions left unanswered: their words are asked again next time
        const auto waiting = m_waiting;
        m_waiting.clear();
        m_buffer.clear();
        m_asked.clear();
        for (const auto &answer : waiting)
            if (answer) answer(QJsonObject());
    });
}

bool SpellClient::connected()
{
    if (m_socket.state() == QLocalSocket::ConnectedState) return true;
    if (m_unavailable) return false;
    m_socket.connectToServer(socketPath());
    if (m_socket.state() != QLocalSocket::ConnectedState && !m_socket.waitForConnected(500)) {
        m_socket.abort();
        m_unavailable = true;
        m_ready = true;
        m_retry.start();
        return false;
    }
    // A new connection: what was known may have changed since (another app added a word)
    forget();
    send(QJsonObject{{"op", "hello"}}, [this](const QJsonObject &a) {
        if (a.isEmpty()) return;
        m_on = a.value(QLatin1String("on")).toBool(true);
        m_langs = a.value(QLatin1String("langs")).toArray().toVariantList();
        m_off = a.value(QLatin1String("off")).toArray().toVariantList();
        m_ready = true;
        emit changed();
    });
    return true;
}

void SpellClient::forget()
{
    m_known.clear();
    m_looks.clear();
    m_asked.clear();
    m_suggested.clear();
    m_suggesting.clear();
}

void SpellClient::send(QJsonObject q, std::function<void(const QJsonObject &)> answer)
{
    if (!connected()) {
        if (answer) answer(QJsonObject());
        return;
    }
    const int id = m_next++;
    q.insert(QStringLiteral("id"), id);
    if (answer) m_waiting.insert(id, std::move(answer));
    m_socket.write(QJsonDocument(q).toJson(QJsonDocument::Compact) + '\n');
    m_socket.flush();
    m_quiet.start();
}

void SpellClient::onReadyRead()
{
    m_buffer += m_socket.readAll();
    qsizetype nl;
    while ((nl = m_buffer.indexOf('\n')) >= 0) {
        const QJsonObject a = QJsonDocument::fromJson(m_buffer.left(nl)).object();
        m_buffer.remove(0, nl + 1);
        if (a.value(QLatin1String("op")).toString() == QLatin1String("changed")) {
            // Something changed for everyone: ask again
            forget();
            send(QJsonObject{{"op", "hello"}}, [this](const QJsonObject &h) {
                if (h.isEmpty()) return;
                m_on = h.value(QLatin1String("on")).toBool(true);
                m_langs = h.value(QLatin1String("langs")).toArray().toVariantList();
                m_off = h.value(QLatin1String("off")).toArray().toVariantList();
                emit changed();
            });
            continue;
        }
        const int id = a.value(QLatin1String("id")).toInt();
        if (auto answer = m_waiting.take(id)) answer(a);
    }
}

bool SpellClient::isOff(const QString &field) const
{
    if (field.isEmpty()) return false;
    for (const QVariant &v : m_off)
        if (v.toMap().value(QStringLiteral("field")).toString() == field) return true;
    return false;
}

int SpellClient::status(const QString &word)
{
    const auto it = m_known.constFind(word);
    if (it != m_known.constEnd()) return *it ? 1 : 0;
    if (m_unavailable) return 1;
    if (!m_asked.contains(word)) {
        m_asked.insert(word);
        m_queue << word;
        if (!m_batch.isActive()) m_batch.start();
    }
    return -1;
}

void SpellClient::askQueued()
{
    if (m_queue.isEmpty()) return;
    const QStringList words = m_queue.mid(0, 2000);
    m_queue = m_queue.mid(2000);
    if (!m_queue.isEmpty()) m_batch.start();
    send(QJsonObject{{"op", "check"}, {"words", QJsonArray::fromStringList(words)}}, [this, words](const QJsonObject &a) {
        if (a.isEmpty() || !a.contains(QLatin1String("bad"))) {
            for (const QString &w : words) m_asked.remove(w);
            if (m_unavailable) emit answered();   // (no service: nothing is wrong)
            return;
        }
        for (const QString &w : words) m_known.insert(w, true);
        for (const QJsonValue &i : a.value(QLatin1String("bad")).toArray()) m_known.insert(words.value(i.toInt()), false);
        for (const QJsonValue &u : a.value(QLatin1String("unchecked")).toArray()) {
            const QJsonArray pair = u.toArray();
            const int i = pair.at(0).toInt(-1);
            if (i >= 0 && i < words.size()) m_looks.insert(words.at(i), pair.at(1).toString().left(10));
        }
        emit answered();
    });
}

void SpellClient::prefetch(const QString &word)
{
    if (m_suggested.contains(word) || m_suggesting.contains(word)) return;
    m_suggesting.insert(word);
    send(QJsonObject{{"op", "suggest"}, {"word", word}}, [this, word](const QJsonObject &a) {
        m_suggesting.remove(word);
        if (a.isEmpty()) return;
        m_suggested.insert(word, Suggested{a.value(QLatin1String("words")).toVariant().toStringList(), a.value(QLatin1String("in")).toVariant().toStringList()});
    });
}

QStringList SpellClient::suggestions(const QString &word, QStringList *checkedIn)
{
    if (!m_suggested.contains(word)) {
        prefetch(word);
        // A right-click waits for them a moment (hunspell takes a few hundredths)
        QEventLoop loop;
        QTimer giveUp;
        giveUp.setSingleShot(true);
        connect(&giveUp, &QTimer::timeout, &loop, &QEventLoop::quit);
        giveUp.start(800);
        QTimer poll;
        connect(&poll, &QTimer::timeout, &loop, [this, word, &loop] {
            if (!m_suggesting.contains(word)) loop.quit();
        });
        poll.start(10);
        if (m_suggesting.contains(word)) loop.exec(QEventLoop::ExcludeUserInputEvents);
    }
    const Suggested s = m_suggested.value(word);
    if (checkedIn) *checkedIn = s.in;
    return s.words;
}

void SpellClient::add(const QString &word, const QString &app)
{
    m_known.insert(word, true);
    send(QJsonObject{{"op", "add"}, {"word", word}, {"app", app}});
    emit answered();
}

void SpellClient::setOff(const QString &field, const QString &place, bool off)
{
    // At once here; the service tells everyone else
    QVariantList list;
    for (const QVariant &v : std::as_const(m_off))
        if (v.toMap().value(QStringLiteral("field")).toString() != field) list << v;
    if (off) list << QVariantMap{{"field", field}, {"place", place}};
    m_off = list;
    send(QJsonObject{{"op", "off"}, {"field", field}, {"place", place}, {"off", off}});
    emit changed();
}

void SpellClient::words(std::function<void(const QVariantList &)> done)
{
    send(QJsonObject{{"op", "words"}}, [done](const QJsonObject &a) { done(a.value(QLatin1String("words")).toArray().toVariantList()); });
}

void SpellClient::kinds(const QStringList &codes, std::function<void(const QVariantList &)> done)
{
    send(QJsonObject{{"op", "kinds"}, {"codes", QJsonArray::fromStringList(codes)}},
         [done](const QJsonObject &a) { done(a.value(QLatin1String("kinds")).toArray().toVariantList()); });
}

void SpellClient::remove(const QString &word)
{
    send(QJsonObject{{"op", "remove"}, {"word", word}});
}

void SpellClient::refresh()
{
    if (m_socket.state() == QLocalSocket::ConnectedState) {
        send(QJsonObject{{"op", "hello"}}, [this](const QJsonObject &a) {
            if (a.isEmpty()) return;
            m_on = a.value(QLatin1String("on")).toBool(true);
            m_langs = a.value(QLatin1String("langs")).toArray().toVariantList();
            m_off = a.value(QLatin1String("off")).toArray().toVariantList();
            emit changed();
        });
    } else {
        connected();
    }
}
