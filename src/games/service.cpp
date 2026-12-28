// SPDX-License-Identifier: GPL-3.0-or-later
#include "service.h"

#include "gamelaunch.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSysInfo>

#include <algorithm>
#include <cerrno>
#include <string_view>
#include <cstring>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/netlink.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace zirah::games
{
namespace
{
QByteArray readSmall(const QString &path, qint64 most = 64 * 1024)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.read(most) : QByteArray();
}

QString dataPath(const QString &name)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/") + name;
}

bool writeJson(const QString &path, const QJsonObject &o)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    return f.commit();
}

QJsonObject readJson(const QString &path)
{
    return QJsonDocument::fromJson(readSmall(path, 1024 * 1024)).object();
}

qint64 nowSecs() { return QDateTime::currentSecsSinceEpoch(); }

// The processes in a cgroup and the ones under it (a few levels)
QList<Proc> procsOf(const QString &dir, int depth = 0)
{
    QList<Proc> out;
    for (const QByteArray &line : readSmall(dir + QStringLiteral("/cgroup.procs"), 256 * 1024).split('\n')) {
        bool ok = false;
        const int pid = line.trimmed().toInt(&ok);
        if (!ok || pid <= 0) continue;
        QList<QByteArray> raw = readSmall(QStringLiteral("/proc/%1/cmdline").arg(pid), 16 * 1024).split('\0');
        if (!raw.isEmpty() && raw.last().isEmpty()) raw.removeLast();
        Proc p;
        p.pid = pid;
        for (const QByteArray &a : std::as_const(raw)) p.argv << QString::fromLocal8Bit(a);
        out << p;
    }
    if (depth < 3)
        for (const QString &sub : QDir(dir).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            out += procsOf(dir + u'/' + sub, depth + 1);
    return out;
}

const QStringList kSettingKeys{QStringLiteral("auto"), QStringLiteral("quiet"), QStringLiteral("nvidia"), QStringLiteral("lockMinutes"),
                               QStringLiteral("waitUpdates"), QStringLiteral("warn")};
} // namespace

Service::Service(QObject *parent) : QObject(parent), m_list(AntiCheatList::defaultPath())
{
    m_scanSoon.setSingleShot(true);
    m_scanSoon.setInterval(400);
    connect(&m_scanSoon, &QTimer::timeout, this, &Service::scanApps);
    m_launcherPoll.setInterval(4000);
    connect(&m_launcherPoll, &QTimer::timeout, this, &Service::scanLaunchers);
    m_padSoon.setSingleShot(true);
    m_padSoon.setInterval(300);
    connect(&m_padSoon, &QTimer::timeout, this, &Service::readPads);
    // Some pads say nothing when their battery moves: look every two minutes while there are any
    m_padPoll.setInterval(120000);
    connect(&m_padPoll, &QTimer::timeout, this, &Service::readPads);
    m_watchEnd.setSingleShot(true);
    m_watchEnd.setInterval(10 * 60 * 1000);   // a button test left open ends by itself
    connect(&m_watchEnd, &QTimer::timeout, this, [this] { m_watchers.clear(); openPads(); });
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, [this] { m_scanSoon.start(); });
}

Service::~Service()
{
    closePads();
    for (Asked &a : m_asked)
        if (a.pidfd >= 0) ::close(a.pidfd);
    if (m_uevents >= 0) ::close(m_uevents);
}

bool Service::start()
{
    // This service's own cgroup: …/user@UID.service/app.slice/zirah-games.service
    const QString own = QString::fromUtf8(readSmall(QStringLiteral("/proc/self/cgroup"))).section(u'\n', 0, 0).section(u':', 2);
    const int at = own.indexOf(QLatin1String(".service/"));
    if (at > 0) m_appSlice = QStringLiteral("/sys/fs/cgroup") + own.left(at + 8) + QStringLiteral("/app.slice");
    const QByteArray fake = qgetenv("ZIRAH_GAMES_APP_SLICE");   // (the tests)
    if (!fake.isEmpty()) m_appSlice = QFile::decodeName(fake);
    if (!m_appSlice.isEmpty() && QFileInfo(m_appSlice).isDir()) m_watch.addPath(m_appSlice);
    else qWarning("zirah-games: no app.slice (%s): games aren't seen starting", qPrintable(m_appSlice));
    uevents();
    readPads();
    scanApps();
    return true;
}

// ---- the kernel's word on controllers coming, going and their batteries ----------------------

bool Service::uevents()
{
    m_uevents = ::socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_KOBJECT_UEVENT);
    if (m_uevents < 0) return false;
    sockaddr_nl a{};
    a.nl_family = AF_NETLINK;
    a.nl_groups = 1;
    if (::bind(m_uevents, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0) {
        ::close(m_uevents);
        m_uevents = -1;
        return false;
    }
    auto *n = new QSocketNotifier(m_uevents, QSocketNotifier::Read, this);
    connect(n, &QSocketNotifier::activated, this, [this] {
        char buf[16384];
        for (int i = 0; i < 64; ++i) {
            sockaddr_nl from{};
            socklen_t len = sizeof from;
            const ssize_t got = ::recvfrom(m_uevents, buf, sizeof buf, MSG_DONTWAIT, reinterpret_cast<sockaddr *>(&from), &len);
            if (got < 0 && errno == ENOBUFS) { m_padSoon.start(); continue; }
            if (got <= 0) return;
            if (from.nl_pid != 0) continue;   // the kernel's only
            const std::string_view msg(buf, size_t(got));
            if (msg.find(std::string_view("\0SUBSYSTEM=input\0", 17)) != std::string_view::npos
                || msg.find(std::string_view("\0SUBSYSTEM=power_supply\0", 24)) != std::string_view::npos)
                m_padSoon.start();
        }
    });
    return true;
}

// ---- settings and state ------------------------------------------------------------------------

QJsonObject Service::settings() const
{
    const QJsonObject s = zirah::gamelaunch::settings();
    return {{"auto", s.value("auto").toBool(true)}, {"quiet", s.value("quiet").toBool(true)},
            {"nvidia", s.value("nvidia").toBool(true)}, {"lockMinutes", qBound(15, s.value("lockMinutes").toInt(30), 60)},
            {"waitUpdates", s.value("waitUpdates").toBool(true)}, {"warn", s.value("warn").toBool(true)}};
}

QJsonObject Service::stateObject() const
{
    QJsonObject o;
    o.insert("playing", m_playing.valid());
    if (m_playing.valid()) {
        QJsonObject g{{"name", m_playing.name}, {"launcher", m_playing.launcher}, {"key", m_playing.key},
                      {"steamAppId", m_playing.steamAppId}, {"since", m_since}};
        // "Will it play?": what AreWeAntiCheatYet says about it (G9)
        // (a Steam game by its number; others by their Epic id, else by name)
        const AntiCheatGame *a = !m_playing.steamAppId.isEmpty() ? m_list.bySteam(m_playing.steamAppId) : nullptr;
        if (!a && m_playing.steamAppId.isEmpty() && !m_playing.epicId.isEmpty()) a = m_list.byEpic(m_playing.epicId);
        if (!a && m_playing.steamAppId.isEmpty()) a = m_list.byName(m_playing.name);
        if (a) {
            g.insert("verdict", QJsonObject::fromVariantMap(AntiCheatList::toMap(a)));
            g.insert("warn", AntiCheatList::warnAtStart(a) && settings().value("warn").toBool(true));
        }
        o.insert("game", g);
    }
    o.insert("pads", QJsonArray::fromVariantList(padsToList(m_pads)));
    o.insert("padIdleMs", m_padTouched ? m_lastPad.elapsed() : qint64(-1));
    o.insert("settings", settings());
    o.insert("nvidiaHere", zirah::gamelaunch::nvidiaOffload());
    o.insert("chip", QSysInfo::currentCpuArchitecture() == QLatin1String("x86_64") ? QStringLiteral("x86_64") : QStringLiteral("aarch64"));
    o.insert("listDate", m_list.date());
    o.insert("listSize", m_list.size());
    o.insert("asked", int(m_asked.size()));
    return o;
}

void Service::changed() { emit Changed(QString::fromUtf8(QJsonDocument(stateObject()).toJson(QJsonDocument::Compact))); }

QString Service::State() { return QString::fromUtf8(QJsonDocument(stateObject()).toJson(QJsonDocument::Compact)); }

QString Service::Pads() { return QString::fromUtf8(QJsonDocument(QJsonArray::fromVariantList(padsToList(m_pads))).toJson(QJsonDocument::Compact)); }

QString Service::Search(const QString &query)
{
    QJsonArray out;
    for (const AntiCheatGame *g : m_list.search(query.left(80), 30)) out.append(QJsonObject::fromVariantMap(AntiCheatList::toMap(g)));
    return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
}

bool Service::Set(const QString &key, const QDBusVariant &value)
{
    if (!kSettingKeys.contains(key)) return false;
    QJsonObject s = zirah::gamelaunch::settings();
    const QVariant v = value.variant();
    if (key == QLatin1String("lockMinutes")) {
        const int m = v.toInt();
        if (!(m == 15 || m == 30 || m == 60)) return false;   // (never "never": G7)
        s.insert(key, m);
    } else {
        s.insert(key, v.toBool());
    }
    if (!writeJson(zirah::gamelaunch::settingsPath(), s)) return false;
    decide();   // (auto off: game mode ends)
    changed();
    return true;
}

// ---- the week ----------------------------------------------------------------------------------

void Service::addMinutes(const QString &named, qint64 secs)
{
    if (secs < 30) return;
    const QString name = named.isEmpty() ? QStringLiteral("?") : named;   // (shown as "A game")
    const QString path = dataPath(QStringLiteral("games-week.json"));
    QJsonObject all = readJson(path);
    QJsonObject days = all.value("days").toObject();
    const QString today = QDate::currentDate().toString(Qt::ISODate);
    QJsonObject day = days.value(today).toObject();
    day.insert(name, day.value(name).toDouble() + double(secs) / 60.0);
    days.insert(today, day);
    // Two weeks kept, no more
    const QString oldest = QDate::currentDate().addDays(-13).toString(Qt::ISODate);
    for (const QString &d : days.keys())
        if (d < oldest) days.remove(d);
    all.insert("days", days);
    writeJson(path, all);
}

QString Service::Week()
{
    const QJsonObject days = readJson(dataPath(QStringLiteral("games-week.json"))).value("days").toObject();
    QJsonArray list;
    QMap<QString, double> games;
    double total = 0;
    for (int i = 6; i >= 0; --i) {
        const QString d = QDate::currentDate().addDays(-i).toString(Qt::ISODate);
        const QJsonObject day = days.value(d).toObject();
        double m = 0;
        for (auto it = day.begin(); it != day.end(); ++it) {
            m += it.value().toDouble();
            games[it.key()] += it.value().toDouble();
        }
        // (today's game still playing counts too)
        if (i == 0 && m_playing.valid() && m_since > 0) {
            const double now = double(nowSecs() - m_since) / 60.0;
            m += now;
            games[m_playing.name.isEmpty() ? QStringLiteral("?") : m_playing.name] += now;
        }
        total += m;
        list.append(QJsonObject{{"day", d}, {"minutes", qRound(m)}});
    }
    QList<QPair<double, QString>> ranked;
    for (auto it = games.begin(); it != games.end(); ++it) ranked << qMakePair(it.value(), it.key());
    std::sort(ranked.begin(), ranked.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    QJsonArray top;
    for (int i = 0; i < ranked.size() && i < 5; ++i) top.append(QJsonObject{{"name", ranked.at(i).second}, {"minutes", qRound(ranked.at(i).first)}});
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"days", list}, {"games", top}, {"minutes", qRound(total)}}).toJson(QJsonDocument::Compact));
}

// ---- games starting ----------------------------------------------------------------------------

QString Service::storeName(const QString &appId, QStringList *categories) const
{
    for (const QString &root : {QStringLiteral("/var/lib/flatpak/exports/share/applications/"),
                                QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/flatpak/exports/share/applications/")}) {
        const QByteArray text = readSmall(root + appId + QStringLiteral(".desktop"));
        if (text.isEmpty()) continue;
        QString name;
        bool main = false;
        for (const QByteArray &raw : text.split('\n')) {
            const QByteArray line = raw.trimmed();
            if (line.startsWith('[')) { main = line == "[Desktop Entry]"; continue; }
            if (!main) continue;
            if (line.startsWith("Name=") && name.isEmpty()) name = QString::fromUtf8(line.mid(5));
            if (line.startsWith("Categories=") && categories) *categories = QString::fromUtf8(line.mid(11)).split(u';', Qt::SkipEmptyParts);
        }
        return name;
    }
    return {};
}

void Service::scanApps()
{
    QMap<QString, QString> launchers;
    Playing store;
    for (const QString &dir : QDir(m_appSlice).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString app = appOfCgroup(dir);
        if (app.isEmpty() || app.startsWith(QLatin1String("org.zirah."))) continue;
        if (zirah::xscreen::launcher(app)) {
            if (dir.startsWith(QLatin1String("app-flatpak-")) || !launchers.contains(app)) launchers.insert(app, m_appSlice + u'/' + dir);
            continue;
        }
        if (store.valid() || !dir.startsWith(QLatin1String("app-flatpak-"))) continue;
        QStringList categories;
        const QString name = storeName(app, &categories);
        if (!zirah::gamelaunch::isGame(app, categories)) continue;
        store.launcher = QStringLiteral("store");
        store.key = QStringLiteral("store:") + app;
        store.name = name.isEmpty() ? app : name;
        const QList<Proc> procs = procsOf(m_appSlice + u'/' + dir);
        store.pid = procs.isEmpty() ? 0 : procs.first().pid;
    }
    m_store = store;
    m_launcherDirs = launchers;
    if (m_launcherDirs.isEmpty()) {
        m_launcherPoll.stop();
        m_launcher = {};
    } else {
        if (!m_launcherPoll.isActive()) m_launcherPoll.start();
        scanLaunchers();
        return;   // (it decides)
    }
    decide();
}

void Service::scanLaunchers()
{
    Playing found;
    for (auto it = m_launcherDirs.begin(); it != m_launcherDirs.end() && !found.valid(); ++it)
        found = gameAmong(it.key(), procsOf(it.value()));
    if (found.valid() && found.name.isEmpty() && !found.steamAppId.isEmpty()) found.name = steamName(found.steamAppId);
    if (found.valid() && found.name.isEmpty() && !found.epicId.isEmpty())
        if (const AntiCheatGame *a = m_list.byEpic(found.epicId)) found.name = a->name;
    // (no name: the shell and Control Panel say "A game" in the person's language)
    // (the same game: keep its name as first found)
    if (found.valid() && m_launcher.key == found.key) return;
    m_launcher = found;
    decide();
}

QString Service::steamName(const QString &appId) const
{
    const QString home = QDir::homePath() + QStringLiteral("/.var/app/com.valvesoftware.Steam");
    QStringList libraries{home + QStringLiteral("/.local/share/Steam"), home + QStringLiteral("/data/Steam"), home + QStringLiteral("/.steam/steam")};
    // Other drives' libraries ("path" "/run/media/…/SteamLibrary")
    static const QRegularExpression path(QStringLiteral("\"path\"\\s+\"([^\"]+)\""));
    auto it = path.globalMatch(QString::fromUtf8(readSmall(libraries.first() + QStringLiteral("/steamapps/libraryfolders.vdf"))));
    while (it.hasNext()) libraries << it.next().captured(1);
    for (const QString &lib : std::as_const(libraries)) {
        const QString name = steamManifestName(readSmall(lib + QStringLiteral("/steamapps/appmanifest_") + appId + QStringLiteral(".acf")));
        if (!name.isEmpty()) return name;
    }
    if (const AntiCheatGame *a = m_list.bySteam(appId)) return a->name;
    return {};
}

void Service::decide()
{
    const bool autoOn = settings().value("auto").toBool(true);
    Playing next;
    // A game that asked first (it knows), then the launchers' and the Store's
    if (!m_asked.isEmpty()) {
        const auto first = m_asked.constBegin();
        next.launcher = QStringLiteral("gamemode");
        next.key = QStringLiteral("pid:%1").arg(first.key());
        next.name = first.value().name;
        next.pid = first.key();
        // The launcher knows its name better
        if (m_launcher.valid()) { next = m_launcher; }
    } else if (m_launcher.valid()) {
        next = m_launcher;
    } else if (m_store.valid()) {
        next = m_store;
    }
    if (!autoOn) next = {};
    setPlaying(next);
}

void Service::setPlaying(const Playing &p)
{
    if (p.key == m_playing.key) return;
    if (m_playing.valid() && m_since > 0) addMinutes(m_playing.name, nowSecs() - m_since);
    m_playing = p;
    m_since = p.valid() ? nowSecs() : 0;
    if (p.valid()) {
        // A controller counts as the person being there from now (G7)
        m_lastPad.start();
        m_padTouched = true;
    }
    openPads();
    changed();
}

// ---- GameMode (gamemode.h) ---------------------------------------------------------------------

int Service::registerGame(int pid, int pidfd)
{
    if (pid <= 0 || pidfd < 0) { if (pidfd >= 0) ::close(pidfd); return -1; }
    if (m_asked.contains(pid)) { ::close(pidfd); return 0; }
    if (m_asked.size() >= 16) { ::close(pidfd); return -1; }
    Asked a;
    a.pidfd = pidfd;
    a.name = QString::fromUtf8(readSmall(QStringLiteral("/proc/%1/comm").arg(pid), 64)).trimmed();
    a.notifier = new QSocketNotifier(pidfd, QSocketNotifier::Read, this);
    connect(a.notifier, &QSocketNotifier::activated, this, [this, pid] { unregisterGame(pid); });   // it ended
    m_asked.insert(pid, a);
    decide();
    return 0;
}

int Service::unregisterGame(int pid)
{
    auto it = m_asked.find(pid);
    if (it == m_asked.end()) return -1;
    it->notifier->setEnabled(false);
    it->notifier->deleteLater();
    ::close(it->pidfd);
    m_asked.erase(it);
    decide();
    return 0;
}

int Service::queryGame(int pid) const
{
    // GameMode's words: 0 off, 1 on, 2 on and this game registered
    if (m_asked.contains(pid)) return 2;
    return m_playing.valid() ? 1 : 0;
}

// ---- controllers ---------------------------------------------------------------------------------

void Service::readPads()
{
    const QList<Pad> before = m_pads;
    m_pads = listPads();
    if (m_pads.isEmpty()) m_padPoll.stop();
    else if (!m_padPoll.isActive()) m_padPoll.start();
    // Low battery, once each time it gets there (the shell says so)
    for (const Pad &p : std::as_const(m_pads)) {
        if (p.battery < 0 || p.charge == QLatin1String("charging")) { m_lowSaid.remove(p.id); continue; }
        if (p.battery > 20) m_lowSaid.remove(p.id);
    }
    bool same = before.size() == m_pads.size();
    for (int i = 0; same && i < m_pads.size(); ++i)
        same = before.at(i).id == m_pads.at(i).id && before.at(i).battery == m_pads.at(i).battery && before.at(i).charge == m_pads.at(i).charge;
    openPads();
    if (!same) changed();
}

// Read a pad's buttons only while a game plays (it counts as the person) or
// while Control Panel's button test watches
void Service::openPads()
{
    const bool want = m_playing.valid() || !m_watchers.isEmpty();
    QSet<QString> keep;
    if (want)
        for (const Pad &p : std::as_const(m_pads))
            if (!p.made && !p.event.isEmpty()) keep.insert(p.id);
    for (auto it = m_open.begin(); it != m_open.end();) {
        if (keep.contains(it.key())) { ++it; continue; }
        it->notifier->setEnabled(false);
        it->notifier->deleteLater();
        ::close(it->fd);
        it = m_open.erase(it);
    }
    for (const Pad &p : std::as_const(m_pads)) {
        if (!keep.contains(p.id) || m_open.contains(p.id)) continue;
        const int fd = ::open(QFile::encodeName(p.event).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;   // (uaccess gives the person's session pads, nothing else)
        Open o;
        o.fd = fd;
        for (int code : {ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ, ABS_HAT0X, ABS_HAT0Y}) {
            input_absinfo info{};
            if (::ioctl(fd, EVIOCGABS(code), &info) == 0 && info.maximum > info.minimum) o.ranges.insert(code, qMakePair(info.minimum, info.maximum));
        }
        o.notifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        const QString id = p.id;
        connect(o.notifier, &QSocketNotifier::activated, this, [this, id] { readPad(id); });
        m_open.insert(id, o);
    }
}

void Service::closePads()
{
    for (Open &o : m_open) {
        if (o.notifier) o.notifier->setEnabled(false);
        ::close(o.fd);
    }
    m_open.clear();
}

void Service::readPad(const QString &id)
{
    auto it = m_open.find(id);
    if (it == m_open.end()) return;
    input_event ev[64];
    for (int round = 0; round < 8; ++round) {
        const ssize_t n = ::read(it->fd, ev, sizeof ev);
        if (n < 0 && errno == ENODEV) {   // pulled out
            it->notifier->setEnabled(false);
            it->notifier->deleteLater();
            ::close(it->fd);
            m_open.erase(it);
            m_padSoon.start();
            return;
        }
        if (n <= 0) return;
        for (size_t i = 0; i < size_t(n) / sizeof(input_event); ++i) {
            const input_event &e = ev[i];
            bool touched = false;
            if (e.type == EV_KEY) {
                touched = e.value == 1;
                if (!m_watchers.isEmpty()) emit PadEvent(id, QStringLiteral("key"), e.code, e.value);
            } else if (e.type == EV_ABS) {
                const auto r = it->ranges.value(e.code, qMakePair(0, 0));
                const int span = r.second - r.first;
                // Sticks rest in the middle, triggers at the bottom: a quarter of the way counts
                const int rest = (e.code == ABS_Z || e.code == ABS_RZ) ? r.first : (r.first + r.second) / 2;
                touched = span > 0 ? qAbs(e.value - rest) * 4 > span : e.value != 0;
                if (!m_watchers.isEmpty()) {
                    const qint64 now = QDateTime::currentMSecsSinceEpoch();
                    if (now - it->lastAbsSent.value(e.code) >= 33) {
                        it->lastAbsSent.insert(e.code, now);
                        // as 0–1000 of its range
                        const int scaled = span > 0 ? int(qint64(e.value - r.first) * 1000 / span) : e.value;
                        emit PadEvent(id, QStringLiteral("abs"), e.code, scaled);
                    }
                }
            }
            if (touched) { m_lastPad.start(); m_padTouched = true; }
        }
    }
}

bool Service::Rumble(const QString &pad)
{
    QString event;
    for (const Pad &p : std::as_const(m_pads))
        if (p.id == pad && p.rumble && !p.made) event = p.event;
    if (event.isEmpty()) return false;
    const int fd = ::open(QFile::encodeName(event).constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return false;
    ff_effect effect{};
    effect.type = FF_RUMBLE;
    effect.id = -1;
    effect.u.rumble.strong_magnitude = 0xC000;
    effect.u.rumble.weak_magnitude = 0x8000;
    effect.replay.length = 400;
    if (::ioctl(fd, EVIOCSFF, &effect) < 0) { ::close(fd); return false; }
    input_event play{};
    play.type = EV_FF;
    play.code = quint16(effect.id);
    play.value = 1;
    const bool ok = ::write(fd, &play, sizeof play) == ssize_t(sizeof play);
    // (closing the device ends its buzz: after it)
    QTimer::singleShot(600, this, [fd] { ::close(fd); });
    return ok;
}

void Service::Watch(bool on)
{
    const QString who = calledFromDBus() ? message().service() : QString();
    if (who.isEmpty()) return;
    if (on) m_watchers.insert(who);
    else m_watchers.remove(who);
    if (!m_watcherGone) {
        m_watcherGone = new QDBusServiceWatcher(this);
        m_watcherGone->setConnection(QDBusConnection::sessionBus());
        m_watcherGone->setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
        connect(m_watcherGone, &QDBusServiceWatcher::serviceUnregistered, this, [this](const QString &gone) {
            m_watchers.remove(gone);
            m_watcherGone->removeWatchedService(gone);
            openPads();
        });
    }
    if (on) m_watcherGone->addWatchedService(who);
    else m_watcherGone->removeWatchedService(who);
    if (m_watchers.isEmpty()) m_watchEnd.stop();
    else m_watchEnd.start();
    openPads();
}
} // namespace zirah::games
