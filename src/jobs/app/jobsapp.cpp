#include "jobsapp.h"

#include "control.h"
#include "job.h"
#include "schedule.h"
#include "systemdwatch.h"
#include "watch.h"

#include <QClipboard>
#include <QDBusPendingCall>
#include <QJSEngine>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QRandomGenerator>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QTimeZone>
#include <QWindow>
#include <QtConcurrent>

#include <functional>

#include <grp.h>
#include <unistd.h>

using namespace jobs;

namespace
{
QString tr(const char *s, const char *c = nullptr, int n = -1) { return QCoreApplication::translate("JobsApp", s, c, n); }

const QDateTime &sampleNow()
{
    static const QDateTime t(QDate(2026, 12, 4), QTime(16, 40));
    return t;
}

QByteArray runOut(const QString &program, const QStringList &args, int timeoutMs = 15000, int *code = nullptr)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::SeparateChannels);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    env.insert(QStringLiteral("SYSTEMD_COLORS"), QStringLiteral("0"));
    p.setProcessEnvironment(env);
    p.start(program, args);
    if (!p.waitForStarted(3000)) { if (code) *code = -1; return {}; }
    if (!p.waitForFinished(timeoutMs)) { p.kill(); if (code) *code = -1; return {}; }
    if (code) *code = p.exitCode();
    return p.readAllStandardOutput();
}

// systemctl show for many units at once: unit → property → value (times as
// @seconds since the epoch)
QHash<QString, QHash<QString, QString>> show(bool user, const QStringList &units, const QStringList &props)
{
    QHash<QString, QHash<QString, QString>> out;
    if (units.isEmpty()) return out;
    QStringList args;
    if (user) args << QStringLiteral("--user");
    args << QStringLiteral("show") << QStringLiteral("--timestamp=unix") << QStringLiteral("--property=Id,") + props.join(QLatin1Char(',')) << units;
    const QByteArray text = runOut(QStringLiteral("systemctl"), args);
    QHash<QString, QString> cur;
    auto flush = [&] { if (!cur.value(QStringLiteral("Id")).isEmpty()) out.insert(cur.value(QStringLiteral("Id")), cur); cur.clear(); };
    for (const QByteArray &raw : text.split('\n')) {
        const QString line = QString::fromUtf8(raw);
        if (line.isEmpty()) { flush(); continue; }
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        // A timer with two monotonic times prints TimersMonotonic= twice: keep both
        const QString k = line.left(eq), v = line.mid(eq + 1);
        if (cur.contains(k) && k.startsWith(QLatin1String("Timers"))) cur[k] += QLatin1Char(' ') + v;
        else cur.insert(k, v);
    }
    flush();
    return out;
}

struct TimerInfo { qint64 next = 0, last = 0; QString activates; };

QHash<QString, TimerInfo> listTimers(bool user)
{
    QHash<QString, TimerInfo> out;
    QStringList args;
    if (user) args << QStringLiteral("--user");
    args << QStringLiteral("list-timers") << QStringLiteral("--all") << QStringLiteral("-o") << QStringLiteral("json") << QStringLiteral("--no-pager");
    const QJsonArray a = QJsonDocument::fromJson(runOut(QStringLiteral("systemctl"), args)).array();
    for (const QJsonValue &v : a) {
        const QJsonObject o = v.toObject();
        TimerInfo t;
        t.next = o.value("next").toInteger() / 1000;   // µs → ms
        t.last = o.value("last").toInteger() / 1000;
        t.activates = o.value("activates").toString();
        out.insert(o.value("unit").toString(), t);
    }
    return out;
}

bool inJournalGroup()
{
    if (getuid() == 0) return true;
    QList<gid_t> groups(std::max(0, getgroups(0, nullptr)));
    // Only the groups it really gave (a failed call leaves zeros: root's group)
    groups.resize(std::max(0, getgroups(int(groups.size()), groups.data())));
    for (const char *name : {"systemd-journal", "adm"})
        if (const group *g = getgrnam(name); g && (groups.contains(g->gr_gid) || getgid() == g->gr_gid)) return true;
    return false;
}

// Zirah's and Debian's own timers, in plain words
struct Own { const char *name; const char *icon; };
const QHash<QString, Own> &ownNames()
{
    static const QHash<QString, Own> h{
        {"zirah-store-update", {"Update the store’s apps", "download"}},
        {"zirah-apps-box-update", {"Update the apps in your boxes", "box"}},
        {"zirah-backup", {"See whether a backup is due", "refresh"}},
        {"systemd-tmpfiles-clean", {"Clean up temporary files", "trash"}},
        {"dpkg-db-backup", {"Keep a copy of the package list", "list"}},
        {"fstrim", {"Trim the SSD", "layers"}},
        {"e2scrub_all", {"Check the disk for errors", "checked"}},
        {"podman-auto-update", {"Update containers that update themselves", "box"}},
        {"podman-clean-transient", {"Clean up after containers", "trash"}},
        {"man-db", {"Update the manual pages’ index", "book"}},
        {"apt-daily", {"Look for Debian updates", "download"}},
        {"apt-daily-upgrade", {"Install Debian updates", "download"}},
        {"logrotate", {"Tidy the old logs", "list"}},
        {"systemd-sysupdate", {"Look for Zirah updates", "download"}},
        {"systemd-sysupdate-reboot", {"Restart into a Zirah update", "restart"}},
        {"zirah-updated", {"Look for Zirah updates", "download"}},
        // Zirah Clocks' one system timer (src/clocks/wake): see it and its log, not change it
        {"zirah-wake", {"Wake for alarms", "wake"}}};
    return h;
}

// "OnCalendar=weekly ; next_elapse=…" or "OnUnitActiveUSec=6h ; …" → plain words
QString everyFrom(const QString &calendar, const QString &monotonic)
{
    static const QRegularExpression cal(QStringLiteral("OnCalendar=([^;]+?)\\s*;"));
    QStringList words;
    auto it = cal.globalMatch(calendar);
    QStringList lines;
    while (it.hasNext()) lines << it.next().captured(1).trimmed();
    if (!lines.isEmpty()) {
        const Parsed p = parseCalendar(lines.join(QLatin1Char('\n')));
        const QString w = p.ok ? toWords(p.schedule) : QString();
        return w.isEmpty() ? lines.join(QStringLiteral("; ")) : w;
    }
    static const QRegularExpression mono(QStringLiteral("(On\\w+?)USec=([^;]+?)\\s*;"));
    auto mt = mono.globalMatch(monotonic);
    QString every, after;
    while (mt.hasNext()) {
        const auto m = mt.next();
        const QString what = m.captured(1), span = m.captured(2).trimmed();
        if (what == QLatin1String("OnUnitActive") || what == QLatin1String("OnUnitInactive")) every = span;
        else after = span;
    }
    // systemd's spans: "15min", "6h", "1d", "1w"; anything else as it is
    static const QRegularExpression spanRe(QStringLiteral("^(\\d+)\\s*(min|h|d|w)$"));
    auto everyText = [](const QString &span) {
        const auto m = spanRe.match(span);
        if (!m.hasMatch()) return tr("Every %1").arg(span);
        const int n = m.captured(1).toInt();
        const QString u = m.captured(2);
        if (u == QLatin1String("min")) return n == 1 ? tr("Every minute") : tr("Every %1 minutes").arg(n);
        if (u == QLatin1String("h")) return n == 1 ? tr("Every hour") : tr("Every %1 hours").arg(n);
        if (u == QLatin1String("d")) return n == 1 ? tr("Every day") : tr("Every %1 days").arg(n);
        return n == 1 ? tr("Every week") : tr("Every %1 weeks").arg(n);
    };
    // With a start-up delay too ("15 min after start-up, then every day"),
    // the repeat is what matters, and it fits the column
    if (!every.isEmpty()) return everyText(every);
    if (!after.isEmpty()) return tr("After start-up");
    return {};
}

QVariantMap runMap(const Run &r)
{
    return {{"start", double(r.start)}, {"end", double(r.end)}, {"result", r.result}, {"code", r.code}, {"why", r.why}, {"by", r.by}, {"tail", r.tail}};
}

QString whereLabel(const QString &where, const QString &target)
{
    if (where == QLatin1String("box")) return target == QLatin1String("debian-apps") ? tr("Debian apps box") : target == QLatin1String("fedora-apps") ? tr("Fedora box") : target;
    if (where == QLatin1String("container")) return target;
    if (where == QLatin1String("system")) return tr("System");
    return tr("Zirah");
}

QString sourceLabel(const Job &j)
{
    if (j.source == QLatin1String("crontab")) return tr("From crontab -e");
    if (j.source == QLatin1String("import")) return tr("From a crontab");
    if (j.source == QLatin1String("workflow")) return tr("Workflow: %1").arg(j.sourceDetail);
    return tr("Made in Zirah Jobs");
}

struct SvcState { QString active; qint64 since = 0; };

bool isRunning(const QString &active)
{
    return active == QLatin1String("active") || active == QLatin1String("activating") || active == QLatin1String("deactivating");
}

// A service's state, and when this run started: when it left "inactive"
// (a stable start for the page's "Now" tab, and for following its log)
SvcState svcStateOf(const QHash<QString, QString> &props)
{
    SvcState x;
    x.active = props.value(QStringLiteral("ActiveState"));
    const QString at = props.value(QStringLiteral("InactiveExitTimestamp"));
    if (isRunning(x.active) && at.startsWith(QLatin1Char('@'))) x.since = at.mid(1).toLongLong() * 1000;
    return x;
}

QVariantMap jobMap(const Job &j, const TimerInfo &t, const SvcState &svc, const QList<Run> &history, const QDateTime &now)
{
    QVariantMap m;
    const QString key = (j.system ? QStringLiteral("s:") : QStringLiteral("u:")) + j.id;
    m.insert("key", key);
    m.insert("id", j.id);
    m.insert("kind", j.system ? QStringLiteral("system") : QStringLiteral("yours"));
    m.insert("name", j.name);
    m.insert("command", j.command);
    m.insert("where", j.where);
    m.insert("target", j.target);
    m.insert("whereLabel", whereLabel(j.where, j.target));
    m.insert("unit", j.unit() + QStringLiteral(".service"));
    m.insert("words", toWords(j.schedule).isEmpty() ? toCalendar(j.schedule).join(QStringLiteral("; ")) : toWords(j.schedule));
    m.insert("cron", toCron(j.schedule));
    m.insert("calendar", toCalendar(j.schedule));
    m.insert("schedule", toMap(j.schedule));
    m.insert("typed", j.typed);
    m.insert("typedAs", j.typedAs);
    m.insert("loginJob", j.schedule.kind == Schedule::Login);
    m.insert("startupJob", j.schedule.kind == Schedule::Startup);
    m.insert("raw", j.schedule.isRaw());
    m.insert("paused", j.paused);
    m.insert("editable", true);
    m.insert("canRun", true);
    m.insert("canPause", true);
    m.insert("canDelete", true);
    m.insert("source", j.source);
    m.insert("sourceLabel", sourceLabel(j));
    m.insert("sourceDetail", j.sourceDetail);
    // A workflow's "At set times": the job is workflow-<its id>, opened in Zirah Workflows
    m.insert("workflowId", j.source == QLatin1String("workflow") && j.id.startsWith(QLatin1String("workflow-")) ? j.id.mid(9) : QString());
    m.insert("notify", j.notify);
    m.insert("catchUp", j.catchUp);
    m.insert("limitMinutes", j.limitMinutes);
    m.insert("waitNetwork", j.waitNetwork);
    m.insert("needPower", j.needPower);
    m.insert("avoidMetered", j.avoidMetered);
    m.insert("spreadMinutes", j.spreadMinutes);
    m.insert("wake", j.wake);
    m.insert("made", double(j.made));
    const bool running = isRunning(svc.active);
    m.insert("running", running);
    m.insert("runningSince", double(running ? svc.since : 0));
    QList<QDateTime> next = j.paused ? QList<QDateTime>() : nextRuns(j.schedule, now, 6);
    qint64 nextMs = j.paused ? 0 : (t.next > 0 ? t.next : (next.isEmpty() ? 0 : next.first().toMSecsSinceEpoch()));
    QVariantList nexts;
    for (const QDateTime &d : next) nexts << double(d.toMSecsSinceEpoch());
    if (nexts.isEmpty() && nextMs) nexts << double(nextMs);
    m.insert("next", double(nextMs));
    m.insert("nextRuns", nexts);
    QVariantList h;
    const qsizetype from = std::max<qsizetype>(0, history.size() - 40);
    for (qsizetype i = from; i < history.size(); ++i) h << runMap(history[i]);
    m.insert("history", h);
    if (!history.isEmpty()) {
        const Run &r = history.last();
        m.insert("last", double(r.start));
        m.insert("lastResult", r.result);
        m.insert("lastCode", r.code);
        m.insert("lastTook", double(r.end - r.start));
        m.insert("explain", explain(r, j));
    } else {
        m.insert("last", double(t.last));
        m.insert("lastResult", QString());
        m.insert("explain", QVariantMap());
    }
    return m;
}

QVariantMap otherMap(const QString &timer, const QString &kind, bool user, const TimerInfo &t, const QHash<QString, QString> &tp, const QHash<QString, QString> &sp)
{
    const QString base = timer.chopped(6);
    const Own own = ownNames().value(base, Own{nullptr, "clock"});
    QVariantMap m;
    m.insert("key", kind + QLatin1Char(':') + (user ? QStringLiteral("u:") : QStringLiteral("s:")) + base);
    m.insert("id", base);
    m.insert("kind", kind);
    m.insert("user", user);
    m.insert("name", own.name ? tr(own.name) : (tp.value(QStringLiteral("Description")).isEmpty() ? base : tp.value(QStringLiteral("Description"))));
    m.insert("icon", QString::fromLatin1(own.icon));
    m.insert("unitName", timer);
    m.insert("unit", t.activates.isEmpty() ? base + QStringLiteral(".service") : t.activates);
    m.insert("command", sp.value(QStringLiteral("ExecStart")).section(QStringLiteral("argv[]="), 1).section(QStringLiteral(" ;"), 0, 0).trimmed());
    // Wake for alarms: its time is the next alarm's, not a schedule of its own
    const bool wake = base == QLatin1String("zirah-wake");
    const QString every = wake ? tr("A minute before each alarm or timer that wakes the computer (Zirah Clocks)")
                               : everyFrom(tp.value(QStringLiteral("TimersCalendar")), tp.value(QStringLiteral("TimersMonotonic")));
    m.insert("words", every);
    m.insert("every", every);
    m.insert("paused", tp.value(QStringLiteral("UnitFileState")) == QLatin1String("disabled") || tp.value(QStringLiteral("ActiveState")) != QLatin1String("active"));
    m.insert("editable", false);
    m.insert("canRun", !wake);
    m.insert("canPause", kind == QLatin1String("hand"));
    m.insert("canDelete", false);
    m.insert("where", user ? QStringLiteral("zirah") : QStringLiteral("system"));
    m.insert("whereLabel", user ? tr("Zirah") : tr("System"));
    m.insert("sourceLabel", kind == QLatin1String("hand") ? tr("Made by hand") : tr("Zirah’s own"));
    const SvcState svc = svcStateOf(sp);
    const bool running = svc.active == QLatin1String("active") || svc.active == QLatin1String("activating");
    m.insert("running", running);
    m.insert("runningSince", double(running ? svc.since : 0));
    m.insert("next", double(t.next));
    m.insert("nextRuns", t.next ? QVariantList{double(t.next)} : QVariantList());
    m.insert("last", double(t.last));
    const QString result = sp.value(QStringLiteral("Result"));
    m.insert("lastResult", t.last == 0 ? QString() : (result == QLatin1String("success") ? QStringLiteral("ok") : QStringLiteral("failed")));
    m.insert("lastCode", sp.value(QStringLiteral("ExecMainStatus")).toInt());
    m.insert("history", QVariantList());
    m.insert("explain", QVariantMap());
    m.insert("schedule", QVariantMap());
    m.insert("calendar", QStringList());
    return m;
}

struct Snapshot
{
    QVariantList list;
    bool linger = false;
    // The units in the list, for SystemdWatch: yours, and the system's
    Watched user, system;
};

QVariantList readBoxes()
{
    QVariantList out;
    // Each locker's last copy, as Lockers last listed them (bytes), for "Back up lockers"
    QHash<QString, double> lastCopy;
    {
        QFile f(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/zirah/lockers-copies.json"));
        if (f.open(QIODevice::ReadOnly))
            for (const QJsonValue &l : QJsonDocument::fromJson(f.readAll()).object().value("lockers").toArray())
                for (const QJsonValue &c : l.toObject().value("copies").toArray())
                    if (c.toObject().value("complete").toBool()) { lastCopy.insert(l.toObject().value("name").toString(), c.toObject().value("bytes").toDouble()); break; }
    }
    int code = 0;
    const QByteArray j = runOut(QStringLiteral("podman"), {QStringLiteral("ps"), QStringLiteral("-a"), QStringLiteral("--format"), QStringLiteral("json")}, 20000, &code);
    if (code != 0) return out;
    for (const QJsonValue &v : QJsonDocument::fromJson(j).array()) {
        const QJsonObject o = v.toObject();
        const QString name = o.value("Names").toArray().first().toString();
        const QJsonObject labels = o.value("Labels").toObject();
        const bool box = labels.value("org.zirah.box").toString() == QLatin1String("1");
        if (o.value("Labels").toObject().contains("org.zirah.vm")) continue;
        const bool running = o.value("State").toString() == QLatin1String("running");
        const QString apps = labels.value("org.zirah.box.apps").toString();
        out << QVariantMap{{"name", name}, {"kind", box ? "box" : "container"}, {"running", running},
                           {"label", box ? (apps == QLatin1String("debian") ? tr("Debian apps box") : apps == QLatin1String("fedora") ? tr("Fedora box") : name) : name},
                           {"letter", apps == QLatin1String("fedora") ? "F" : apps == QLatin1String("debian") ? "D" : ""},
                           {"project", labels.value("com.docker.compose.project").toString()},
                           {"projectBytes", lastCopy.value(labels.value("com.docker.compose.project").toString())},
                           {"system", labels.value("org.zirah.box.system").toString()},
                           {"copyBytes", lastCopy.value(name)},
                           {"sub", box ? tr("A Linux box: its own programs") : (running ? tr("%1 is running").arg(name) : tr("%1 is stopped").arg(name))}};
    }
    // Lockers' virtual machines (for "Back up lockers"): ~/Virtual machines/NAME/vm.json
    const QDir vms(QDir::homePath() + QStringLiteral("/Virtual machines"));
    for (const QString &d : vms.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        QFile f(vms.filePath(d + QStringLiteral("/vm.json")));
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QJsonObject vm = QJsonDocument::fromJson(f.readAll()).object();
        out << QVariantMap{{"name", d}, {"kind", "vm"}, {"label", d}, {"system", vm.value("os").toString()},
                           {"copyBytes", lastCopy.value(d)}, {"sub", tr("A virtual machine")}};
    }
    return out;
}

Snapshot collect()
{
    Snapshot s;
    const QDateTime now = QDateTime::currentDateTime();
    const QList<Job> mine = loadJobs(false), sys = loadJobs(true);
    const QHash<QString, TimerInfo> ut = listTimers(true), st = listTimers(false);
    QStringList userUnits, sysUnits;
    for (const Job &j : mine) userUnits << j.unit() + QStringLiteral(".service");
    for (const Job &j : sys) sysUnits << j.unit() + QStringLiteral(".service");
    // Other timers: Zirah's own (in /usr) and the person's hand-made ones
    QStringList userTimers, sysTimers;
    for (auto it = ut.cbegin(); it != ut.cend(); ++it) if (!it.key().startsWith(QLatin1String("zirah-job-"))) userTimers << it.key();
    for (auto it = st.cbegin(); it != st.cend(); ++it) if (!it.key().startsWith(QLatin1String("zirah-job-"))) sysTimers << it.key();
    const QStringList tprops{"Description", "FragmentPath", "TimersCalendar", "TimersMonotonic", "UnitFileState", "ActiveState"};
    const auto uTimerProps = show(true, userTimers, tprops), sTimerProps = show(false, sysTimers, tprops);
    QStringList uOtherSvc, sOtherSvc;
    for (const QString &t : userTimers) uOtherSvc << (ut.value(t).activates.isEmpty() ? t.chopped(6) + QStringLiteral(".service") : ut.value(t).activates);
    for (const QString &t : sysTimers) sOtherSvc << (st.value(t).activates.isEmpty() ? t.chopped(6) + QStringLiteral(".service") : st.value(t).activates);
    const QStringList sprops{"ActiveState", "Result", "ExecMainStatus", "InactiveExitTimestamp", "ExecStart"};
    const auto uSvc = show(true, userUnits + uOtherSvc, sprops), sSvc = show(false, sysUnits + sOtherSvc, sprops);
    for (const Job &j : mine) {
        s.list << jobMap(j, ut.value(j.unit() + QStringLiteral(".timer")), svcStateOf(uSvc.value(j.unit() + QStringLiteral(".service"))), readHistory(j.id, false, 60), now);
        s.user.units << j.unit() + QStringLiteral(".timer") << j.unit() + QStringLiteral(".service");
    }
    for (const Job &j : sys) {
        s.list << jobMap(j, st.value(j.unit() + QStringLiteral(".timer")), svcStateOf(sSvc.value(j.unit() + QStringLiteral(".service"))), readHistory(j.id, true, 60), now);
        s.system.units << j.unit() + QStringLiteral(".timer") << j.unit() + QStringLiteral(".service");
    }
    for (int i = 0; i < userTimers.size(); ++i) {
        const QString &t = userTimers[i];
        const auto tp = uTimerProps.value(t);
        const QString path = tp.value(QStringLiteral("FragmentPath"));
        const bool own = path.startsWith(QLatin1String("/usr/")) || path.startsWith(QLatin1String("/lib/"));
        s.list << otherMap(t, own ? QStringLiteral("own") : QStringLiteral("hand"), true, ut.value(t), tp, uSvc.value(uOtherSvc[i]));
        s.user.units << t << uOtherSvc[i];
    }
    for (int i = 0; i < sysTimers.size(); ++i) {
        const QString &t = sysTimers[i];
        const auto tp = sTimerProps.value(t);
        const QString path = tp.value(QStringLiteral("FragmentPath"));
        if (!(path.startsWith(QLatin1String("/usr/")) || path.startsWith(QLatin1String("/lib/")))) continue;   // hand-made system timers aren't shown
        s.list << otherMap(t, QStringLiteral("own"), false, st.value(t), tp, sSvc.value(sOtherSvc[i]));
        s.system.units << t << sOtherSvc[i];
    }
    for (auto it = ut.cbegin(); it != ut.cend(); ++it) s.user.timers << it.key();
    for (auto it = st.cbegin(); it != st.cend(); ++it) s.system.timers << it.key();
    s.linger = lingerOn();
    return s;
}

QVariantMap countsOf(const QVariantList &list, const QDateTime &now)
{
    int yours = 0, system = 0, own = 0, failed = 0, paused = 0, today = 0, todayBad = 0, inBoxes = 0;
    qint64 weekMs = 0;
    const qint64 dayStart = QDateTime(now.date(), QTime(0, 0)).toMSecsSinceEpoch();
    const qint64 weekStart = now.toMSecsSinceEpoch() - 7LL * 86400000;
    for (const QVariant &v : list) {
        const QVariantMap m = v.toMap();
        const QString k = m.value("kind").toString();
        if (k == QLatin1String("yours") || k == QLatin1String("hand")) ++yours;
        else if (k == QLatin1String("system")) ++system;
        else ++own;
        if (k == QLatin1String("yours") && (m.value("where") == QLatin1String("box") || m.value("where") == QLatin1String("container"))) ++inBoxes;
        const QString r = m.value("lastResult").toString();
        if ((k == QLatin1String("yours") || k == QLatin1String("system")) && (r == QLatin1String("failed") || r == QLatin1String("limit"))) ++failed;
        if (m.value("paused").toBool() && k != QLatin1String("own")) ++paused;
        for (const QVariant &h : m.value("history").toList()) {
            const QVariantMap run = h.toMap();
            const qint64 st = qint64(run.value("start").toDouble());
            if (st >= dayStart) { ++today; todayBad += (run.value("result") == QLatin1String("failed") || run.value("result") == QLatin1String("limit")); }
            if (st >= weekStart) weekMs += qint64(run.value("end").toDouble()) - st;
        }
    }
    return {{"yours", yours}, {"system", system + own}, {"systemMine", system}, {"own", own}, {"failed", failed}, {"paused", paused}, {"all", list.size()},
            {"today", today}, {"todayBad", todayBad}, {"inBoxes", inBoxes}, {"weekMs", double(weekMs)}};
}
// journalctl -o json's lines → the page's: {ms, t, text, err, sys}
QVariantList logLines(const QByteArray &out, const QStringList &tail)
{
    QVariantList lines;
    static const QRegularExpression errRe(QStringLiteral("error|refused|denied|not found|failed|fatal|no such file|cannot|can't|couldn't"), QRegularExpression::CaseInsensitiveOption);
    for (const QByteArray &l : out.split('\n')) {
        const QJsonObject o = QJsonDocument::fromJson(l).object();
        if (o.isEmpty()) continue;
        QString text;
        const QJsonValue mv = o.value("MESSAGE");
        if (mv.isString()) text = mv.toString();
        else if (mv.isArray()) { QByteArray b; for (const QJsonValue &x : mv.toArray()) b.append(char(x.toInt())); text = QString::fromUtf8(b); }
        const qint64 us = o.value("__REALTIME_TIMESTAMP").toString().toLongLong();
        const int prio = o.value("PRIORITY").toString().toInt();
        const bool zirah = text.startsWith(QLatin1String("Zirah: ")) || text.startsWith(QLatin1String("Started ")) || text.startsWith(QLatin1String("Starting "))
                            || text.contains(QLatin1String("Main process exited")) || text.contains(QLatin1String("Failed with result")) || text.contains(QLatin1String("Deactivated successfully"))
                            || text.contains(QLatin1String("Consumed "));
        const bool err = !zirah && (prio <= 3 || (tail.contains(text) && errRe.match(text).hasMatch()) || (errRe.match(text).hasMatch() && prio <= 4));
        lines << QVariantMap{{"ms", double(us / 1000)}, {"t", QDateTime::fromMSecsSinceEpoch(us / 1000).toString(QStringLiteral("HH:mm:ss"))}, {"text", text}, {"err", err}, {"sys", zirah}};
    }
    return lines;
}

// A job whose log is in your own journal (--user-unit), not the system's
bool isUserUnit(const QVariantMap &job)
{
    const QString kind = job.value("kind").toString();
    return kind == QLatin1String("yours") || kind == QLatin1String("hand") || (kind == QLatin1String("own") && job.value("user").toBool());
}

QStringList logArgs(bool userUnit, const QString &unit)
{
    return {userUnit ? QStringLiteral("--user-unit=") + unit : QStringLiteral("--unit=") + unit, QStringLiteral("-o"), QStringLiteral("json"), QStringLiteral("--no-pager"), QStringLiteral("-q"),
            QStringLiteral("--output-fields=MESSAGE,PRIORITY,__REALTIME_TIMESTAMP")};
}
}   // namespace

// =====================================================================

static JobsApp *s_instance = nullptr;

JobsApp::JobsApp(QObject *parent) : QObject(parent)
{
    s_instance = this;
    m_sample = !qEnvironmentVariableIsEmpty("ZIRAH_JOBS_SAMPLE");
    if (m_sample) { loadSample(); return; }
    // Runs start and end, timers move on, jobs are saved elsewhere (crontab,
    // Zirah Workflows, the system helper): systemd says so, and the list is
    // read again once per burst of its signals. Nothing is read on a timer.
    m_userWatch = new SystemdWatch(QDBusConnection::sessionBus(), QStringLiteral("yours"), this);
    m_systemWatch = new SystemdWatch(QDBusConnection::systemBus(), QStringLiteral("system"), this);
    connect(m_userWatch, &SystemdWatch::changed, this, &JobsApp::lookSoon);
    connect(m_systemWatch, &SystemdWatch::changed, this, &JobsApp::lookSoon);
    m_soon.setSingleShot(true);
    connect(&m_soon, &QTimer::timeout, this, [this] {
        qCDebug(lcWatch) << "looking again";
        refresh();
    });
    // "Run while logged out" is a file of logind's, changed by this window,
    // by crontab (after its jobs are saved, so after their look) or by hand
    m_lingerWatch = new QFileSystemWatcher(this);
    connect(m_lingerWatch, &QFileSystemWatcher::directoryChanged, this, [this] {
        watchLinger();
        lookSoon(QStringLiteral("linger folder changed"));
    });
    watchLinger();
    // "in 5 min", "5 min ago" and the clock move with the minute, while the
    // window is on screen (see watchWindow)
    m_tick.setSingleShot(true);
    m_tick.setTimerType(Qt::PreciseTimer);
    connect(&m_tick, &QTimer::timeout, this, &JobsApp::onTick);
    m_followSend.setSingleShot(true);
    connect(&m_followSend, &QTimer::timeout, this, [this] { emit logReady(m_followKey, double(m_followFrom), m_followLines); });
    refresh();
    refreshBoxes();
}

JobsApp::~JobsApp() { stopFollowing(); }

JobsApp *JobsApp::instance() { return s_instance ? s_instance : new JobsApp(qApp); }
JobsApp *JobsApp::create(QQmlEngine *, QJSEngine *)
{
    JobsApp *a = instance();
    QJSEngine::setObjectOwnership(a, QJSEngine::CppOwnership);
    return a;
}

double JobsApp::nowMs() const { return double(m_sample ? sampleNow().toMSecsSinceEpoch() : QDateTime::currentMSecsSinceEpoch()); }
QString JobsApp::user() const { return m_sample ? QStringLiteral("Alex Lee") : qEnvironmentVariable("USER"); }

void JobsApp::refresh()
{
    if (m_sample) return;
    if (m_refreshing) { m_again = true; return; }
    m_refreshing = true;
    // This look starts after every signal so far: they need no other
    m_soon.stop();
    auto *w = new QFutureWatcher<Snapshot>(this);
    connect(w, &QFutureWatcher<Snapshot>::finished, this, [this, w] {
        const Snapshot s = w->result();
        w->deleteLater();
        m_refreshing = false;
        m_userWatch->setWatched(s.user);
        m_systemWatch->setWatched(s.system);
        const bool same = s.list == m_list && s.linger == m_linger && m_loaded;
        m_list = s.list;
        m_linger = s.linger;
        m_countedOn = QDate::currentDate();
        m_counts = countsOf(m_list, QDateTime::currentDateTime());
        m_loaded = true;
        if (!same) emit changed();
        if (m_again) { m_again = false; refresh(); }
    });
    w->setFuture(QtConcurrent::run(collect));
}

QVariantMap JobsApp::lockersRun() const
{
    QJsonObject run;
    if (m_sample) {
        QFile f(qEnvironmentVariable("ZIRAH_JOBS_SAMPLE"));
        if (f.open(QIODevice::ReadOnly)) run = QJsonDocument::fromJson(f.readAll()).object().value("lockersRun").toObject();
        // Its times count back from the sample's now, in minutes
        const QDateTime now = sampleNow();
        run.insert("start", double(now.addSecs(-60 * run.value("startAgo").toInt()).toMSecsSinceEpoch()));
        run.insert("end", double(now.addSecs(-60 * run.value("endAgo").toInt()).toMSecsSinceEpoch()));
        return run.toVariantMap();
    }
    QFile f(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/lockers-copies.json"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    run = QJsonDocument::fromJson(f.readAll()).object().value("lastRun").toObject();
    if (run.isEmpty()) return {};
    run.insert("start", double(QDateTime::fromString(run.value("start").toString(), Qt::ISODate).toMSecsSinceEpoch()));
    run.insert("end", double(QDateTime::fromString(run.value("end").toString(), Qt::ISODate).toMSecsSinceEpoch()));
    return run.toVariantMap();
}

void JobsApp::openLockersCopies() const
{
    if (m_sample) return;
    QProcess::startDetached(QStringLiteral("zirah-lockers"), {QStringLiteral("--page"), QStringLiteral("copies")});
}

void JobsApp::refreshBoxes()
{
    if (m_sample) return;
    if (m_boxing) { m_boxAgain = true; return; }
    m_boxing = true;
    auto *w = new QFutureWatcher<QVariantList>(this);
    connect(w, &QFutureWatcher<QVariantList>::finished, this, [this, w] {
        const QVariantList boxes = w->result();
        w->deleteLater();
        m_boxing = false;
        if (boxes != m_boxes) {
            m_boxes = boxes;
            emit changed();
        }
        if (m_boxAgain) { m_boxAgain = false; refreshBoxes(); }
    });
    w->setFuture(QtConcurrent::run(readBoxes));
}

void JobsApp::lookSoon(const QString &why)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!m_soon.isActive()) m_burstFirst = now;
    m_soon.start(int(std::max<qint64>(0, lookAt(m_burstFirst, now) - now)));
    qCDebug(lcWatch) << why;
}

void JobsApp::watchLinger()
{
    // Its folder appears with the first account to linger; until then, its parent's
    const QString dir = QStringLiteral("/var/lib/systemd/linger");
    const QString at = QFileInfo::exists(dir) ? dir : QStringLiteral("/var/lib/systemd");
    if (m_lingerWatch->directories() == QStringList{at}) return;
    if (!m_lingerWatch->directories().isEmpty()) m_lingerWatch->removePaths(m_lingerWatch->directories());
    m_lingerWatch->addPath(at);
}

// ----------------------------------------------------------- on screen
void JobsApp::watchWindow(QWindow *window)
{
    if (!window || m_window) return;
    m_window = window;
    window->installEventFilter(this);
    connect(window, &QWindow::visibilityChanged, this, &JobsApp::updateShown);
    updateShown();
}

bool JobsApp::eventFilter(QObject *watched, QEvent *event)
{
    // Shown, hidden, or (where the compositor says so) covered or minimised
    if (watched == m_window && (event->type() == QEvent::Expose || event->type() == QEvent::Show || event->type() == QEvent::Hide))
        QMetaObject::invokeMethod(this, &JobsApp::updateShown, Qt::QueuedConnection);
    return QObject::eventFilter(watched, event);
}

void JobsApp::updateShown()
{
    const bool on = m_window && m_window->isVisible() && m_window->isExposed() && m_window->visibility() != QWindow::Minimized;
    if (on == m_shown) return;
    m_shown = on;
    emit shownChanged();
    if (m_sample) return;
    // Back on screen: the time moved on while it was away
    if (on) onTick();
    else m_tick.stop();
}

void JobsApp::onTick()
{
    emit tick();
    // Today's runs are counted again from midnight; nothing is asked of systemd
    if (m_loaded && QDate::currentDate() != m_countedOn) {
        m_countedOn = QDate::currentDate();
        m_counts = countsOf(m_list, QDateTime::currentDateTime());
        emit changed();
    }
    if (!m_shown) return;
    // Just after the minute turns, as the top bar's clock does
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    m_tick.start(int(60000 - now % 60000) + 50);
}

QVariantMap JobsApp::job(const QString &key) const
{
    for (const QVariant &v : m_list)
        if (v.toMap().value("key").toString() == key) return v.toMap();
    return {};
}

// ------------------------------------------------------------- schedules
QVariantMap JobsApp::parse(const QString &text, const QString &mode) const
{
    Parsed p = mode == QLatin1String("cron") ? parseCron(text) : mode == QLatin1String("systemd") ? parseCalendar(text) : parseWords(text);
    QVariantMap out{{"ok", p.ok}, {"error", p.error}, {"note", p.note}};
    if (!p.ok) return out;
    const Schedule &s = p.schedule;
    QVariantList next;
    if (s.isRaw()) {
        // Ask systemd itself
        for (const QString &line : s.raw) {
            int code = 0;
            const QByteArray o = runOut(QStringLiteral("systemd-analyze"), {QStringLiteral("calendar"), QStringLiteral("--iterations=5"), line}, 5000, &code);
            if (code != 0) return {{"ok", false}, {"error", tr("systemd doesn’t understand “%1”.").arg(line)}};
            static const QRegularExpression utc(QStringLiteral("\\(in UTC\\): \\w+ (\\d{4}-\\d\\d-\\d\\d \\d\\d:\\d\\d:\\d\\d) UTC"));
            auto it = utc.globalMatch(QString::fromUtf8(o));
            while (it.hasNext()) {
                QDateTime d = QDateTime::fromString(it.next().captured(1), QStringLiteral("yyyy-MM-dd HH:mm:ss"));
                d.setTimeZone(QTimeZone::UTC);
                next << double(d.toMSecsSinceEpoch());
            }
        }
        std::sort(next.begin(), next.end(), [](const QVariant &a, const QVariant &b) { return a.toDouble() < b.toDouble(); });
        while (next.size() > 5) next.removeLast();
    } else {
        const QDateTime now = m_sample ? sampleNow() : QDateTime::currentDateTime();
        for (const QDateTime &d : nextRuns(s, now, 5)) next << double(d.toMSecsSinceEpoch());
    }
    out.insert("words", toWords(s));
    out.insert("cron", toCron(s));
    out.insert("calendar", toCalendar(s));
    out.insert("next", next);
    out.insert("schedule", toMap(s));
    out.insert("kind", s.kind == Schedule::Startup ? "startup" : s.kind == Schedule::Login ? "login" : "calendar");
    out.insert("raw", s.isRaw());
    return out;
}

QVariantList JobsApp::scheduleRuns(const QVariantMap &schedule, double fromMs, double toMs) const
{
    QVariantList out;
    const Schedule s = fromMap(schedule);
    for (const QDateTime &d : runsBetween(s, QDateTime::fromMSecsSinceEpoch(qint64(fromMs)), QDateTime::fromMSecsSinceEpoch(qint64(toMs)), 600))
        out << double(d.toMSecsSinceEpoch());
    return out;
}

QVariantList JobsApp::runs(const QString &key, double fromMs, double toMs) const
{
    const QVariantMap m = job(key);
    if (m.isEmpty()) return {};
    if (!m.value("schedule").toMap().isEmpty() && !m.value("raw").toBool()) return scheduleRuns(m.value("schedule").toMap(), fromMs, toMs);
    QVariantList out;
    for (const QVariant &n : m.value("nextRuns").toList())
        if (n.toDouble() > fromMs && n.toDouble() <= toMs) out << n;
    return out;
}

QVariantMap JobsApp::explainRun(const QString &key, const QVariantMap &run) const
{
    Job j;
    const QVariantMap m = job(key);
    j.name = m.value("name").toString();
    j.where = m.value("where").toString();
    j.target = m.value("target").toString();
    j.limitMinutes = m.value("limitMinutes").toInt();
    j.system = m.value("kind") == QLatin1String("system");
    Run r;
    r.start = qint64(run.value("start").toDouble());
    r.end = qint64(run.value("end").toDouble());
    r.result = run.value("result").toString();
    r.code = run.value("code").toInt();
    r.why = run.value("why").toString();
    r.tail = run.value("tail").toStringList();
    return explain(r, j);
}

QString JobsApp::duration(double ms) const { return durationText(qint64(ms)); }

// ------------------------------------------------------------- changes
void JobsApp::setBusy(const QString &key, bool on)
{
    if (on && !m_busy.contains(key)) m_busy << key;
    if (!on) m_busy.removeAll(key);
    emit busyChanged();
}

void JobsApp::helper(const QString &key, const QString &kind, const QStringList &args, const QByteArray &input)
{
    setBusy(key, true);
    auto *p = new QProcess(this);
    p->setProgram(QStringLiteral("/usr/bin/pkexec"));
    p->setArguments(QStringList{QString::fromLatin1(helperPath())} + args);
    connect(p, &QProcess::finished, this, [this, p, key, kind](int code, QProcess::ExitStatus st) {
        const QString err = QString::fromUtf8(p->readAllStandardError()).trimmed();
        p->deleteLater();
        setBusy(key, false);
        const bool ok = st == QProcess::NormalExit && code == 0;
        // 126/127: the password card was closed, or polkit said no
        // Run, stop and the log change nothing, so they say so differently
        const QString noPassword = kind == QLatin1String("run") ? tr("It didn’t run: the administrator’s password wasn’t given.")
                                 : kind == QLatin1String("stop") ? tr("It’s still running: the administrator’s password wasn’t given.")
                                 : kind == QLatin1String("log") ? tr("The log needs the administrator’s password.")
                                                                : tr("Nothing was changed: the administrator’s password wasn’t given.");
        const QString text = ok ? QString() : (code == 126 || code == 127 ? noPassword : err);
        emit done(kind, ok, text, key);
        refresh();
    });
    p->start();
    if (!input.isEmpty()) { p->write(input); }
    p->closeWriteChannel();
}

static void inWorker(JobsApp *app, const QString &key, const QString &kind, std::function<bool(QString *)> work, std::function<void(JobsApp *, bool, QString)> after = {})
{
    QPointer<JobsApp> guard(app);
    auto *w = new QFutureWatcher<QPair<bool, QString>>(app);
    QObject::connect(w, &QFutureWatcher<QPair<bool, QString>>::finished, app, [guard, w, key, kind, after] {
        const auto r = w->result();
        w->deleteLater();
        if (!guard) return;
        if (after) after(guard, r.first, r.second);
        emit guard->done(kind, r.first, r.second, key);
        guard->refresh();
    });
    w->setFuture(QtConcurrent::run([work] { QString e; const bool ok = work(&e); return qMakePair(ok, e); }));
}

void JobsApp::save(const QVariantMap &f)
{
    const bool system = f.value("kind").toString() == QLatin1String("system");
    QString key = f.value("key").toString();
    if (m_sample) { emit done("save", true, QString(), key.isEmpty() ? QStringLiteral("u:weekly-sales-report") : key); return; }
    Job j;
    const QString oldId = key.section(QLatin1Char(':'), 1);
    const bool existing = !key.isEmpty() && loadJob(oldId, system, &j);
    if (!existing) {
        QStringList taken;
        for (const Job &x : loadJobs(system)) taken << x.id;
        j.id = makeId(f.value("name").toString(), taken);
        j.made = QDateTime::currentMSecsSinceEpoch();
        j.source = f.value("source", QStringLiteral("app")).toString();
        j.sourceDetail = f.value("sourceDetail").toString();
    }
    j.system = system;
    j.name = f.value("name").toString().simplified();
    j.command = f.value("command").toString().trimmed();
    j.where = system ? QStringLiteral("system") : f.value("where", QStringLiteral("zirah")).toString();
    j.target = f.value("target").toString();
    j.schedule = fromMap(f.value("schedule").toMap());
    j.typed = f.value("typed").toString();
    j.typedAs = f.value("typedAs", QStringLiteral("words")).toString();
    j.paused = f.value("paused").toBool();
    j.catchUp = f.value("catchUp", true).toBool();
    j.limitMinutes = f.value("limitMinutes", 60).toInt();
    j.waitNetwork = f.value("waitNetwork").toBool();
    j.needPower = f.value("needPower").toBool();
    j.avoidMetered = f.value("avoidMetered").toBool();
    j.spreadMinutes = f.value("spreadMinutes").toInt();
    j.notify = f.value("notify", QStringLiteral("first")).toString();
    j.wake = system && f.value("wake").toBool();
    key = (system ? QStringLiteral("s:") : QStringLiteral("u:")) + j.id;
    if (j.name.isEmpty()) { emit done("save", false, tr("Give the job a name."), key); return; }
    if (j.command.isEmpty() && !(system && !f.value("script").toString().isEmpty())) { emit done("save", false, tr("Say what to run."), key); return; }
    if (system) {
        QString script = f.value("script").toString();
        if (script.isEmpty()) script = j.command;
        j.scriptFrom = f.value("scriptFrom").toString();
        const QByteArray in = QJsonDocument(QJsonObject{{"job", j.toJson()}, {"script", script}}).toJson(QJsonDocument::Compact);
        helper(key, QStringLiteral("save"), {QStringLiteral("save")}, in);
        return;
    }
    const bool wantLinger = f.value("keepLoggedOut", true).toBool() && !m_linger;
    setBusy(key, true);
    inWorker(this, key, QStringLiteral("save"), [j, wantLinger](QString *e) {
        if (wantLinger) jobs::setLinger(true, nullptr);
        return applyJob(j, e);
    }, [key](JobsApp *a, bool, QString) { a->setBusy(key, false); });
}

void JobsApp::remove(const QString &key)
{
    const QVariantMap m = job(key);
    if (m_sample || m.isEmpty()) { emit done("delete", true, QString(), key); return; }
    const QString kind = m.value("kind").toString(), id = m.value("id").toString();
    if (kind == QLatin1String("system")) { helper(key, QStringLiteral("delete"), {QStringLiteral("delete"), id}, {}); return; }
    if (kind != QLatin1String("yours")) { emit done("delete", false, tr("Only jobs made in Zirah Jobs can be deleted here."), key); return; }
    inWorker(this, key, QStringLiteral("delete"), [id](QString *e) { return deleteJob(id, e); });
}

void JobsApp::pause(const QString &key, bool paused)
{
    const QVariantMap m = job(key);
    if (m_sample || m.isEmpty()) { emit done(paused ? "pause" : "resume", true, QString(), key); return; }
    const QString kind = m.value("kind").toString(), id = m.value("id").toString();
    const QString kindText = paused ? QStringLiteral("pause") : QStringLiteral("resume");
    if (kind == QLatin1String("system")) { helper(key, kindText, {kindText, id}, {}); return; }
    if (kind == QLatin1String("hand")) {
        const QString timer = m.value("unitName").toString();
        inWorker(this, key, kindText, [timer, paused](QString *e) {
            return userSystemctl({paused ? QStringLiteral("disable") : QStringLiteral("enable"), QStringLiteral("--now"), timer}, e);
        });
        return;
    }
    if (kind != QLatin1String("yours")) return;
    inWorker(this, key, kindText, [id, paused](QString *e) { return pauseJob(id, paused, e); });
}

void JobsApp::runNow(const QString &key)
{
    const QVariantMap m = job(key);
    if (m_sample || m.isEmpty()) { emit done("run", true, QString(), key); return; }
    const QString kind = m.value("kind").toString(), id = m.value("id").toString(), unit = m.value("unit").toString();
    if (kind == QLatin1String("system")) { helper(key, QStringLiteral("run"), {QStringLiteral("run"), id}, {}); return; }
    if (kind == QLatin1String("own") && !m.value("user").toBool()) { helper(key, QStringLiteral("run"), {QStringLiteral("run-own"), unit}, {}); return; }
    if (kind == QLatin1String("yours")) { inWorker(this, key, QStringLiteral("run"), [id](QString *e) { return runJob(id, e); }); return; }
    inWorker(this, key, QStringLiteral("run"), [unit](QString *e) { return userSystemctl({QStringLiteral("start"), QStringLiteral("--no-block"), unit}, e); });
}

void JobsApp::stop(const QString &key)
{
    const QVariantMap m = job(key);
    if (m_sample || m.isEmpty()) { emit done("stop", true, QString(), key); return; }
    const QString kind = m.value("kind").toString(), id = m.value("id").toString(), unit = m.value("unit").toString();
    if (kind == QLatin1String("system")) { helper(key, QStringLiteral("stop"), {QStringLiteral("stop"), id}, {}); return; }
    if (kind == QLatin1String("yours")) { inWorker(this, key, QStringLiteral("stop"), [id](QString *e) { return stopJob(id, e); }); return; }
    if (m.value("user").toBool() || kind == QLatin1String("hand"))
        inWorker(this, key, QStringLiteral("stop"), [unit](QString *e) { return userSystemctl({QStringLiteral("stop"), QStringLiteral("--no-block"), unit}, e); });
}

void JobsApp::setLinger(bool on)
{
    if (m_sample) { m_linger = on; emit changed(); return; }
    inWorker(this, QStringLiteral("linger"), QStringLiteral("linger"), [on](QString *e) { return jobs::setLinger(on, e); });
}

// ---------------------------------------------------------------- logs
void JobsApp::log(const QString &key, double fromMs, double untilMs)
{
    const QVariantMap m = job(key);
    if (m_sample) {
        // After the page has started listening
        const QVariantList lines = m_sampleLogs.value(key).toList();
        const bool latest = !m.value("history").toList().isEmpty() && qint64(m.value("history").toList().last().toMap().value("start").toDouble()) == qint64(fromMs);
        const bool live = m.value("running").toBool() && untilMs == 0;
        QTimer::singleShot(50, this, [this, key, fromMs, lines, latest, live] {
            emit logReady(key, fromMs, (latest || live) ? lines : QVariantList{QVariantMap{{"t", ""}, {"text", tr("Zirah: finished.")}, {"sys", true}}});
        });
        return;
    }
    if (m.isEmpty()) return;
    const QString unit = m.value("unit").toString();
    const bool userUnit = isUserUnit(m);
    const auto parseLines = logLines;
    QStringList tail;
    for (const QVariant &h : m.value("history").toList())
        if (qint64(h.toMap().value("start").toDouble()) == qint64(fromMs)) tail = h.toMap().value("tail").toStringList();
    QStringList args;
    if (fromMs > 0) args << QStringLiteral("--since=@%1").arg(qint64(fromMs) / 1000);
    if (untilMs > 0) args << QStringLiteral("--until=@%1").arg(qint64(untilMs) / 1000 + 2);
    if (fromMs <= 0 && untilMs <= 0) args << QStringLiteral("-n") << QStringLiteral("200");
    if (userUnit || inJournalGroup()) {
        args = logArgs(userUnit, unit) + args;
        QPointer<JobsApp> guard(this);
        auto *w = new QFutureWatcher<QByteArray>(this);
        connect(w, &QFutureWatcher<QByteArray>::finished, this, [guard, w, key, fromMs, parseLines, tail] {
            const QByteArray out = w->result();
            w->deleteLater();
            if (guard) emit guard->logReady(key, fromMs, parseLines(out, tail));
        });
        w->setFuture(QtConcurrent::run([args] { return runOut(QStringLiteral("journalctl"), args, 20000); }));
        return;
    }
    // A system job's log without the journal's group: the helper, with the password
    auto *p = new QProcess(this);
    p->setProgram(QStringLiteral("/usr/bin/pkexec"));
    p->setArguments({QString::fromLatin1(helperPath()), QStringLiteral("log"), unit, QString::number(qint64(fromMs)), QString::number(qint64(untilMs))});
    connect(p, &QProcess::finished, this, [this, p, key, fromMs, parseLines, tail](int code, QProcess::ExitStatus) {
        const QByteArray out = p->readAllStandardOutput();
        p->deleteLater();
        if (code != 0) { emit done("log", false, tr("The log needs the administrator’s password."), key); return; }
        emit logReady(key, fromMs, parseLines(out, tail));
    });
    p->start();
}

int JobsApp::follow(const QString &key, double fromMs)
{
    // Asked again for the same run (a new page for it): its lines so far at
    // once, and only the new page's unfollow stops it
    if (m_follow && m_followKey == key && m_followFrom == qint64(fromMs)) {
        if (!m_followSend.isActive()) m_followSend.start(0);
        return ++m_followToken;
    }
    stopFollowing();
    const QVariantMap m = job(key);
    const bool userUnit = isUserUnit(m);
    // The sample, and a system job's log without the journal's group (the
    // helper asks once and can't follow): the lines so far, once; the run's
    // whole log is read again when it ends
    if (m_sample || m.isEmpty() || !(userUnit || inJournalGroup())) {
        log(key, fromMs, 0);
        return 0;
    }
    // The run's lines so far, then each new one as the journal gets it
    // (journalctl waits on the journal's files; nothing asks again and again)
    const QStringList args = logArgs(userUnit, m.value("unit").toString())
                             << QStringLiteral("--since=@%1").arg(qint64(fromMs) / 1000) << QStringLiteral("--follow") << QStringLiteral("--no-tail");
    m_followKey = key;
    m_followFrom = qint64(fromMs);
    m_followLines.clear();
    m_followPartial.clear();
    auto *p = new QProcess(this);
    m_follow = p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    env.insert(QStringLiteral("SYSTEMD_COLORS"), QStringLiteral("0"));
    p->setProcessEnvironment(env);
    p->setStandardErrorFile(QProcess::nullDevice());
    connect(p, &QProcess::readyReadStandardOutput, this, [this, p] {
        m_followPartial += p->readAllStandardOutput();
        const qsizetype nl = m_followPartial.lastIndexOf('\n');
        if (nl < 0) return;
        m_followLines += logLines(m_followPartial.left(nl), {});
        m_followPartial.remove(0, nl + 1);
        // A chatty job keeps its last 2000 lines on the page
        if (m_followLines.size() > 2000) m_followLines.remove(0, m_followLines.size() - 2000);
        // A burst of lines is one change of the page
        if (!m_followSend.isActive()) m_followSend.start(100);
    });
    connect(p, &QProcess::finished, this, [this, p] {
        p->deleteLater();
        if (p != m_follow) return;
        m_follow = nullptr;
        m_followSend.stop();
        emit logReady(m_followKey, double(m_followFrom), m_followLines);
    });
    p->start(QStringLiteral("journalctl"), args);
    // Lines or none, the page stops saying "Reading the journal…" soon
    m_followSend.start(300);
    return ++m_followToken;
}

void JobsApp::unfollow(int token)
{
    if (token != 0 && token == m_followToken) stopFollowing();
}

void JobsApp::stopFollowing()
{
    m_followSend.stop();
    if (!m_follow) return;
    QProcess *p = m_follow;
    m_follow = nullptr;
    p->disconnect(this);
    p->kill();
    p->waitForFinished(1000);
    delete p;
}

// ---------------------------------------------------------------- import
QVariantList JobsApp::importText(const QString &text) const
{
    QVariantList rows;
    static const QRegularExpression env(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*\\s*="));
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
        QVariantMap r{{"line", line}, {"checked", false}, {"selectable", false}};
        if (env.match(line).hasMatch()) {
            const QString var = line.section(QLatin1Char('='), 0, 0).trimmed();
            r.insert("words", tr("Not a job: a setting for the jobs below"));
            r.insert("status", "info");
            r.insert("note", var == QLatin1String("MAILTO") ? tr("Zirah shows a notification instead of mail, and keeps the output in the log")
                                                           : tr("Left out: put %1 in the command, or in Control Panel › Environment & Aliases").arg(var));
            rows << r;
            continue;
        }
        QString command;
        const Parsed p = parseCronLine(line, &command);
        if (!p.ok) {
            r.insert("words", tr("Not understood"));
            r.insert("status", "bad");
            r.insert("note", p.error);
            rows << r;
            continue;
        }
        r.insert("words", p.schedule.kind == Schedule::Startup ? tr("After start-up") : toWords(p.schedule));
        r.insert("command", command);
        r.insert("schedule", toMap(p.schedule));
        r.insert("cron", line.left(line.size() - command.size()).trimmed());
        const QString first = command.section(QLatin1Char(' '), 0, 0);
        const QString expanded = first.startsWith(QLatin1String("~/")) ? QDir::homePath() + first.mid(1) : first;
        if (command.contains(QRegularExpression(QStringLiteral("\\b(apt|apt-get|dpkg)\\b")))) {
            r.insert("status", "warn");
            r.insert("note", tr("Left out: Zirah updates itself, and there’s no apt on a sealed Zirah"));
        } else if (command.startsWith(QLatin1String("sudo ")) || command.contains(QLatin1String(" sudo "))) {
            r.insert("status", "warn");
            r.insert("note", tr("Uses sudo: make it a system job instead, in New job › Run it as"));
        } else if (expanded.startsWith(QLatin1Char('/')) && !QFileInfo::exists(expanded) && !first.startsWith(QLatin1String("~/"))) {
            r.insert("status", "bad");
            r.insert("note", tr("%1 isn’t on this computer").arg(first));
            r.insert("fix", tr("Choose the script…"));
        } else if (first.startsWith(QLatin1String("~/")) && !QFileInfo::exists(expanded)) {
            r.insert("status", "warn");
            r.insert("selectable", true);
            r.insert("checked", true);
            r.insert("note", tr("Ready, once %1 is copied over from the other computer").arg(first));
        } else {
            r.insert("status", "ok");
            r.insert("selectable", true);
            r.insert("checked", true);
            if (p.schedule.kind == Schedule::Startup) r.insert("note", tr("Ready: runs when your jobs start, at start-up or at login"));
            else if (command.contains(QLatin1String("/dev/null"))) r.insert("note", tr("Ready. Its output goes nowhere, as before"));
            else if (p.schedule.eitherDay()) r.insert("note", tr("Ready. Either day will do, as with cron"));
            else r.insert("note", tr("Ready"));
        }
        rows << r;
    }
    return rows;
}

void JobsApp::importApply(const QVariantList &rows, const QString &where, const QString &target)
{
    QList<Job> made;
    QStringList taken;
    for (const Job &x : loadJobs(false)) taken << x.id;
    for (const QVariant &v : rows) {
        const QVariantMap r = v.toMap();
        if (!r.value("checked").toBool() || r.value("command").toString().isEmpty()) continue;
        Job j;
        QString name = r.value("command").toString().simplified();
        if (name.size() > 48) name = name.left(46) + QStringLiteral("…");
        j.name = name;
        j.id = makeId(name, taken);
        taken << j.id;
        j.command = r.value("command").toString();
        j.schedule = fromMap(r.value("schedule").toMap());
        j.typed = r.value("cron").toString();
        j.typedAs = QStringLiteral("cron");
        j.where = where.isEmpty() ? QStringLiteral("zirah") : where;
        j.target = target;
        j.source = QStringLiteral("import");
        j.sourceDetail = r.value("line").toString();
        j.made = QDateTime::currentMSecsSinceEpoch();
        made << j;
    }
    if (m_sample) { emit done("import", true, (made.size() == 1 ? tr("1 job imported.") : tr("%1 jobs imported.").arg(made.size())), QString()); return; }
    const int n = int(made.size());
    inWorker(this, QStringLiteral("import"), QStringLiteral("import"), [made](QString *e) {
        // A crontab's jobs ran whether you were logged in or not: keep that
        if (!made.isEmpty() && !made.first().system && !lingerOn()) jobs::setLinger(true, nullptr);
        for (const Job &j : made)
            if (!applyJob(j, e)) return false;
        return true;
    }, [n](JobsApp *a, bool ok, QString) { if (ok) emit a->done("imported", true, (n == 1 ? QCoreApplication::translate("JobsApp", "1 job imported.") : QCoreApplication::translate("JobsApp", "%1 jobs imported.").arg(n)), QString()); });
}

QString JobsApp::readFile(const QString &path) const
{
    const QString p = path.startsWith(QLatin1String("file:")) ? QUrl(path).toLocalFile() : path;
    QFile f(p);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 1024 * 1024) return {};
    return QString::fromUtf8(f.readAll());
}

void JobsApp::copy(const QString &text) const
{
    if (QGuiApplication::clipboard()) QGuiApplication::clipboard()->setText(text);
}

void JobsApp::openConsole() const { QProcess::startDetached(QStringLiteral("zirah-console"), {}); }

void JobsApp::openWorkflow(const QString &workflowId) const
{
    if (m_sample || workflowId.isEmpty()) return;
    QProcess::startDetached(QStringLiteral("zirah-workflows"), {QStringLiteral("--open"), workflowId});
}

void JobsApp::chooseFile(const QString &purpose, const QString &title)
{
    if (m_sample) return;
    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString token = QStringLiteral("zirahjobs%1").arg(QRandomGenerator::global()->bounded(1000000));
    // The request's path is known ahead (sender name and token): listen before asking
    QString sender = bus.baseService().mid(1).replace(QLatin1Char('.'), QLatin1Char('_'));
    const QString path = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
    bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"), path, QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
                this, SLOT(onPortalResponse(uint, QVariantMap)));
    m_choosing = purpose;
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
                                                    QStringLiteral("org.freedesktop.portal.FileChooser"), QStringLiteral("OpenFile"));
    m << QString() << title << QVariantMap{{QStringLiteral("handle_token"), token}, {QStringLiteral("modal"), true}};
    bus.asyncCall(m);
}

void JobsApp::onPortalResponse(uint response, const QVariantMap &results)
{
    const QString purpose = m_choosing;
    m_choosing.clear();
    if (response != 0) return;
    const QStringList uris = results.value(QStringLiteral("uris")).toStringList();
    if (!uris.isEmpty()) emit fileChosen(purpose, QUrl(uris.first()).toLocalFile());
}

// ---------------------------------------------------------------- sample
void JobsApp::loadSample()
{
    QFile f(qEnvironmentVariable("ZIRAH_JOBS_SAMPLE"));
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    const QDateTime now = sampleNow();
    m_linger = root.value("linger").toBool(true);
    m_boxes = root.value("boxes").toArray().toVariantList();
    for (const QJsonValue &v : root.value("jobs").toArray()) {
        const QJsonObject o = v.toObject();
        const QString kind = o.value("kind").toString(QStringLiteral("yours"));
        if (kind == QLatin1String("own")) {
            QVariantMap m = o.toVariantMap();
            m.insert("key", QStringLiteral("own:") + o.value("id").toString());
            m.insert("editable", false);
            m.insert("canRun", true);
            m.insert("canPause", false);
            m.insert("canDelete", false);
            m.insert("where", o.value("user").toBool() ? "zirah" : "system");
            m.insert("whereLabel", o.value("user").toBool() ? tr("Zirah") : tr("System"));
            m.insert("sourceLabel", tr("Zirah’s own"));
            m.insert("words", o.value("every").toString());
            m.insert("last", double(now.addSecs(-60 * o.value("lastAgo").toInt()).toMSecsSinceEpoch()));
            m.insert("next", double(now.addSecs(60 * o.value("nextIn").toInt()).toMSecsSinceEpoch()));
            m.insert("nextRuns", QVariantList{m.value("next")});
            m.insert("lastResult", "ok");
            m.insert("history", QVariantList());
            m_list << m;
            continue;
        }
        Job j;
        j.system = kind == QLatin1String("system");
        j.id = o.value("id").toString();
        j.name = o.value("name").toString();
        j.command = o.value("command").toString();
        j.where = j.system ? QStringLiteral("system") : o.value("where").toString(QStringLiteral("zirah"));
        j.target = o.value("target").toString();
        j.schedule = parseCron(o.value("cron").toString()).schedule;
        j.typed = o.value("cron").toString();
        j.typedAs = QStringLiteral("cron");
        j.paused = o.value("paused").toBool();
        j.catchUp = o.value("catchUp").toBool(true);
        j.limitMinutes = o.value("limitMinutes").toInt(60);
        j.waitNetwork = o.value("waitNetwork").toBool();
        j.wake = o.value("wake").toBool();
        j.source = o.value("source").toString(QStringLiteral("app"));
        j.sourceDetail = o.value("sourceDetail").toString();
        j.made = QDateTime(QDate(2026, 11, 12), QTime(10, 0)).toMSecsSinceEpoch();
        // Past runs from the schedule, newest last
        QList<QDateTime> past = runsBetween(j.schedule, now.addDays(-o.value("days").toInt(15)), j.paused ? QDateTime(QDate(2026, 11, 24), QTime(0, 0)) : now, 2000);
        while (past.size() > 40) past.removeFirst();
        const QJsonArray took = o.value("took").toArray();
        QSet<int> bad;
        for (const QJsonValue &b : o.value("bad").toArray()) bad.insert(b.toInt());
        QList<Run> history;
        for (int i = 0; i < past.size(); ++i) {
            const int fromEnd = int(past.size()) - 1 - i;
            Run r;
            r.start = past[i].toMSecsSinceEpoch() + 1000;
            const bool isBad = bad.contains(fromEnd);
            const int secs = isBad ? o.value("badTook").toInt(4) : took.at(i % std::max<qsizetype>(1, took.size())).toInt(5);
            r.end = r.start + secs * 1000;
            r.result = isBad ? QStringLiteral("failed") : QStringLiteral("ok");
            r.code = isBad ? o.value("badCode").toInt(1) : 0;
            r.by = QStringLiteral("timer");
            if (isBad) for (const QJsonValue &t : o.value("badTail").toArray()) r.tail << t.toString();
            history << r;
        }
        SvcState svc;
        if (o.value("running").toBool()) { svc.active = QStringLiteral("active"); svc.since = now.addSecs(-4).toMSecsSinceEpoch(); }
        QVariantMap m = jobMap(j, TimerInfo{}, svc, history, now);
        if (o.contains("pausedSince")) m.insert("pausedSince", o.value("pausedSince").toString());
        m_list << m;
    }
    const QJsonObject logs = root.value("logs").toObject();
    for (auto it = logs.begin(); it != logs.end(); ++it) {
        QVariantList lines;
        for (const QJsonValue &l : it.value().toArray()) {
            const QJsonObject o = l.toObject();
            lines << QVariantMap{{"t", o.value("t").toString()}, {"text", o.value("text").toString()}, {"err", o.value("err").toBool()}, {"sys", o.value("sys").toBool()}};
        }
        m_sampleLogs.insert(it.key(), lines);
    }
    m_counts = countsOf(m_list, now);
    m_loaded = true;
}
