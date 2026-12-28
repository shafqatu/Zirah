// SPDX-License-Identifier: GPL-3.0-or-later
#include "games.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace
{
const QString kService = QStringLiteral("org.zirah.Games");
const QString kPath = QStringLiteral("/org/zirah/Games");
const QString kInterface = QStringLiteral("org.zirah.Games1");

QVariant parse(const QString &json)
{
    const QJsonDocument d = QJsonDocument::fromJson(json.toUtf8());
    return d.isArray() ? QVariant(d.array().toVariantList()) : QVariant(d.object().toVariantMap());
}
} // namespace

GamesInfo::GamesInfo(QObject *parent) : QObject(parent)
{
    const QString sample = qEnvironmentVariable("ZIRAH_GAMES_SAMPLE");
    if (!sample.isEmpty()) {
        m_sample = m_running = true;
        QString words;
        QFile f(sample);
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
            m_state = o.value(QLatin1String("state")).toObject().toVariantMap();
            m_week = o.value(QLatin1String("week")).toObject().toVariantMap();
            m_sampleResults = o.value(QLatin1String("results")).toArray().toVariantList();
            words = o.value(QLatin1String("query")).toString();   // (Will it play? with words typed)
        }
        search(words);
        return;
    }
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(kService, kPath, kInterface, QStringLiteral("Changed"), this, SLOT(onChanged(QString)));
    bus.connect(kService, kPath, kInterface, QStringLiteral("PadEvent"), this, SLOT(onPadEvent(QString,QString,int,int)));
    m_refresh.setSingleShot(true);
    m_refresh.setInterval(120);
    connect(&m_refresh, &QTimer::timeout, this, [this] {
        // (the first call starts the service: D-Bus activation)
        call(QStringLiteral("State"), {}, [this](const QDBusPendingCall &c) {
            const QDBusPendingReply<QString> r = c;
            m_running = r.isValid();
            if (r.isValid()) m_state = parse(r.value()).toMap();
            emit changed();
        });
    });
    // Search after the typing stops for a moment
    m_searchSoon.setSingleShot(true);
    m_searchSoon.setInterval(180);
    connect(&m_searchSoon, &QTimer::timeout, this, [this] {
        const QString words = m_pendingQuery;
        const int ticket = ++m_searchTicket;
        call(QStringLiteral("Search"), {words}, [this, words, ticket](const QDBusPendingCall &c) {
            if (ticket != m_searchTicket) return;   // newer words since
            const QDBusPendingReply<QString> r = c;
            m_query = words;
            m_results = r.isValid() ? parse(r.value()).toList() : QVariantList();
            emit resultsChanged();
        });
    });
    refresh();
}

void GamesInfo::call(const QString &method, const QVariantList &args, std::function<void(const QDBusPendingCall &)> done)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, method);
    m.setArguments(args);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, 8000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [w, done = std::move(done)] {
        if (done) done(*w);
        w->deleteLater();
    });
}

void GamesInfo::refresh()
{
    if (!m_sample && !m_refresh.isActive()) m_refresh.start();
}

void GamesInfo::onChanged(const QString &json)
{
    m_state = parse(json).toMap();
    m_running = true;
    emit changed();
}

void GamesInfo::onPadEvent(const QString &pad, const QString &kind, int code, int value)
{
    if (m_watching) emit padEvent(pad, kind, code, value);
}

void GamesInfo::loadWeek()
{
    if (m_sample) { emit weekChanged(); return; }
    call(QStringLiteral("Week"), {}, [this](const QDBusPendingCall &c) {
        const QDBusPendingReply<QString> r = c;
        if (!r.isValid()) return;
        m_week = parse(r.value()).toMap();
        emit weekChanged();
    });
}

void GamesInfo::search(const QString &words)
{
    const QString w = words.trimmed().left(80);
    if (m_sample) {
        m_query = w;
        m_results.clear();
        for (const QVariant &v : std::as_const(m_sampleResults))
            if (w.isEmpty() || v.toMap().value(QStringLiteral("name")).toString().contains(w, Qt::CaseInsensitive)) m_results << v;
        emit resultsChanged();
        return;
    }
    if (w.isEmpty()) {
        ++m_searchTicket;
        m_searchSoon.stop();
        m_query.clear();
        m_results.clear();
        emit resultsChanged();
        return;
    }
    m_pendingQuery = w;
    m_searchSoon.start();
}

void GamesInfo::set(const QString &key, const QVariant &value)
{
    if (m_sample) {
        QVariantMap s = m_state.value(QStringLiteral("settings")).toMap();
        s.insert(key, value);
        m_state.insert(QStringLiteral("settings"), s);
        emit changed();
        return;
    }
    call(QStringLiteral("Set"), {key, QVariant::fromValue(QDBusVariant(value))}, [this](const QDBusPendingCall &) { refresh(); });
}

void GamesInfo::rumble(const QString &pad)
{
    if (m_sample) { emit buzzed(pad, true); return; }
    call(QStringLiteral("Rumble"), {pad}, [this, pad](const QDBusPendingCall &c) {
        const QDBusPendingReply<bool> r = c;
        emit buzzed(pad, r.isValid() && r.value());
    });
}

void GamesInfo::watch(bool on)
{
    if (m_watching == on) return;
    m_watching = on;
    if (!m_sample) call(QStringLiteral("Watch"), {on}, nullptr);
}
