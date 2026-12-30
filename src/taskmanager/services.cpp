// SPDX-License-Identifier: GPL-3.0-or-later
// Task Manager's services (systemd's, the system's and the person's own), the
// Since start-up and While on battery lists, and the side panel's words.
// Restart, Stop, Try again, Turn off and on go to systemd itself
// (org.freedesktop.systemd1): for the system's, polkit asks for an
// administrator's password through the shell's agent.
#include "monitor.h"
#include "monitorparts.h"
#include "opener.h"
#include "passwordwait.h"
#include "rowsmodel.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QTimer>
#include <QtConcurrent>

#include <unistd.h>

using zirah::memorySize;

namespace
{
QString clock(qint64 secs) { return QLocale().toString(QDateTime::fromSecsSinceEpoch(secs).time(), QLocale::ShortFormat); }
QString clockSeconds(qint64 ms) { return QDateTime::fromMSecsSinceEpoch(ms).time().toString(QStringLiteral("HH:mm:ss")); }
// "18:00", or "Thu 31 Dec, 09:00" when it isn't today
QString when(qint64 secs)
{
    const QDateTime t = QDateTime::fromSecsSinceEpoch(secs);
    if (t.date() == QDate::currentDate()) return clock(secs);
    return QLocale().toString(t.date(), QStringLiteral("ddd d MMM")) + QStringLiteral(", ") + clock(secs);
}
QString span(double seconds)
{
    // (the counts first: lupdate 6.8 never ends on "if (a < b) … translate(…, f(x))")
    const int s = qMax(1, qRound(seconds)), m = qRound(seconds / 60), h = qRound(seconds / 3600);
    if (seconds >= 90 * 60) return QCoreApplication::translate("Monitor", "%n hours", nullptr, h);
    if (seconds >= 90) return QCoreApplication::translate("Monitor", "%n minutes", nullptr, m);
    return QCoreApplication::translate("Monitor", "%n seconds", nullptr, s);
}

QByteArray run(const QString &program, const QStringList &args, int ms = 8000)
{
    QProcess p;
    p.start(program, args);
    if (!p.waitForFinished(ms)) { p.kill(); p.waitForFinished(500); }
    return p.readAllStandardOutput();
}

const QStringList kShow{"Id", "Description", "LoadState", "ActiveState", "SubState", "Result", "NRestarts", "ExecMainStatus", "ExecMainCode",
                        "StartLimitBurst", "StartLimitIntervalUSec", "StatusText", "UnitFileState", "UnitFilePreset", "ActiveEnterTimestamp",
                        "StateChangeTimestamp", "IPAddressDeny", "IPAddressAllow", "PrivateNetwork", "Type", "TriggeredBy", "CanStop", "CanStart",
                        "RefuseManualStop", "RefuseManualStart", "Transient", "WantedBy", "RequiredBy", "UpheldBy"};

// What systemd has of its services, on the worker. keep: the ones listed last time ("user:" before
// the person's own), listed while they're loaded even once stopped: sealed Zirah's services are
// "disabled" (their .wants links are in /usr), and one stopped with Stop… would leave the list.
SystemMonitor::Services readServices(const QSet<QString> &keep)
{
    SystemMonitor::Services out;
    for (bool user : {false, true}) {
        QStringList base{"--no-pager", "--output=json"};
        if (user) base.prepend("--user");
        QHash<QString, QPair<QString, QString>> files;   // unit file → state, preset
        for (const QJsonValue &v : QJsonDocument::fromJson(run("systemctl", base + QStringList{"list-unit-files", "--type=service"})).array())
            files.insert(v.toObject().value("unit_file").toString(), {v.toObject().value("state").toString(), v.toObject().value("preset").toString()});
        QHash<QString, qint64> timers;   // service → when its timer next starts it (s)
        for (const QJsonValue &v : QJsonDocument::fromJson(run("systemctl", base + QStringList{"list-timers", "--all"})).array()) {
            const QJsonObject o = v.toObject();
            const qint64 next = qint64(o.value("next").toDouble() / 1e6);
            const QString service = o.value("activates").toString();
            if (!service.isEmpty() && next > 0 && (!timers.contains(service) || next < timers.value(service))) timers.insert(service, next);
        }
        QStringList chosen;
        QSet<QString> seen;
        for (const QJsonValue &v : QJsonDocument::fromJson(run("systemctl", base + QStringList{"list-units", "--type=service", "--all"})).array()) {
            const QJsonObject o = v.toObject();
            const QString unit = o.value("unit").toString(), active = o.value("active").toString(), load = o.value("load").toString();
            if (unit.isEmpty() || unit.startsWith("app-") || load == QLatin1String("not-found") || load == QLatin1String("masked")) continue;
            seen.insert(unit);
            const auto file = files.value(unit, files.value(unit.section('@', 0, 0) + "@.service"));
            const bool off = file.first == QLatin1String("disabled") && file.second == QLatin1String("enabled");
            if (active == QLatin1String("inactive") && file.first != QLatin1String("enabled") && !timers.contains(unit) && !off
                && !keep.contains((user ? QStringLiteral("user:") : QString()) + unit))
                continue;
            chosen << unit;
        }
        // turned off by the person: Zirah starts it, but not now (their files only, not loaded)
        for (auto it = files.constBegin(); it != files.constEnd(); ++it)
            if (it->first == QLatin1String("disabled") && it->second == QLatin1String("enabled") && !it.key().contains(u'@') && !seen.contains(it.key()))
                chosen << it.key();
        QHash<QString, QHash<QString, QString>> props;
        for (int i = 0; i < chosen.size(); i += 120) {
            QStringList args{"--no-pager", "show", "--timestamp=unix", "-p", kShow.join(u',')};
            if (user) args.prepend("--user");
            args << chosen.mid(i, 120);
            for (const auto &b : tmd::showBlocks(run("systemctl", args))) props.insert(b.value("Id"), b);
        }
        for (const QString &unit : std::as_const(chosen)) {
            const QHash<QString, QString> p = props.value(unit);
            if (p.isEmpty()) continue;
            QVariantMap m;
            const QString active = p.value("ActiveState"), sub = p.value("SubState");
            const QString fileState = p.value("UnitFileState"), preset = p.value("UnitFilePreset");
            const qint64 next = timers.value(unit);
            QString state;
            if (active == QLatin1String("failed")) state = QStringLiteral("failed");
            else if (active == QLatin1String("activating")) state = QStringLiteral("starting");
            else if (active == QLatin1String("deactivating")) state = QStringLiteral("stopping");
            else if (active == QLatin1String("active") || active == QLatin1String("reloading"))
                state = sub == QLatin1String("exited") ? QStringLiteral("done") : QStringLiteral("running");
            else if (next > 0) state = QStringLiteral("waiting");
            else if (fileState == QLatin1String("disabled") && preset == QLatin1String("enabled")) state = QStringLiteral("off");
            else state = QStringLiteral("stopped");
            m["unit"] = unit;
            m["user"] = user;
            m["description"] = p.value("Description");
            m["active"] = active;
            m["sub"] = sub;
            m["state"] = state;
            m["result"] = p.value("Result");
            m["fileState"] = fileState;
            m["preset"] = preset;
            m["statusText"] = p.value("StatusText").simplified().left(200);
            m["since"] = tmd::systemdTime(p.value("ActiveEnterTimestamp"));
            m["changed"] = tmd::systemdTime(p.value("StateChangeTimestamp"));
            m["walled"] = tmd::walledOff(p);
            m["next"] = next;
            m["nrestarts"] = p.value("NRestarts").toInt();
            m["refuseStop"] = p.value("RefuseManualStop") == QLatin1String("yes") || p.value("CanStop") == QLatin1String("no");
            m["refuseStart"] = p.value("RefuseManualStart") == QLatin1String("yes") || p.value("CanStart") == QLatin1String("no");
            m["transient"] = p.value("Transient") == QLatin1String("yes");
            m["withStart"] = tmd::startsWithTarget(p, user);
            m["running"] = state == QLatin1String("running") || state == QLatin1String("starting") || state == QLatin1String("stopping");
            if (state == QLatin1String("failed")) {
                // its tries, from the journal (the person may read it: Console's groups); else systemd's count
                QStringList args{"-b", "-q", "--no-pager", "-o", "json", "-n", "60", "--output-fields=MESSAGE_ID,EXIT_CODE,EXIT_STATUS"};
                if (user) args.prepend("--user");
                args << QStringLiteral("%1=%2").arg(user ? "USER_UNIT" : "UNIT", unit)
                     << QStringLiteral("MESSAGE_ID=") + QLatin1String(tmd::kUnitProcessExit) << QStringLiteral("MESSAGE_ID=") + QLatin1String(tmd::kUnitFailureResult);
                const QList<tmd::Try> tries = tmd::tries(run("journalctl", args, 6000));
                QVariantList marks;
                for (const tmd::Try &t : tries) marks << QVariantMap{{"at", t.atMs}, {"ok", t.ok}};
                m["tries"] = marks;
                const int n = !tries.isEmpty() ? int(tries.size()) : p.value("NRestarts").toInt() + 1;
                m["tryCount"] = n;
                const tmd::Failure f = tmd::failure(p, n);
                m["failLine"] = f.line;
                m["failWords"] = f.words;
            }
            out.units << m;
        }
    }
    return out;
}

int groupRank(const QString &g) { return g == QLatin1String("app") ? 0 : g == QLatin1String("bg") ? 1 : 2; }

int stateRank(const QString &s)
{
    static const QStringList order{"failed", "starting", "stopping", "running", "waiting", "done", "stopped", "off"};
    const int i = int(order.indexOf(s));
    return i < 0 ? int(order.size()) : i;
}
}

void SystemMonitor::refreshServices()
{
    if (m_servicesBusy || m_paused) return;
    m_servicesBusy = true;
    auto *w = new QFutureWatcher<Services>(this);
    connect(w, &QFutureWatcher<Services>::finished, this, [this, w] {
        applyServices(w->result());
        w->deleteLater();
        m_servicesBusy = false;
    });
    const QStringList listed = m_unitInfo.keys();
    w->setFuture(QtConcurrent::run([keep = QSet<QString>(listed.begin(), listed.end())] { return readServices(keep); }));
}

void SystemMonitor::applyServices(const Services &s)
{
    m_unitList.clear();
    m_unitInfo.clear();
    m_failedCount = 0;
    for (QVariantMap m : s.units) {
        const QString unit = m.value("unit").toString();
        const bool user = m.value("user").toBool();
        QString name = tmwords::unitName(unit, user);
        if (name.isEmpty()) name = m.value("description").toString();
        if (name.isEmpty()) name = unit.section('.', 0, -2);
        QString what = tmwords::unitWhat(unit, user);
        if (what.isEmpty()) what = m.value("description").toString();
        m["name"] = name;
        m["what"] = what;
        const QString state = m.value("state").toString();
        const qint64 next = m.value("next").toLongLong();
        QString stateText, kind = QStringLiteral("none");
        if (state == QLatin1String("failed")) { stateText = tr("Failed"); kind = QStringLiteral("bad"); ++m_failedCount; }
        else if (state == QLatin1String("starting")) { stateText = tr("Starting"); kind = QStringLiteral("warn"); }
        else if (state == QLatin1String("stopping")) { stateText = tr("Stopping"); kind = QStringLiteral("warn"); }
        else if (state == QLatin1String("running")) { stateText = tr("Running"); kind = QStringLiteral("ok"); }
        else if (state == QLatin1String("waiting")) stateText = tr("Waiting");
        else if (state == QLatin1String("done")) stateText = tr("Done");
        else if (state == QLatin1String("off")) stateText = tr("Turned off");
        else stateText = tr("Not running");
        m["stateText"] = state == QLatin1String("waiting") && next > 0 ? tr("Waiting · next at %1").arg(when(next)) : stateText;
        m["stateShort"] = stateText;
        m["stateKind"] = kind;
        const QString file = m.value("fileState").toString();
        QString starts;
        if (next > 0) starts = tr("Next at %1").arg(when(next));
        else if (state == QLatin1String("off")) starts = tr("Turned off");
        else if (file == QLatin1String("enabled") || file == QLatin1String("enabled-runtime") || m.value("withStart").toBool())
            starts = user ? tr("When you sign in") : tr("At start-up");
        else if (file == QLatin1String("disabled")) starts = tr("Only when asked");
        else if (file == QLatin1String("masked")) starts = tr("Blocked");
        else starts = tr("When needed");
        m["starts"] = starts;
        m_unitInfo.insert((user ? "user:" : "") + unit, m);
        m_unitList << m;
    }
    rebuildServices();
    rebuildView();
    emit servicesChanged();
    emit updated();
}

// ---- the Services view ---------------------------------------------------------------

void SystemMonitor::rebuildServices()
{
    const QString f = m_serviceFilter.trimmed();
    const qint64 total = zirah::memoryNow().total;
    struct Row { QVariantMap u; const Live *live = nullptr; QString group; int start = -1; QString hit; };
    QList<Row> rows;
    int waiting = 0;
    for (const QVariantMap &u : std::as_const(m_unitList)) {
        Row r;
        r.u = u;
        const bool user = u.value("user").toBool();
        const QString unit = u.value("unit").toString();
        const int i = m_liveIndex.value((user ? "user:" : "unit:") + unit, -1);
        r.live = i >= 0 ? &m_live->at(i) : nullptr;
        r.group = u.value("state") == QLatin1String("failed") ? QStringLiteral("look") : user ? QStringLiteral("user") : QStringLiteral("sys");
        if (u.value("state") == QLatin1String("waiting")) ++waiting;
        if (!f.isEmpty()) {
            const QString name = u.value("name").toString();
            r.start = int(name.indexOf(f, 0, Qt::CaseInsensitive));
            if (r.start < 0) {
                if (u.value("what").toString().contains(f, Qt::CaseInsensitive) || u.value("description").toString().contains(f, Qt::CaseInsensitive)) r.hit = QStringLiteral("what");
                else if (unit.contains(f, Qt::CaseInsensitive)) r.hit = QStringLiteral("programs");
                else continue;
            }
        }
        rows << r;
    }
    const QString k = m_serviceSort;
    auto num = [&k](const Row &r) -> double {
        if (!r.live) return -1;
        if (k == QLatin1String("cpu")) return r.live->cpu;
        if (k == QLatin1String("mem")) return double(r.live->mem);
        if (k == QLatin1String("swap")) return double(r.live->swap);
        return r.live->busy;
    };
    const QCollator order = tmd::nameOrder();
    std::stable_sort(rows.begin(), rows.end(), [&](const Row &a, const Row &b) {
        const QString na = a.u.value("name").toString(), nb = b.u.value("name").toString();
        if (k == QLatin1String("name")) return order.compare(na, nb) < 0;
        if (k == QLatin1String("starts")) {
            const int c = order.compare(a.u.value("starts").toString(), b.u.value("starts").toString());
            if (c) return c < 0;
        } else if (k == QLatin1String("kind")) {
            if (a.u.value("user").toBool() != b.u.value("user").toBool()) return m_serviceSortUp ? a.u.value("user").toBool() : !a.u.value("user").toBool();
        } else if (k == QLatin1String("look") || k == QLatin1String("status")) {
            const int x = stateRank(a.u.value("state").toString()), y = stateRank(b.u.value("state").toString());
            if (x != y) return x < y;
            if (k == QLatin1String("look") && num(a) != num(b)) return num(a) > num(b);
        } else if (num(a) != num(b)) {
            return num(a) > num(b);
        }
        return order.compare(na, nb) < 0;
    });
    if (m_serviceSortUp && k != QLatin1String("kind")) std::reverse(rows.begin(), rows.end());

    QVariantList out;
    auto rowOf = [&](const Row &r) {
        const QString unit = r.u.value("unit").toString();
        QVariantMap m{{"key", (r.u.value("user").toBool() ? "usvc:" : "svc:") + unit}, {"kind", "row"}, {"group", r.group},
                      // strings, never "nothing": a row without a failure must clear the reason its
                      // delegate showed for another (a running USB guard said "Stopped with an error")
                      {"name", r.u.value("name").toString()}, {"sub", unit}, {"unit", unit}, {"glyph", tmwords::unitGlyph(unit)}, {"label", QString()},
                      {"names", QString()}, {"count", 0}, {"open", false}, {"status", r.u.value("stateShort").toString()},
                      {"stateKind", r.u.value("stateKind").toString()}, {"reason", r.u.value("failLine").toString()},
                      {"starts", r.u.value("starts").toString()}, {"hit", r.hit}, {"hitStart", r.start},
                      {"hitLength", r.start >= 0 ? int(f.size()) : 0}};
        if (r.live) {
            m["cpuText"] = tmd::percent(r.live->cpu);
            m["cpuHeat"] = tmd::cpuHeat(r.live->cpu, m_cores);
            m["memText"] = memorySize(r.live->mem);
            m["memHeat"] = tmd::memHeat(r.live->mem, total);
            m["swapText"] = r.live->swap >= 1 << 20 ? tr("+ %1 in swap").arg(memorySize(r.live->swap)) : QString();
        } else {
            m["cpuText"] = QStringLiteral("—");
            m["memText"] = QStringLiteral("—");
            m["cpuHeat"] = 0;
            m["memHeat"] = 0;
            m["swapText"] = QString();
        }
        return m;
    };
    auto header = [&](const QString &group, const QString &label, int n) {
        out << QVariantMap{{"key", "header:" + group}, {"kind", "header"}, {"group", group}, {"name", QString()}, {"sub", QString()}, {"unit", QString()},
                           {"glyph", QString()}, {"label", label}, {"names", QString()}, {"count", n}, {"open", false}, {"status", QString()},
                           {"stateKind", QString()}, {"reason", QString()}, {"cpuText", QString()}, {"cpuHeat", 0}, {"memText", QString()},
                           {"memHeat", 0}, {"swapText", QString()}, {"starts", QString()}, {"hit", QString()}, {"hitStart", -1}, {"hitLength", 0}};
    };
    auto part = [&](const QString &group, const QString &label, const QList<Row> &items) {
        if (items.isEmpty()) return;
        if (!label.isEmpty()) header(group, label, int(items.size()));
        const bool folding = f.isEmpty() && k == QLatin1String("look") && !m_serviceSortUp;
        QList<const Row *> folded;
        for (const Row &r : items) {
            const QString st = r.u.value("state").toString();
            if (folding && (st == QLatin1String("done") || st == QLatin1String("stopped") || st == QLatin1String("off"))) { folded << &r; continue; }
            out << rowOf(r);
        }
        if (folded.size() <= 1) { for (const Row *r : folded) out << rowOf(*r); return; }
        const QString fk = QStringLiteral("svc-") + (group.isEmpty() ? QStringLiteral("all") : group);
        const bool open = m_unfolded.contains(fk);
        if (open) for (const Row *r : std::as_const(folded)) out << rowOf(*r);
        QStringList names;
        for (const Row *r : std::as_const(folded)) if (names.size() < 8) names << r->u.value("name").toString();
        QVariantMap fold = rowOf(*folded.first());
        fold["key"] = "fold:" + fk;
        fold["kind"] = QStringLiteral("fold");
        fold["label"] = tr("+ %n done or not running", nullptr, int(folded.size()));
        fold["names"] = names.join(QStringLiteral(", "));
        fold["count"] = int(folded.size());
        fold["open"] = open;
        out << fold;
    };
    if (m_serviceGrouped) {
        QList<Row> look, sys, user;
        for (const Row &r : std::as_const(rows)) (r.group == QLatin1String("look") ? look : r.group == QLatin1String("user") ? user : sys) << r;
        part(QStringLiteral("look"), tr("Needs a look"), look);
        part(QStringLiteral("sys"), tr("Zirah’s services"), sys);
        part(QStringLiteral("user"), tr("Yours, started when you sign in"), user);
    } else {
        part(QString(), QString(), rows);
    }
    m_servicesModel->setRows(out);
    QStringList foot{m_unitList.size() == 1 ? tr("1 service") : tr("%n services", nullptr, int(m_unitList.size()))};
    if (m_failedCount) foot << tr("%n failed", nullptr, m_failedCount);
    if (waiting) foot << tr("%n waiting for their time", nullptr, waiting);
    if (!f.isEmpty()) foot.prepend(tr("%n found for “%1”", nullptr, int(rows.size())).arg(f));
    m_servicesFooter = foot.join(QStringLiteral(" · "));
}

void SystemMonitor::setServiceFilter(const QString &f)
{
    if (f == m_serviceFilter) return;
    m_serviceFilter = f;
    emit viewChanged();
    rebuildServices();
    emit servicesChanged();
}
void SystemMonitor::setServiceSort(const QString &s)
{
    if (s == m_serviceSort) return;
    m_serviceSort = s;
    m_serviceSortUp = false;
    save();
    emit viewChanged();
    rebuildServices();
}
void SystemMonitor::setServiceSortUp(bool up)
{
    if (up == m_serviceSortUp) return;
    m_serviceSortUp = up;
    save();
    emit viewChanged();
    rebuildServices();
}
void SystemMonitor::setServiceGrouped(bool g)
{
    if (g == m_serviceGrouped) return;
    m_serviceGrouped = g;
    save();
    emit viewChanged();
    rebuildServices();
}

// ---- Since start-up and While on battery -----------------------------------------------

void SystemMonitor::rebuildSince()
{
    const bool battery = m_sinceMode == QLatin1String("battery");
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const tmd::Unplugged &u = m_unplugged;
    const bool stretch = u.known && (u.onBattery || u.in.valid());   // it was on battery since it started
    const bool still = stretch && u.onBattery;
    struct Row { const Live *r; double cput = 0, gput = 0, points = 0, share = 0; qint64 net = -1; };
    QList<Row> rows;
    double sum = 0, maxCpu = 0, maxShare = 0;
    qint64 maxNet = 0;
    for (const Live &r : std::as_const(*m_live)) {
        Row x{&r};
        if (!battery) {
            x.cput = r.cpuSeconds;
            x.gput = r.gpuSeconds;
            x.net = r.netToday;
        } else {
            if (!stretch) continue;
            qint64 usec = 0;
            for (auto it = r.usageNow.constBegin(); it != r.usageNow.constEnd(); ++it) {
                const qint64 end = still ? it.value() : u.in.usage.value(it.key(), -1);
                if (end >= 0) usec += tmd::usageBetween(it.key(), end, u.out);
            }
            if (r.perProcessUsec > 0) {
                if (!still || !r.allAfter) { if (r.usageNow.isEmpty()) continue; }   // its processes' share can't be told: left out
                else usec += r.perProcessUsec;
            }
            x.cput = usec / 1e6;
        }
        x.points = 100.0 * x.cput / m_cores + 60.0 * x.gput;
        if (x.cput < 0.5 && x.net <= 0 && x.gput < 0.5) continue;   // used nothing worth a line
        sum += x.points;
        maxCpu = qMax(maxCpu, x.cput);
        maxNet = qMax(maxNet, x.net);
        rows << x;
    }
    for (Row &x : rows) {
        x.share = sum > 0 ? x.points / sum : 0;
        maxShare = qMax(maxShare, x.share);
    }
    const QString k = m_sinceSort;
    const bool up = m_sinceSortUp;
    const QCollator order = tmd::nameOrder();
    std::stable_sort(rows.begin(), rows.end(), [&](const Row &a, const Row &b) {
        if (k == QLatin1String("name")) return order.compare(a.r->name, b.r->name) < 0;
        if (k == QLatin1String("kind") && groupRank(a.r->group) != groupRank(b.r->group))
            return up ? groupRank(a.r->group) > groupRank(b.r->group) : groupRank(a.r->group) < groupRank(b.r->group);
        const double x = k == QLatin1String("cputime") ? a.cput : k == QLatin1String("net") ? double(a.net) : a.points;
        const double y = k == QLatin1String("cputime") ? b.cput : k == QLatin1String("net") ? double(b.net) : b.points;
        if (x != y) return x > y;
        return order.compare(a.r->name, b.r->name) < 0;
    });
    if (up && k != QLatin1String("kind")) std::reverse(rows.begin(), rows.end());
    QVariantList out;
    auto rowOf = [&](const Row &x) {
        const Live &r = *x.r;
        const bool late = r.group == QLatin1String("app") && m_bootTime > 0 && r.startedAt > m_bootTime + 300;
        return QVariantMap{{"key", r.key}, {"kind", "row"}, {"group", r.group}, {"name", r.name},
                           {"sub", late ? tr("Since %1").arg(when(r.startedAt)) : r.sub}, {"appId", r.appId}, {"icon", r.icon}, {"picture", r.picture},
                           {"glyph", r.glyph}, {"label", QString()}, {"count", 0},
                           {"kindWord", r.group == QLatin1String("app") ? tr("App") : r.group == QLatin1String("bg") ? tr("Background") : tr("Zirah’s", "kind")},
                           {"cpuTime", tmd::cpuTime(x.cput)}, {"cpuBar", maxCpu > 0 ? x.cput / maxCpu : 0.0},
                           {"netText", x.net < 0 ? QStringLiteral("—") : x.net < 1000000 ? tr("None") : tmd::amount(x.net)},
                           {"netBar", maxNet > 0 && x.net > 0 ? double(x.net) / maxNet : 0.0},
                           {"shareText", tmd::aboutShare(x.share)}, {"shareBar", maxShare > 0 ? x.share / maxShare : 0.0}};
    };
    static const QHash<QString, const char *> headers{{"app", QT_TRANSLATE_NOOP("Monitor", "Apps")},
                                                      {"bg", QT_TRANSLATE_NOOP("Monitor", "In the background")},
                                                      {"sys", QT_TRANSLATE_NOOP("Monitor", "Zirah’s services")}};
    if (m_sinceGrouped) {
        QStringList order{"app", "bg", "sys"};
        if (k == QLatin1String("kind") && m_sinceSortUp) std::reverse(order.begin(), order.end());
        for (const QString &g : std::as_const(order)) {
            QVariantList part;
            for (const Row &x : std::as_const(rows)) if (x.r->group == g) part << rowOf(x);
            if (part.isEmpty()) continue;
            out << QVariantMap{{"key", "header:" + g}, {"kind", "header"}, {"group", g}, {"name", QString()}, {"sub", QString()}, {"appId", QString()}, {"icon", QString()},
                               {"picture", QString()}, {"glyph", QString()}, {"label", QCoreApplication::translate("Monitor", headers.value(g))},
                               {"count", int(part.size())}, {"kindWord", QString()}, {"cpuTime", QString()}, {"cpuBar", 0.0}, {"netText", QString()},
                               {"netBar", 0.0}, {"shareText", QString()}, {"shareBar", 0.0}};
            out << part;
        }
    } else {
        for (const Row &x : std::as_const(rows)) out << rowOf(x);
    }
    m_sinceModel->setRows(out);

    // the facts above the list
    QVariantMap f;
    f["mode"] = m_sinceMode;
    f["started"] = m_bootTime > 0 ? when(m_bootTime) : QString();
    f["hasBattery"] = m_bat.present;
    f["batteryKnown"] = stretch;
    f["onBattery"] = still;
    f["unplugged"] = stretch ? when(u.out.at) : QString();
    // the tab's own words: since it came out, or from then until it went back in
    f["span"] = !stretch ? QString() : still ? tr("since %1", "on battery since a time").arg(when(u.out.at))
                                             : tr("%1 to %2", "on battery from one time to another").arg(when(u.out.at), when(u.in.at));
    const qint64 end = still ? now : u.in.at;
    const int endPercent = still ? m_bat.percent : u.in.percent;
    const double from = m_bootTime > 0 ? double(m_bootTime) : double(now - 1);
    f["outFraction"] = stretch ? qBound(0.0, (u.out.at - from) / qMax(1.0, now - from), 1.0) : 1.0;
    f["inFraction"] = stretch ? qBound(0.0, (end - from) / qMax(1.0, now - from), 1.0) : 1.0;
    f["outPercent"] = stretch ? u.out.percent : -1;
    f["endPercent"] = endPercent;
    f["endLabel"] = still ? tr("%1 now").arg(clock(now)) : stretch ? tr("%1 plugged in").arg(when(u.in.at)) : tr("%1 now").arg(clock(now));
    f["nowLabel"] = tr("%1 now").arg(clock(now));
    f["startLabel"] = tr("%1 started").arg(when(m_bootTime));
    f["outLabel"] = stretch ? tr("%1 unplugged").arg(when(u.out.at)) : QString();
    f["pluggedLabel"] = stretch && !still ? tr("%1 plugged in").arg(when(u.in.at)) : QString();
    f["stretchWords"] = stretch && u.out.percent >= 0 && endPercent >= 0 ? tr("On battery · %1% → %2%").arg(u.out.percent).arg(endPercent) : tr("On battery");
    f["batteryTip"] = !m_bat.present ? QString()
                      : stretch ? QString()
                                : tr("It hasn’t been on battery since it started, or the note from when the cable came out is missing.");
    QString cardTitle, cardValue, cardText;
    if (!battery) {
        cardTitle = tr("Running for");
        cardValue = tmd::cpuTime(qMax<qint64>(0, now - m_bootTime));
        cardText = tr("Started at %1.").arg(when(m_bootTime));
        if (still) cardText += u' ' + tr("On battery since %1.").arg(when(u.out.at));
    } else if (stretch) {
        const int used = u.out.percent >= 0 && endPercent >= 0 ? qMax(0, u.out.percent - endPercent) : -1;
        cardTitle = still ? tr("On battery for") : tr("On battery");
        cardValue = tmd::cpuTime(qMax<qint64>(0, end - u.out.at));
        QStringList words;
        if (!still) words << tr("From %1 to %2.").arg(when(u.out.at), when(u.in.at));
        if (used >= 0) words << tr("Used %1% of the battery.").arg(used);
        const double h = m_bat.hoursLeft();
        if (still && h > 0) words << (h < 1 ? tr("About %1 min left at this rate.").arg(qMax(1, qRound(h * 60 / 5) * 5))
                                            : tr("About %1 h left at this rate.").arg(QLocale().toString(qRound(h * 2) / 2.0)));
        cardText = words.join(u' ');
    }
    f["cardTitle"] = cardTitle;
    f["cardValue"] = cardValue;
    f["cardText"] = cardText;
    // the sentence: where it went
    QList<Row> top = rows;
    std::sort(top.begin(), top.end(), [battery](const Row &a, const Row &b) { return battery ? a.points > b.points : a.cput > b.cput; });
    auto b = [](const QString &s) { return QStringLiteral("<b>") + s.toHtmlEscaped() + QStringLiteral("</b>"); };
    QString summary;
    if (!battery && top.size() >= 2 && top.at(1).cput >= 60)
        summary = tr("Since %1, the most processor time went to %2 (%3) and %4 (%5).")
                      .arg(when(m_bootTime), b(top.at(0).r->name), tmd::cpuTime(top.at(0).cput), b(top.at(1).r->name), tmd::cpuTime(top.at(1).cput));
    else if (!battery && !top.isEmpty())
        summary = tr("Since %1, the most processor time went to %2 (%3).").arg(when(m_bootTime), b(top.at(0).r->name), tmd::cpuTime(top.at(0).cput));
    else if (battery && stretch && still && top.size() >= 2)
        summary = tr("On battery since %1, most of the apps’ power went to %2 (%3) and %4 (%5).")
                      .arg(when(u.out.at), b(top.at(0).r->name), tmd::aboutShare(top.at(0).share), b(top.at(1).r->name), tmd::aboutShare(top.at(1).share));
    else if (battery && stretch && still && !top.isEmpty())
        summary = tr("On battery since %1, most of the apps’ power went to %2 (%3).").arg(when(u.out.at), b(top.at(0).r->name), tmd::aboutShare(top.at(0).share));
    // plugged in again: the stretch is over
    else if (battery && stretch && top.size() >= 2)
        summary = tr("On battery from %1 to %2, most of the apps’ power went to %3 (%4) and %5 (%6).")
                      .arg(when(u.out.at), when(u.in.at), b(top.at(0).r->name), tmd::aboutShare(top.at(0).share), b(top.at(1).r->name),
                           tmd::aboutShare(top.at(1).share));
    else if (battery && stretch && !top.isEmpty())
        summary = tr("On battery from %1 to %2, most of the apps’ power went to %3 (%4).")
                      .arg(when(u.out.at), when(u.in.at), b(top.at(0).r->name), tmd::aboutShare(top.at(0).share));
    f["summary"] = summary;
    f["footer"] = battery ? tr("Est. power share: of what the apps used, from their processor time. The screen, Wi-Fi and the computer itself use the rest; they can’t be split by app. Network use isn’t noted per app when the cable comes out.")
                          : tr("Only what still runs: an app closed since %1 leaves the list. Processor time: all of its programs together. Est. power share: from processor and graphics time.").arg(when(m_bootTime));
    m_sinceFacts = f;
}

void SystemMonitor::setSinceMode(const QString &m)
{
    if (m == m_sinceMode) return;
    m_sinceMode = m;
    if (m == QLatin1String("battery") && m_sinceSort == QLatin1String("net")) m_sinceSort = QStringLiteral("share");
    emit viewChanged();
    rebuildSince();
    emit updated();
}
void SystemMonitor::setSinceSort(const QString &s)
{
    if (s == m_sinceSort) return;
    m_sinceSort = s;
    m_sinceSortUp = false;
    save();
    emit viewChanged();
    rebuildSince();
}
void SystemMonitor::setSinceSortUp(bool up)
{
    if (up == m_sinceSortUp) return;
    m_sinceSortUp = up;
    save();
    emit viewChanged();
    rebuildSince();
}
void SystemMonitor::setSinceGrouped(bool g)
{
    if (g == m_sinceGrouped) return;
    m_sinceGrouped = g;
    save();
    emit viewChanged();
    rebuildSince();
}

// ---- the side panel -------------------------------------------------------------------

QString SystemMonitor::unitWhat(const QString &unit, bool user) const
{
    const QString w = tmwords::unitWhat(unit, user);
    return w.isEmpty() ? m_unitInfo.value((user ? "user:" : "") + unit).value("description").toString() : w;
}

QVariantMap SystemMonitor::details(const QString &key) const
{
    if (key.startsWith(QLatin1String("svc:")) || key.startsWith(QLatin1String("usvc:"))) return serviceDetails(key);
    const int i = m_liveIndex.value(key, -1);
    if (i < 0) return {};
    const Live &r = m_live->at(i);
    const qint64 total = zirah::memoryNow().total;
    const QVariantMap info = r.unit.isEmpty() ? QVariantMap() : m_unitInfo.value((r.user ? "user:" : "") + r.unit);
    QVariantMap d;
    d["key"] = r.key;
    d["name"] = r.name;
    d["mono"] = !r.unit.isEmpty() ? r.unit : r.others ? QString() : r.command;   // (theirs: no one program names them)
    d["appId"] = r.appId;
    d["icon"] = r.icon;
    d["picture"] = r.picture;
    d["glyph"] = r.glyph;
    d["group"] = r.group;
    d["kindWord"] = r.box ? tr("Lockers box") : r.key.startsWith(QLatin1String("windows:")) ? tr("Windows app")
                    : r.user && r.group == QLatin1String("bg") ? tr("Your service") : r.group == QLatin1String("app") ? tr("App")
                    : r.group == QLatin1String("bg") ? tr("In the background") : r.desktop ? tr("Part of Zirah") : tr("Zirah’s service");
    const qint64 since = info.value("since").toLongLong() > 0 ? info.value("since").toLongLong() : r.startedAt;
    d["stateText"] = since > 0 ? tr("Running since %1").arg(QDateTime::fromSecsSinceEpoch(since).date() == QDate::currentDate() ? clock(since) : when(since))
                               : tr("Running");
    d["stateKind"] = QStringLiteral("ok");
    // the four tiles
    QVariantList hc, hm;
    double memMax = 1;
    for (double v : m_rowCpu.value(r.key)) hc << v;
    for (double v : m_rowMem.value(r.key)) { hm << v; memMax = qMax(memMax, v * 1.25); }
    double cpuMax = 100.0 / m_cores;   // a whole core, at the least
    for (double v : m_rowCpu.value(r.key)) cpuMax = qMax(cpuMax, v * 1.25);
    d["cpuText"] = tmd::percent(r.cpu);
    d["cpuHeat"] = tmd::cpuHeat(r.cpu, m_cores);
    d["cpuHistory"] = hc;
    d["cpuMax"] = cpuMax;
    d["memText"] = memorySize(r.mem);
    d["memHeat"] = tmd::memHeat(r.mem, total);
    d["memHistory"] = hm;
    d["memMax"] = memMax;
    d["swapText"] = r.swap >= 1 << 20 ? tr("+ %1 in swap").arg(memorySize(r.swap)) : QString();
    if (r.net >= 0) {
        d["netText"] = r.netWhy == QLatin1String("walled") ? tr("None") : tmd::rate(r.net);
        d["netSub"] = r.netWhy == QLatin1String("walled") ? tr("walled off") : tr("%1 today").arg(tmd::amount(qMax<qint64>(0, r.netToday)));
        d["netHeat"] = tmd::netHeat(r.net);
    } else {
        d["netText"] = QStringLiteral("—");
        d["netSub"] = r.netWhy == QLatin1String("together") ? tr("counted with Zirah’s") : r.netWhy == QLatin1String("others") ? tr("not yours to see")
                                                                                                                              : tr("can’t be read now");
        d["netHeat"] = 0;
    }
    d["netTip"] = r.netWhy == QLatin1String("together")
                      ? tr("Zirah’s services are counted together: %1 now, %2 today.").arg(tmd::rate(m_systemNetRate), tmd::amount(m_systemNetToday))
                      : QString();
    d["gpuText"] = tmd::gpuPercent(r.gpu);
    d["gpuSub"] = r.gpu >= 0 ? tr("now") : r.anyMine ? tr("not reported") : tr("can’t tell for others");
    d["gpuHeat"] = r.gpu >= 0 ? tmd::gpuHeat(r.gpu) : 0;
    // what it is, and why it may be busy: what the service itself says, or plain general words
    d["what"] = r.what == r.name ? QString() : r.what;   // (a description that only repeats its name says nothing)
    const QString status = info.value("statusText").toString();
    const int ch = tmd::cpuHeat(r.cpu, m_cores), nh = r.net >= 0 ? tmd::netHeat(r.net) : 0, gh = r.gpu >= 0 ? tmd::gpuHeat(r.gpu) : 0,
              mh = tmd::memHeat(r.mem, total);
    const bool service = !r.unit.isEmpty() || r.desktop;
    QString why;
    QStringList notes;
    if (!status.isEmpty()) why = tr("It says: “%1”").arg(status);
    if (ch >= 2) {
        if (why.isEmpty())
            why = service ? tr("It’s working hard now. Services are busy for a while after start-up, after an update, or when there’s much for them to do.")
                          : tr("It’s working hard now: apps are busy while they do what you asked, such as loading a page, playing or saving.");
    } else if (nh >= 2) {
        if (why.isEmpty()) why = tr("It’s sending or receiving a lot now.");
    } else if (gh >= 2) {
        if (why.isEmpty()) why = tr("It’s drawing a lot: videos, games and moving pictures keep the graphics chip busy.");
    } else if (mh >= 2) {
        if (why.isEmpty()) why = tr("It holds a lot of memory. It gives it back when it ends or is started again.");
    }
    const double coresBusy = r.cpu * m_cores / 100.0;
    if (coresBusy >= 0.9)
        notes << tr("It keeps about %1 of the %n cores busy.", nullptr, m_cores).arg(qRound(coresBusy));
    if (ch >= 3) notes << tr("While it’s this busy, other programs may be a little slower.");
    if (r.swap >= 1 << 20)
        notes << tr("%1 of its memory is in swap: memory it hadn’t used for a while, moved out to make room.").arg(memorySize(r.swap));
    d["why"] = why;
    d["whyNote"] = notes.join(u' ');
    d["whySpecific"] = !status.isEmpty();
    d["busyNow"] = ch >= 2 || nh >= 2 || gh >= 2 || mh >= 2;   // (its own words alone, when it isn't: Good to know)
    d["busy"] = !why.isEmpty() || !notes.isEmpty();
    // its programs, how it starts
    QList<QPair<QString, int>> progs;
    for (auto it = r.programs.constBegin(); it != r.programs.constEnd(); ++it) progs << qMakePair(it.key(), it.value());
    std::sort(progs.begin(), progs.end(), [](const auto &a, const auto &b) { return a.second != b.second ? a.second > b.second : a.first < b.first; });
    QStringList names;
    for (const auto &p : std::as_const(progs)) {
        if (names.size() >= 4) { names << QStringLiteral("…"); break; }
        names << (p.second > 1 ? p.first + QStringLiteral(" ×") + QString::number(p.second) : p.first);
    }
    d["programsText"] = (r.count == 1 ? tr("1 program") : tr("%n programs", nullptr, r.count)) + QStringLiteral(" · ") + names.join(QStringLiteral(", "));
    QString starts;
    const QString file = info.value("fileState").toString();
    if (r.desktop) starts = tr("When you sign in.");
    else if (r.box) starts = tr("When you open one of its apps, or Lockers.");
    else if (r.autostart) starts = tr("When you sign in.");
    else if (!r.unit.isEmpty() && !info.isEmpty()) {
        if (info.value("next").toLongLong() > 0) starts = tr("At its time: next at %1.").arg(when(info.value("next").toLongLong()));
        else if (file == QLatin1String("enabled") || file == QLatin1String("enabled-runtime") || info.value("withStart").toBool())
            starts = r.user ? tr("When you sign in.") : tr("With the computer, for everyone.");
        else starts = tr("When something needs it.");
    } else if (r.group == QLatin1String("app")) starts = tr("When you open it.");
    d["startsText"] = starts;
    // what can be done
    QVariantList buttons;
    auto button = [&buttons](const QString &id, const QString &label, bool lock, bool danger) {
        buttons << QVariantMap{{"id", id}, {"label", label}, {"lock", lock}, {"danger", danger}};
    };
    if (!r.unit.isEmpty() && !tmwords::kept(r.unit, r.user) && !info.isEmpty()) {
        button(QStringLiteral("restart"), tr("Restart…"), !r.user, false);
        if (!tmwords::restartOnly(r.unit) && !info.value("refuseStop").toBool()) button(QStringLiteral("stop"), tr("Stop…"), !r.user, false);
    }
    if (r.canEnd) button(QStringLiteral("end"), tr("End…"), false, true);
    if (r.box) button(QStringLiteral("lockers"), tr("Open in Lockers"), false, false);
    if (!r.unit.isEmpty() || r.desktop) button(QStringLiteral("messages"), tr("Show its messages"), false, false);
    d["buttons"] = buttons;
    d["unit"] = r.unit;
    d["user"] = r.user;
    d["serviceKey"] = r.unit.isEmpty() ? QString() : (r.user ? "usvc:" : "svc:") + r.unit;
    d["failed"] = false;
    d["running"] = true;
    d["keptWhy"] = !r.unit.isEmpty() && tmwords::kept(r.unit, r.user) ? tr("Zirah needs it to run, so it can’t be stopped or restarted from here.")
                   : tmwords::restartOnly(r.unit) ? tr("It keeps the computer safe, so it can be restarted but not stopped.")
                   : r.others ? tr("They belong to another person signed in to this computer.") : QString();
    return d;
}

QVariantMap SystemMonitor::serviceDetails(const QString &key) const
{
    const bool user = key.startsWith(QLatin1String("usvc:"));
    const QString unit = key.section(u':', 1);
    const QVariantMap info = m_unitInfo.value((user ? "user:" : "") + unit);
    if (info.isEmpty()) return {};
    const QString liveKey = (user ? "user:" : "unit:") + unit;
    QVariantMap d = m_liveIndex.contains(liveKey) ? details(liveKey) : QVariantMap();
    const QString state = info.value("state").toString();
    const bool running = !d.isEmpty();
    d["key"] = key;
    d["name"] = info.value("name");
    d["mono"] = unit;
    d["unit"] = unit;
    d["user"] = user;
    d["glyph"] = tmwords::unitGlyph(unit);
    d["group"] = user ? QStringLiteral("bg") : QStringLiteral("sys");
    d["kindWord"] = user ? tr("Your service") : tr("Zirah’s service");
    d["what"] = info.value("what") == info.value("name") ? QVariant(QString()) : info.value("what");
    d["running"] = running;
    d["failed"] = state == QLatin1String("failed");
    const qint64 changed = info.value("changed").toLongLong();
    const QString at = changed > 0 ? (QDateTime::fromSecsSinceEpoch(changed).date() == QDate::currentDate() ? clock(changed) : when(changed)) : QString();
    if (state == QLatin1String("failed")) { d["stateText"] = at.isEmpty() ? tr("Failed") : tr("Failed at %1").arg(at); d["stateKind"] = QStringLiteral("bad"); }
    else if (state == QLatin1String("waiting")) { d["stateText"] = info.value("stateText"); d["stateKind"] = QStringLiteral("none"); }
    else if (state == QLatin1String("done")) { d["stateText"] = at.isEmpty() ? tr("Done") : tr("Done at %1").arg(at); d["stateKind"] = QStringLiteral("none"); }
    else if (!running) { d["stateText"] = info.value("stateShort"); d["stateKind"] = info.value("stateKind"); }
    if (!running) {
        d["cpuText"] = tr("Not running");
        d["memText"] = tr("None in use");
        d["swapText"] = QString();
        d["why"] = QString();
        d["whyNote"] = QString();
        d["busy"] = false;
        d["busyNow"] = false;
        d["programsText"] = QString();
        d["buttons"] = QVariantList();
    }
    QString starts;
    const QString file = info.value("fileState").toString();
    if (info.value("next").toLongLong() > 0) starts = tr("At its time: next at %1.").arg(when(info.value("next").toLongLong()));
    else if (state == QLatin1String("off")) starts = tr("Not at all: it was turned off.");
    else if (file == QLatin1String("enabled") || file == QLatin1String("enabled-runtime") || info.value("withStart").toBool())
        starts = user ? tr("When you sign in.") : tr("At start-up, for everyone.");
    else if (file == QLatin1String("disabled")) starts = tr("Only when someone asks for it.");
    else starts = tr("When something needs it.");
    d["startsText"] = starts;
    // what went wrong, and its tries
    if (state == QLatin1String("failed")) {
        d["failWords"] = info.value("failWords");
        const QVariantList tries = info.value("tries").toList();
        const int n = info.value("tryCount").toInt();
        QVariantList marks;
        if (tries.size() >= 2) {
            const qint64 first = tries.first().toMap().value("at").toLongLong(), last = tries.last().toMap().value("at").toLongLong();
            for (const QVariant &t : tries)
                marks << QVariantMap{{"x", last > first ? double(t.toMap().value("at").toLongLong() - first) / double(last - first) : 0.5},
                                     {"ok", t.toMap().value("ok")}};
            d["triesFrom"] = clockSeconds(first);
            d["triesTo"] = clockSeconds(last);
            d["triesWords"] = tr("%n tries in %1", nullptr, int(tries.size())).arg(span((last - first) / 1000.0));
            d["triesTitle"] = tr("Its tries, %1 to %2").arg(clock(first / 1000), clock(last / 1000));
        } else {
            for (int i = 0; i < n && i < 12; ++i) marks << QVariantMap{{"x", n > 1 ? double(i) / (n - 1) : 0.5}, {"ok", false}};
            d["triesFrom"] = QString();
            d["triesTo"] = QString();
            d["triesWords"] = n == 1 ? tr("Tried once") : tr("Tried %n times", nullptr, n);
            d["triesTitle"] = tr("Its tries");
        }
        d["tries"] = marks;
        d["doText"] = tr("Try again starts it once more. If it fails again, Show its messages opens Console, where its newest messages say more.");
    }
    QVariantList buttons;
    auto button = [&buttons](const QString &id, const QString &label, bool lock, bool danger) {
        buttons << QVariantMap{{"id", id}, {"label", label}, {"lock", lock}, {"danger", danger}};
    };
    const bool kept = tmwords::kept(unit, user);
    if (state == QLatin1String("failed")) {
        if (!kept) button(QStringLiteral("try"), tr("Try again…"), !user, false);
        button(QStringLiteral("messages"), tr("Show its messages"), false, false);
        if (!kept && !tmwords::restartOnly(unit) && (file == QLatin1String("enabled"))) button(QStringLiteral("off"), tr("Turn off…"), !user, false);
    } else if (state == QLatin1String("off")) {
        button(QStringLiteral("on"), tr("Turn on…"), !user, false);
    } else if (!kept) {
        if (running) {
            button(QStringLiteral("restart"), tr("Restart…"), !user, false);
            if (!tmwords::restartOnly(unit) && !info.value("refuseStop").toBool()) button(QStringLiteral("stop"), tr("Stop…"), !user, false);
        } else if (!info.value("refuseStart").toBool() && !info.value("transient").toBool()) {
            button(QStringLiteral("start"), tr("Start…"), !user, false);
        }
        button(QStringLiteral("messages"), tr("Show its messages"), false, false);
    } else {
        button(QStringLiteral("messages"), tr("Show its messages"), false, false);
    }
    d["buttons"] = buttons;
    d["serviceKey"] = key;
    d["keptWhy"] = kept ? tr("Zirah needs it to run, so it can’t be stopped or restarted from here.")
                   : tmwords::restartOnly(unit) ? tr("It keeps the computer safe, so it can be restarted but not stopped.") : QString();
    return d;
}

// ---- Restart, Stop, Try again, Turn off and on ---------------------------------------------

void SystemMonitor::callSystemd(bool user, const QString &method, const QVariantList &args, const std::function<void(bool, QString)> &done)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
                                                    QStringLiteral("org.freedesktop.systemd1.Manager"), method);
    m.setArguments(args);
    // the system's: an administrator's password first (polkit, through the shell's agent)
    m.setInteractiveAuthorizationAllowed(!user);
    QDBusConnection bus = user ? QDBusConnection::sessionBus() : QDBusConnection::systemBus();
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [w, done] {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() != QDBusMessage::ErrorMessage) { done(true, QString()); return; }
        const QString name = r.errorName();
        if (name == QLatin1String("org.freedesktop.DBus.Error.AccessDenied") || name == QLatin1String("org.freedesktop.DBus.Error.InteractiveAuthorizationRequired")
            || r.errorMessage().contains(QLatin1String("uthenticat")) || r.errorMessage().contains(QLatin1String("uthoriz")))
            done(false, tr("Not done: it needs an administrator’s password."));
        else
            done(false, tr("Couldn’t do it: %1").arg(r.errorMessage()));
    });
}

void SystemMonitor::serviceAction(const QString &key, const QString &action)
{
    if (action == QLatin1String("messages")) { showMessages(key); return; }
    if (action == QLatin1String("lockers")) { zirah::launchApp(QStringLiteral("org.zirah.Lockers")); return; }
    QString unit = key.section(u':', 1);
    const bool user = key.startsWith(QLatin1String("usvc:")) || key.startsWith(QLatin1String("user:"));
    if (key.startsWith(QLatin1String("unit:")) || key.startsWith(QLatin1String("user:"))) unit = key.section(u':', 1);
    if (unit.isEmpty() || tmwords::kept(unit, user)) { emit actionDone(tr("Zirah needs it to run, so it can’t be stopped or restarted from here."), false); return; }
    if (action == QLatin1String("stop") && tmwords::restartOnly(unit)) { emit actionDone(tr("It keeps the computer safe, so it can be restarted but not stopped."), false); return; }
    const QString name = m_unitInfo.value((user ? "user:" : "") + unit).value("name", unit).toString();
    ++m_actions;
    emit actionChanged();
    auto finish = [this, name, action](bool ok, const QString &why) {
        --m_actions;
        emit actionChanged();
        QString words;
        if (!ok) words = why;
        else if (action == QLatin1String("restart")) words = tr("“%1” started again.").arg(name);
        else if (action == QLatin1String("stop")) words = tr("“%1” stopped.").arg(name);
        else if (action == QLatin1String("start")) words = tr("“%1” started.").arg(name);
        else if (action == QLatin1String("try")) words = tr("“%1” is starting again.").arg(name);
        else if (action == QLatin1String("off")) words = tr("“%1” won’t start with the computer any more.").arg(name);
        else if (action == QLatin1String("on")) words = tr("“%1” is turned on again.").arg(name);
        emit actionDone(words, ok);
        QTimer::singleShot(800, this, &SystemMonitor::refreshServices);
    };
    const QVariantList replace{unit, QStringLiteral("replace")};
    if (action == QLatin1String("restart")) callSystemd(user, QStringLiteral("RestartUnit"), replace, finish);
    else if (action == QLatin1String("stop")) callSystemd(user, QStringLiteral("StopUnit"), replace, finish);
    else if (action == QLatin1String("start")) callSystemd(user, QStringLiteral("StartUnit"), replace, finish);
    else if (action == QLatin1String("try"))
        // a service that stopped too often must be forgiven first (systemctl reset-failed)
        callSystemd(user, QStringLiteral("ResetFailedUnit"), {unit}, [this, user, replace, finish](bool ok, const QString &why) {
            if (!ok) { finish(false, why); return; }
            callSystemd(user, QStringLiteral("RestartUnit"), replace, finish);
        });
    else if (action == QLatin1String("off"))
        callSystemd(user, QStringLiteral("DisableUnitFiles"), {QStringList{unit}, false}, [this, user, unit, finish](bool ok, const QString &why) {
            if (!ok) { finish(false, why); return; }
            callSystemd(user, QStringLiteral("Reload"), {}, [this, user, unit, finish](bool, const QString &) {
                callSystemd(user, QStringLiteral("ResetFailedUnit"), {unit}, [finish](bool, const QString &) { finish(true, QString()); });
            });
        });
    else if (action == QLatin1String("on"))
        callSystemd(user, QStringLiteral("EnableUnitFiles"), {QStringList{unit}, false, false}, [this, user, replace, finish](bool ok, const QString &why) {
            if (!ok) { finish(false, why); return; }
            callSystemd(user, QStringLiteral("Reload"), {}, [this, user, replace, finish](bool, const QString &) {
                callSystemd(user, QStringLiteral("StartUnit"), replace, finish);
            });
        });
    else { --m_actions; emit actionChanged(); }
}

void SystemMonitor::showMessages(const QString &key)
{
    Q_UNUSED(key)
    // Console has no way to open at one service: it opens on the newest messages
    zirah::launchApp(QStringLiteral("org.zirah.Console"));
}
