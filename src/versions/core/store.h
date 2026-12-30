#pragma once
// Where older versions are kept: one folder of root's, with a small SQLite
// index and each kept state as a plain file beside it.
//
//   index.db            whose, which file, when, how big
//   objects/ab/1234     the bytes, named by the version's number
//   new/…               copies being made (emptied at the start)
//
// A state is kept when something is about to replace it. "time" is when it
// was saved (the file's own time), "kept" when it was set aside; the rules
// (rules.h) count from "kept". Paths are bytes, as the file system has them.
#include "rules.h"

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>

struct sqlite3;

namespace versions
{
struct Kept
{
    qint64 id = 0;
    qint64 time = 0, kept = 0, size = 0;
};

/** A file on the disk: its number there and when that was given out (numbers are used again). */
struct Inode
{
    quint64 dev = 0, ino = 0;
    qint64 born = 0;
    bool operator==(const Inode &) const = default;
};

/** One state on its way in. */
struct State
{
    uint uid = 0;
    QByteArray path;
    QString copy;         // the finished copy, in newFolder(): moved away or deleted by add()
    qint64 time = 0, size = 0;
    QByteArray hash;
    Inode inode;
    bool slow = false;    // only added to (a log): one an hour is enough
    bool fixed = false;   // kept on purpose: the next one doesn't take its place
    bool pending = false; // copied before a change that may not come: settle() or drop() follows
};

/** One version with its file's name (a folder's, for travel mode). */
struct KeptIn
{
    QByteArray path;
    Kept version;
};

struct Recent
{
    QByteArray path;
    qint64 time = 0;   // when the newest was set aside
    int count = 0;
};

class Store
{
  public:
    explicit Store(const QString &folder);
    ~Store();
    Store(const Store &) = delete;
    Store &operator=(const Store &) = delete;
    bool open(QString *why);
    QString newFolder() const { return m_folder + QStringLiteral("/new"); }

    Choice choice(uint uid) const;
    void setChoice(uint uid, const Choice &choice);

    /** How much everyone's versions may use together. */
    void setCap(qint64 bytes) { m_cap = bytes; }
    qint64 cap() const { return m_cap; }
    qint64 used() const { return m_used; }
    qint64 usedBy(uint uid) const;
    int filesOf(uint uid) const;
    int versionsOf(uint uid) const;

    /**
     * Take a state in. Returns its version's number: a new one, or the newest
     * one when it says the same; 0 when there's no room for it. `fresh` says
     * whether it was new.
     */
    qint64 add(const State &s, qint64 now, bool *fresh = nullptr);
    /** The change came: the state counts now, and may take the place of the one before (five minutes). */
    void settle(qint64 id);
    /** The change never came. False when it isn't waiting any more but kept (as it was, or on purpose). */
    bool drop(qint64 id);
    /** A copy waiting for a change: 1 still waiting, 0 kept by now, -1 gone. */
    int waiting(qint64 id) const;
    /** It stands for the file at another time too (saved again without a change): false if it can't. */
    bool retime(qint64 id, qint64 time);

    /** Oldest first. */
    QList<Kept> list(uint uid, const QByteArray &path) const;
    /** The newest one kept of this file (id 0: none). */
    Kept newest(uint uid, const QByteArray &path) const;
    /** What a version says, hashed ("" if not known: one put back). */
    QByteArray hashOf(qint64 id) const;
    bool known(uint uid, const QByteArray &path) const;
    /** Opens a version to read; -1 if it isn't this person's. */
    int openVersion(uint uid, qint64 id, Kept *what = nullptr) const;
    QList<Recent> recent(uint uid, int most) const;

    /** A file or a folder was given another name: what's kept goes along. */
    void moved(uint uid, const QByteArray &from, const QByteArray &to, bool folder);
    /** No file by this name has versions, but the same file had another name while nobody watched. */
    bool adopt(uint uid, const QByteArray &path, const Inode &inode);
    /** The name this very file's versions are kept by. */
    QByteArray nameOf(uint uid, const Inode &inode) const;

    /** Out of sight now, gone in a week (deleted from the Trash by some other program). */
    void hide(uint uid, const QByteArray &path, bool folder, qint64 now);
    /** The same for files in this folder that aren't there any more. */
    bool hideLost(uint uid, const QByteArray &folder, qint64 now);
    void forget(uint uid, const QByteArray &path, bool folder);

    /** Every version of every file in a folder, file by file, oldest first (travel mode packs them). */
    QList<KeptIn> listIn(uint uid, const QByteArray &folder) const;
    /** A version that was packed comes back, at its place among the file's others. 0: no room, or too old to keep. */
    qint64 putBack(const State &s, qint64 kept, qint64 now);
    /** Like forget() for a folder and itself, but the bytes are written over first and the index keeps no trace. */
    void scrub(uint uid, const QByteArray &path);
    void forgetAll(uint uid);

    /** The keeping rule: all for a week, then the last of each day, then gone. Returns how many went. */
    int thin(qint64 now);
    /** Oldest first, until everyone's fit the cap and `needed` bytes more are free. Never the last day's. */
    int trim(qint64 now, qint64 needed = 0);

  private:
    struct Row { qint64 id = 0, size = 0; };
    void merge(qint64 id);
    qint64 file(uint uid, const QByteArray &path, bool make);
    QList<qint64> under(uint uid, const QByteArray &path, bool folder) const;
    QString object(qint64 id) const;
    void erase(const QList<Row> &rows);
    void eraseFile(qint64 file);
    bool room(qint64 file, qint64 size, qint64 now);
    bool exec(const char *sql);
    void clean();

    QString m_folder;
    sqlite3 *m_db = nullptr;
    qint64 m_cap = 0, m_used = 0;
    mutable QHash<uint, Choice> m_choices;
};
}
