#pragma once
// Lockers' copies in Zirah Backup's restic repository (zirah-lockers
// backup): each copy of a locker is a few restic snapshots, one per part
// (its settings, a box's system and home, a container's saved data, a VM's
// disk and folder…), tagged
//   zirah-locker  locker=NAME  part=PART  copy=YYYYMMDDTHHMMSSZ  kind=KIND
// The settings part (settings.json: what the locker is and which snapshot
// holds each part) is written last: a copy without it didn't finish.
//
// Thinning works on whole copies, per locker, like Zirah Backup's rule for
// files: the newest copy of each of the last 30 days that have one, and of
// each of the last 520 weeks. Copies that didn't finish go after a day.
// 13 December 2026.
#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace lockers::copies
{
struct Part
{
    QString snapshot;   // restic's id (64 hex digits)
    QString locker, part, copy, kind;
    QDateTime time;
    QStringList paths;
    qint64 added = 0, bytes = 0;   // from restic's summary (0.17+)
};

struct Copy
{
    QString locker, kind, id;
    QDateTime time;     // from the id (UTC)
    QList<Part> parts;
    bool complete() const;
    const Part *part(const QString &name) const;
    qint64 added() const;
    qint64 bytes() const;
};

// Copy ids are UTC times: 20261213T020000Z
QString idFor(const QDateTime &utc);
QDateTime timeOf(const QString &id);

// restic snapshots --json (only those tagged zirah-locker count)
QList<Part> parseSnapshots(const QByteArray &json);
// Per locker (by name), oldest first
QList<Copy> group(const QList<Part> &parts);

struct Thinning
{
    QStringList forget;    // snapshots to let go
    QStringList dropped;   // "locker copy" of the copies that go
};
// What goes, among the copies of the lockers named (all when empty).
// `now` is the current time; days and weeks are counted in local time.
Thinning thin(const QList<Copy> &copies, const QDateTime &now, const QStringList &lockers = {});

// For the Copies page: every locker with its copies, newest first
QJsonObject toJson(const QList<Copy> &copies);
}
