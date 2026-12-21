#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// One trip: packed (copied, read back, compared, taken off) and unpacked
// again. Everything here may be stopped by a power cut at any moment and run
// again: what is done is written down in job.json before and after each step,
// and no step takes a file away before the store has given back the same
// bytes. ../CONTRACT.md has the steps and what each promises.
//
// Files, all in ~/.local/share/zirah/travel (0700), on the home's disk:
//   job.json       where the trip is; names only until everything has left
//   parcel/        what goes into the store besides your folders (passwords,
//                  sealed by the keyring; accounts; traces)
//   manifest       what was compared, gone with the last folder
//   leaving/<n>    the packed folders on their way out: written over, removed
//   arriving/      unpacking: what came from the store, before it's placed
#include "files.h"
#include "restic.h"

#include <QDate>
#include <QJsonObject>
#include <QStringList>

#include <atomic>
#include <functional>

namespace travel
{
/** Something to pack: a path under the home folder. */
struct Item
{
    QByteArray path;             // "Work", "Pictures/Family", ".config/zirah/clouds"
    bool yours = true;           // a folder you put in the house; else one of Zirah's (accounts, traces)
    bool keep = false;           // left empty in its place (Documents, Pictures…: programs look for them)
    QJsonObject toJson() const;
    static Item fromJson(const QJsonObject &o);
};

struct Place
{
    QString kind;                // drive, ssh, cloud
    QString label;               // "Blue drive"
    QString driveUuid, driveFolder;   // the store, under the drive's root
    QString target;              // ssh: "sftp:ana@desk:/path"; cloud: "rclone:remote:path"
    QJsonObject toJson() const;
    static Place fromJson(const QJsonObject &o);
};

struct Job
{
    // "": none. packing: copying, comparing (nothing has left). leaving: all compared; moved aside, written
    // over, the traces cleared. sweeping: the empty space. away. arriving: unpacking. home.
    QString phase, step;
    QString id, name;
    Place place;
    QList<Item> items;
    QDate left, back, keepUntil;
    int folders = 0, passwordsHome = 0, passwordsHere = 0;
    qint64 bytes = 0, files = 0;
    QStringList accounts;        // their labels
    QStringList accountKeys;     // "mail:<id>", "clouds", "sites"
    QStringList come;            // the passwords that travel (the keyring's ids), until they're settled
    QJsonObject extra;           // the engine's own notes (the locks, the store's remote…)
    QJsonObject report;          // after unpacking: {files, both, same, damaged: […], passwords, …}

    QJsonObject toJson() const;
    static Job fromJson(const QJsonObject &o);
};

struct Progress
{
    QString step;                // copying, comparing, removing, traces, sweeping; restoring, checking, placing, passwords
    qint64 done = 0, total = 0;  // bytes
    qint64 filesDone = 0, files = 0;
};

struct Outcome
{
    bool ok = false;
    // full, password, damaged, unreachable, missing, changing, busy, unreadable, space, keyring, stopped, other
    QString kind;
    QString words;               // for people, whole sentences
    QStringList names;           // the files it's about, a few
    static Outcome good() { Outcome o; o.ok = true; return o; }
    static Outcome bad(const QString &kind, const QString &words, const QStringList &names = {}) { Outcome o; o.kind = kind; o.words = words; o.names = names; return o; }
};

/** What's done outside the files: the engine does it with the keyring, the services and root's part; tests stand in. */
class Helpers
{
  public:
    virtual ~Helpers() = default;
    /** Passwords that stay home (and the accounts' and Backup's own), sealed into `file` with the trip's password. */
    virtual Outcome passwordsOut(const QByteArray &file, const QByteArray &password, Job *job) = 0;
    /** The ones handed over are removed. Run again after a power cut: what's gone is gone. */
    virtual Outcome passwordsForget(const Job &job) = 0;
    /** Back into the keyring, beside what's new; what's there already is left. */
    virtual Outcome passwordsBack(const QByteArray &file, const QByteArray &password, QJsonObject *report) = 0;
    /** Accounts and traces that aren't plain files: written down in the parcel. Nothing is taken away yet. */
    virtual Outcome collect(const QByteArray &parcel, Job *job) = 0;
    /** Everything has been compared: accounts signed out, traces cleared. Run again after a power cut. */
    virtual Outcome clear(const QByteArray &parcel, const Job &job) = 0;
    /** Unpacking: the accounts and traces go back. Run again after a power cut. */
    virtual Outcome putBack(const QByteArray &parcel, const Job &job, QJsonObject *report) = 0;
    /** Where the services it asks keep their things: on the disk too before a step counts as done (the home folder always is). */
    virtual QList<QByteArray> places() const { return {}; }
    /** A file of Zirah's own that is there twice (Firefox's cookies): made one; false leaves both. */
    virtual bool merge(const QByteArray &path, const QByteArray &fromHome) { (void)path; (void)fromHome; return false; }
    /** The empty space written over, the journal, TRIM (root's part). False: it couldn't now; it's asked again later. */
    virtual bool sweep(const std::function<void(qint64, qint64)> &progress, const std::function<bool()> &stop) = 0;
    /** Programs with files of these folders open, by name ("" if they can't be told). */
    virtual QStringList openPrograms(const QByteArray &folder) { (void)folder; return {}; }
};

class Trip
{
  public:
    Trip(QByteArray home, QByteArray base, Helpers *helpers);
    ~Trip();

    Job job;                                         // as on disk
    std::function<void(const Progress &)> onProgress;
    std::function<void()> onJob;                     // job.json was written
    Store second;                                    // a second drive with the same sealed copy ("" folder: none)
    std::atomic<bool> stopped{false};                // packing only (and unpacking before anything is placed)

    QByteArray home() const { return m_home; }
    QByteArray base() const { return m_base; }
    bool load();                                     // job.json; false when there's none
    bool save(QString *why = nullptr);
    /** Nothing has left: the parcel goes, job.json goes. The half-made store is the caller's to take off the drive. */
    void forget();

    /** The folders can be packed: there, readable, yours, not inside one another, on the home's disk. */
    Outcome check(const QList<Item> &items, Manifest *manifest = nullptr) const;

    /** From the start, or again after a stop: to "away". Needs the password until everything has been compared. */
    Outcome pack(const Store &store, const QByteArray &password);
    /** From "leaving" or "sweeping" on: no password, no drive. */
    Outcome goOn();
    /** From "away" or "arriving" to "home". */
    Outcome unpack(const Store &store, const QByteArray &password);
    /** On another computer: the job as the store knows it, for unpack(). */
    Outcome readStore(const Store &store, const QByteArray &password);
    /** The packed files' names and sizes, for fetching one; and one of them, into `folder`. */
    Outcome list(const Store &store, const QByteArray &password, Manifest *out);
    Outcome fetch(const Store &store, const QByteArray &password, const QByteArray &path, const QByteArray &folder, QByteArray *made);

    /** "report.odt" beside one of that name: "report (from home).odt", then "(from home 2)". */
    static QByteArray besideName(const QByteArray &name, int n);

  private:
    Outcome copyAndCompare(Restic &restic);
    Outcome compareAll(Restic &restic, const QString &snapshot, Manifest *m);
    Outcome compareSome(Restic &restic, const QString &snapshot, Manifest *m);
    Outcome takeOff();
    Outcome moveBack();
    Outcome finishLeaving();
    Outcome sealList(Restic &restic);
    Outcome copyStore(const Store &from);
    Outcome fetchParcel(Restic &restic);
    Outcome place(const Manifest &m, QJsonObject *report);
    bool placeOne(const QByteArray &from, const QByteArray &to, const Item &item, QJsonObject *report, QString *why);
    bool step(const char *name, QString *why);
    void tell(const QString &step, qint64 done, qint64 total, qint64 filesDone = 0, qint64 files = 0);
    Outcome cantWrite(const QString &why) const;
    QByteArray at(const char *name) const { return m_base + '/' + name; }

    QByteArray m_home, m_base;
    Helpers *m_helpers;
    Manifest m_manifest;
};

/** The store's folders on a drive: "Zirah Travel/<id>". */
inline constexpr char kDriveFolder[] = "Zirah Travel";
inline constexpr int kKeepDays = 30;

/** A store found on a drive, without its password: {id, sealed}. */
struct Found { QString id; QDate sealed; QByteArray folder; };
QList<Found> storesOn(const QByteArray &mount);
/** A store goes from a drive: its keys first (then nobody can open what's left), then the rest. */
bool removeStore(const QByteArray &folder, QString *why);

/** Tests end the program here, as a power cut would: ZIRAH_TRAVEL_KILL_AT="name" or "name:3" (the third time). */
void checkpoint(const char *name);
}
