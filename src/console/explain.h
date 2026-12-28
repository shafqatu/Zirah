#pragma once
// What a log message means, in plain words: a small set of rules for the
// messages people meet most. Anything else gets an honest general line.
#include <QString>

namespace console
{
/** startUp: the line is from the first seconds of the start (journald's _RUNTIME_SCOPE=initrd) */
QString explain(const QString &source, const QString &message, int priority, bool startUp = false);
/** What a signal that stopped a program means. */
QString signalMeaning(int signal);
QString signalName(int signal);
/** A crash in a few words, as Crash reports names it ("Used memory it didn't own"); kind "oom"
    for one Linux stopped for using all the memory */
QString crashSummary(const QString &kind, int signal);
/** The app a crashed program is ("Calculator"), and its id; the program's own name when it is
    none of the apps. Logs and Crash reports load in threads of their own, and the list of apps
    is filled the first time it's asked for: they ask here, one at a time. */
QString crashedApp(const QString &program, QString *appId = nullptr);
}
