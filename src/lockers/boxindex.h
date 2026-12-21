#pragma once
// The boxes as Podman knows them now, and which commands each one has
// (boxanswers.h): the names straight from the box's own folders (nothing runs
// in it for that), the packages, versions and one-line descriptions from its
// package manager, which does need it running.
#include "boxanswers.h"

#include <sys/types.h>

namespace lockers::answers
{
struct Live
{
    QString name, id, system, home, apps;   // apps: one of the Installer's boxes (appsbox.cpp)
    bool running = false;
    pid_t pid = 0;
    qint64 startedAt = 0;
};
/** Every Linux box, the stopped ones too. `ok` is false when Podman doesn't answer. */
QList<Live> liveBoxes(bool *ok = nullptr);
/** Those whose commands are looked up: all but the Installer's boxes. */
QList<Live> answering(const QList<Live> &all);

/** Runs a program to its end: its output, or nothing. Never with the person's
 *  search path (a changed command there would come back here). */
QByteArray output(const QStringList &command, int *status = nullptr, int seconds = 60);
/** The search path for Zirah's own helpers. */
inline const char *kSystemPath = "/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin";
/** The search path for a command in a box. */
QString pathInBox(const QString &home);

/** Reads a running box's command names again if its folders changed since
 *  `box` was read. True when they had. */
bool readNames(const Live &live, Box *box);
/** The names in a box's files under `root` (`home` inside it). */
QStringList namesUnder(const QString &root, const QString &home);
/** Packages, versions and descriptions, from a running box. */
bool readDetails(const Live &live, Box *box);

/** The same for Zirah's own commands, read again after an update. */
void refreshZirah();

/** Brings the kept lists up to date: boxes that are gone are forgotten, new
 *  ones read, running ones read again if something was installed. With
 *  `details` also what the question and Lockers show beside each command.
 *  Returns the lists. */
QList<Box> refresh(const QList<Live> &live, bool details, const QString &only = {});
}
