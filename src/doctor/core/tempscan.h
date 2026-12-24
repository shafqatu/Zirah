// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
/*  Temporary files (board DoctorClean, "Temporary files"; pick P5): only those
    older than 10 days that no program has open.

      tmp       the person's own things in /tmp (in memory on Debian 13: a restart
                clears them anyway)
      vartmp    the person's own things in /var/tmp (kept across restarts)
      partial   unfinished downloads in Downloads: name.part, name.crdownload…, and
                Zirah Downloads' own .zirah-download-ID.part when it no longer
                lists that download (src/downloads/store.cpp)

    "Open" is what the person's programs hold: /proc/PID/fd, their working
    folders and the files they have mapped (/proc/PID/maps). A folder counts as
    open when anything in it is. Live service folders (sockets inside, X11's and
    ssh's, Kerberos tickets) are never looked at.

    Never the caches that make things quick (picture previews, the browser's
    cache, the search index, font lists): clearing them frees space for a day,
    then makes everything slower while they come back. Problem reports are the
    problems agent's to tidy (src/problems), so they're left to it.
*/
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <atomic>

namespace doctor::temps
{
constexpr qint64 kDay = 24 * 3600;
constexpr qint64 kOld = 10 * kDay;

/** (device, inode) of everything the person's programs have open, their working folders and mapped files */
struct OpenSet
{
    QSet<QPair<quint64, quint64>> ids;
    QStringList paths;        // the same, by name (what /proc says), for folders
    bool has(quint64 dev, quint64 ino) const { return ids.contains(qMakePair(dev, ino)); }
    bool under(const QString &folder) const;
};
/** Reads `procRoot` (/proc) for the programs of user `uid` */
OpenSet openFiles(const QString &procRoot, uint uid);

struct Item
{
    QString path;
    QString pile;             // tmp | vartmp | partial
    qint64 bytes = 0;
    qint64 touched = 0;       // the newest change, opening or move of it or anything in it
    bool open = false;
    bool old = false;         // older than 10 days and not open: can go
};

struct Roots
{
    QString tmp = QStringLiteral("/tmp");
    QString varTmp = QStringLiteral("/var/tmp");
    QString downloads;
    QSet<QString> downloadIds;   // the downloads Zirah Downloads still lists
};

struct Scan
{
    QList<Item> items;
    qint64 bytes(const QString &pile = {}, int which = 0) const;   // which: 0 all, 1 can go, 2 newer, 3 open
    int count(const QString &pile = {}, int which = 0) const;
    /** By age: today, 1–10 days, 10–30 days, 1–3 months, older */
    qint64 ages[5] = {0, 0, 0, 0, 0};
};
Scan scan(const Roots &roots, uint uid, qint64 now, const OpenSet &open, const std::atomic_bool *stop = nullptr);

/** today 0, 1–10 days 1, 10–30 days 2, 1–3 months 3, older 4 */
int ageBucket(qint64 touched, qint64 now);
/** A name in /tmp that belongs to something running (X11's, ssh's, Kerberos tickets…), never touched */
bool liveName(const QString &name);
/** The ids in Zirah Downloads' state.json */
QSet<QString> downloadIds(const QByteArray &stateJson);
}
