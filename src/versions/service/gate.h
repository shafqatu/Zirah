#pragma once
// The gate: every file opened in a watched folder waits here for a moment
// (fanotify's permission events), so that what's in it can be set aside
// before a program changes it.
//
//   opened to read    let through at once; the file is remembered by an
//                     O_PATH descriptor, which keeps its bytes on the disk if
//                     a program then puts a new file in its place
//   opened to write   copied first, then let through (or after three
//                     seconds, whichever comes first)
//
// Nothing here may ever hold up the desktop: one thread answers and never
// opens, reads or waits for anything in a watched folder itself; a few others
// copy. If the whole service hangs, systemd ends it (the watchdog is fed from
// the answering thread) and the kernel lets everyone through.
//
// Every open in a watched folder costs the answering thread a little, so a
// program reading thousands of files makes it work: what it can answer
// without a look at the file's name (a file held already) goes first, and
// reads that never lead to a save aren't held at all: this service's own,
// and those of Zirah's sealed readers, which can't write a file (Search's
// and Audio's, see sealedReader() in gate.cpp).
#include <QByteArray>
#include <QHash>
#include <QSet>
#include <QString>

#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <sys/stat.h>
#include <thread>
#include <vector>

namespace versions
{
struct FileKey
{
    quint64 dev = 0, ino = 0;
    bool operator==(const FileKey &) const = default;
};
inline size_t qHash(const FileKey &k, size_t seed = 0) { return qHashMulti(seed, k.dev, k.ino); }
FileKey keyOf(const struct stat &st);
/** A file's time in milliseconds. */
qint64 timeOf(const struct stat &st);

/** What a file says, in 32 bytes. */
QByteArray hashOf(int fd, qint64 size);
/** A file handle as fanotify's events carry it: its type, then its bytes. */
QByteArray handleOf(int fd);
/** The same for a path, not followed if it's a link. */
QByteArray handleAt(const QByteArray &path);
/** The file a handle names, as a place only (O_PATH), found through `mount`'s file system. */
int openHandle(int mount, const QByteArray &handle);
/** Where a descriptor's file is, in this service's view (" (deleted)" taken off). */
QByteArray pathOf(int fd, bool *deleted = nullptr);

/** A copy that was made (or not: `copy` empty). */
struct Copied
{
    int held = -1;       // the file, O_PATH: the receiver closes it
    QByteArray path;     // where it was when the copy began; for copyHeld(), what was asked
    FileKey key;
    struct stat st{};
    QString copy;
    QByteArray hash;
    bool slow = false;   // opened only to add to its end
    bool before = false; // made before a change (the gate), not by copyHeld()
    quint64 tag = 0;
};

class Gate
{
  public:
    /**
     * Called from the gate's threads. `opened` gets an O_PATH descriptor to keep
     * or close, and where the file was when it was opened, as this service sees
     * it (`gone`: deleted already), if the program sees that part of the disk
     * the same way; else `path` is empty and the receiver looks.
     */
    struct Calls
    {
        std::function<void(int held, FileKey key, QByteArray path, bool gone)> opened;
        std::function<void(const Copied &)> copied;
        std::function<void()> alive;   // about once a second, while the answering thread answers
    };
    Gate(const QString &newFolder, Calls calls);
    ~Gate();
    bool start(QString *why);
    /** Before start(). */
    void setAlive(std::function<void()> alive) { m_calls.alive = std::move(alive); }

    bool mark(const QByteArray &folder);
    void unmark(const QByteArray &folder);
    /** Before sleep: no marks at all, so nothing can be waiting while programs are frozen. */
    void unmarkAll();

    /** A file system whose files may be asked about; `fd` is any folder on it (the gate keeps it). */
    void addMount(quint64 dev, int fd);
    void dropMount(quint64 dev);
    /** Bigger files than this go through without a copy. */
    void setBiggest(qint64 bytes) { m_biggest = bytes; }

    /** Copy a held file (replaced, or kept on purpose); takes the descriptor. The result comes to `copied`. */
    void copyHeld(int held, const QByteArray &path, quint64 tag);

    /** Already held by the service: no need to hand it over again. */
    void setHeld(const FileKey &key, bool held);
    /** A writer closed the file. Returns how many are left. */
    int closed(const FileKey &key);
    int writers(const FileKey &key);
    /**
     * Who may have written to it: how many have it open to write now, and
     * which writer let in was its last (a number that changes with each one,
     * copied for or not; 0 when it isn't known).
     */
    int writers(const FileKey &key, quint64 *opened);
    /** The copy made of this state was thrown away: the next writer needs a new one. */
    void uncopied(const FileKey &key);
    /** The file says the same as its copy, at another time: that copy is this state's too. */
    void restate(const FileKey &key, const struct stat &st);
    /** Versions were deleted: no state counts as kept any more. */
    void forgetCopies();

  private:
    struct Job
    {
        std::vector<int> waiting;   // the events' descriptors; the first one is read from
        int held = -1;
        QByteArray path;
        FileKey key;
        struct stat st{};
        qint64 until = 0;           // the programs are let through by then
        bool slow = false, before = false, answered = false;
        quint64 tag = 0;
    };
    // A file's last copy: the state it was of (size -1: none), whether it's
    // kept, when one was last tried (good or not), and the number of its last writer
    struct Before
    {
        qint64 sec = 0, nsec = 0, size = -1, tried = 0;
        bool kept = false;
        quint64 opened = 0;
    };
    // A file system's folder, closed when the last one using it lets go
    struct Mount
    {
        explicit Mount(int fd);
        Mount(const Mount &) = delete;
        Mount &operator=(const Mount &) = delete;
        ~Mount();
        const int fd;
        quint64 id = 0;   // which mount it is in this service's view (statx's mnt_id)
    };
    // A thread that opened a file lately: its /proc/<thread>/syscall, kept
    // open (a thread that ended can't be read through it, even if another
    // gets its number), and whether it's one of Zirah's sealed readers
    struct Opener
    {
        int thread = 0;
        int syscall = -1;
        int sealed = -1;   // not looked at yet
    };
    static constexpr int kCopiers = 3;

    void answerLoop();
    void copyLoop();
    void decide(int fd, int thread);
    Opener &opener(int thread);
    bool own(int thread) const;
    void allow(int fd);
    void release(Job &job);          // with m_lock held
    /** `sameView`: the descriptor's file is reached through the same mount as this service's. */
    int placeOf(int fd, const FileKey &key, bool *sameView = nullptr);
    void copy(Job &job);

    QString m_newFolder;
    Calls m_calls;
    int m_fd = -1, m_wake = -1;
    std::atomic<bool> m_stop{false};
    std::atomic<qint64> m_biggest{0};
    std::thread m_answers;
    std::vector<std::thread> m_copiers;

    std::mutex m_lock;
    std::condition_variable m_work;
    std::deque<std::shared_ptr<Job>> m_jobs;
    QHash<FileKey, std::shared_ptr<Job>> m_copying;
    QHash<FileKey, Before> m_before;   // what was copied last of each file, and when
    QHash<FileKey, int> m_writers;
    quint64 m_opened = 0;              // writers let in so far, all files together
    QSet<FileKey> m_held;
    QHash<quint64, std::shared_ptr<const Mount>> m_mounts;
    quint64 m_number = 0;
    std::array<Opener, 8> m_openers;    // the answering thread's own
    unsigned m_nextOpener = 0;
    std::array<std::atomic<int>, 1 + kCopiers> m_own{};   // this service's threads that open files: Watch's, the copiers
};
}
