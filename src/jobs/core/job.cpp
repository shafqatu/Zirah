#include "job.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

namespace jobs
{
namespace
{
QString tr(const char *s) { return QCoreApplication::translate("jobs::Job", s); }

// Tests and pictures put the system's folders somewhere else
QString sysRoot() { return qEnvironmentVariable("ZIRAH_JOBS_SYSTEM_ROOT"); }

QString unitEscape(QString s)
{
    s.replace(QLatin1Char('\n'), QLatin1Char(' ')).replace(QLatin1Char('\r'), QLatin1Char(' '));
    s.replace(QLatin1Char('%'), QLatin1String("%%"));
    return s.trimmed();
}

bool save(const QString &path, const QByteArray &data, QFileDevice::Permissions perms, QString *error)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) { if (error) *error = f.errorString(); return false; }
    f.write(data);
    f.setPermissions(perms);
    if (!f.commit()) { if (error) *error = f.errorString(); return false; }
    return true;
}
}

// ------------------------------------------------------------------ JSON
QJsonObject Job::toJson() const
{
    QJsonObject o{{"id", id}, {"name", name}, {"command", command}, {"where", where}, {"schedule", QJsonObject::fromVariantMap(toMap(schedule))},
                  {"typed", typed}, {"typedAs", typedAs}, {"paused", paused}, {"catchUp", catchUp}, {"limitMinutes", limitMinutes},
                  {"waitNetwork", waitNetwork}, {"needPower", needPower}, {"avoidMetered", avoidMetered}, {"spreadMinutes", spreadMinutes},
                  {"notify", notify}, {"source", source}, {"made", made}};
    if (!target.isEmpty()) o.insert("target", target);
    if (!sourceDetail.isEmpty()) o.insert("sourceDetail", sourceDetail);
    if (system) { o.insert("wake", wake); if (!scriptFrom.isEmpty()) o.insert("scriptFrom", scriptFrom); }
    return o;
}

Job Job::fromJson(const QJsonObject &o, bool sys)
{
    Job j;
    j.id = o.value("id").toString();
    j.name = o.value("name").toString();
    j.command = o.value("command").toString();
    j.where = sys ? QStringLiteral("system") : o.value("where").toString(QStringLiteral("zirah"));
    if (!sys && !QStringList{"zirah", "box", "container"}.contains(j.where)) j.where = QStringLiteral("zirah");
    j.target = o.value("target").toString();
    j.schedule = fromMap(o.value("schedule").toObject().toVariantMap());
    j.typed = o.value("typed").toString();
    j.typedAs = o.value("typedAs").toString(QStringLiteral("words"));
    j.paused = o.value("paused").toBool();
    j.catchUp = o.value("catchUp").toBool(true);
    j.wake = sys && o.value("wake").toBool();
    j.limitMinutes = std::max(0, o.value("limitMinutes").toInt(60));
    j.waitNetwork = o.value("waitNetwork").toBool();
    j.needPower = o.value("needPower").toBool();
    j.avoidMetered = o.value("avoidMetered").toBool();
    j.spreadMinutes = std::clamp(o.value("spreadMinutes").toInt(0), 0, 24 * 60);
    j.notify = o.value("notify").toString(QStringLiteral("first"));
    if (!QStringList{"first", "every", "all", "never"}.contains(j.notify)) j.notify = QStringLiteral("first");
    j.source = o.value("source").toString(QStringLiteral("app"));
    j.sourceDetail = o.value("sourceDetail").toString();
    j.scriptFrom = o.value("scriptFrom").toString();
    j.made = o.value("made").toInteger();
    j.system = sys;
    return j;
}

QJsonObject Run::toJson() const
{
    QJsonObject o{{"start", start}, {"end", end}, {"result", result}, {"code", code}, {"by", by}};
    if (!why.isEmpty()) o.insert("why", why);
    if (!tail.isEmpty()) o.insert("tail", QJsonArray::fromStringList(tail));
    return o;
}

Run Run::fromJson(const QJsonObject &o)
{
    Run r;
    r.start = o.value("start").toInteger();
    r.end = o.value("end").toInteger();
    r.result = o.value("result").toString();
    r.code = o.value("code").toInt();
    r.why = o.value("why").toString();
    r.by = o.value("by").toString();
    for (const QJsonValue &v : o.value("tail").toArray()) r.tail << v.toString();
    return r;
}

// ----------------------------------------------------------------- names
bool validId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^[a-z0-9](?:[a-z0-9-]{0,46}[a-z0-9])?$"));
    return re.match(id).hasMatch();
}

QString makeId(const QString &name, const QStringList &taken)
{
    QString base = name.toLower();
    base.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")), QStringLiteral("-"));
    base.remove(QRegularExpression(QStringLiteral("^-+|-+$")));
    base = base.left(40);
    base.remove(QRegularExpression(QStringLiteral("-+$")));
    if (base.isEmpty()) base = QStringLiteral("job");
    QString id = base;
    for (int n = 2; taken.contains(id); ++n) id = base + QLatin1Char('-') + QString::number(n);
    return id;
}

QString jobsDir(bool system)
{
    if (system) return sysRoot() + QStringLiteral("/etc/zirah/jobs");
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/jobs");
}
QString unitDir(bool system)
{
    if (system) return sysRoot() + QStringLiteral("/etc/systemd/system");
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/systemd/user");
}
QString historyDir(bool system)
{
    if (system) return sysRoot() + QStringLiteral("/var/lib/zirah-jobs");
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/jobs");
}
QString jobFile(const QString &id, bool system) { return jobsDir(system) + QLatin1Char('/') + id + QStringLiteral(".json"); }
QString scriptFile(const QString &id) { return jobsDir(true) + QLatin1Char('/') + id + QStringLiteral(".sh"); }

bool loadJob(const QString &id, bool system, Job *job)
{
    if (!validId(id)) return false;
    QFile f(jobFile(id, system));
    if (!f.open(QIODevice::ReadOnly) || f.size() > 256 * 1024) return false;
    const QJsonDocument d = QJsonDocument::fromJson(f.readAll());
    if (!d.isObject()) return false;
    Job j = Job::fromJson(d.object(), system);
    if (j.id != id) return false;
    *job = j;
    return true;
}

QList<Job> loadJobs(bool system)
{
    QList<Job> out;
    for (const QFileInfo &fi : QDir(jobsDir(system)).entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
        Job j;
        if (loadJob(fi.completeBaseName(), system, &j)) out << j;
    }
    return out;
}

// ----------------------------------------------------------------- units
// The units' first comment: where to change the job (crontab has only yours)
static QString changeHere(const Job &job)
{
    return job.system ? QStringLiteral("Change the job in Zirah Jobs; changes here are written over.")
                      : QStringLiteral("Change the job in Zirah Jobs (or with crontab -e); changes here are written over.");
}

QString timerText(const Job &job)
{
    if (job.schedule.kind == Schedule::Login) return {};
    QString t;
    t += QStringLiteral("# Made by Zirah Jobs from %1.\n# %2\n")
             .arg(job.system ? QStringLiteral("/etc/zirah/jobs/") + job.id + QStringLiteral(".json") : QStringLiteral("~/.config/zirah/jobs/") + job.id + QStringLiteral(".json"), changeHere(job));
    t += QStringLiteral("[Unit]\nDescription=Zirah job: %1 (when it runs)\n\n[Timer]\n").arg(unitEscape(job.name));
    if (job.schedule.kind == Schedule::Startup) {
        t += job.system ? QStringLiteral("OnBootSec=1min\n") : QStringLiteral("OnStartupSec=30s\n");
    } else {
        for (const QString &line : toCalendar(job.schedule)) t += QStringLiteral("OnCalendar=%1\n").arg(unitEscape(line));
        t += QStringLiteral("Persistent=%1\n").arg(job.catchUp ? QStringLiteral("true") : QStringLiteral("false"));
    }
    t += QStringLiteral("AccuracySec=1s\n");
    if (job.spreadMinutes > 0) t += QStringLiteral("RandomizedDelaySec=%1min\n").arg(job.spreadMinutes);
    if (job.system && job.wake) t += QStringLiteral("WakeSystem=true\n");
    t += QStringLiteral("\n[Install]\nWantedBy=timers.target\n");
    return t;
}

QString serviceText(const Job &job)
{
    QString t;
    t += QStringLiteral("# Made by Zirah Jobs. %1\n").arg(changeHere(job));
    t += QStringLiteral("[Unit]\nDescription=Zirah job: %1\n").arg(unitEscape(job.name));
    if (job.needPower) t += QStringLiteral("ConditionACPower=true\n");
    t += QStringLiteral("\n[Service]\nType=exec\n");
    t += job.system ? QStringLiteral("ExecStart=/usr/libexec/zirah-job-run --system %1\nWorkingDirectory=/\n").arg(job.id)
                    : QStringLiteral("ExecStart=/usr/libexec/zirah-job-run %1\nWorkingDirectory=-%h\n").arg(job.id);
    t += QStringLiteral("SyslogIdentifier=zirah-job\n");
    // The runner keeps the time limit and says so in the history; this is a backstop
    if (job.limitMinutes > 0) t += QStringLiteral("RuntimeMaxSec=%1min\n").arg(job.limitMinutes + 2);
    t += QStringLiteral("TimeoutStopSec=20s\n");
    return t;
}

bool writeJob(const Job &job, QString *error)
{
    if (!validId(job.id)) { if (error) *error = tr("That job’s name can’t be used."); return false; }
    const QByteArray json = QJsonDocument(job.toJson()).toJson(QJsonDocument::Indented);
    const auto pub = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther;
    const auto own = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
    if (!save(jobFile(job.id, job.system), json, job.system ? pub : own, error)) return false;
    const QString base = unitDir(job.system) + QLatin1Char('/') + job.unit();
    if (!save(base + QStringLiteral(".service"), serviceText(job).toUtf8(), pub, error)) return false;
    const QString timer = timerText(job);
    if (timer.isEmpty()) QFile::remove(base + QStringLiteral(".timer"));
    else if (!save(base + QStringLiteral(".timer"), timer.toUtf8(), pub, error)) return false;
    return true;
}

void removeJobFiles(const QString &id, bool system)
{
    if (!validId(id)) return;
    QFile::remove(jobFile(id, system));
    if (system) QFile::remove(scriptFile(id));
    const QString base = unitDir(system) + QStringLiteral("/zirah-job-") + id;
    QFile::remove(base + QStringLiteral(".service"));
    QFile::remove(base + QStringLiteral(".timer"));
    // timers.target's link, if systemctl disable didn't get to it
    QFile::remove(unitDir(system) + QStringLiteral("/timers.target.wants/zirah-job-") + id + QStringLiteral(".timer"));
    QFile::remove(historyDir(system) + QLatin1Char('/') + id + QStringLiteral(".jsonl"));
    const QString stamps = system ? sysRoot() + QStringLiteral("/var/lib/systemd/timers")
                                  : QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/systemd/timers");
    QFile::remove(stamps + QStringLiteral("/stamp-zirah-job-") + id + QStringLiteral(".timer"));
}

// ---------------------------------------------------------------- history
QList<Run> readHistory(const QString &id, bool system, int last)
{
    QList<Run> out;
    if (!validId(id)) return out;
    QFile f(historyDir(system) + QLatin1Char('/') + id + QStringLiteral(".jsonl"));
    if (!f.open(QIODevice::ReadOnly)) return out;
    const QList<QByteArray> lines = f.readAll().split('\n');
    for (qsizetype i = std::max<qsizetype>(0, lines.size() - last - 1); i < lines.size(); ++i) {
        if (lines[i].trimmed().isEmpty()) continue;
        const QJsonDocument d = QJsonDocument::fromJson(lines[i]);
        if (d.isObject()) out << Run::fromJson(d.object());
    }
    while (out.size() > last) out.removeFirst();
    return out;
}

bool appendRun(const QString &id, bool system, const Run &run)
{
    if (!validId(id)) return false;
    const QString dir = historyDir(system);
    QDir().mkpath(dir);
    const QString path = dir + QLatin1Char('/') + id + QStringLiteral(".jsonl");
    const QByteArray line = QJsonDocument(run.toJson()).toJson(QJsonDocument::Compact) + '\n';
    QFile f(path);
    if (f.exists() && f.size() > 192 * 1024) {
        // Keep the last 200 runs
        QList<Run> keep = readHistory(id, system, 199);
        QByteArray all;
        for (const Run &r : keep) all += QJsonDocument(r.toJson()).toJson(QJsonDocument::Compact) + '\n';
        all += line;
        return save(path, all, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther, nullptr);
    }
    if (!f.open(QIODevice::WriteOnly | QIODevice::Append)) return false;
    if (system) f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    return f.write(line) == line.size();
}

// --------------------------------------------------------------- words
QString durationText(qint64 ms)
{
    if (ms < 1000) return tr("under a second");
    const qint64 s = ms / 1000;
    if (s < 60) return tr("%1 s").arg(s);
    if (s < 3600) return s % 60 ? tr("%1 min %2 s").arg(s / 60).arg(s % 60) : tr("%1 min").arg(s / 60);
    const qint64 m = s / 60;
    return m % 60 ? tr("%1 h %2 min").arg(m / 60).arg(m % 60) : tr("%1 h").arg(m / 60);
}

QVariantMap explain(const Run &run, const Job &job)
{
    const QString took = durationText(run.end - run.start);
    const QString all = run.tail.join(QLatin1Char('\n'));
    const QString low = all.toLower();
    auto out = [](const QString &title, const QString &text, const QString &brief) {
        return QVariantMap{{"title", title}, {"text", text}, {"short", brief}};
    };
    if (run.result == QLatin1String("ok")) return out(tr("Ran fine"), tr("Took %1.").arg(took), tr("Fine · %1").arg(took));
    if (run.result == QLatin1String("skipped")) {
        if (run.why == QLatin1String("metered")) return out(tr("Skipped: the network was metered"), tr("This job waits for a network that isn’t metered. It runs again at its next time."), tr("Skipped (metered)"));
        if (run.why == QLatin1String("network")) return out(tr("Skipped: there was no network"), tr("It waited two minutes for the network, then left this run. It runs again at its next time."), tr("Skipped (no network)"));
        if (run.why == QLatin1String("drive"))
            return out(tr("Skipped: the backup drive wasn’t plugged in"), tr("Lockers backs them up as soon as the drive is back, without waiting for the next night."), tr("Skipped (drive away)"));
        return out(tr("Skipped"), tr("Something it waits for wasn’t there."), tr("Skipped"));
    }
    if (run.result == QLatin1String("limit"))
        return out(tr("Stopped at its time limit"), tr("It ran longer than %1, so Zirah stopped it. Raise the limit in If things go wrong, or find out why it took so long.").arg(durationText(qint64(job.limitMinutes) * 60000)),
                   tr("Stopped at the time limit"));
    if (run.result == QLatin1String("stopped")) return out(tr("Stopped"), tr("It was stopped after %1, by you or because the computer was shutting down.").arg(took), tr("Stopped"));

    // Didn't finish: look for words people can act on
    QString title, text;
    // "connect to host nas.example.com", "Failed to connect to 127.0.0.1 port 9",
    // curl's "Could not resolve host: example.com"
    static const QRegularExpression hostRe(QStringLiteral("(?:host|to|connect to):?\\s+([A-Za-z0-9][A-Za-z0-9.-]*\\.[A-Za-z]{2,}|\\d+\\.\\d+\\.\\d+\\.\\d+)"));
    const QString host = hostRe.match(all).captured(1);
    // curl -f: "The requested URL returned error: 404"
    static const QRegularExpression httpRe(QStringLiteral("returned error:\\s*(\\d{3})"));
    const QString http = httpRe.match(all).captured(1);
    auto has = [&low](std::initializer_list<const char *> words) {
        for (const char *w : words)
            if (low.contains(QLatin1String(w))) return true;
        return false;
    };
    if (run.why == QLatin1String("container")) {
        title = tr("The container wasn’t running");
        text = tr("%1 wasn’t running, so the command couldn’t start in it. Start it in Lockers, or let the job run on Zirah.").arg(job.target);
    } else if (run.why == QLatin1String("box")) {
        title = tr("The Linux box didn’t start");
        text = tr("%1 couldn’t start. Open it once in Lockers, then try again.").arg(job.target);
    } else if (run.code == 127 || low.contains(QLatin1String("command not found")) || low.contains(QLatin1String(": not found"))) {
        title = tr("A program it uses wasn’t found");
        text = job.where == QLatin1String("zirah") ? tr("Check the program’s name. If it’s installed in a Linux box, choose that box under Run it in.")
                                                    : tr("Check the program’s name, and that it’s installed in %1.").arg(job.target);
    } else if (low.contains(QLatin1String("connection refused"))) {
        title = tr("The connection was refused");
        text = host.isEmpty() ? tr("The other computer refused the connection. It may have been asleep, turned off or not listening.")
                              : tr("%1 refused the connection. It may have been asleep, turned off or not listening.").arg(host);
    } else if (has({"could not resolve", "couldn't resolve", "unable to resolve", "name or service not known", "temporary failure in name resolution"})) {
        title = tr("An address couldn’t be found");
        text = host.isEmpty() ? tr("A name it uses couldn’t be looked up. Was the computer online?") : tr("%1 couldn’t be looked up. Was the computer online?").arg(host);
    } else if (has({"no route to host", "network is unreachable", "timed out", "timeout was reached"})) {
        title = tr("The other computer didn’t answer");
        text = host.isEmpty() ? tr("It couldn’t reach the other computer in time.") : tr("%1 didn’t answer in time.").arg(host);
    } else if (has({"could not connect", "couldn't connect", "failed to connect"})) {
        // curl's exit 7: refused, or nothing listening on that port
        title = tr("It couldn’t connect");
        text = host.isEmpty() ? tr("The other computer didn’t take the connection. It may have been asleep, turned off or not listening.")
                              : tr("%1 didn’t take the connection. It may have been asleep, turned off or not listening.").arg(host);
    } else if (!http.isEmpty()) {
        const int c = http.toInt();
        title = tr("The web server answered with error %1").arg(c);
        text = c == 404 ? tr("The page or file it asked for wasn’t there. Check the address in the command.")
             : c == 401 || c == 403 ? tr("The server didn’t let it in. The address may need a sign-in or a key.")
             : c == 429 ? tr("The server said it was asked too often. Try a less frequent schedule.")
             : c >= 500 ? tr("The server had trouble on its side. It may work at the next run.")
                        : tr("The server refused the request.");
    } else if (low.contains(QLatin1String("no space left"))) {
        title = tr("A disk was full");
        text = tr("There was no room left to write. Disks shows what takes the space.");
    } else if (low.contains(QLatin1String("permission denied"))) {
        title = tr("Permission was refused");
        text = job.system ? tr("Even as the system it wasn’t allowed. Something it writes may be read-only.")
                          : tr("It isn’t allowed to read or write something it needs. System files need a system job.");
    } else if (low.contains(QLatin1String("no such file or directory"))) {
        title = tr("A file or folder wasn’t there");
        text = tr("Something it reads or writes was missing when it ran.");
    } else if (run.code == 126) {
        title = tr("The file isn’t a program it can run");
        text = tr("Make the script runnable (chmod +x), or start it with sh or python3 in the command.");
    } else {
        title = tr("Didn’t finish: code %1").arg(run.code);
        text = run.tail.isEmpty() ? tr("It stopped with code %1 and printed nothing.").arg(run.code) : tr("It stopped with code %1. The last thing it printed is marked in the log.").arg(run.code);
    }
    return out(title, text, run.tail.isEmpty() ? tr("Code %1").arg(run.code) : run.tail.last().left(140));
}

}
