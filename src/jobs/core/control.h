#pragma once
// Putting a person's jobs into effect with their own systemd (systemctl
// --user), shared by Zirah Jobs, its agent and Zirah's crontab command.
// System jobs go through the root helper instead (pkexec
// /usr/libexec/zirah-jobs-helper), which uses the same files and units.
#include "job.h"

#include <QString>
#include <QStringList>

namespace jobs
{
// systemctl --user ARGS…; true when it worked (the error's text otherwise)
bool userSystemctl(const QStringList &args, QString *error = nullptr, int timeoutMs = 20000);

// Writes the job and its units, reloads, and starts or stops its timer
// (paused jobs and "when I log in" jobs have none running)
bool applyJob(const Job &job, QString *error);
bool deleteJob(const QString &id, QString *error);
bool runJob(const QString &id, QString *error);    // now, in the background
bool stopJob(const QString &id, QString *error);
bool pauseJob(const QString &id, bool paused, QString *error);

// "Run while logged out": systemd's linger for this account (no password)
bool lingerOn();
bool setLinger(bool on, QString *error);

// The system helper's path and how to call it
inline const char *helperPath() { return "/usr/libexec/zirah-jobs-helper"; }
}
