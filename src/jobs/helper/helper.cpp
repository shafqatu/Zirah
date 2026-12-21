// zirah-jobs-helper: system jobs, as root, through pkexec (polkit action
// org.zirah.jobs.system: the administrator's password, kept for 5 minutes).
//
//   save                 a system job from the JSON on stdin: {"job": {…}, "script": "…"}
//   delete ID | pause ID | resume ID | run ID | stop ID
//   run-own UNIT         start one of Zirah's own timed services now
//   log UNIT FROM UNTIL  a system unit's journal lines (ms since the epoch), as JSON lines
//
// The script is copied into /etc/zirah/jobs/ID.sh (root's, 0700), so what
// runs as root can't be changed later through the file it came from.
// Exit: 0 done, 1 failed, 2 refused, 3 wrong use. Errors are one line on stderr.
#include "job.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>

#include <cstdio>
#include <unistd.h>

using namespace jobs;

namespace
{
int fail(const QString &s, int code = 1)
{
    std::fprintf(stderr, "%s\n", s.toUtf8().constData());
    return code;
}

bool systemctl(const QStringList &args, QString *err = nullptr)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(QStringLiteral("/usr/bin/systemctl"), args);
    if (!p.waitForFinished(30000)) { p.kill(); if (err) *err = QStringLiteral("systemctl took too long"); return false; }
    if (p.exitCode() != 0 && err) *err = QString::fromUtf8(p.readAll()).trimmed();
    return p.exitCode() == 0;
}

// One of Zirah's own timed services: shipped in /usr with a timer of the same name
bool ownUnit(const QString &unit)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9@_.-]+\\.service$"));
    if (!re.match(unit).hasMatch() || unit.startsWith(QLatin1String("zirah-job-"))) return false;
    const QString base = unit.chopped(8);
    for (const char *dir : {"/usr/lib/systemd/system/", "/lib/systemd/system/"})
        if (QFileInfo::exists(QString::fromLatin1(dir) + base + QStringLiteral(".timer")) && QFileInfo::exists(QString::fromLatin1(dir) + unit)) return true;
    return false;
}

bool apply(const Job &job, QString *err)
{
    if (!systemctl({QStringLiteral("daemon-reload")}, err)) return false;
    const QString timer = job.unit() + QStringLiteral(".timer");
    if (job.paused || job.schedule.kind == Schedule::Login) {
        systemctl({QStringLiteral("disable"), QStringLiteral("--now"), timer});
        return true;
    }
    if (!systemctl({QStringLiteral("enable"), timer}, err)) return false;
    // "After start-up" waits for the next start (OnBootSec is long past)
    if (job.schedule.kind == Schedule::Startup) {
        systemctl({QStringLiteral("stop"), timer});
        return true;
    }
    return systemctl({QStringLiteral("restart"), timer}, err);
}

int save()
{
    QFile in;
    if (!in.open(stdin, QIODevice::ReadOnly)) return fail(QStringLiteral("no input"), 3);
    const QByteArray data = in.read(2 * 1024 * 1024);
    const QJsonObject o = QJsonDocument::fromJson(data).object();
    Job job = Job::fromJson(o.value("job").toObject(), true);
    const QString script = o.value("script").toString();
    if (!validId(job.id)) return fail(QStringLiteral("That job's name can't be used."), 2);
    if (job.name.trimmed().isEmpty() || job.name.size() > 200) return fail(QStringLiteral("The job needs a name."), 2);
    if (script.trimmed().isEmpty() || script.size() > 1024 * 1024) return fail(QStringLiteral("There's nothing to run."), 2);
    if (job.schedule.kind == Schedule::Login) return fail(QStringLiteral("System jobs can't run at login."), 2);
    if (job.schedule.isRaw()) {
        // Checked by systemd itself before it goes in
        for (const QString &line : job.schedule.raw) {
            QProcess p;
            p.start(QStringLiteral("/usr/bin/systemd-analyze"), {QStringLiteral("calendar"), line});
            if (!p.waitForFinished(10000) || p.exitCode() != 0) return fail(QStringLiteral("systemd doesn't understand “%1”.").arg(line), 2);
        }
    }
    job.system = true;
    job.where = QStringLiteral("system");
    job.target.clear();
    if (job.made == 0) job.made = QDateTime::currentMSecsSinceEpoch();
    QDir().mkpath(jobsDir(true));
    QFile::setPermissions(jobsDir(true), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner | QFileDevice::ReadGroup | QFileDevice::ExeGroup
                                             | QFileDevice::ReadOther | QFileDevice::ExeOther);
    {
        QSaveFile f(scriptFile(job.id));
        if (!f.open(QIODevice::WriteOnly)) return fail(f.errorString());
        QString body = script;
        if (!body.startsWith(QLatin1String("#!"))) body.prepend(QStringLiteral("#!/bin/sh\n"));
        if (!body.endsWith(QLatin1Char('\n'))) body += QLatin1Char('\n');
        f.write(body.toUtf8());
        f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        if (!f.commit()) return fail(f.errorString());
    }
    QString err;
    if (!writeJob(job, &err)) return fail(err);
    if (!apply(job, &err)) return fail(err);
    return 0;
}

int changeJob(const QString &what, const QString &id)
{
    Job job;
    if (!loadJob(id, true, &job)) return fail(QStringLiteral("There's no system job called %1.").arg(id), 2);
    QString err;
    if (what == QLatin1String("delete")) {
        systemctl({QStringLiteral("disable"), QStringLiteral("--now"), job.unit() + QStringLiteral(".timer")});
        systemctl({QStringLiteral("stop"), job.unit() + QStringLiteral(".service")});
        removeJobFiles(id, true);
        systemctl({QStringLiteral("daemon-reload")});
        systemctl({QStringLiteral("reset-failed"), job.unit() + QStringLiteral(".service")});
        return 0;
    }
    if (what == QLatin1String("pause") || what == QLatin1String("resume")) {
        job.paused = what == QLatin1String("pause");
        if (!writeJob(job, &err) || !apply(job, &err)) return fail(err);
        return 0;
    }
    if (what == QLatin1String("run")) return systemctl({QStringLiteral("start"), QStringLiteral("--no-block"), job.unit() + QStringLiteral(".service")}, &err) ? 0 : fail(err);
    if (what == QLatin1String("stop")) return systemctl({QStringLiteral("stop"), QStringLiteral("--no-block"), job.unit() + QStringLiteral(".service")}, &err) ? 0 : fail(err);
    return fail(QStringLiteral("usage"), 3);
}

int log(const QString &unit, qint64 from, qint64 until)
{
    const bool jobUnit = unit.startsWith(QLatin1String("zirah-job-")) && unit.endsWith(QLatin1String(".service")) && validId(unit.mid(QLatin1String("zirah-job-").size()).chopped(8));
    if (!jobUnit && !ownUnit(unit)) return fail(QStringLiteral("That isn't a job's log."), 2);
    QStringList args{QStringLiteral("-u"), unit, QStringLiteral("-o"), QStringLiteral("json"), QStringLiteral("--no-pager"), QStringLiteral("-q"),
                     QStringLiteral("--output-fields=MESSAGE,PRIORITY,__REALTIME_TIMESTAMP")};
    if (from > 0) args << QStringLiteral("--since=@%1").arg(from / 1000);
    if (until > 0) args << QStringLiteral("--until=@%1").arg(until / 1000 + 2);
    else args << QStringLiteral("-n") << QStringLiteral("300");
    QProcess p;
    p.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    p.start(QStringLiteral("/usr/bin/journalctl"), args);
    if (!p.waitForFinished(30000)) { p.kill(); return fail(QStringLiteral("journalctl took too long")); }
    const QByteArray out = p.readAllStandardOutput();
    std::fwrite(out.constData(), 1, size_t(out.size()), stdout);
    return 0;
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (geteuid() != 0) return fail(QStringLiteral("zirah-jobs-helper runs as root, through pkexec"), 3);
    const QStringList a = app.arguments().mid(1);
    if (a.isEmpty()) return fail(QStringLiteral("usage: zirah-jobs-helper save | delete|pause|resume|run|stop ID | run-own UNIT | log UNIT FROM UNTIL"), 3);
    const QString cmd = a.first();
    if (cmd == QLatin1String("save") && a.size() == 1) return save();
    if (QStringList{"delete", "pause", "resume", "run", "stop"}.contains(cmd) && a.size() == 2) return changeJob(cmd, a[1]);
    if (cmd == QLatin1String("run-own") && a.size() == 2) {
        if (!ownUnit(a[1])) return fail(QStringLiteral("That isn't one of Zirah's own jobs."), 2);
        QString err;
        return systemctl({QStringLiteral("start"), QStringLiteral("--no-block"), a[1]}, &err) ? 0 : fail(err);
    }
    if (cmd == QLatin1String("log") && a.size() == 4) return log(a[1], a[2].toLongLong(), a[3].toLongLong());
    return fail(QStringLiteral("usage: zirah-jobs-helper save | delete|pause|resume|run|stop ID | run-own UNIT | log UNIT FROM UNTIL"), 3);
}
