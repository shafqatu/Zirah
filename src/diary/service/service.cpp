#include "service.h"

#include "passwordwait.h"
#include "protectedcaller.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace diary
{
namespace
{
const QString kLess = QStringLiteral("org.zirah.diary.less");
constexpr qint64 kSitesEvery = 5 * 60;   // seconds; and when someone looks

QString compact(const QJsonObject &o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }
QString link(const QString &path) { char b[4096]; const ssize_t n = ::readlink(QFile::encodeName(path).constData(), b, sizeof b); return n > 0 ? QFile::decodeName(QByteArray(b, n)) : QString(); }
bool isPerson(uint uid) { return uid >= 1000 && uid < 60000; }

qint64 awake()   // seconds, without the time asleep
{
    timespec t{};
    ::clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec;
}

// One plain line, as names and messages go into pages and lists
QString line(const QJsonValue &v, int most = 300) { return v.toString().simplified().left(most); }
}

Service::Service(const QString &folder, QObject *parent) : QObject(parent), m_folder(folder), m_opens(&m_who)
{
    connect(&m_opens, &Opens::opened, this, &Service::opened);
    connect(&m_signedIn, &QFileSystemWatcher::directoryChanged, this, [this] { people(); });
    m_minute.setInterval(60 * 1000);
    connect(&m_minute, &QTimer::timeout, this, &Service::minute);
    m_tell.setInterval(3000);
    m_tell.setSingleShot(true);
    connect(&m_tell, &QTimer::timeout, this, [this] {
        for (uint uid : std::as_const(m_changed)) emit Changed(uid);
        m_changed.clear();
    });
    m_reporters.setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(&m_reporters, &QDBusServiceWatcher::serviceUnregistered, this, [this](const QString &name) {
        // The desktop ended: so did what was open on it
        for (auto &[uid, p] : m_people)
            for (const QString &key : p.open.keys())
                if (p.open.value(key).by == name) close(uid, key);
        m_reporters.removeWatchedService(name);
    });
}

bool Service::start()
{
    QString why;
    if (!m_opens.start(&why)) qWarning("diary: files opened can't be seen: %s", qPrintable(why));   // the rest works without
    QDBusConnection bus = QDBusConnection::systemBus();
    m_reporters.setConnection(bus);
    if (!bus.registerObject(QStringLiteral("/org/zirah/Diary"), this, QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals)
        || !bus.registerService(QStringLiteral("org.zirah.Diary1"))) {
        qCritical("diary: %s", qPrintable(bus.lastError().message()));
        return false;
    }
    m_lastMinute = awake();
    m_minute.start();
    people();
    return true;
}

void Service::stop()
{
    for (auto &[uid, p] : m_people) {
        for (const QString &key : p.open.keys()) close(uid, key);
        p.book->save();
    }
}

void Service::tell(uint uid)
{
    m_changed.insert(uid);
    if (!m_tell.isActive()) m_tell.start();
}

// ---- People ------------------------------------------------------------------

void Service::people()
{
    const QString run = QStringLiteral("/run/user");
    if (m_signedIn.directories().isEmpty()) m_signedIn.addPath(run);
    QSet<uint> here;
    for (const QString &name : QDir(run).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool ok = false;
        const uint uid = name.toUInt(&ok);
        if (ok && isPerson(uid)) here.insert(uid);
    }
    for (auto it = m_people.begin(); it != m_people.end();) {
        if (here.contains(it->first)) {
            ++it;
            continue;
        }
        for (const QString &key : it->second.open.keys()) close(it->first, key);
        it->second.book->save();
        m_opens.leavePerson(it->first);
        it = m_people.erase(it);
    }
    for (uint uid : std::as_const(here)) {
        person(uid);
        m_opens.watchPerson(uid, QDir::cleanPath(Identities::homeOf(uid)));
    }
}

Service::Person *Service::person(uint uid)
{
    if (!isPerson(uid)) return nullptr;
    Person &p = m_people[uid];
    if (!p.book) {
        const QString folder = m_folder + u'/' + QString::number(uid);
        p.book = std::make_unique<Book>(folder);
        ::chmod(QFile::encodeName(folder).constData(), 0700);
        QFile f(folder + QStringLiteral("/cleared.json"));
        if (f.open(QIODevice::ReadOnly)) p.cleared = QJsonDocument::fromJson(f.readAll()).object();
        p.book->tidy(QDate::currentDate());
    }
    return &p;
}

void Service::saveCleared(uint uid)
{
    QSaveFile f(m_folder + u'/' + QString::number(uid) + QStringLiteral("/cleared.json"));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(m_people[uid].cleared).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

// ---- What's written down ---------------------------------------------------------

void Service::opened(const Who &who, const QString &path, bool changed, const QDateTime &at)
{
    if (who.portal) return portalOpened(who.uid, path, changed, at);
    Person *p = person(who.uid);
    if (!p) return;
    p->book->file(at, who.key, who.name, who.icon, path, changed);
    tell(who.uid);
}

// Flatpak's document portal opens a file for the store app it was handed to:
// the one that's open now, when there's only one
void Service::portalOpened(uint uid, const QString &path, bool changed, const QDateTime &at)
{
    Person *p = person(uid);
    if (!p) return;
    const QSet<QString> apps = p->chosen.value(path);
    QString one;
    for (const QString &key : apps)
        if (p->open.contains(key)) {
            if (!one.isEmpty()) return;
            one = key;
        }
    if (one.isEmpty() && apps.size() == 1) one = *apps.begin();
    if (one.isEmpty()) return;
    p->book->file(at, one, p->open.value(one).name, p->open.value(one).icon, path, changed);
    tell(uid);
}

void Service::close(uint uid, const QString &key)
{
    Person *p = person(uid);
    if (!p || !p->open.contains(key)) return;
    const Open o = p->open.take(key);
    p->book->span(o.until, QDateTime::currentDateTime(), key, o.name, o.icon, QStringLiteral("open"));
    tell(uid);
}

void Service::minute()
{
    const QDateTime now = QDateTime::currentDateTime();
    const qint64 t = awake(), gone = t - m_lastMinute;
    m_lastMinute = t;
    const bool slept = gone > 180 || std::any_of(m_people.begin(), m_people.end(), [&now](const auto &x) {
        return std::any_of(x.second.open.begin(), x.second.open.end(), [&now](const Open &o) { return o.until.secsTo(now) > 180; });
    });
    for (auto &[uid, p] : m_people) {
        // What's open is written down as it goes: a power cut loses a minute
        for (auto it = p.open.begin(); it != p.open.end(); ++it) {
            if (!slept && it->until <= now) p.book->span(it->until, now, it.key(), it->name, it->icon, QStringLiteral("open"));
            it->until = now;
        }
        sites(uid, false);
        if (p.book->dirty()) p.book->save();
        if (!p.open.isEmpty()) tell(uid);
    }
    if (m_tidied != now.date()) {   // each night, and at the start
        m_tidied = now.date();
        for (auto &[uid, p] : m_people) {
            p.book->tidy(now.date());
            Q_UNUSED(uid)
        }
    }
}

void Service::sites(uint uid, bool now)
{
    Person *p = person(uid);
    if (!p || !p->book->settings().sites) return;
    const qint64 t = awake();
    if (p->sitesAt != 0 && t - p->sitesAt < (now ? 3 : kSitesEvery)) return;
    p->sitesAt = t;
    const QDate today = QDate::currentDate();
    for (const QDate &day : {today, today.addDays(-1)}) {
        if (day != today && QTime::currentTime() > QTime(0, 20)) break;
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security"), QStringLiteral("org.zirah.Security1"),
                                                        QStringLiteral("DiaryDay"));
        m.setAutoStartService(false);
        m << uid << day.toString(Qt::ISODate);
        if (now) {   // someone is waiting for the page: not for long
            const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 1500);
            if (r.type() == QDBusMessage::ReplyMessage) takeSites(uid, day, r.arguments().value(0).toString().toUtf8());
            continue;
        }
        auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 10000), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, uid, day](QDBusPendingCallWatcher *w) {
            w->deleteLater();
            const QDBusPendingReply<QString> r = *w;
            if (r.isValid()) takeSites(uid, day, r.value().toUtf8());
        });
    }
}

void Service::takeSites(uint uid, const QDate &day, const QByteArray &json)
{
    Person *p = person(uid);
    if (!p) return;
    bool any = false;
    for (const QJsonValue &v : QJsonDocument::fromJson(json).array()) {
        QString key = v[QLatin1String("key")].toString();
        if (key.startsWith(QLatin1String("container:"))) {
            const QString box = key.mid(10);
            if (!m_who.isBox(uid, box)) continue;
            key = QStringLiteral("box:") + box;
        }
        if (!parseKey(key).valid()) continue;
        const qint64 since = std::max(p->cleared.value(key).toInteger(), p->cleared.value(QLatin1String("")).toInteger());
        QHash<QString, SiteUse> found;   // by host: its ports together
        for (const QJsonValue &s : v[QLatin1String("sites")].toArray()) {
            if (s[QLatin1String("last")].toInteger() <= since) continue;
            const QString host = line(s[QLatin1String("host")], 260);
            if (host.isEmpty()) continue;
            SiteUse &u = found[host];
            u.host = host;
            u.bytes += s[QLatin1String("bytes")].toInteger();
            u.up += s[QLatin1String("up")].toInteger();
            u.n += s[QLatin1String("count")].toInt();
            u.stopped += s[QLatin1String("denied")].toInt();
            if (s[QLatin1String("denied")].toInt() > 0) u.why = line(s[QLatin1String("why")], 60);
            for (const QJsonValue &t : s[QLatin1String("at")].toArray())
                if (!u.at.contains(t.toInt())) u.at << t.toInt();
        }
        if (found.isEmpty()) continue;
        AppDay *a = p->book->write(QDateTime(day, QTime(0, 0)), key, line(v[QLatin1String("name")]), line(v[QLatin1String("icon")]));
        if (!a) continue;
        for (SiteUse &u : found) {
            std::sort(u.at.begin(), u.at.end());
            while (u.at.size() > kMostTimes) u.at.removeFirst();
            if (a->sites.size() < kMostSites || a->sites.contains(u.host)) a->sites.insert(u.host, u);
        }
        any = true;
    }
    if (any) tell(uid);
}

// Zirah Store's updates are everyone's, and it writes them down itself
void Service::storeUpdates(uint uid)
{
    Person *p = person(uid);
    QFile f(QStringLiteral("/var/lib/zirah-store/history.json"));
    if (!p || !f.open(QIODevice::ReadOnly)) return;
    const QJsonObject all = QJsonDocument::fromJson(f.readAll()).object();
    const QDate oldest = QDate::currentDate().addDays(1 - p->book->settings().days);
    for (auto it = all.begin(); it != all.end(); ++it) {
        const QString key = QStringLiteral("flatpak:") + it.key();
        if (!parseKey(key).valid()) continue;
        for (const QJsonValue &v : it.value().toArray()) {
            if (v[QLatin1String("kind")].toString() == QLatin1String("back")) continue;
            const QDateTime when = QDateTime::fromSecsSinceEpoch(qint64(v[QLatin1String("when")].toDouble()));
            if (when.date() < oldest || when.toSecsSinceEpoch() <= std::max(p->cleared.value(key).toInteger(), p->cleared.value(QLatin1String("")).toInteger())) continue;
            const int at = when.time().msecsSinceStartOfDay() / 1000;
            const QJsonArray known = p->book->day(when.date()).value(key).updates;
            if (std::any_of(known.begin(), known.end(), [at](const QJsonValue &u) { return u[QLatin1String("at")].toInt() == at; })) continue;
            // Only for apps this person has used: an update alone isn't something an app did
            bool used = false;
            for (int d = 0; d < 7 && !used; ++d) used = p->book->day(QDate::currentDate().addDays(-d)).contains(key);
            if (!used) continue;
            if (AppDay *a = p->book->write(when, key))
                if (a->updates.size() < kMostMarks) a->updates.append(QJsonObject{{"at", at}, {"from", v[QLatin1String("fromVersion")].toString()}, {"to", v[QLatin1String("toVersion")].toString()}});
        }
    }
}

// ---- Who asks ----------------------------------------------------------------------

bool Service::caller(uint *uid, zirah::BusCaller *out)
{
    // Its user and process in one answer from the bus: uid(-1) and pid 0 when
    // it can't say (the caller left already), and nobody is refused
    const zirah::BusCaller who = zirah::busCaller(connection(), message());
    *uid = who.uid;
    if (out) *out = who;
    // A program in walls has its own view of who's who on this computer (a
    // user namespace): apps in lockers can't read the diary, not even their own.
    // What /proc says is the caller's only while its pidfd says the pid is still its own.
    static const QString ours = link(QStringLiteral("/proc/1/ns/user"));
    const bool here = who.known() && !ours.isEmpty() && link(QStringLiteral("/proc/%1/ns/user").arg(who.pid)) == ours && who.stillThere();
    if (here && isPerson(*uid)) return true;
    sendErrorReply(QDBusError::AccessDenied, QStringLiteral("The diary is for the people of this computer."));
    return false;
}

void Service::authorize(const QString &action, const std::function<void()> &then)
{
    setDelayedReply(true);
    const QDBusMessage msg = message();
    QDBusConnection conn = connection();
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.PolicyKit1"), QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                                                       QStringLiteral("org.freedesktop.PolicyKit1.Authority"), QStringLiteral("CheckAuthorization"));
    QDBusArgument subject;
    subject.beginStructure();
    subject << QStringLiteral("system-bus-name");
    subject.beginMap(QMetaType::fromType<QString>(), QMetaType::fromType<QDBusVariant>());
    subject.beginMapEntry();
    subject << QStringLiteral("name") << QDBusVariant(msg.service());
    subject.endMapEntry();
    subject.endMap();
    subject.endStructure();
    QDBusArgument details;
    details.beginMap(QMetaType::fromType<QString>(), QMetaType::fromType<QString>());
    details.endMap();
    static uint asked = 0;
    const QString cancelId = QStringLiteral("zirah-diary-%1").arg(++asked);
    call << QVariant::fromValue(subject) << action << QVariant::fromValue(details) << uint(1) << cancelId;
    auto *watcher = new QDBusPendingCallWatcher(conn.asyncCall(call, ZirahPassword::kServiceWaitMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [msg, conn, then, cancelId](QDBusPendingCallWatcher *w) mutable {
        w->deleteLater();
        bool authorized = false;
        const QDBusMessage reply = w->reply();
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            const QDBusArgument arg = reply.arguments().first().value<QDBusArgument>();
            arg.beginStructure();
            arg >> authorized;
            arg.endStructure();
        } else {   // nobody answered in time: the prompt goes away (passwordwait.h)
            QDBusMessage cancel = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.PolicyKit1"), QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                                                                 QStringLiteral("org.freedesktop.PolicyKit1.Authority"), QStringLiteral("CancelCheckAuthorization"));
            cancel << cancelId;
            conn.call(cancel, QDBus::NoBlock);
        }
        if (!authorized) {
            conn.send(msg.createErrorReply(QDBusError::AccessDenied, QStringLiteral("Not allowed.")));
            return;
        }
        then();
        conn.send(msg.createReply());
    });
}

// ---- What can be asked --------------------------------------------------------------

QString Service::Week(int days)
{
    uint uid = 0;
    if (!caller(&uid)) return {};
    Person *p = person(uid);
    sites(uid, true);
    storeUpdates(uid);
    return compact(p->book->week(days <= 0 ? 7 : days, QDate::currentDate()));
}

QString Service::Day(const QString &key, const QString &day)
{
    uint uid = 0;
    if (!caller(&uid)) return {};
    const QDate d = day.isEmpty() ? QDate::currentDate() : QDate::fromString(day, Qt::ISODate);
    if (!d.isValid() || !parseKey(key).valid()) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Which app, and which day?"));
        return {};
    }
    if (d == QDate::currentDate()) sites(uid, true);
    storeUpdates(uid);
    Person *p = person(uid);
    QJsonObject o = p->book->appDay(key, d);
    o.insert(QLatin1String("now"), d == QDate::currentDate() && p->open.contains(key));
    return compact(o);
}

QString Service::Settings()
{
    uint uid = 0;
    if (!caller(&uid)) return {};
    return compact(person(uid)->book->settings().toJson());
}

void Service::Set(const QString &json)
{
    uint uid = 0;
    if (!caller(&uid)) return;
    const diary::Settings was = person(uid)->book->settings();
    diary::Settings next = was;
    if (const QString wrong = next.apply(QJsonDocument::fromJson(json.toUtf8()).object()); !wrong.isEmpty()) return sendErrorReply(QDBusError::InvalidArgs, wrong);
    const auto set = [this, uid, next] {
        Book *b = person(uid)->book.get();
        b->setSettings(next);
        b->tidy(QDate::currentDate());
        tell(uid);
    };
    if (was.less(next)) authorize(kLess, set);
    else set();
}

void Service::Clear(const QString &key)
{
    uint uid = 0;
    if (!caller(&uid)) return;
    if (!key.isEmpty() && !parseKey(key).valid()) return sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Which app?"));
    authorize(kLess, [this, uid, key] {
        Person *p = person(uid);
        p->book->clear(key);
        p->cleared.insert(key, QDateTime::currentSecsSinceEpoch());
        saveCleared(uid);
        tell(uid);
    });
}

// ---- Travel mode (src/travel) --------------------------------------------------------

bool Service::travels(uint *uid)
{
    zirah::BusCaller sender;
    if (!caller(uid, &sender)) return false;
    // (and the pid still the caller's once /proc was read)
    if (zirah_trust::runs_plainly(pid_t(sender.pid), "/usr/libexec/zirah/zirah-travel-engine") && sender.stillThere()) return true;
    sendErrorReply(QDBusError::AccessDenied, QStringLiteral("This is travel mode’s."));
    return false;
}

QString Service::TakeOut(const QStringList &folders)
{
    uint uid = 0;
    if (!travels(&uid)) return {};
    return compact(person(uid)->book->takeOut(folders));
}

void Service::Forget(const QStringList &folders)
{
    uint uid = 0;
    if (!travels(&uid)) return;
    Person *p = person(uid);
    p->chosen.clear();
    p->book->forget(folders);
    tell(uid);
}

void Service::PutBack(const QString &json)
{
    uint uid = 0;
    if (!travels(&uid)) return;
    QJsonParseError wrong;
    const QJsonDocument doc = json.size() > (32 << 20) ? QJsonDocument() : QJsonDocument::fromJson(json.toUtf8(), &wrong);
    if (!doc.isObject() || !person(uid)->book->putBack(doc.object(), QDir::cleanPath(Identities::homeOf(uid)), QDate::currentDate()))
        return sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("That isn’t what the diary gave."));
    tell(uid);
}

bool Service::fromWalls(uint pid, const QString &id)
{
    const char *walls = "/usr/libexec/zirah-windows-wall";
    const pid_t above = zirah_trust::parent_of(pid_t(pid));
    if (above <= 1 || !zirah_trust::runs_plainly(pid_t(pid), "/usr/bin/zirah-diary") || !zirah_trust::runs_plainly(above, walls)) return false;
    QFile f(QStringLiteral("/proc/%1/cmdline").arg(above));
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QList<QByteArray> argv = f.readAll().split('\0');
    const qsizetype at = argv.indexOf("--id");
    return at > 0 && argv.value(at + 1) == id.toUtf8() && zirah_trust::parent_of(pid_t(pid)) == above;
}

// Zirah's own programs, each for what it alone sees. The shell is the kernel's
// word (its group, src/capture/trust.hpp); the others are known by their file.
void Service::Report(const QString &json)
{
    uint uid = 0;
    zirah::BusCaller sender;   // (one answer for every check of who it is)
    if (!caller(&uid, &sender)) return;
    const QJsonObject o = QJsonDocument::fromJson(json.toUtf8()).object();
    const QString type = o.value(QLatin1String("type")).toString();
    QString key = o.value(QLatin1String("key")).toString();
    Person *p = person(uid);
    QString asker, askerIcon;
    if (key.isEmpty() && type == QLatin1String("password")) {
        // Whose process asked: it, or what started it
        for (int at = o.value(QLatin1String("pid")).toInt(), hop = 0; at > 1 && hop < 16; ++hop) {
            const Who who = m_who.of(at);
            if (who.here()) {
                if (who.uid == uid) key = who.key, asker = who.name, askerIcon = who.icon;
                break;
            }
            at = zirah_trust::parent_of(at);
        }
        if (key.isEmpty()) return;   // nobody's in a locker: not for the diary
    }
    if (!parseKey(key).valid()) return sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Which app?"));
    const QString name = asker.isEmpty() ? line(o.value(QLatin1String("name"))) : asker, icon = askerIcon.isEmpty() ? line(o.value(QLatin1String("icon"))) : askerIcon;
    const QDateTime now = QDateTime::currentDateTime();

    // A Windows app's own walls tell that it closed by itself (src/windows/wall.cpp):
    // no window of it and no report of the system's says so
    if (type == QLatin1String("crash") && key.startsWith(QLatin1String("windows:")) && fromWalls(sender.pid, key.mid(8)) && sender.stillThere()) {
        const qint64 ms = now.toMSecsSinceEpoch(), from = o.value(QLatin1String("from")).toInteger(), gone = o.value(QLatin1String("gone")).toInteger(),
                     run = o.value(QLatin1String("run")).toInteger();
        if (from > ms || ms - from > 60 * 60 * 1000) return sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("When?"));
        if (!closedByItself(o.value(QLatin1String("first")).toBool(), run, gone, p->open.contains(key), p->closed.value(key))) return;
        const QDateTime at = QDateTime::fromMSecsSinceEpoch(from);
        if (AppDay *a = p->book->write(at, key, name, icon); a && a->crashes.size() < kMostMarks) a->crashes << at.time().msecsSinceStartOfDay() / 1000;
        return tell(uid);
    }

    static const QSet<QString> desktop{QStringLiteral("open"), QStringLiteral("closed"), QStringLiteral("device"), QStringLiteral("password"), QStringLiteral("crash")};
    if (desktop.contains(type)) {
        if (!zirah::callerIsProtected(sender, zirah_trust::protected_program::shell)) return sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only the desktop says this."));
        if (type == QLatin1String("open")) {
            if (p->open.contains(key)) return;
            p->open.insert(key, {now, now, name, icon, message().service()});
            m_reporters.addWatchedService(message().service());
            p->book->span(now, now, key, name, icon, QStringLiteral("open"));
        } else if (type == QLatin1String("closed")) {
            if (key.startsWith(QLatin1String("windows:"))) p->closed.insert(key, now.toMSecsSinceEpoch());
            close(uid, key);
        } else if (type == QLatin1String("device")) {
            const QString what = o.value(QLatin1String("what")).toString();
            if (what != QLatin1String("mic") && what != QLatin1String("camera")) return;
            const QDateTime from = QDateTime::fromSecsSinceEpoch(o.value(QLatin1String("from")).toInteger()), to = QDateTime::fromSecsSinceEpoch(o.value(QLatin1String("to")).toInteger());
            if (from.secsTo(now) > 2 * kDaySeconds || to > now.addSecs(5)) return;
            p->book->span(from, to, key, name, icon, what);
        } else if (type == QLatin1String("password")) {
            if (!p->book->settings().passwords) return;
            if (AppDay *a = p->book->write(now, key, name, icon); a && a->passwords.size() < kMostMarks)
                a->passwords << Asked{now.time().msecsSinceStartOfDay() / 1000, line(o.value(QLatin1String("what"))), line(o.value(QLatin1String("words")), 500), o.value(QLatin1String("said")).toBool()};
        } else if (AppDay *a = p->book->write(now, key, name, icon); a && a->crashes.size() < kMostMarks) {
            a->crashes << now.time().msecsSinceStartOfDay() / 1000;
        }
        return tell(uid);
    }

    // (and the pid still the caller's once /proc was read)
    const auto runs = [&sender](const char *program) { return zirah_trust::runs_plainly(pid_t(sender.pid), program) && sender.stillThere(); };
    if (type == QLatin1String("file")) {
        // (handed on by `zirah-diary file`, from the file chooser and from what opens files: src/common/diarytell.h)
        if (!runs("/usr/bin/zirah-diary")) return sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only the diary’s own program says this."));
        const QString path = QDir::cleanPath(o.value(QLatin1String("path")).toString());
        if (!Opens::counts(path, QDir::cleanPath(Identities::homeOf(uid)))) return;
        if (p->chosen.size() > 5000) p->chosen.clear();
        p->chosen[path].insert(key);
        p->book->file(now, key, name, icon, path, false);
        return tell(uid);
    }
    if (type == QLatin1String("update") || type == QLatin1String("putBack")) {
        if (!runs("/usr/bin/zirah-diary")) return sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only the diary’s own program says this."));
        AppDay *a = p->book->write(now, key, name, icon);
        if (!a) return;
        const int at = now.time().msecsSinceStartOfDay() / 1000;
        if (type == QLatin1String("update")) {
            // "after": when it was last seen as the old one, for what went wrong since
            QJsonObject u{{"at", at}, {"from", line(o.value(QLatin1String("from")), 80)}, {"to", line(o.value(QLatin1String("to")), 80)}};
            if (const qint64 after = o.value(QLatin1String("after")).toInteger(); after > 0 && after <= now.toSecsSinceEpoch()) u.insert(QLatin1String("after"), after);
            if (a->updates.size() < kMostMarks) a->updates.append(u);
        } else if (a->putBack.size() < kMostMarks) {
            a->putBack.append(QJsonObject{{"at", at}, {"to", line(o.value(QLatin1String("to")), 40)}, {"undo", o.value(QLatin1String("undo")).toBool()}});
        }
        return tell(uid);
    }
    sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("What happened?"));
}
}
