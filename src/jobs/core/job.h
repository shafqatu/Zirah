#pragma once
// A Zirah job: what runs, where, when, and what happens if things go wrong.
//
// The job's own file is the truth: ~/.config/zirah/jobs/ID.json for a
// person's jobs, /etc/zirah/jobs/ID.json (with its script, ID.sh) for system
// jobs. Its systemd units are made from it:
//   zirah-job-ID.timer    when it runs (none for "when I log in")
//   zirah-job-ID.service  runs /usr/libexec/zirah-job-run, which runs the
//                          command, keeps its last lines, applies the time
//                          limit and writes the run to the job's history
// in ~/.config/systemd/user (the person's) or /etc/systemd/system (system).
//
// History, one JSON line per run: ~/.local/state/zirah/jobs/ID.jsonl, or
// /var/lib/zirah-jobs/ID.jsonl for system jobs (readable by everyone: times,
// results and the last lines only).
#include "schedule.h"

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QVariantMap>

namespace jobs
{

struct Job
{
    QString id;                  // [a-z0-9-], also in the unit names
    QString name;                // "Back up Projects to the NAS"
    QString command;             // shell text (system jobs: the script's own copy is ID.sh)
    QString where = QStringLiteral("zirah");   // zirah | box | container | system
    QString target;              // the box's or container's name
    Schedule schedule;
    QString typed;               // what the person typed for "when"
    QString typedAs = QStringLiteral("words");  // words | cron | systemd
    bool paused = false;
    bool catchUp = true;         // Persistent=: run once when the computer is back
    bool wake = false;           // WakeSystem= (system jobs only)
    int limitMinutes = 60;       // 0: no limit
    bool waitNetwork = false;
    bool needPower = false;      // ConditionACPower=
    bool avoidMetered = false;
    int spreadMinutes = 0;       // RandomizedDelaySec=
    QString notify = QStringLiteral("first");   // first | every | all | never
    QString source = QStringLiteral("app");     // app | crontab | import | workflow
    QString sourceDetail;        // the crontab line it came from, a workflow's name …
    QString scriptFrom;          // system jobs: the file the script was copied from
    qint64 made = 0;             // ms since the epoch
    bool system = false;

    QJsonObject toJson() const;
    static Job fromJson(const QJsonObject &o, bool system);
    QString unit() const { return QStringLiteral("zirah-job-") + id; }
};

struct Run
{
    qint64 start = 0, end = 0;   // ms
    QString result;              // ok | failed | limit | stopped | skipped
    int code = 0;                // exit code, or the signal's number + 128
    QString why;                 // skipped: metered | network; failed: notfound | container …
    QString by;                  // timer | you
    QStringList tail;            // the last lines it printed
    QJsonObject toJson() const;
    static Run fromJson(const QJsonObject &o);
};

bool validId(const QString &id);
QString makeId(const QString &name, const QStringList &taken);

QString jobsDir(bool system);      // where the job files are
QString unitDir(bool system);      // where its units go
QString historyDir(bool system);   // where its runs are kept

QString jobFile(const QString &id, bool system);
QString scriptFile(const QString &id);   // system jobs only

QList<Job> loadJobs(bool system);
bool loadJob(const QString &id, bool system, Job *job);

QString timerText(const Job &job);     // empty for "when I log in"
QString serviceText(const Job &job);

// Writes the job's file and its units (not the system script; the helper does
// that). Doesn't reload systemd.
bool writeJob(const Job &job, QString *error);
// Removes the job's file, units, history and the timer's stamp
void removeJobFiles(const QString &id, bool system);

QList<Run> readHistory(const QString &id, bool system, int last = 200);
// Appends a run and keeps the file to its last 200
bool appendRun(const QString &id, bool system, const Run &run);

// A run's result in plain words: {title, text}
QVariantMap explain(const Run &run, const Job &job);

// "a time limit in minutes" → "1 hour"
QString durationText(qint64 ms);

}
