// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Files a once-locker made: found when it closes, looked at, and kept in
// Downloads when the person says so (CONTRACT.md, "made").
//
// They were written by something the person didn't trust, so looking at them
// never runs, unpacks to disk or renders anything: it reads their bytes.
#include <QList>
#include <QString>

namespace zirah::once
{
struct Look
{
    bool warn = false;
    QString text;   // "checked, nothing hidden in it", "It carries macros…"
};

/** What's in it, as far as reading it tells: programs, macros, scripts, a name that says something else. */
Look lookAt(const QString &path);

struct Made
{
    QString name;    // in the "made" folder
    qint64 bytes = 0;
    Look look;
};

/** Moves what's worth offering from a throwaway home into `to` (made if needed): plain files in the folders
 *  people use and at the home's top, never links or hidden files. `given` is the copy that was opened
 *  (skipped while it's as it was: `givenStamp`). */
QList<Made> gather(const QString &home, const QStringList &folders, const QString &to, const QString &given, const QString &givenStamp, qint64 since = 0);

/** Moves one into Downloads under a free name; "" and *why when it can't. */
QString keepInDownloads(const QString &path, const QString &original, QString *why);
}
