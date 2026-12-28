#include "notifications.h"
#include "capture.h"
#include "shell.h"
#include "language.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

namespace {
NotificationServer *s_instance = nullptr;
constexpr int kBannerMs = 5000;
constexpr int kFirstBannerMs = 12000;
constexpr int kKeep = 200;   // notifications kept in the list at most

QString settingsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/notifications.json");
}
// Kept on this computer only, in the state folder
QString stateDir()
{
    const QString base = qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + QStringLiteral("/.local/state"));
    return base + QStringLiteral("/zirah");
}
QString listPath() { return stateDir() + QStringLiteral("/notifications.json"); }
QString statsPath() { return stateDir() + QStringLiteral("/notification-apps.json"); }

bool writeJson(const QString &path, const QJsonDocument &doc)
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(doc.toJson(QJsonDocument::Compact));
    return f.commit();
}
QJsonDocument readJson(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.read(4 << 20)) : QJsonDocument();
}

// Bodies may carry a little markup; Zirah shows plain text
QString plain(QString s)
{
    static const QRegularExpression tags(QStringLiteral("<[^>]*>"));
    s.remove(tags);
    s.replace(QStringLiteral("&lt;"), QStringLiteral("<")).replace(QStringLiteral("&gt;"), QStringLiteral(">"))
     .replace(QStringLiteral("&quot;"), QStringLiteral("\"")).replace(QStringLiteral("&apos;"), QStringLiteral("'"))
     .replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    return s.trimmed();
}

bool validTime(const QString &t)
{
    static const QRegularExpression re(QStringLiteral("^([01][0-9]|2[0-3]):[0-5][0-9]$"));
    return re.match(t).hasMatch();
}
int minutes(const QString &t) { return t.left(2).toInt() * 60 + t.mid(3, 2).toInt(); }
}   // namespace

NotificationServer::NotificationServer(QObject *parent) : QObject(parent)
{
    s_instance = this;
    loadSettings();
    loadList();
    m_quietReason = computeQuiet();
    // The schedule's edges: look again every half minute
    m_clock.setInterval(30000);
    connect(&m_clock, &QTimer::timeout, this, &NotificationServer::reconsider);
    m_clock.start();
    // The list is written a moment after it changes, not on every change
    m_saveList.setSingleShot(true);
    m_saveList.setInterval(2000);
    connect(&m_saveList, &QTimer::timeout, this, &NotificationServer::saveList);
    connect(this, &NotificationServer::changed, &m_saveList, qOverload<>(&QTimer::start));
    // Do Not Disturb for a while ends by itself
    m_dndEnd.setSingleShot(true);
    connect(&m_dndEnd, &QTimer::timeout, this, [this] { setDoNotDisturb(false); });
    if (m_dnd && m_dndUntil.isValid()) m_dndEnd.start(qMax<qint64>(1000, QDateTime::currentDateTime().msecsTo(m_dndUntil)));
    // The Undo card goes after a few seconds
    m_lastChangeEnd.setSingleShot(true);
    m_lastChangeEnd.setInterval(8000);
    connect(&m_lastChangeEnd, &QTimer::timeout, this, [this] { m_lastChange.clear(); emit changed(); });
}

NotificationServer *NotificationServer::instance() { return s_instance; }

NotificationServer *NotificationServer::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance) new NotificationServer(nullptr);
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

bool NotificationServer::registerOnBus()
{
    new NotificationsAdaptor(this);
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerObject(QStringLiteral("/org/freedesktop/Notifications"), this)) return false;
    // Replace another notification server (a leftover one) rather than queue behind it
    const auto reply = bus.interface()->registerService(QStringLiteral("org.freedesktop.Notifications"),
                                                       QDBusConnectionInterface::ReplaceExistingService,
                                                       QDBusConnectionInterface::AllowReplacement);
    // The screen shared or recorded may make it quiet
    if (CaptureMonitor *c = CaptureMonitor::instance()) connect(c, &CaptureMonitor::changed, this, &NotificationServer::reconsider);
    // …and so may a window going full screen
    if (ShellController *s = ShellController::instance()) connect(s, &ShellController::windowsChanged, this, &NotificationServer::reconsider);
    return reply.isValid() && reply.value() == QDBusConnectionInterface::ServiceRegistered;
}

// ---- settings ---------------------------------------------------------------

void NotificationServer::loadSettings()
{
    const QJsonObject o = readJson(settingsPath()).object();
    m_dnd = o.value(QLatin1String("doNotDisturb")).toBool();
    m_schedule = o.value(QLatin1String("schedule")).toBool(true);
    const QString from = o.value(QLatin1String("from")).toString(), to = o.value(QLatin1String("to")).toString();
    if (validTime(from)) m_from = from;
    if (validTime(to)) m_to = to;
    m_whileSharing = o.value(QLatin1String("whileSharing")).toBool(true);
    m_whileFullscreen = o.value(QLatin1String("whileFullscreen")).toBool(false);
    const int keep = o.value(QLatin1String("keepDays")).toInt(7);
    m_keepDays = (keep == 1 || keep == 7 || keep == 30) ? keep : 7;
    // Do Not Disturb for a while: over already, or still on until then
    m_dndUntil = QDateTime::fromString(o.value(QLatin1String("dndUntil")).toString(), Qt::ISODate);
    if (m_dndUntil.isValid() && m_dndUntil <= QDateTime::currentDateTime()) { m_dnd = false; m_dndUntil = QDateTime(); }
    if (!m_dnd) m_dndUntil = QDateTime();
    for (const auto &v : o.value(QLatin1String("asked")).toArray()) if (v.isString()) m_asked.insert(v.toString());
    const QJsonObject apps = o.value(QLatin1String("apps")).toObject();
    for (auto it = apps.begin(); it != apps.end(); ++it) {
        const QString mode = it.value().toString();
        if (mode == QLatin1String("list") || mode == QLatin1String("off")) m_modes.insert(it.key(), mode);
    }
    // How often each app notified (for the page's last 7 days)
    const QJsonObject stats = readJson(statsPath()).object();
    for (auto it = stats.begin(); it != stats.end(); ++it) {
        const QJsonObject s = it.value().toObject();
        AppStats a;
        a.name = s.value(QLatin1String("name")).toString();
        a.appId = s.value(QLatin1String("appId")).toString();
        a.icon = s.value(QLatin1String("icon")).toString();
        a.last = QDateTime::fromString(s.value(QLatin1String("last")).toString(), Qt::ISODate);
        const QJsonObject days = s.value(QLatin1String("days")).toObject();
        for (auto d = days.begin(); d != days.end(); ++d) a.days.insert(d.key(), d.value().toInt());
        m_stats.insert(it.key(), a);
    }
}

void NotificationServer::saveSettings()
{
    QJsonObject apps;
    for (auto it = m_modes.cbegin(); it != m_modes.cend(); ++it) apps.insert(it.key(), it.value());
    QStringList asked(m_asked.cbegin(), m_asked.cend());
    asked.sort();
    QJsonObject o{{"doNotDisturb", m_dnd}, {"schedule", m_schedule}, {"from", m_from}, {"to", m_to},
                  {"whileSharing", m_whileSharing}, {"whileFullscreen", m_whileFullscreen},
                  {"keepDays", m_keepDays}, {"apps", apps}, {"asked", QJsonArray::fromStringList(asked)}};
    if (m_dnd && m_dndUntil.isValid()) o.insert(QStringLiteral("dndUntil"), m_dndUntil.toString(Qt::ISODate));
    writeJson(settingsPath(), QJsonDocument(o));
}

void NotificationServer::saveStats()
{
    // Two weeks of days per app is plenty for the page's last 7
    const QString oldest = QDate::currentDate().addDays(-14).toString(Qt::ISODate);
    QJsonObject out;
    for (auto it = m_stats.begin(); it != m_stats.end(); ++it) {
        QJsonObject days;
        for (auto d = it->days.begin(); d != it->days.end(); ) {
            if (d.key() < oldest) { d = it->days.erase(d); continue; }
            days.insert(d.key(), d.value());
            ++d;
        }
        out.insert(it.key(), QJsonObject{{"name", it->name}, {"appId", it->appId}, {"icon", it->icon},
                                         {"last", it->last.toString(Qt::ISODate)}, {"days", days}});
    }
    writeJson(statsPath(), QJsonDocument(out));
}

QVariantMap NotificationServer::settings() const
{
    return {{"schedule", m_schedule}, {"from", m_from}, {"to", m_to}, {"whileSharing", m_whileSharing},
            {"whileFullscreen", m_whileFullscreen}, {"keepDays", m_keepDays}};
}

QString NotificationServer::setSetting(const QString &key, const QString &value)
{
    const bool on = value == QLatin1String("true") || value == QLatin1String("on") || value == QLatin1String("1");
    if (key == QLatin1String("schedule")) m_schedule = on;
    else if (key == QLatin1String("whileSharing")) m_whileSharing = on;
    else if (key == QLatin1String("whileFullscreen")) m_whileFullscreen = on;
    else if (key == QLatin1String("doNotDisturb")) { setDoNotDisturb(on); return {}; }
    else if (key == QLatin1String("from") || key == QLatin1String("to")) {
        if (!validTime(value)) return tr("That isn’t a time (like 22:00).");
        (key == QLatin1String("from") ? m_from : m_to) = value;
    } else if (key == QLatin1String("keepDays")) {
        const int n = value.toInt();
        if (n != 1 && n != 7 && n != 30) return tr("Keep them a day, a week or a month.");
        m_keepDays = n;
        prune();
    } else return tr("That isn’t a setting.");
    saveSettings();
    reconsider();
    emit changed();
    return {};
}

QString NotificationServer::setAppMode(const QString &appKey, const QString &mode)
{
    if (appKey.isEmpty() || appKey.size() > 200) return tr("That isn’t an app.");
    if (mode != QLatin1String("banners") && mode != QLatin1String("list") && mode != QLatin1String("off")) return tr("That isn’t a choice.");
    if (mode == QLatin1String("banners")) m_modes.remove(appKey); else m_modes.insert(appKey, mode);
    saveSettings();
    // Off: what it sent goes from the list too
    if (mode == QLatin1String("off")) {
        const QList<Note> all = m_notes;
        for (const Note &n : all) if (keyFor(n.app, n.appId) == appKey) close(n.id, 2);
    }
    emit changed();
    return {};
}

QVariantList NotificationServer::apps() const
{
    QList<QPair<int, QVariantMap>> rows;
    const QDate today = QDate::currentDate();
    for (auto it = m_stats.cbegin(); it != m_stats.cend(); ++it) {
        QVariantList week;
        int total = 0;
        for (int i = 6; i >= 0; --i) {
            const int n = it->days.value(today.addDays(-i).toString(Qt::ISODate));
            week << n;
            total += n;
        }
        rows << qMakePair(total, QVariantMap{{"key", it.key()}, {"name", it->name}, {"appId", it->appId}, {"icon", it->icon},
                                              {"mode", m_modes.value(it.key(), QStringLiteral("banners"))}, {"week", week}, {"total", total},
                                              {"last", it->last.toString(Qt::ISODate)}});
    }
    std::sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) {
        if (a.first != b.first) return a.first > b.first;
        return a.second.value("last").toString() > b.second.value("last").toString();
    });
    QVariantList out;
    for (const auto &r : rows) out << r.second;
    return out;
}

// ---- quiet ------------------------------------------------------------------

QString NotificationServer::computeQuiet() const
{
    if (m_dnd) return QStringLiteral("hand");
    if (m_schedule) {
        const QTime t = QTime::currentTime();
        const int now = t.hour() * 60 + t.minute(), from = minutes(m_from), to = minutes(m_to);
        // "22:00 to 07:00" runs past midnight
        const bool in = from <= to ? (now >= from && now < to) : (now >= from || now < to);
        if (in && from != to) return QStringLiteral("schedule");
    }
    if (m_whileSharing)
        if (CaptureMonitor *c = CaptureMonitor::instance(); c && !c->sessions().isEmpty()) return QStringLiteral("sharing");
    // (after "sharing": timers and alarms keep their own rule for that one)
    if (m_game) return QStringLiteral("game");
    if (m_whileFullscreen)
        if (ShellController *s = ShellController::instance(); s && s->focused().value(QStringLiteral("fullscreen")).toBool())
            return QStringLiteral("fullscreen");
    return {};
}

void NotificationServer::reconsider()
{
    const QString why = computeQuiet();
    if (why == m_quietReason) return;
    m_quietReason = why;
    // Becoming quiet hides what is showing, except urgent ones. A transient one
    // is never listed, so it's over: its app hears so (it may be waiting for it).
    if (!why.isEmpty()) {
        QList<uint> over;
        for (Note &n : m_notes) {
            if (n.urgency >= 2 || !n.banner) continue;
            n.banner = false;
            if (n.transient) over << n.id;
        }
        for (uint id : std::as_const(over)) close(id, 1);
    }
    emit changed();
}

void NotificationServer::setGameQuiet(bool on)
{
    if (on == m_game) return;
    m_game = on;
    reconsider();
}

void NotificationServer::setDoNotDisturb(bool on)
{
    // (by hand: until switched off again)
    const bool timed = m_dndUntil.isValid();
    m_dndUntil = QDateTime();
    m_dndEnd.stop();
    if (m_dnd == on) { if (timed) { saveSettings(); emit changed(); } return; }
    m_dnd = on;
    saveSettings();
    reconsider();
    emit changed();
}

void NotificationServer::quietFor(const QString &howLong)
{
    const QDateTime now = QDateTime::currentDateTime();
    QDateTime until;
    if (howLong == QLatin1String("hour")) {
        until = now.addSecs(3600);
    } else if (howLong == QLatin1String("morning")) {
        // The schedule's end when it has one, else 7:00; tomorrow's, unless it's still night
        const QTime end = QTime::fromString(m_schedule ? m_to : QStringLiteral("07:00"), QStringLiteral("HH:mm"));
        until = QDateTime(now.date(), end.isValid() ? end : QTime(7, 0));
        if (until <= now.addSecs(1800)) until = until.addDays(1);
    } else {
        setDoNotDisturb(false);
        return;
    }
    setDoNotDisturb(true);
    m_dndUntil = until;
    m_dndEnd.start(qMax<qint64>(1000, now.msecsTo(until)));
    saveSettings();
    emit changed();
}

QString NotificationServer::quietUntil() const
{
    return m_dnd && m_dndUntil.isValid() ? zirah::language::clock(m_dndUntil) : QString();
}

// ---- how each app may notify, from its notifications --------------------------

void NotificationServer::choose(const QString &appKey, const QString &mode)
{
    const QString before = m_modes.value(appKey, QStringLiteral("banners"));
    if (!setAppMode(appKey, mode).isEmpty()) return;
    // The question on its first banner is answered
    for (Note &n : m_notes) if (keyFor(n.app, n.appId) == appKey) n.first = false;
    QString name = m_stats.value(appKey).name;
    if (name.isEmpty()) name = appKey;
    m_lastChange = {{"key", appKey}, {"name", name}, {"mode", mode}, {"before", before}};
    m_lastChangeEnd.start();
    emit changed();
}

void NotificationServer::undoChoice()
{
    if (m_lastChange.isEmpty()) return;
    setAppMode(m_lastChange.value("key").toString(), m_lastChange.value("before").toString());
    m_lastChange.clear();
    m_lastChangeEnd.stop();
    emit changed();
}

void NotificationServer::keep(uint id)
{
    for (Note &n : m_notes) {
        if (n.id != id || !n.first) continue;
        n.first = false;
        emit changed();
        return;
    }
}

// ---- the list ---------------------------------------------------------------

QString NotificationServer::keyFor(const QString &appName, const QString &appId)
{
    return !appId.isEmpty() ? appId : appName.trimmed().toLower();
}

QVariantMap NotificationServer::toMap(const Note &n) const
{
    QVariantList actions;
    for (const auto &[key, label] : n.actions)
        if (key != QLatin1String("default")) actions << QVariantMap{{"key", key}, {"label", label}};
    const bool today = n.time.date() == QDate::currentDate();
    return QVariantMap{{"id", n.id}, {"app", n.app}, {"appId", n.appId}, {"icon", n.icon}, {"summary", n.summary}, {"body", n.body},
                       {"actions", actions}, {"hasDefault", std::any_of(n.actions.cbegin(), n.actions.cend(), [](const auto &a) { return a.first == QLatin1String("default"); })},
                       {"urgency", n.urgency}, {"time", today ? zirah::language::clock(n.time) : n.time.toString(QStringLiteral("d MMM ")) + zirah::language::clock(n.time)}, {"read", n.read},
                       // How its app may notify (the "⋯" menu), and whether this banner asks
                       {"key", keyFor(n.app, n.appId)}, {"mode", m_modes.value(keyFor(n.app, n.appId), QStringLiteral("banners"))}, {"first", n.first}};
}

QVariantList NotificationServer::items() const
{
    QVariantList out;
    for (const Note &n : m_notes) if (!n.transient) out << toMap(n);
    return out;
}

QVariantList NotificationServer::banners() const
{
    QVariantList out;
    for (const Note &n : m_notes) if (n.banner) out << toMap(n);
    return out;
}

int NotificationServer::unread() const
{
    int count = 0;
    for (const Note &n : m_notes) if (!n.read && !n.transient) ++count;
    return count;
}

void NotificationServer::loadList()
{
    const QJsonArray list = readJson(listPath()).array();
    for (const auto &v : list) {
        const QJsonObject o = v.toObject();
        Note n;
        n.id = m_nextId++;
        n.app = o.value(QLatin1String("app")).toString();
        n.appId = o.value(QLatin1String("appId")).toString();
        n.icon = o.value(QLatin1String("icon")).toString();
        n.summary = o.value(QLatin1String("summary")).toString();
        n.body = o.value(QLatin1String("body")).toString();
        n.urgency = qBound(0, o.value(QLatin1String("urgency")).toInt(1), 2);
        n.read = o.value(QLatin1String("read")).toBool(true);
        n.tag = o.value(QLatin1String("tag")).toString();
        n.time = QDateTime::fromString(o.value(QLatin1String("time")).toString(), Qt::ISODate);
        if (!n.time.isValid()) continue;
        // The app that sent it may be gone: its buttons are not kept
        m_notes << n;
    }
    prune();
}

void NotificationServer::saveList()
{
    QJsonArray list;
    for (const Note &n : std::as_const(m_notes)) {
        if (n.transient) continue;
        QJsonObject o{{"app", n.app}, {"appId", n.appId}, {"icon", n.icon}, {"summary", n.summary}, {"body", n.body},
                      {"urgency", n.urgency}, {"read", n.read}, {"time", n.time.toString(Qt::ISODate)}};
        if (!n.tag.isEmpty()) o.insert(QLatin1String("tag"), n.tag);
        list.append(o);
    }
    writeJson(listPath(), QJsonDocument(list));
}

// Older than the time chosen goes
void NotificationServer::prune()
{
    const QDateTime oldest = QDateTime::currentDateTime().addDays(-m_keepDays);
    bool any = false;
    for (int i = m_notes.size() - 1; i >= 0; --i) {
        if (m_notes[i].time >= oldest) continue;
        if (m_notes[i].timer) m_notes[i].timer->deleteLater();
        const uint id = m_notes[i].id;
        m_notes.removeAt(i);
        emit closed(id, 1);   // expired: an app still waiting on it can let go
        any = true;
    }
    if (any) emit changed();
}

uint NotificationServer::notify(const QString &appName, uint replacesId, const QString &appIcon, const QString &summary, const QString &body,
                                const QStringList &actions, const QVariantMap &hints, int expireTimeout)
{
    Note n;
    n.id = replacesId;
    bool replaced = false;
    for (int i = 0; i < m_notes.size(); ++i) {
        if (replacesId != 0 && m_notes[i].id == replacesId) {
            if (m_notes[i].timer) m_notes[i].timer->deleteLater();
            m_notes.removeAt(i);
            replaced = true;
            break;
        }
    }
    if (n.id == 0) n.id = m_nextId++;
    n.app = appName;
    n.appId = hints.value(QStringLiteral("desktop-entry")).toString();
    n.icon = appIcon.isEmpty() ? hints.value(QStringLiteral("image-path")).toString() : appIcon;
    if (n.icon.startsWith(QLatin1String("file://"))) n.icon = n.icon.mid(7);
    n.summary = plain(summary);
    n.body = plain(body);
    for (int i = 0; i + 1 < actions.size(); i += 2) n.actions << qMakePair(actions[i], actions[i + 1]);
    n.urgency = hints.contains(QStringLiteral("urgency")) ? qBound(0, hints.value(QStringLiteral("urgency")).toInt(), 2) : 1;
    n.resident = hints.value(QStringLiteral("resident")).toBool();
    n.transient = hints.value(QStringLiteral("transient")).toBool();
    n.tag = hints.value(QStringLiteral("x-zirah-tag")).toString();
    n.time = QDateTime::currentDateTime();
    const uint id = n.id;

    // Counted for the page, whatever the app may do
    const QString key = keyFor(n.app, n.appId);
    if (!key.isEmpty() && replacesId == 0) {
        AppStats &a = m_stats[key];
        if (!n.app.isEmpty()) a.name = n.app;
        if (!n.appId.isEmpty()) a.appId = n.appId;
        if (!appIcon.isEmpty() && !appIcon.startsWith(QLatin1String("/")) && !appIcon.startsWith(QLatin1String("file:"))) a.icon = appIcon;
        a.last = n.time;
        a.days[n.time.date().toString(Qt::ISODate)] += 1;
        saveStats();
    }
    // This app may not notify: nothing shows, nothing is kept (urgent ones too:
    // it was turned off)
    const QString mode = m_modes.value(key, QStringLiteral("banners"));
    // Closed at once, as far as the app knows (it may wait for that), once it has
    // its id: the signal goes after Notify's answer. As expired (1), not dismissed
    // (2): nobody saw it, and the shell's own notes read 2 as the person saying no
    // (the power note cancels a log-out on it).
    auto over = [this, id, replaced](uint reason) {
        QTimer::singleShot(0, this, [this, id, reason] { emit closed(id, reason); });
        if (replaced) emit changed();
        return id;
    };
    if (mode == QLatin1String("off")) return over(1);

    // A banner, unless Do Not Disturb holds it back (urgent ones always show)
    // or the app goes in the list only
    n.banner = mode == QLatin1String("banners") && (!quiet() || n.urgency == 2);
    // A transient one is never listed: one that can't show now is over (expired, 1)
    if (n.transient && !n.banner) return over(1);
    // An app's first banner asks, once, how it may notify; ignoring it keeps
    // banners. Not Zirah's own apps, and not the shell's own notes.
    n.fromApp = m_fromApp;
    if (m_fromApp && n.banner && replacesId == 0 && !key.isEmpty() && !m_asked.contains(key)
        && !n.appId.startsWith(QLatin1String("org.zirah.")) && !n.appId.startsWith(QLatin1String("zirah-"))) {
        n.first = true;
        m_asked.insert(key);
        saveSettings();
    }
    // An app asking for a sound: Zirah plays none, but a visual alert stands
    // in for it (a11ykeys.cpp, Accessibility › Hearing), unless it's quiet now
    if (n.banner && !hints.value(QStringLiteral("suppress-sound")).toBool()
        && (hints.contains(QStringLiteral("sound-file")) || hints.contains(QStringLiteral("sound-name"))))
        emit rang(n.appId.isEmpty() ? n.app : n.appId);
    // Urgent banners stay; others go after a few seconds (or the app's own time)
    if (n.banner && n.urgency < 2 && expireTimeout != 0) {
        n.timer = new QTimer(this);
        n.timer->setSingleShot(true);
        connect(n.timer, &QTimer::timeout, this, [this, id] {
            for (Note &x : m_notes) {
                if (x.id != id) continue;
                x.banner = false;
                if (x.transient) { close(id, 1); return; }
                emit changed();
                return;
            }
        });
        // (the one that asks stays a little longer: there's more to read)
        n.timer->start(n.first ? kFirstBannerMs : expireTimeout > 0 ? qMin(expireTimeout, 30000) : kBannerMs);
    }
    m_notes.prepend(n);
    while (m_notes.size() > kKeep) {
        if (m_notes.last().timer) m_notes.last().timer->deleteLater();
        const uint gone = m_notes.last().id;
        m_notes.removeLast();
        emit closed(gone, 1);   // the oldest, past the list's limit: expired
    }
    emit changed();
    return id;
}

uint NotificationServer::notifyFromApp(const QString &appName, uint replacesId, const QString &appIcon, const QString &summary, const QString &body,
                                       const QStringList &actions, const QVariantMap &hints, int expireTimeout)
{
    m_fromApp = true;
    const uint id = notify(appName, replacesId, appIcon, summary, body, actions, hints, expireTimeout);
    m_fromApp = false;
    return id;
}

void NotificationServer::close(uint id, uint reason)
{
    for (int i = 0; i < m_notes.size(); ++i) {
        if (m_notes[i].id != id) continue;
        if (m_notes[i].timer) m_notes[i].timer->deleteLater();
        m_notes.removeAt(i);
        emit closed(id, reason);
        emit changed();
        return;
    }
}

void NotificationServer::closeTagged(const QString &prefix, const QString &keep)
{
    if (prefix.isEmpty()) return;
    QList<uint> ids;
    for (const Note &n : std::as_const(m_notes))
        if (n.tag.startsWith(prefix) && n.tag != keep) ids << n.id;
    for (uint id : std::as_const(ids)) close(id, 3);
}

void NotificationServer::closeUnmarked(const QString &appName, const QString &summary)
{
    QList<uint> ids;
    for (const Note &n : std::as_const(m_notes))
        if (n.tag.isEmpty() && n.app == appName && n.summary == summary) ids << n.id;
    for (uint id : std::as_const(ids)) close(id, 3);
}

void NotificationServer::invoke(uint id, const QString &actionKey)
{
    for (const Note &n : std::as_const(m_notes)) {
        if (n.id != id) continue;
        emit actionInvoked(id, actionKey);
        if (!n.resident) close(id, 2);
        return;
    }
}

void NotificationServer::activate(uint id)
{
    for (const Note &n : std::as_const(m_notes)) {
        if (n.id != id) continue;
        for (const auto &a : n.actions)
            if (a.first == QLatin1String("default")) { invoke(id, a.first); return; }
        hideBanner(id);
        return;
    }
}

void NotificationServer::dismiss(uint id) { close(id, 2); }

void NotificationServer::hideBanner(uint id)
{
    for (Note &n : m_notes) {
        if (n.id != id || !n.banner) continue;
        n.banner = false;
        if (n.transient) { close(id, 2); return; }
        emit changed();
        return;
    }
}

void NotificationServer::holdBanner(uint id, bool hold)
{
    for (Note &n : m_notes) {
        if (n.id != id || !n.banner || !n.timer) continue;
        if (hold) n.timer->stop();
        else n.timer->start(kBannerMs);
        return;
    }
}

void NotificationServer::clearAll()
{
    const QList<Note> all = m_notes;
    for (const Note &n : all) close(n.id, 2);
}

void NotificationServer::markRead()
{
    bool any = false;
    for (Note &n : m_notes) if (!n.read) { n.read = true; any = true; }
    if (any) emit changed();
}

// ---- pictures ---------------------------------------------------------------

void NotificationServer::sample(const QString &what)
{
    // A week of made-up apps, the noisiest first (the clock's Apps)
    const QDate today = QDate::currentDate();
    const struct { const char *key, *name, *icon; int week[7]; const char *mode; } apps[] = {
        {"podcasts", "Podcasts", "", {12, 9, 14, 6, 11, 8, 4}, "list"},
        {"mail", "Mail", "thunderbird", {3, 6, 4, 8, 5, 2, 3}, "banners"},
        {"org.zirah.Downloads", "Downloads", "", {1, 0, 3, 1, 2, 0, 2}, "banners"},
        {"shopdeals", "Shop Deals", "", {7, 9, 8, 11, 6, 10, 9}, "off"},
        {"org.zirah.Lockers", "Lockers", "", {0, 2, 0, 1, 1, 0, 1}, "list"},
        {"org.zirah.Store", "Software", "", {0, 0, 1, 0, 0, 1, 0}, "banners"},
    };
    for (const auto &a : apps) {
        AppStats st;
        st.name = QString::fromUtf8(a.name);
        st.appId = QString::fromLatin1(a.key).contains(QLatin1Char('.')) ? QString::fromLatin1(a.key) : QString();
        st.icon = QString::fromLatin1(a.icon);
        st.last = QDateTime::currentDateTime();
        for (int i = 0; i < 7; ++i) st.days.insert(today.addDays(i - 6).toString(Qt::ISODate), a.week[i]);
        m_stats.insert(QString::fromLatin1(a.key), st);
        if (qstrcmp(a.mode, "banners") != 0) m_modes.insert(QString::fromLatin1(a.key), QString::fromLatin1(a.mode));
    }
    auto note = [this](const QString &app, const QString &icon, const QString &summary, const QString &body, bool banner, bool first) {
        Note n;
        n.id = m_nextId++;
        n.app = app;
        if (app == QLatin1String("Downloads")) n.appId = QStringLiteral("org.zirah.Downloads");
        n.icon = icon;
        n.summary = summary;
        n.body = body;
        n.banner = banner;
        n.first = first;
        n.fromApp = true;
        n.read = !banner;
        n.time = QDateTime::currentDateTime();
        m_notes.prepend(n);
    };
    m_quietReason.clear();
    m_dnd = false;
    if (what == QLatin1String("list") || what == QLatin1String("apps")) {
        note(QStringLiteral("Downloads"), QString(), QStringLiteral("Report.pdf is here"), QStringLiteral("2.4 MB, in Downloads"), false, false);
        note(QStringLiteral("Mail"), QStringLiteral("thunderbird"), QStringLiteral("Lunch on Friday?"), QStringLiteral("Sara: The new place by the river opens at noon."), false, false);
    }
    if (what == QLatin1String("first"))
        note(QStringLiteral("Podcasts"), QString(), QStringLiteral("New episode: The Night Shift"), QStringLiteral("42 minutes, downloaded and ready."), true, true);
    if (what == QLatin1String("banner") || what == QLatin1String("menu"))
        note(QStringLiteral("Mail"), QStringLiteral("thunderbird"), QStringLiteral("Lunch on Friday?"), QStringLiteral("Sara: The new place by the river opens at noon."), true, false);
    if (what == QLatin1String("undo")) {
        m_modes.insert(QStringLiteral("mail"), QStringLiteral("list"));
        m_lastChange = {{"key", "mail"}, {"name", "Mail"}, {"mode", "list"}, {"before", "banners"}};
    }
    if (what == QLatin1String("apps")) m_showApps = true;
    emit changed();
}

// ---- D-Bus ----------------------------------------------------------------

NotificationsAdaptor::NotificationsAdaptor(NotificationServer *server) : QDBusAbstractAdaptor(server), m_server(server)
{
    setAutoRelaySignals(false);
    connect(server, &NotificationServer::closed, this, &NotificationsAdaptor::NotificationClosed);
    connect(server, &NotificationServer::actionInvoked, this, &NotificationsAdaptor::ActionInvoked);
}

QStringList NotificationsAdaptor::GetCapabilities()
{
    return {QStringLiteral("actions"), QStringLiteral("body"), QStringLiteral("persistence"), QStringLiteral("icon-static")};
}

uint NotificationsAdaptor::Notify(const QString &app_name, uint replaces_id, const QString &app_icon, const QString &summary, const QString &body,
                                  const QStringList &actions, const QVariantMap &hints, int expire_timeout)
{
    return m_server->notifyFromApp(app_name, replaces_id, app_icon, summary, body, actions, hints, expire_timeout);
}

void NotificationsAdaptor::CloseNotification(uint id) { m_server->close(id, 3); }

QString NotificationsAdaptor::GetServerInformation(QString &vendor, QString &version, QString &spec_version)
{
    vendor = QStringLiteral("Zirah");
    version = ShellController::instance() ? ShellController::instance()->version() : QString();
    spec_version = QStringLiteral("1.2");
    return QStringLiteral("Zirah");
}
