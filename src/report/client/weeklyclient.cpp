// SPDX-License-Identifier: GPL-3.0-or-later
#include "weeklyclient.h"

#include "opener.h"
#include "words.h"

#include "language.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>
#include <QJSEngine>
#include <QFileInfo>
#include <QJsonDocument>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

#include <unistd.h>

using namespace weekly;

namespace
{
const QString kSecurity = QStringLiteral("org.zirah.Security");
const QString kSecurityPath = QStringLiteral("/org/zirah/Security");
const QString kSecurity1 = QStringLiteral("org.zirah.Security1");
QString str(const QJsonObject &o, const char *k) { return o.value(QLatin1String(k)).toString(); }
bool sample() { return qEnvironmentVariableIsSet("ZIRAH_WEEKLY_HOME"); }
// Lend it safely (src/lend/CONTRACT.md): History() is for the computer's own people, not a borrower
const QString kLend = QStringLiteral("org.zirah.Lend");
const QString kLendPath = QStringLiteral("/org/zirah/Lend");
const QString kLend1 = QStringLiteral("org.zirah.Lend1");
}

WeeklyClient *WeeklyClient::instance()
{
    static QPointer<WeeklyClient> one;
    if (!one) one = new WeeklyClient(nullptr);
    return one;
}
WeeklyClient *WeeklyClient::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(instance(), QJSEngine::CppOwnership);
    return instance();
}

WeeklyClient::WeeklyClient(QObject *parent) : QObject(parent)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(120);
    connect(&m_soon, &QTimer::timeout, this, [this] {
        // (other programs' files in the same folders change all day)
        if (fileStamp() == m_stamp) { watch(); return; }
        load();
        emit changed();
    });
    connect(&m_watch, &QFileSystemWatcher::fileChanged, &m_soon, qOverload<>(&QTimer::start));
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, &m_soon, qOverload<>(&QTimer::start));
    load();
    // A lending that ends writes its note: the status changes, and the history is read again
    m_lentSoon.setSingleShot(true);
    m_lentSoon.setInterval(1500);
    connect(&m_lentSoon, &QTimer::timeout, this, &WeeklyClient::readLent);
    if (!qEnvironmentVariableIsSet("ZIRAH_LEND_SAMPLE"))
        QDBusConnection::systemBus().connect(kLend, kLendPath, kLend1, QStringLiteral("Changed"), &m_lentSoon, SLOT(start()));
    readLent();
}

// ---- lending this computer -------------------------------------------------------------

void WeeklyClient::readLent()
{
    const QString sampled = qEnvironmentVariable("ZIRAH_LEND_SAMPLE");
    if (!sampled.isEmpty()) {
        QFile f(QFileInfo(sampled).path() + QStringLiteral("/lend-history.json"));
        setLent(f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).array() : QJsonArray());
        return;
    }
    QDBusMessage m = QDBusMessage::createMethodCall(kLend, kLendPath, kLend1, QStringLiteral("History"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage reply = w->reply();
        // (no service on this computer, or a borrower asking: nothing to say)
        if (reply.type() != QDBusMessage::ReplyMessage) return;
        const QVariant v = reply.arguments().value(0);
        setLent(v.metaType() == QMetaType::fromType<QString>() ? QJsonDocument::fromJson(v.toString().toUtf8()).array() : QJsonArray::fromVariantList(v.toList()));
    });
}

void WeeklyClient::setLent(const QJsonArray &lent)
{
    if (lent == m_lent) return;
    m_lent = lent;
    m_read.clear();
    emit changed();
}

// The lendings that ended in this week (one still going isn't in the history yet), oldest first
QJsonArray WeeklyClient::lentIn(const Week &w) const
{
    QJsonArray out;
    for (const QJsonValue &v : m_lent) {
        const QJsonObject h = v.toObject();
        const qint64 at = h.value(QLatin1String("back")).toInteger(h.value(QLatin1String("since")).toInteger());
        if (at <= 0) continue;
        const QDate day = QDateTime::fromSecsSinceEpoch(at).date();
        if (day >= w.monday() && day <= w.sunday()) out.prepend(h);
    }
    return out;
}

QDateTime WeeklyClient::now() const
{
    const QDateTime given = QDateTime::fromString(qEnvironmentVariable("ZIRAH_WEEKLY_NOW"), Qt::ISODate);
    return given.isValid() ? given : QDateTime::currentDateTime();
}

void WeeklyClient::load()
{
    m_settings = m_store.settings();
    m_seen = m_store.seen();
    m_counter = m_store.counter();
    m_weeks = m_store.weeks();
    m_read.clear();
    m_stamp = fileStamp();
    watch();
}

QString WeeklyClient::fileStamp() const
{
    QString s;
    for (const QString &p : {m_store.weeksFolder(), m_store.seenFile(), m_store.settingsFile(), m_store.folder() + QStringLiteral("/counter.json")}) {
        const QFileInfo f(p);
        s += f.exists() ? QStringLiteral("%1 %2;").arg(f.lastModified().toMSecsSinceEpoch()).arg(f.size()) : QStringLiteral("-;");
    }
    return s;
}

// zirah-lock runs while the screen is locked (src/lock)
bool WeeklyClient::locked() const
{
    const uint me = ::getuid();
    for (const QString &pid : QDir(QStringLiteral("/proc")).entryList({QStringLiteral("[0-9]*")}, QDir::Dirs)) {
        QFile f(QStringLiteral("/proc/%1/comm").arg(pid));
        if (f.open(QIODevice::ReadOnly) && f.readAll().trimmed() == "zirah-lock" && QFileInfo(f.fileName()).ownerId() == me) return true;
    }
    return false;
}

void WeeklyClient::watch()
{
    // Files are replaced whole, so each is watched again once it's new; a folder that
    // isn't there yet is watched through the one above it
    QStringList want;
    for (const QString &p : {m_store.weeksFolder(), m_store.folder(), m_store.seenFile(), m_store.settingsFile(), QFileInfo(m_store.settingsFile()).path(), QFileInfo(m_store.folder()).path()})
        if (QFileInfo::exists(p)) want << p;
    QStringList gone;
    for (const QString &p : m_watch.files() + m_watch.directories()) if (!want.contains(p)) gone << p;
    if (!gone.isEmpty()) m_watch.removePaths(gone);
    const QStringList have = m_watch.files() + m_watch.directories();
    for (const QString &p : std::as_const(want)) if (!have.contains(p)) m_watch.addPath(p);
}

QJsonObject WeeklyClient::week(const QString &key) const
{
    const auto it = m_read.constFind(key);
    if (it != m_read.constEnd()) return *it;
    QJsonObject w = m_store.week(Week::fromKey(key));
    // (a week that wasn't counted has nothing to tell, lent or not)
    if (!w.isEmpty()) {
        const QJsonArray lent = lentIn(Week::fromKey(key));
        if (!lent.isEmpty()) w.insert(QLatin1String("lent"), lent);
    }
    m_read.insert(key, w);
    return w;
}

// ---- which week is waiting -------------------------------------------------------------

QString WeeklyClient::due() const
{
    if (m_settings.when == QLatin1String("never")) return {};
    const Week w = lastWeek(now().date());
    const QJsonObject o = week(w.key());
    // A week the computer was off all along has nothing to tell
    if (o.isEmpty() || !o.value(QLatin1String("days")).toArray().contains(true)) return {};
    // (a week this computer was lent in always has something to tell)
    if (m_settings.when == QLatin1String("new") && quiet(o, m_seen.value(QLatin1String("fine")).toObject()) && !o.contains(QLatin1String("lent"))) return {};
    return w.key();
}
QString WeeklyClient::waiting() const
{
    const QString k = due();
    return k.isEmpty() || m_seen.value(QLatin1String("read")).toObject().contains(k) ? QString() : k;
}
bool WeeklyClient::cardDue() const
{
    const QString k = waiting();
    return !k.isEmpty() && !m_seen.value(QLatin1String("shown")).toObject().contains(k);
}

QVariantList WeeklyClient::weeks() const
{
    QVariantList out;
    for (const Week &w : m_weeks) {
        const QJsonObject o = week(w.key());
        if (!o.isEmpty()) out << Words::notebook(w, o);
    }
    return out;
}
QString WeeklyClient::latest() const { return m_weeks.isEmpty() ? QString() : m_weeks.first().key(); }
QString WeeklyClient::weekBefore(const QString &key) const
{
    for (const Week &w : m_weeks) if (w.monday() < Week::fromKey(key).monday()) return w.key();
    return {};
}
QString WeeklyClient::weekAfter(const QString &key) const
{
    for (qsizetype i = m_weeks.size() - 1; i >= 0; --i) if (m_weeks.at(i).monday() > Week::fromKey(key).monday()) return m_weeks.at(i).key();
    return {};
}
QString WeeklyClient::firstDay() const
{
    if (!m_weeks.isEmpty()) return {};
    QDate since = QDate::fromString(str(m_counter, "since"), Qt::ISODate);
    const QDate today = now().date();
    if (!since.isValid() || since > today) since = today;
    Week w = Week::of(since);
    if (w.monday() < since) w = w.after();
    while (w.sunday() < today) w = w.after();
    return zirah::language::date(w.sunday().addDays(1), QStringLiteral("dddd d MMMM"));
}

QVariantList WeeklyClient::fine() const
{
    QVariantList out;
    const QJsonObject f = m_seen.value(QLatin1String("fine")).toObject();
    for (auto it = f.constBegin(); it != f.constEnd(); ++it)
        // (one that's about a single week has had its day)
        if (!it.key().startsWith(QLatin1String("backup|")) && !it.key().startsWith(QLatin1String("full|")) && !it.key().startsWith(QLatin1String("back|")))
            out << QVariantMap{{"id", it.key()}, {"name", str(it->toObject(), "name")}};
    return out;
}

// ---- what the pages draw -----------------------------------------------------------------

QVariantMap WeeklyClient::card(const QString &key) const
{
    const QJsonObject o = week(key);
    return o.isEmpty() ? QVariantMap() : Words::card(Week::fromKey(key), o, m_seen.value(QLatin1String("fine")).toObject(), now());
}
QVariantMap WeeklyClient::report(const QString &key) const
{
    const QJsonObject o = week(key);
    return o.isEmpty() ? QVariantMap() : Words::report(Week::fromKey(key), o, m_seen.value(QLatin1String("fine")).toObject());
}
QVariantMap WeeklyClient::look(const QString &key, const QString &id) const
{
    const QJsonObject o = week(key);
    return o.isEmpty() ? QVariantMap() : Words::look(Week::fromKey(key), o, id);
}
QVariantList WeeklyClient::facts(const QString &key) const
{
    const QJsonObject o = week(key);
    return o.isEmpty() ? QVariantList() : Words::facts(Week::fromKey(key), o);
}

QVariantMap WeeklyClient::forProfessor(const QString &key) const
{
    const QJsonObject o = week(key);
    if (o.isEmpty()) return {};
    const Week w = Week::fromKey(key);
    const QJsonObject fine = m_seen.value(QLatin1String("fine")).toObject();
    const QVariantMap report = Words::report(w, o, fine);
    // What it may do: block one of the places nobody knows, nothing else
    QVariantList actions;
    QStringList starters;
    for (const QVariant &sv : report.value(QStringLiteral("strips")).toList()) {
        const QVariantMap s = sv.toMap();
        if (s.value(QStringLiteral("kind")).toString() != QLatin1String("places")) continue;
        const QVariantMap look = Words::look(w, o, s.value(QStringLiteral("id")).toString());
        const QString app = look.value(QStringLiteral("key")).toString();
        for (const QVariant &rv : look.value(QStringLiteral("rows")).toList()) {
            const QVariantMap r = rv.toMap();
            const QString host = r.value(QStringLiteral("host")).toString();
            if (!r.value(QStringLiteral("odd")).toBool() || host.isEmpty() || actions.size() >= 3) continue;
            actions << QVariantMap{{"do", "block"}, {"id", app + u'|' + host}, {"label", QStringLiteral("Block %1 for %2").arg(host, look.value(QStringLiteral("app")).toString())},
                                   {"words", QStringLiteral("block stop forbid deny refuse that place site address %1 %2").arg(host, look.value(QStringLiteral("app")).toString())}};
        }
        if (starters.isEmpty()) starters << Words::tr("What is odd about %1?", "an app").arg(look.value(QStringLiteral("app")).toString());
    }
    for (const QVariant &av : report.value(QStringLiteral("went")).toMap().value(QStringLiteral("apps")).toList()) {
        const QVariantMap a = av.toMap();
        starters << Words::tr("Why was it %1 in %2?", "how much data; an app").arg(a.value(QStringLiteral("size")).toString(), a.value(QStringLiteral("name")).toString());
        break;
    }
    if (report.contains(QStringLiteral("stopped"))) starters << Words::tr("Was more stopped than usual?");
    if (starters.size() < 3 && report.contains(QStringLiteral("used"))) starters << Words::tr("When was the microphone on?");
    return {{"key", key}, {"title", report.value(QStringLiteral("title"))}, {"about", Words::tr("About week %1").arg(Words::number(w.number))},
            {"facts", Words::forAi(w, o, fine)}, {"starters", starters.mid(0, 3)},
            {"suggest", QVariantMap{{"pages", QVariantList()}, {"settings", QVariantList()}, {"actions", actions},
                                    {"apps", QVariantList{QVariantMap{{"id", "org.zirah.NetworkMonitor"}, {"name", "Network Monitor"}, {"words", "which sites where online connections traffic companies countries"}}}}}}};
}

// The app a question names, and its seven days: the small chart under an answer
QVariantMap WeeklyClient::daysOf(const QString &key, const QString &question) const
{
    const QJsonObject o = week(key);
    const Week w = Week::fromKey(key);
    const QString q = question.toLower();
    for (const QJsonValue &v : o.value(QLatin1String("net")).toObject().value(QLatin1String("apps")).toArray()) {
        const QJsonObject a = v.toObject();
        const QString name = str(a, "name");
        if (name.size() < 3 || !q.contains(name.toLower()) || a.value(QLatin1String("bytes")).toDouble() <= 0) continue;
        QVariantList days;
        int peak = 0, i = 0;
        const QJsonArray d = a.value(QLatin1String("days")).toArray();
        for (const QJsonValue &b : d) {
            if (b.toDouble() > d.at(peak).toDouble()) peak = i;
            days << QVariantMap{{"day", zirah::language::date(w.monday().addDays(i), QStringLiteral("ddd"))}, {"bytes", b.toDouble()}, {"size", Words::size(b.toDouble())}};
            ++i;
        }
        return {{"name", name}, {"days", days}, {"peak", peak}};
    }
    return {};
}

// ---- what the person does -----------------------------------------------------------------

void WeeklyClient::setWhen(const QString &when)
{
    if (when == m_settings.when || (when != QLatin1String("every") && when != QLatin1String("new") && when != QLatin1String("never"))) return;
    m_settings.when = when;
    m_store.saveSettings(m_settings);
    emit changed();
    if (when != QLatin1String("never")) count();
}
void WeeklyClient::setPart(const QString &part, bool on)
{
    if (!kParts.contains(part) || on == !m_settings.off.contains(part)) return;
    if (on) m_settings.off.removeAll(part);
    else m_settings.off << part;
    m_store.saveSettings(m_settings);
    emit changed();
}

static void stamp(const Store &store, const char *list, const QString &key, const QDateTime &now)
{
    if (!Week::fromKey(key).valid()) return;
    store.changeSeen([&](QJsonObject &o) {
        QJsonObject l = o.value(QLatin1String(list)).toObject();
        l.insert(key, now.date().toString(Qt::ISODate));
        while (l.size() > 60) l.erase(l.begin());          // (the oldest key comes first)
        o.insert(QLatin1String(list), l);
    });
}
void WeeklyClient::markShown(const QString &key)
{
    if (m_seen.value(QLatin1String("shown")).toObject().contains(key)) return;
    stamp(m_store, "shown", key, now());
    load();
    emit changed();
}
void WeeklyClient::markRead(const QString &key)
{
    if (m_seen.value(QLatin1String("read")).toObject().contains(key)) return;
    stamp(m_store, "shown", key, now());
    stamp(m_store, "read", key, now());
    load();
    emit changed();
}
void WeeklyClient::setFine(const QString &id, const QString &name, bool fine)
{
    if (id.isEmpty() || id.size() > 400) return;
    m_store.changeSeen([&](QJsonObject &o) {
        QJsonObject f = o.value(QLatin1String("fine")).toObject();
        if (fine) f.insert(id, QJsonObject{{"since", now().date().toString(Qt::ISODate)}, {"name", name}});
        else f.remove(id);
        o.insert(QStringLiteral("fine"), f);
    });
    load();
    emit changed();
}
void WeeklyClient::remove(const QString &key)
{
    const Week w = Week::fromKey(key);
    if (!w.valid()) return;
    m_store.changeSeen([&](QJsonObject &o) {
        QJsonArray gone = o.value(QLatin1String("gone")).toArray();
        if (!gone.contains(key)) gone.append(key);
        while (gone.size() > 60) gone.removeFirst();
        o.insert(QStringLiteral("gone"), gone);
    });
    m_store.removeWeek(w);
    load();
    emit changed();
}

void WeeklyClient::count()
{
    if (sample()) { QTimer::singleShot(0, this, &WeeklyClient::counted); return; }
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p] { p->deleteLater(); load(); emit changed(); emit counted(); });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) { p->deleteLater(); emit counted(); } });
    // (its own service, with its limits; systemctl waits until it's done)
    p->start(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("start"), QStringLiteral("zirah-weekly.service")});
}

void WeeklyClient::block(const QString &key, const QString &host, bool block, std::function<void(bool, const QString &)> then)
{
    QPointer<WeeklyClient> self(this);
    auto finish = [self, key, host, block, then = std::move(then)](bool ok, const QString &why) {
        if (self) {
            const QString both = key + u'|' + host;
            if (ok && block && !self->m_blocked.contains(both)) self->m_blocked << both;
            if (ok && !block) self->m_blocked.removeAll(both);
            if (ok) emit self->blockedChanged();
            emit self->done(key, host, block, ok, why);
        }
        if (then) then(ok, why);
    };
    static const QRegularExpression fits(QStringLiteral("^[A-Za-z0-9._:-]{1,253}$"));
    if (key.isEmpty() || !fits.match(host).hasMatch()) { finish(false, Words::tr("That place has no name to block.")); return; }
    if (sample()) { QTimer::singleShot(0, this, [finish] { finish(true, {}); }); return; }
    QDBusMessage m = QDBusMessage::createMethodCall(kSecurity, kSecurityPath, kSecurity1, QStringLiteral("SetSiteRule"));
    m << key << host << (block ? QStringLiteral("deny") : QStringLiteral("forget"));
    m.setInteractiveAuthorizationAllowed(true);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 5 * 60 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, finish, key, host, block] {
        w->deleteLater();
        if (w->isError()) {
            const bool no = w->error().type() == QDBusError::AccessDenied;
            finish(false, no ? Words::tr("Nothing was changed.") : Words::tr("Zirah’s firewall didn’t answer."));
            return;
        }
        // The firewall says what it has now: "blocked" is only said once it is
        QDBusMessage ask = QDBusMessage::createMethodCall(kSecurity, kSecurityPath, kSecurity1, QStringLiteral("Monitor"));
        ask << QStringLiteral("now");
        auto *r = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(ask, 20000), this);
        connect(r, &QDBusPendingCallWatcher::finished, this, [r, finish, key, host, block] {
            r->deleteLater();
            const QDBusPendingReply<QString> reply = *r;
            if (reply.isError()) { finish(true, {}); return; }
            bool there = false;
            for (const QJsonValue &v : QJsonDocument::fromJson(reply.value().toUtf8()).object().value(QLatin1String("rules")).toArray()) {
                const QJsonObject o = v.toObject();
                there |= str(o, "key") == key && str(o, "host") == host && str(o, "verdict") == QLatin1String("deny");
            }
            finish(there == block, there == block ? QString() : Words::tr("Zirah’s firewall didn’t take it."));
        });
    });
}
void WeeklyClient::block(const QString &key, const QString &host, bool on) { block(key, host, on, {}); }

void WeeklyClient::readBlocked()
{
    if (sample()) return;
    QDBusMessage ask = QDBusMessage::createMethodCall(kSecurity, kSecurityPath, kSecurity1, QStringLiteral("Monitor"));
    ask << QStringLiteral("now");
    auto *r = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(ask, 20000), this);
    connect(r, &QDBusPendingCallWatcher::finished, this, [this, r] {
        r->deleteLater();
        const QDBusPendingReply<QString> reply = *r;
        if (reply.isError()) return;
        QStringList now;
        for (const QJsonValue &v : QJsonDocument::fromJson(reply.value().toUtf8()).object().value(QLatin1String("rules")).toArray()) {
            const QJsonObject o = v.toObject();
            if (str(o, "verdict") == QLatin1String("deny") && !str(o, "host").isEmpty()) now << str(o, "key") + u'|' + str(o, "host");
        }
        if (now != m_blocked) { m_blocked = now; emit blockedChanged(); }
    });
}

void WeeklyClient::open(const QString &what)
{
    const QString kind = what.section(u':', 0, 0), rest = what.section(u':', 1);
    if (kind == QLatin1String("page")) {
        zirah::launchApp(QStringLiteral("org.zirah.ControlPanel"), {QStringLiteral("--page"), rest});
    } else if (kind == QLatin1String("app")) {
        const QStringList w = rest.split(u' ');
        zirah::launchApp(w.first(), w.mid(1));
    }
}

// ---- the locker diary (src/diary/CONTRACT.md) ------------------------------------------------

static bool hasDiary(const QString &key)
{
    static const QRegularExpression fits(QStringLiteral("^(windows|flatpak):[A-Za-z0-9._@+-]{1,290}$"));
    return fits.match(key).hasMatch() && QFileInfo(QStringLiteral("/usr/bin/zirah-diary")).isExecutable();
}
QString WeeklyClient::diaryPage(const QString &key) const { return hasDiary(key) ? QStringLiteral("page:security/diary/") + key : QString(); }

void WeeklyClient::findWayBack(const QString &key, const QString &day)
{
    const QDate before = QDate::fromString(day, Qt::ISODate);
    if (!hasDiary(key) || !before.isValid()) { emit wayBack(key, {}, {}); return; }
    auto *p = new QProcess(this);
    connect(p, &QProcess::errorOccurred, this, [this, p, key](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) { p->deleteLater(); emit wayBack(key, {}, {}); } });
    connect(p, &QProcess::finished, this, [this, p, key, before](int code) {
        p->deleteLater();
        QString way;
        QDate at;
        qint64 newest = 0;
        if (code == 0)
            for (const QJsonValue &v : QJsonDocument::fromJson(p->readAllStandardOutput()).object().value(QLatin1String("ways")).toArray()) {
                const QJsonObject o = v.toObject();
                const QDate d = QDate::fromString(str(o, "day"), Qt::ISODate);
                const QString why = str(o, "why");
                // How it was before the first day of it: the end of an earlier day,
                // or just before an update that day
                if (!d.isValid() || why == QLatin1String("undo") || !(d < before || (d == before && why == QLatin1String("update")))) continue;
                const qint64 t = o.value(QLatin1String("at")).toInteger(qint64(o.value(QLatin1String("at")).toDouble()));
                if (t >= newest) { newest = t; way = str(o, "id"); at = d; }
            }
        static const QRegularExpression fits(QStringLiteral("^[A-Za-z0-9._:@+-]{1,100}$"));
        if (!fits.match(way).hasMatch()) way.clear();
        emit wayBack(key, way, way.isEmpty() ? QString() : Words::dayName(at));
    });
    p->start(QStringLiteral("/usr/bin/zirah-diary"), {QStringLiteral("ways"), key});
}
