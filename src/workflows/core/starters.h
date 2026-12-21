#pragma once
// Putting a workflow's starters into effect (and taking them away):
//   drop     its icon on the desktop: ~/Desktop/zirah-workflow-ID.desktop,
//            which the desktop shows with the workflow's name and takes drops on
//   times    a job in Zirah Jobs (source "workflow"), which runs
//            `zirah-workflows --run ID --by times` on its schedule
// The rest need nothing written: Files reads the workflows for its right-click
// menu, and zirah-workflows-agent watches folders, drives, Wi-Fi and logging
// in for the workflows that ask for them. Only allowed workflows get any.
#include "flow.h"

#include <QString>

namespace wf
{
// Make the workflow's starters so (after saving or allowing it); "" or why not.
// Its job in Zirah Jobs is read again first: a schedule changed there (or the
// job taken away there) stays so unless `timesChanged` (changed here, or new).
// Calls `systemctl --user` for that job (up to a second): not on a GUI thread.
QString applyStarters(const Flow &flow, bool allowed, bool timesChanged = false);
// Its schedule as Zirah Jobs has it now, in words ("" if it has no job)
QString whenInJobs(const QString &flowId);
// Take every starter of a workflow away (before deleting it); not on a GUI thread
void removeStarters(const QString &id);

QString desktopLauncher(const QString &id);   // where its desktop icon's file is
QString jobIdFor(const QString &flowId);      // its job in Zirah Jobs: "workflow-ID"

// "every weekday at 9:00": "" if Zirah Jobs understands it, else what to type instead
QString checkWhen(const QString &words, QString *understood = nullptr);
}
