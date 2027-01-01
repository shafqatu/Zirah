#include "nearby.h"
#include "buscaller.h"

#include "opener.h"
#include "trust.hpp"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDateTime>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>

namespace
{
const QString kService = QStringLiteral("org.zirah.Nearby");
const QString kPath = QStringLiteral("/org/zirah/Nearby");
const QString kInterface = QStringLiteral("org.zirah.Nearby1");
const char *kProgram = "/usr/bin/zirah-nearby";

QVariantMap parse(const QString &json) { return QJsonDocument::fromJson(json.toUtf8()).toVariant().toMap(); }
}

NearbyAgent::NearbyAgent(QObject *parent) : QObject(parent)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(kService, kPath, kInterface, QStringLiteral("Asking"), this, SLOT(onAsking(QString)));
    bus.connect(kService, kPath, kInterface, QStringLiteral("AskDone"), this, SLOT(onAskDone(QString)));
    bus.connect(kService, kPath, kInterface, QStringLiteral("Message"), this, SLOT(onMessage(QString)));
    bus.connect(kService, kPath, kInterface, QStringLiteral("Received"), this, SLOT(onReceived(QString)));
    bus.connect(kService, kPath, kInterface, QStringLiteral("Changed"), this, SLOT(onChanged()));
    // Progress cards follow Changed; the countdowns need nothing from here
    m_refresh.setSingleShot(true);
    m_refresh.setInterval(200);
    connect(&m_refresh, &QTimer::timeout, this, &NearbyAgent::refresh);
    // Cards asked for before the shell (re)started, and the tile's state
    QTimer::singleShot(1500, this, &NearbyAgent::refresh);
}

// The real Nearby Share owns the name: its file, unsteered
bool NearbyAgent::genuine()
{
#ifdef ZIRAH_NEARBY_TESTING
    return true;
#else
    QDBusConnectionInterface *bus = QDBusConnection::sessionBus().interface();
    if (!bus) return false;
    const zirah::BusCaller service = zirah::busCallerOf(QDBusConnection::sessionBus(), kService);
    if (!service.known()) { qWarning("zirah-shell: Nearby Share's service has no process the bus can name"); return false; }
    if (!zirah_trust::runs(pid_t(service.pid), kProgram)) { qWarning("zirah-shell: org.zirah.Nearby (pid %u) isn't %s", service.pid, kProgram); return false; }
    const std::string why = zirah_trust::distrust(pid_t(service.pid), kProgram);
    if (!why.empty()) qWarning("zirah-shell: not showing Nearby Share's cards: its service %s", why.c_str());
    return why.empty();
#endif
}

void NearbyAgent::onChanged() { if (!m_refresh.isActive()) m_refresh.start(); }

void NearbyAgent::refresh()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.interface() || !bus.interface()->isServiceRegistered(kService).value()) {
        if (!m_status.isEmpty()) { m_status.clear(); emit statusChanged(); }
        return;
    }
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(QDBusMessage::createMethodCall(kService, kPath, kInterface, QStringLiteral("Status"))), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty() || !genuine()) return;
        QVariantMap s = parse(r.arguments().first().toString());
        // Cards for what is coming in now (with Stop), and any asks the shell missed
        const QVariantList incoming = s.value(QStringLiteral("incoming")).toList();
        QVariantList cards;
        QSet<QString> live;
        for (const QVariant &v : std::as_const(m_cards)) {
            const QVariantMap c = v.toMap();
            if (c.value(QStringLiteral("kind")).toString() != QLatin1String("receiving")) cards.append(c);
        }
        for (const QVariant &v : incoming) {
            QVariantMap c = v.toMap();
            c.insert(QStringLiteral("kind"), QStringLiteral("receiving"));
            c.insert(QStringLiteral("session"), c.value(QStringLiteral("id")));
            c.insert(QStringLiteral("id"), QStringLiteral("in:") + c.value(QStringLiteral("id")).toString());
            // A speed from the last two readings
            for (const QVariant &old : std::as_const(m_cards)) {
                const QVariantMap o = old.toMap();
                if (o.value(QStringLiteral("id")) != c.value(QStringLiteral("id"))) continue;
                const double dt = (QDateTime::currentMSecsSinceEpoch() - o.value(QStringLiteral("at")).toLongLong()) / 1000.0;
                const double db = c.value(QStringLiteral("got")).toDouble() - o.value(QStringLiteral("got")).toDouble();
                c.insert(QStringLiteral("speed"), dt > 0.1 && db >= 0 ? db / dt : o.value(QStringLiteral("speed")).toDouble());
            }
            c.insert(QStringLiteral("at"), QDateTime::currentMSecsSinceEpoch());
            cards.append(c);
        }
        for (const QVariant &v : s.value(QStringLiteral("asks")).toList()) {
            QVariantMap a = v.toMap();
            bool have = false;
            for (const QVariant &c : std::as_const(cards)) have = have || c.toMap().value(QStringLiteral("id")) == a.value(QStringLiteral("id"));
            if (!have) { a.insert(QStringLiteral("kind"), QStringLiteral("ask")); cards.prepend(a); }
        }
        m_cards = cards;
        emit cardsChanged();
        s.remove(QStringLiteral("history"));   // the tile doesn't need it
        s.remove(QStringLiteral("peers"));
        m_status = s;
        emit statusChanged();
    });
}

void NearbyAgent::addCard(const QVariantMap &card)
{
    removeCard(card.value(QStringLiteral("id")).toString());
    m_cards.prepend(card);
    emit cardsChanged();
}

void NearbyAgent::removeCard(const QString &id)
{
    for (int i = m_cards.size() - 1; i >= 0; --i)
        if (m_cards.at(i).toMap().value(QStringLiteral("id")).toString() == id) m_cards.removeAt(i);
    emit cardsChanged();
}

void NearbyAgent::onAsking(const QString &json)
{
    if (!genuine()) return;
    QVariantMap c = parse(json);
    c.insert(QStringLiteral("kind"), QStringLiteral("ask"));
    addCard(c);
}

void NearbyAgent::onAskDone(const QString &id) { removeCard(id); }

void NearbyAgent::onMessage(const QString &json)
{
    if (!genuine()) return;
    QVariantMap c = parse(json);
    c.insert(QStringLiteral("kind"), QStringLiteral("message"));
    // A link in it, to open on a click (never by itself)
    const QString text = c.value(QStringLiteral("text")).toString();
    static const QRegularExpression link(QStringLiteral("https?://[^\\s<>\"]+"));
    const auto m = link.match(text);
    if (m.hasMatch()) c.insert(QStringLiteral("link"), m.captured(0));
    addCard(c);
}

void NearbyAgent::onReceived(const QString &json)
{
    if (!genuine()) return;
    QVariantMap c = parse(json);
    c.insert(QStringLiteral("kind"), QStringLiteral("done"));
    c.insert(QStringLiteral("id"), QStringLiteral("done:") + c.value(QStringLiteral("id")).toString());
    const QString id = c.value(QStringLiteral("id")).toString();
    addCard(c);
    // Gone by itself after a while; it stays in Nearby Share's Received page
    QTimer::singleShot(15000, this, [this, id] { removeCard(id); });
}

void NearbyAgent::call(const QString &method, const QVariantList &args)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, method);
    m.setArguments(args);
    QDBusConnection::sessionBus().asyncCall(m);
}

void NearbyAgent::answer(const QString &id, bool accept, bool always)
{
    // "Always accept" also keeps the device as one you know
    call(QStringLiteral("Answer"), {id, accept, always, accept && always});
    removeCard(id);
}

void NearbyAgent::stop(const QString &sessionId) { call(QStringLiteral("StopReceiving"), {sessionId}); }

void NearbyAgent::dismiss(const QString &id) { removeCard(id); }

void NearbyAgent::copy(const QString &text)
{
    if (QClipboard *c = QGuiApplication::clipboard()) c->setText(text);
}

void NearbyAgent::openLink(const QString &url)
{
    const QUrl u(url, QUrl::StrictMode);
    if (!u.isValid() || (u.scheme() != QLatin1String("https") && u.scheme() != QLatin1String("http"))) return;
    QString app = zirah::defaultAppForType(QStringLiteral("x-scheme-handler/https"));
    if (app.isEmpty()) app = QStringLiteral("firefox-esr");
    const QStringList argv = zirah::appCommand(app, u.toString(QUrl::FullyEncoded));
    if (!argv.isEmpty()) zirah::launchDetached(argv, app);
}

void NearbyAgent::showFiles(const QString &path)
{
    // Files opens the folder with the file chosen
    const QFileInfo fi(path);
    zirah::launchApp(QStringLiteral("org.zirah.Files"), {fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath()});
}

void NearbyAgent::setMode(const QString &mode)
{
    call(QStringLiteral("SetMode"), {mode});
    QTimer::singleShot(300, this, &NearbyAgent::refresh);
}

void NearbyAgent::openApp(const QString &page)
{
    zirah::launchApp(QStringLiteral("org.zirah.Nearby"), page.isEmpty() ? QStringList{} : QStringList{QStringLiteral("--page"), page});
}
