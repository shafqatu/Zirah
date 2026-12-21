#include "starters.h"

#include "catalog.h"
#include "control.h"    // src/jobs/core
#include "job.h"
#include "schedule.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

namespace wf
{
namespace
{
QString escapeDesktop(QString s)
{
    s.replace(u'\\', QStringLiteral("\\\\")).replace(u'\n', u' ').replace(u'\r', u' ');
    return s;
}

QString writeLauncher(const Flow &flow)
{
    const QString path = desktopLauncher(flow.id);
    QDir().mkpath(QFileInfo(path).absolutePath());
    const QString text = QStringLiteral(
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=%1\n"
        "Comment=Drop files on it to run this workflow\n"
        "Icon=org.zirah.Workflows\n"
        "Exec=zirah-workflows --run %2 --by drop %F\n"
        "Terminal=false\n"
        "X-Zirah-Workflow=%2\n"
        "X-Zirah-Takes=%3\n").arg(escapeDesktop(flow.name), flow.id, kindOut(flow, flow.start() ? flow.start()->id : QString()));
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(text.toUtf8()) < 0 || !f.commit()) return QCoreApplication::translate("workflows", "Its icon couldn’t be put on the desktop.");
    return {};
}
} // namespace

QString desktopLauncher(const QString &id)
{
    QString desktop = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    if (desktop.isEmpty()) desktop = QDir::homePath() + QStringLiteral("/Desktop");
    return desktop + QStringLiteral("/zirah-workflow-") + id + QStringLiteral(".desktop");
}

QString jobIdFor(const QString &flowId) { return QStringLiteral("workflow-") + flowId; }

QString checkWhen(const QString &words, QString *understood)
{
    const jobs::Parsed p = jobs::parseWords(words);
    if (!p.ok) return p.error.isEmpty() ? QCoreApplication::translate("jobs", "Say when it runs, for example “every weekday at 9:00”.") : p.error;
    if (p.schedule.kind != jobs::Schedule::Calendar) return QCoreApplication::translate("workflows", "For logging in, use the “When I log in” starter.");
    if (understood) *understood = jobs::toWords(p.schedule);
    return {};
}

QString applyStarters(const Flow &flow, bool allowed, bool timesChanged)
{
    QString problem;
    // The desktop icon
    const bool icon = allowed && flow.hasStarter(QStringLiteral("drop")) && flow.starter(QStringLiteral("drop")).set.value("desktop", true).toBool();
    if (icon) problem = writeLauncher(flow);
    else QFile::remove(desktopLauncher(flow.id));

    // At set times: a job in Zirah Jobs. Its file is read again first, so what
    // was changed there (paused, the schedule, limits, notices) stays; the
    // schedule is written only when it was changed here.
    const QString jobId = jobIdFor(flow.id);
    if (!jobs::validId(jobId)) return QCoreApplication::translate("workflows", "Its name is too long for Zirah Jobs.");
    jobs::Job job;
    const bool exists = jobs::loadJob(jobId, false, &job);
    if (allowed && flow.hasStarter(QStringLiteral("times"))) {
        if (!exists && !timesChanged) return problem;   // taken away in Zirah Jobs: not put back unasked
        const QString when = flow.starter(QStringLiteral("times")).set.value("when").toString();
        if (!exists || timesChanged) {
            const jobs::Parsed p = jobs::parseWords(when);
            if (!p.ok || p.schedule.kind != jobs::Schedule::Calendar) return QStringLiteral("Zirah Jobs didn’t understand “%1”.").arg(when);
            job.schedule = p.schedule;
            job.typed = when;
            job.typedAs = QStringLiteral("words");
        }
        job.id = jobId;
        job.name = flow.name;
        job.command = QStringLiteral("/usr/bin/zirah-workflows --run %1 --by times").arg(flow.id);
        job.where = QStringLiteral("zirah");
        job.system = false;
        job.source = QStringLiteral("workflow");
        job.sourceDetail = flow.name;
        if (!job.made) job.made = QDateTime::currentMSecsSinceEpoch();
        QString err;
        if (!jobs::applyJob(job, &err)) problem = QStringLiteral("Zirah Jobs couldn’t take it: ") + err;
    } else if (exists) {
        QString err;
        jobs::deleteJob(jobId, &err);
    }
    return problem;
}

QString whenInJobs(const QString &flowId)
{
    jobs::Job job;
    if (!jobs::loadJob(jobIdFor(flowId), false, &job)) return {};
    return job.typed.isEmpty() ? jobs::toWords(job.schedule) : job.typed;
}

void removeStarters(const QString &id)
{
    QFile::remove(desktopLauncher(id));
    jobs::Job job;
    if (jobs::loadJob(jobIdFor(id), false, &job)) {
        QString err;
        jobs::deleteJob(jobIdFor(id), &err);
    }
}
}
