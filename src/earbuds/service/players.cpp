#include "players.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>

namespace earbuds
{
namespace
{
const QString kPrefix = QStringLiteral("org.mpris.MediaPlayer2.");
const QString kPath = QStringLiteral("/org/mpris/MediaPlayer2");
const QString kRoot = QStringLiteral("org.mpris.MediaPlayer2");
const QString kPlayer = QStringLiteral("org.mpris.MediaPlayer2.Player");
const QString kProps = QStringLiteral("org.freedesktop.DBus.Properties");

QDBusConnection bus() { return QDBusConnection::sessionBus(); }
QVariant plain(const QVariant &v) { return v.userType() == qMetaTypeId<QDBusVariant>() ? plain(v.value<QDBusVariant>().variant()) : v; }
QVariantMap map(const QVariant &in)
{
    const QVariant v = plain(in);
    return v.userType() == qMetaTypeId<QDBusArgument>() ? qdbus_cast<QVariantMap>(v) : v.toMap();
}
}

Players::Players(QObject *parent) : QObject(parent)
{
    bus().connect(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"), QStringLiteral("org.freedesktop.DBus"), QStringLiteral("NameOwnerChanged"),
                  this, SLOT(owner(QString, QString, QString)));
    bus().connect(QString(), kPath, kProps, QStringLiteral("PropertiesChanged"), this, SLOT(props(QDBusMessage)));
    if (QDBusConnectionInterface *i = bus().interface())
        for (const QString &n : i->registeredServiceNames().value())
            if (n.startsWith(kPrefix)) owner(n, {}, i->serviceOwner(n).value());
}

void Players::owner(const QString &name, const QString &, const QString &now)
{
    if (!name.startsWith(kPrefix)) return;
    if (now.isEmpty()) { m_players.remove(name); check(); return; }
    m_players[name].owner = now;
    fetch(name);
}

void Players::fetch(const QString &service)
{
    for (const QString &iface : {kPlayer, kRoot}) {
        QDBusMessage m = QDBusMessage::createMethodCall(service, kPath, kProps, QStringLiteral("GetAll"));
        m << iface;
        auto *w = new QDBusPendingCallWatcher(bus().asyncCall(m, 3000), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, service] {
            w->deleteLater();
            const QDBusMessage r = w->reply();
            if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) take(service, map(r.arguments().first()));
        });
    }
}

void Players::take(const QString &service, const QVariantMap &p)
{
    const auto it = m_players.find(service);
    if (it == m_players.end()) return;
    if (p.contains(QStringLiteral("Identity"))) it->app = plain(p.value(QStringLiteral("Identity"))).toString().simplified().left(80);
    if (p.contains(QStringLiteral("CanPause"))) it->canPause = plain(p.value(QStringLiteral("CanPause"))).toBool();
    if (p.contains(QStringLiteral("Metadata")))
        it->title = plain(map(p.value(QStringLiteral("Metadata"))).value(QStringLiteral("xesam:title"))).toString().simplified().left(120);
    if (p.contains(QStringLiteral("PlaybackStatus"))) {
        const QString s = plain(p.value(QStringLiteral("PlaybackStatus"))).toString();
        if (s != it->status) { it->status = s; it->at = ++m_count; }
    }
    check();
}

void Players::props(const QDBusMessage &m)
{
    if (m.arguments().size() < 2) return;
    const QString iface = m.arguments().first().toString();
    if (iface != kPlayer && iface != kRoot) return;
    for (auto it = m_players.cbegin(); it != m_players.cend(); ++it)
        if (it->owner == m.service()) { take(it.key(), map(m.arguments().at(1))); return; }
}

void Players::check()
{
    const bool now = playing();
    if (now == m_was) return;
    m_was = now;
    emit playingChanged(now);
}

bool Players::playing() const
{
    for (const Player &p : m_players) if (p.status == QLatin1String("Playing")) return true;
    return false;
}

QString Players::latest() const
{
    QString best;
    qint64 at = -1;
    bool playing = false;
    for (auto it = m_players.cbegin(); it != m_players.cend(); ++it) {
        const bool p = it->status == QLatin1String("Playing");
        if (!p && it->status != QLatin1String("Paused")) continue;
        if ((p && !playing) || (p == playing && it->at > at)) { best = it.key(); at = it->at; playing = p; }
    }
    return best;
}

QString Players::app() const { return m_players.value(latest()).app; }
QString Players::title() const
{
    const Player p = m_players.value(latest());
    return p.title.isEmpty() ? p.app : p.title;
}

void Players::send(const QString &service, const QString &method)
{
    if (!service.isEmpty()) bus().asyncCall(QDBusMessage::createMethodCall(service, kPath, kPlayer, method), 3000);
}

void Players::pause()
{
    m_paused.clear();
    for (auto it = m_players.cbegin(); it != m_players.cend(); ++it)
        if (it->status == QLatin1String("Playing") && it->canPause) { m_paused << it.key(); send(it.key(), QStringLiteral("Pause")); }
}

void Players::resume()
{
    for (const QString &s : std::as_const(m_paused))
        if (m_players.value(s).status == QLatin1String("Paused")) send(s, QStringLiteral("Play"));
    m_paused.clear();
}

void Players::press(const QString &what)
{
    // "Play" and "Pause" both mean the one button: what it does follows what's playing
    const QString to = latest();
    if (what == QLatin1String("Play") || what == QLatin1String("Pause") || what == QLatin1String("PlayPause"))
        send(to, m_players.value(to).status == QLatin1String("Playing") ? QStringLiteral("Pause") : QStringLiteral("Play"));
    else send(to, what);
}
}
