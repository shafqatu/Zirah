#include "control.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QProcess>

#include <pwd.h>
#include <unistd.h>

namespace jobs
{
namespace
{
QString tr(const char *s) { return QCoreApplication::translate("jobs::Control", s); }

bool run(const QString &program, const QStringList &args, QString *error, int timeoutMs)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(program, args);
    if (!p.waitForStarted(5000)) { if (error) *error = tr("%1 didn’t start.").arg(program); return false; }
    if (!p.waitForFinished(timeoutMs)) { p.kill(); if (error) *error = tr("%1 took too long.").arg(program); return false; }
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        if (error) *error = QString::fromUtf8(p.readAll()).trimmed();
        return false;
    }
    return true;
}
}

bool userSystemctl(const QStringList &args, QString *error, int timeoutMs)
{
    return run(QStringLiteral("systemctl"), QStringList{QStringLiteral("--user")} + args, error, timeoutMs);
}

bool applyJob(const Job &job, QString *error)
{
    if (job.system) { if (error) *error = tr("System jobs are saved by the system helper."); return false; }
    if (!writeJob(job, error)) return false;
    if (!userSystemctl({QStringLiteral("daemon-reload")}, error)) return false;
    const QString timer = job.unit() + QStringLiteral(".timer");
    const bool hasTimer = job.schedule.kind != Schedule::Login;
    if (!hasTimer || job.paused) {
        QString ignore;
        userSystemctl({QStringLiteral("disable"), QStringLiteral("--now"), timer}, &ignore);
        return true;
    }
    if (!userSystemctl({QStringLiteral("enable"), timer}, error)) return false;
    // "After start-up" waits for the next start, as cron's @reboot does: a
    // timer started now would fire at once, its start-up delay long past
    if (job.schedule.kind == Schedule::Startup) {
        QString ignore;
        userSystemctl({QStringLiteral("stop"), timer}, &ignore);
        return true;
    }
    // Restart so a changed schedule is used straight away
    return userSystemctl({QStringLiteral("restart"), timer}, error);
}

bool deleteJob(const QString &id, QString *error)
{
    if (!validId(id)) { if (error) *error = tr("There’s no job called that."); return false; }
    const QString unit = QStringLiteral("zirah-job-") + id;
    QString ignore;
    userSystemctl({QStringLiteral("disable"), QStringLiteral("--now"), unit + QStringLiteral(".timer")}, &ignore);
    userSystemctl({QStringLiteral("stop"), unit + QStringLiteral(".service")}, &ignore);
    removeJobFiles(id, false);
    userSystemctl({QStringLiteral("daemon-reload")}, &ignore);
    userSystemctl({QStringLiteral("reset-failed"), unit + QStringLiteral(".service")}, &ignore);
    return true;
}

bool runJob(const QString &id, QString *error)
{
    if (!validId(id)) return false;
    return userSystemctl({QStringLiteral("start"), QStringLiteral("--no-block"), QStringLiteral("zirah-job-") + id + QStringLiteral(".service")}, error);
}

bool stopJob(const QString &id, QString *error)
{
    if (!validId(id)) return false;
    return userSystemctl({QStringLiteral("stop"), QStringLiteral("--no-block"), QStringLiteral("zirah-job-") + id + QStringLiteral(".service")}, error);
}

bool pauseJob(const QString &id, bool paused, QString *error)
{
    Job job;
    if (!loadJob(id, false, &job)) { if (error) *error = tr("There’s no job called that."); return false; }
    job.paused = paused;
    return applyJob(job, error);
}

bool lingerOn()
{
    const passwd *pw = getpwuid(getuid());
    return pw && QFileInfo::exists(QStringLiteral("/var/lib/systemd/linger/") + QString::fromLocal8Bit(pw->pw_name));
}

bool setLinger(bool on, QString *error)
{
    // logind lets a person change this for themselves without a password
    return run(QStringLiteral("loginctl"), {on ? QStringLiteral("enable-linger") : QStringLiteral("disable-linger")}, error, 20000);
}
}
