#pragma once
// Files' long jobs (copying, moving, unpacking, zipping), run off the
// window's thread: how far they've got (bytes, items, the file now), and a
// pause and a stop that they check between pieces. FileOps runs one at a
// time and shows it (JobPanel.qml).
#include <QHash>
#include <QList>
#include <QMutex>
#include <QPair>
#include <QString>
#include <QStringList>
#include <atomic>

struct JobState {
    std::atomic<qint64> done{0}, total{0};          // bytes
    std::atomic<int> itemsDone{0}, itemsTotal{0};
    std::atomic<bool> cancel{false}, paused{false};
    std::atomic<bool> counting{true}, finishing{false};
    QMutex mutex;
    QString current;   // the file it's on
    void setCurrent(const QString &name)
    {
        QMutexLocker lock(&mutex);
        current = name;
    }
    QString currentName()
    {
        QMutexLocker lock(&mutex);
        return current;
    }
    /** Wait while paused; false once stopped */
    bool keepGoing();
};

/** Something is already there by the name of an item that's to be copied or moved there. */
struct Clash {
    QString name, from, to;
    QString both;                       // what Keep both would call the new one
    bool fromDir = false, toDir = false;
    bool toLink = false;                // what's there is a link: the link is replaced, never what it points to
    bool canReplace = true;             // a file never takes a folder's place, nor a folder a file's
    qint64 fromSize = 0, toSize = 0;    // bytes (files)
    qint64 fromTime = 0, toTime = 0;    // changed, ms
    // Two folders, put together: the files in the one that's coming, how many
    // of them are there already, and how many of those are newer there
    int files = 0, there = 0, newerThere = 0;
    bool atLeast = false;               // counting took too long: there may be more
    // Two text files, when it's the only question: a few lines of both, from
    // where they begin to differ (or from the top, when they don't)
    QStringList toLines, fromLines;
    int firstLine = 1;
};

/** What to do about one of them */
enum class Answer { KeepBoth, Replace, Skip };

/** What a folder's disk can do for what's replaced in it */
struct Place {
    bool trash = false;     // the disk with your Trash: what's replaced goes there
    bool network = false;   // another computer's folder (SFTP, Windows, NFS)
};

struct JobResult {
    QString message;
    bool stopped = false;
    // For Undo: what moved (to, from) and what was made
    QList<QPair<QString, QString>> moved;
    QStringList made;
    QHash<QString, QString> madeFrom;   // what each of them is a copy of
    // What was replaced: (in the Trash, where it was); how many files in all,
    // and how many of them are gone for good, where there's no Trash
    QList<QPair<QString, QString>> replaced;
    int replacedCount = 0, lostCount = 0;
    // Not begun: these are there already, and the person is asked first
    QList<Clash> clashes;
};

enum class TransferMode { Copy, Move, DropMove };

namespace jobs
{
/** Which of @sources are already in @dir by name (not those that are there themselves). */
QList<Clash> findClashes(const QStringList &sources, const QString &dir, JobState *state);
Place placeOf(const QString &dir, const QString &trash);
/** On the same disk as the folder @dir: it can move there at once? */
bool sameDisk(const QString &path, const QString &dir);
/**
 * Copy or move @sources into @dir. What's there already stays and the new one
 * gets a "name 2", unless @answers (by source path) says otherwise: Skip leaves
 * the source where it is; Replace puts the new file in the old one's place, and
 * puts two folders together (nothing that's only in the old one goes).
 *
 * A file is replaced only once the new one is whole: it's written beside the old
 * one first, so a full disk or a lost connection leaves the old file as it was.
 */
JobResult transfer(const QStringList &sources, const QString &dir, TransferMode mode, const QString &trash, JobState *state,
                   const QHash<QString, Answer> &answers = {});
/** Move each (from, to) back: Undo of a move across disks */
JobResult moveBack(const QList<QPair<QString, QString>> &pairs, JobState *state);
/** Take the copies (made, what it's a copy of) away again, where there's no
    Trash to put them in: only what is still just like the one here */
JobResult removeCopies(const QList<QPair<QString, QString>> &copies, JobState *state);
/** Delete files and folders for good, where there's no Trash */
JobResult removeForGood(const QStringList &paths, JobState *state);
/** Copy one file or folder tree, a piece at a time, pausable; false if it failed or was stopped (nothing half-made is left) */
bool copyTree(const QString &from, const QString &to, JobState *state);
/** Size of a file or folder tree in bytes, and its largest file */
qint64 sizeOf(const QString &path, qint64 *largest = nullptr);
/** "name", or "name 2"… (with @firstSuffix first, e.g. " (copy)") so nothing is overwritten */
QString uniqueIn(const QString &dir, const QString &name, const QString &firstSuffix = QString());
bool removeAny(const QString &path);
/** Everything written to the disk @path is on, really written (before a stick is pulled out) */
void flushDisk(const QString &path);
}
