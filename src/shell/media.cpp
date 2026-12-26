#include "media.h"

#include <algorithm>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDateTime>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QUrl>

namespace
{
const QString kPrefix = QStringLiteral("org.mpris.MediaPlayer2.");
const QString kPath = QStringLiteral("/org/mpris/MediaPlayer2");
const QString kRoot = QStringLiteral("org.mpris.MediaPlayer2");
const QString kPlayer = QStringLiteral("org.mpris.MediaPlayer2.Player");
const QString kProps = QStringLiteral("org.freedesktop.DBus.Properties");

// A value as D-Bus hands it over: variants unwrapped, a{sv} as a map
QVariant plain(const QVariant &v)
{
    if (v.userType() == qMetaTypeId<QDBusVariant>()) return plain(v.value<QDBusVariant>().variant());
    return v;
}

QVariantMap toMap(const QVariant &in)
{
    const QVariant v = plain(in);
    if (v.userType() == qMetaTypeId<QDBusArgument>()) {
        QVariantMap m;
        v.value<QDBusArgument>() >> m;
        for (auto it = m.begin(); it != m.end(); ++it) it.value() = plain(it.value());
        return m;
    }
    return v.toMap();
}

QStringList toStrings(const QVariant &in)
{
    const QVariant v = plain(in);
    if (v.userType() == qMetaTypeId<QDBusArgument>()) {
        QStringList l;
        v.value<QDBusArgument>() >> l;
        return l;
    }
    if (v.userType() == QMetaType::QString) return {v.toString()};
    return v.toStringList();
}

// Words from an app are shown as they come, but never at any length
QString shortText(const QString &s)
{
    QString t = s.simplified();
    if (t.size() > 200) t = t.left(200) + QStringLiteral("…");
    return t;
}

// A cover from a file on this computer, or nothing: an address on the web is
// never fetched (it would tell a site what is playing here)
QString coverFrom(const QString &url)
{
    if (url.isEmpty()) return {};
    const QUrl u(url);
    if (!u.isLocalFile()) return {};
    const QFileInfo fi(u.toLocalFile());
    if (!fi.isFile() || !fi.isReadable() || fi.size() > 20 * 1024 * 1024) return {};
    return QUrl::fromLocalFile(fi.absoluteFilePath()).toString();
}
} // namespace

MediaAgent::MediaAgent(QObject *parent) : QObject(parent)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"), QStringLiteral("org.freedesktop.DBus"),
                QStringLiteral("NameOwnerChanged"), this, SLOT(nameOwnerChanged(QString, QString, QString)));
    // Every player's changes, from whoever sends them; matched to a player by the sender
    bus.connect(QString(), kPath, kProps, QStringLiteral("PropertiesChanged"), this, SLOT(propertiesChanged(QDBusMessage)));
    bus.connect(QString(), kPath, kPlayer, QStringLiteral("Seeked"), this, SLOT(seeked(QDBusMessage)));
    if (QDBusConnectionInterface *iface = bus.interface()) {
        const QStringList names = iface->registeredServiceNames().value();
        for (const QString &n : names)
            if (n.startsWith(kPrefix)) add(n, iface->serviceOwner(n).value());
    }
    m_poll.setInterval(1000);
    connect(&m_poll, &QTimer::timeout, this, &MediaAgent::askPosition);
}

void MediaAgent::nameOwnerChanged(const QString &name, const QString &oldOwner, const QString &newOwner)
{
    if (!name.startsWith(kPrefix)) return;
    Q_UNUSED(oldOwner);
    if (newOwner.isEmpty()) {
        if (m_players.remove(name)) {
            if (m_chosen == name) m_chosen.clear();
            pickCurrent();
            emit changed();
        }
        return;
    }
    add(name, newOwner);
}

void MediaAgent::add(const QString &service, const QString &owner)
{
    Player &p = m_players[service];
    p.service = service;
    p.owner = owner;
    p.order = ++m_counter;
    fetch(service);
}

// Both interfaces' properties, all at once
void MediaAgent::fetch(const QString &service)
{
    for (const QString &iface : {kRoot, kPlayer}) {
        QDBusMessage msg = QDBusMessage::createMethodCall(service, kPath, kProps, QStringLiteral("GetAll"));
        msg << iface;
        auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg, 3000), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, service, iface](QDBusPendingCallWatcher *w) {
            w->deleteLater();
            const QDBusMessage reply = w->reply();
            auto it = m_players.find(service);
            if (it == m_players.end() || reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return;
            const QVariantMap props = toMap(reply.arguments().first());
            QVariantMap &into = iface == kRoot ? it->root : it->player;
            for (auto p = props.cbegin(); p != props.cend(); ++p) into.insert(p.key(), plain(p.value()));
            if (iface == kPlayer && into.value(QStringLiteral("PlaybackStatus")).toString() == QLatin1String("Playing"))
                it->active = QDateTime::currentMSecsSinceEpoch();
            pickCurrent();
            emit changed();
        });
    }
}

QString MediaAgent::serviceByOwner(const QString &owner) const
{
    for (const Player &p : m_players)
        if (p.owner == owner) return p.service;
    return {};
}

void MediaAgent::propertiesChanged(const QDBusMessage &msg)
{
    const QString service = serviceByOwner(msg.service());
    if (service.isEmpty() || msg.arguments().size() < 2) return;
    const QString iface = msg.arguments().at(0).toString();
    if (iface != kRoot && iface != kPlayer) return;
    Player &p = m_players[service];
    QVariantMap &into = iface == kRoot ? p.root : p.player;
    const QVariantMap changes = toMap(msg.arguments().at(1));
    const QString before = p.player.value(QStringLiteral("PlaybackStatus")).toString();
    for (auto it = changes.cbegin(); it != changes.cend(); ++it) into.insert(it.key(), plain(it.value()));
    // Some players only say what changed went stale; ask again
    if (msg.arguments().size() > 2 && !toStrings(msg.arguments().at(2)).isEmpty()) fetch(service);
    const QString after = p.player.value(QStringLiteral("PlaybackStatus")).toString();
    if (after != before) {
        p.active = QDateTime::currentMSecsSinceEpoch();
        if (m_chosen == service && after == QLatin1String("Stopped")) m_chosen.clear();
    }
    if (changes.contains(QStringLiteral("Metadata")) && service == m_current) { m_position = 0; emit positionChanged(); }
    pickCurrent();
    emit changed();
}

void MediaAgent::seeked(const QDBusMessage &msg)
{
    if (serviceByOwner(msg.service()) != m_current || msg.arguments().isEmpty()) return;
    m_position = msg.arguments().first().toLongLong() / 1e6;
    emit positionChanged();
}

// The one playing now (the latest to start), else the one chosen in the card,
// else the one that played last; a player that never played isn't shown
void MediaAgent::pickCurrent()
{
    QString best;
    qint64 bestActive = -1;
    for (const Player &p : m_players)
        if (p.player.value(QStringLiteral("PlaybackStatus")).toString() == QLatin1String("Playing") && p.active > bestActive) {
            best = p.service;
            bestActive = p.active;
        }
    if (best.isEmpty() && m_players.contains(m_chosen)) best = m_chosen;
    if (best.isEmpty())
        for (const Player &p : m_players) {
            const QString st = p.player.value(QStringLiteral("PlaybackStatus")).toString();
            if (st == QLatin1String("Paused") && p.active > bestActive) {
                best = p.service;
                bestActive = p.active;
            }
        }
    if (best != m_current) {
        m_current = best;
        m_position = 0;
        emit positionChanged();
        if (m_poll.isActive()) askPosition();
    }
}

// A video, not music: the top bar's capsule and the card show a film sign then.
// By the file's kind where its name says it ("song.mp3" in Zirah Video is
// music), else by the player: Zirah Video and the video players people install
// (a browser can't be told apart: music)
static bool isVideo(const QString &url, const QString &desktopEntry)
{
    const QUrl u(url);
    if (!u.path().isEmpty()) {
        const QString kind = QMimeDatabase().mimeTypeForFile(u.path(), QMimeDatabase::MatchExtension).name();
        if (kind.startsWith(QLatin1String("video/"))) return true;
        if (kind.startsWith(QLatin1String("audio/"))) return false;
    }
    static const QStringList players{QStringLiteral("org.zirah.video"), QStringLiteral("mpv"), QStringLiteral("vlc"), QStringLiteral("org.videolan.vlc"),
                                     QStringLiteral("org.gnome.totem"), QStringLiteral("totem"), QStringLiteral("io.github.celluloid_player.celluloid"),
                                     QStringLiteral("org.kde.haruna"), QStringLiteral("smplayer"), QStringLiteral("kodi"), QStringLiteral("org.gnome.showtime")};
    return players.contains(desktopEntry.toLower());
}

QVariantMap MediaAgent::describe(const Player &p)
{
    const QVariantMap md = toMap(p.player.value(QStringLiteral("Metadata")));
    QString name = shortText(p.root.value(QStringLiteral("Identity")).toString());
    if (name.isEmpty()) name = p.service.mid(kPrefix.size()).section(QLatin1Char('.'), 0, 0);
    QString title = shortText(md.value(QStringLiteral("xesam:title")).toString());
    if (title.isEmpty()) {
        // A file with no title: its name
        const QUrl u(md.value(QStringLiteral("xesam:url")).toString());
        if (u.isLocalFile()) title = shortText(QFileInfo(u.toLocalFile()).completeBaseName());
    }
    const qlonglong len = md.value(QStringLiteral("mpris:length")).toLongLong();
    auto can = [&](const char *k) { return p.player.value(QLatin1String(k)).toBool(); };
    return {
        {"service", p.service},
        {"name", name},
        {"desktopEntry", p.root.value(QStringLiteral("DesktopEntry")).toString()},
        {"video", isVideo(md.value(QStringLiteral("xesam:url")).toString(), p.root.value(QStringLiteral("DesktopEntry")).toString())},
        {"status", p.player.value(QStringLiteral("PlaybackStatus")).toString()},
        {"title", title},
        {"artist", shortText(toStrings(md.value(QStringLiteral("xesam:artist"))).join(QStringLiteral(", ")))},
        {"album", shortText(md.value(QStringLiteral("xesam:album")).toString())},
        {"art", coverFrom(md.value(QStringLiteral("mpris:artUrl")).toString())},
        {"length", len > 0 ? len / 1e6 : 0.0},
        {"canNext", can("CanGoNext")},
        {"canPrevious", can("CanGoPrevious")},
        {"canPause", can("CanPause")},
        {"canPlay", can("CanPlay")},
        {"canSeek", can("CanSeek")},
        {"canRaise", p.root.value(QStringLiteral("CanRaise")).toBool()},
    };
}

QVariantList MediaAgent::players() const
{
    QList<const Player *> list;
    for (const Player &p : m_players) {
        const QString st = p.player.value(QStringLiteral("PlaybackStatus")).toString();
        if (st == QLatin1String("Playing") || st == QLatin1String("Paused")) list << &p;
    }
    std::sort(list.begin(), list.end(), [](const Player *a, const Player *b) { return a->active != b->active ? a->active > b->active : a->order < b->order; });
    QVariantList out;
    for (const Player *p : list) out << describe(*p);
    return out;
}

QVariantMap MediaAgent::current() const
{
    auto it = m_players.constFind(m_current);
    return it == m_players.cend() ? QVariantMap() : describe(*it);
}

QString MediaAgent::serviceFor(const QString &service) const
{
    return service.isEmpty() ? m_current : service;
}

void MediaAgent::call(const QString &service, const QString &method, const QList<QVariant> &args)
{
    const QString s = serviceFor(service);
    if (s.isEmpty() || !m_players.contains(s)) return;
    QDBusMessage msg = QDBusMessage::createMethodCall(s, kPath, method == QLatin1String("Raise") ? kRoot : kPlayer, method);
    msg.setArguments(args);
    QDBusConnection::sessionBus().asyncCall(msg, 3000);
}

void MediaAgent::playPause(const QString &service) { call(service, QStringLiteral("PlayPause")); }
void MediaAgent::next(const QString &service) { call(service, QStringLiteral("Next")); }
void MediaAgent::previous(const QString &service) { call(service, QStringLiteral("Previous")); }
void MediaAgent::raise(const QString &service) { call(service, QStringLiteral("Raise")); }

void MediaAgent::setPosition(double seconds)
{
    auto it = m_players.constFind(m_current);
    if (it == m_players.cend()) return;
    const QVariantMap md = toMap(it->player.value(QStringLiteral("Metadata")));
    const QVariant tid = plain(md.value(QStringLiteral("mpris:trackid")));
    const QString track = tid.userType() == qMetaTypeId<QDBusObjectPath>() ? tid.value<QDBusObjectPath>().path() : tid.toString();
    const qlonglong us = qlonglong(qMax(0.0, seconds) * 1e6);
    if (!track.isEmpty()) call(m_current, QStringLiteral("SetPosition"), {QVariant::fromValue(QDBusObjectPath(track)), us});
    else call(m_current, QStringLiteral("Seek"), {qlonglong(us - qlonglong(m_position * 1e6))});
    m_position = seconds;
    emit positionChanged();
}

void MediaAgent::choose(const QString &service)
{
    if (!m_players.contains(service)) return;
    m_chosen = service;
    m_players[service].active = QDateTime::currentMSecsSinceEpoch();
    pickCurrent();
    emit changed();
}

void MediaAgent::watch(bool on)
{
    if (on) {
        askPosition();
        m_poll.start();
    } else {
        m_poll.stop();
    }
}

void MediaAgent::askPosition()
{
    if (m_current.isEmpty()) return;
    QDBusMessage msg = QDBusMessage::createMethodCall(m_current, kPath, kProps, QStringLiteral("Get"));
    msg << kPlayer << QStringLiteral("Position");
    const QString asked = m_current;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg, 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, asked](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage reply = w->reply();
        if (asked != m_current || reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return;
        const double pos = plain(reply.arguments().first()).toLongLong() / 1e6;
        if (!qFuzzyCompare(pos + 1, m_position + 1)) { m_position = pos; emit positionChanged(); }
    });
}
