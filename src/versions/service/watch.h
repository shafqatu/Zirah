#pragma once
// What happens in people's folders: which ones are watched, where each file
// is now, and which state goes on which file's shelf. Runs in the service's
// main thread; the copying is the gate's (gate.h).
//
// Watched: the homes of people signed in now, on their own disk: every folder
// but hidden ones, cloud drives, virtual machines, folders made again by
// programs, and those the person left out. Names come with the kernel's
// events (who was renamed to what), so a file keeps its versions when it, or
// a folder above it, gets another name, and when a program saves by putting a
// new file in the old one's place.
#include "../core/store.h"
#include "gate.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QSocketNotifier>
#include <QTimer>

#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <vector>

namespace versions
{
class Watch : public QObject
{
    Q_OBJECT

  public:
    Watch(Store &store, QObject *parent = nullptr);
    ~Watch() override;
    /** `alive` is called about once a second from the gate (the systemd watchdog). */
    bool start(std::function<void()> alive, QString *why);

    /** Everyone signed in, now and as they come and go. */
    void watchEveryone();
    /** For the tests: one person's home at `home`, without /run/user. */
    void watchOnly(uint uid, const QByteArray &home);

    /** Home of someone watched now, or "". */
    QByteArray homeOf(uint uid) const;
    /** Why this file has no versions kept (Why::None: it has). `st`: the file as it is now. */
    Why why(uint uid, const QByteArray &path, const struct stat *st = nullptr) const;
    /** Their choice changed (on or off, folders left alone): look at everything again. */
    void choiceChanged(uint uid);
    /** Keep the file as it is right now; `done` gets the version's number (0: it couldn't be kept). */
    void keepNow(uint uid, const QByteArray &path, std::function<void(qint64)> done);
    /** Versions waiting for a change that may not come settle now (before a list is shown). */
    void settle(const QByteArray &path);
    /**
     * This version is the file at `path` as it is now (`st`), so lists leave it out:
     * by its time and size, and a small one by what it says (written to, its
     * time set back after, it says something else).
     */
    bool isTheFile(const QByteArray &path, const struct stat &st, const Kept &version) const;
    /** Versions were deleted: copies kept for what's in the files now may be gone too. */
    void forgotten();

    void pause();    // the computer is about to sleep
    void resume();

    void setBiggest(qint64 bytes) { m_gate.setBiggest(bytes); }
    bool busy() const { return !m_crawl.empty(); }
    int folders() const { return int(m_folders.size()); }
    int held() const { return int(m_held.size()); }

  signals:
    void changed(uint uid);

  private:
    using Handle = QByteArray;
    // A watched folder: its own name and the folder it's in, so a folder
    // renamed above thousands needs one change
    struct Folder
    {
        Handle parent;      // empty: a home (name: its whole path)
        QByteArray name;
        uint uid = 0;
        bool trash = false;   // the Trash: names only, its files aren't kept
    };
    struct Person
    {
        QByteArray home;
        quint64 dev = 0;
        int mount = -1;
        Handle root;
        Handle trash;   // its Trash, once that's watched
    };
    // One name in one folder
    struct Place
    {
        Handle folder;
        QByteArray name;
        bool operator==(const Place &) const = default;
        friend size_t qHash(const Place &p, size_t seed = 0) { return qHashMulti(seed, p.folder, p.name); }
    };
    using Ranks = std::multimap<qint64, Place>;
    struct Held
    {
        int fd = -1;
        FileKey key;
        qint64 rank = 0;     // when it was last opened; the lowest goes first
        bool recent = false; // held because it was changed lately, not because it was opened
        Ranks::iterator at{};   // its place in m_ranks[recent]
    };
    struct Away { Place to; QByteArray path; int held = -1; FileKey key; int pid = 0; qint64 at = 0; };
    // A copy made because a program was about to change the file, waiting to see if it does. A spare:
    // found as it was, with nobody writing, and kept for the next program that opens it to write
    struct Pending
    {
        qint64 id = 0;
        uint uid = 0;
        QByteArray path;
        struct stat st{};
        QByteArray hash;
        qint64 at = 0;        // when it was copied
        bool spare = false;
        quint64 opened = 0;   // the gate's number for its last writer then
        qint64 seen = 0;      // when it was last found so: the spares seen least lately go first
        int uses = 0;         // how often it was found so after a writer (1: only after the one it was copied for)
    };
    using Pendings = QHash<FileKey, Pending>;
    struct Event
    {
        quint64 mask = 0;
        int pid = 0;
        Handle file, dir, oldDir, newDir;
        QByteArray name, oldName, newName;
    };
    struct Visit { Handle parent; QByteArray name; };
    struct Opened { int fd = -1; FileKey key; QByteArray path; bool gone = false; };
    struct LastFolder { QByteArray path; Handle handle; };   // within one batch of Opened: most are in the same folder

    QByteArray otherName(const Event &e, uint uid);
    void refreshPeople();
    bool watchPerson(uint uid, const QByteArray &home);
    void leavePerson(uint uid);
    void watchTrash(uint uid);
    bool markFolder(const QByteArray &path, bool trash);
    void unmarkFolder(const QByteArray &path);
    void startCrawl();
    void crawl();
    void visit(const Visit &v);
    void dropFolder(const Handle &folder);
    void dropUnder(const Handle &folder);
    bool folderWanted(uint uid, const QByteArray &path, const QByteArray &name) const;
    QByteArray pathOfFolder(const Handle &folder, uint *uid = nullptr, bool *trash = nullptr) const;
    /** Watched: the same as pathOfFolder() not being empty, without putting the path together. */
    bool folderKnown(const Handle &folder, uint *uid, bool *trash) const;
    Handle folderAt(const QByteArray &path) const;

    void readEvents();
    void handle(const Event &e);
    void folderEvent(const Event &e);
    void renamed(const Event &e);
    void deleted(const Event &e);
    void appeared(const Place &place, const QByteArray &path, uint uid, int pid);
    void closed(const Event &e);

    void takeOpened();
    void opened(const Opened &o, LastFolder *last = nullptr);
    void copied(const Copied &c);
    void hold(const Place &place, int fd, const FileKey &key, bool recent, qint64 rank);
    void holdNow(const Place &place, const QByteArray &path);
    Held take(const Place &place);
    void letGo(Held &h);
    QHash<Place, Held>::iterator letGo(QHash<Place, Held>::iterator it);   // and no longer held
    void evict();
    /** `fd` (taken) is what this file was until a moment ago. */
    void replaced(uint uid, const QByteArray &path, int fd);
    void sweep();
    Person *personAt(const QByteArray &path, uint *uid);
    bool spare(Pendings::iterator it, const struct stat &st, quint64 opened, bool used);
    void drop(Pendings::iterator it);
    void trimSpares();

    Store &m_store;
    // Files opened to read, on their way here from the gate's thread (before m_gate: still there while it stops)
    std::mutex m_openedLock;
    std::vector<Opened> m_opened;
    std::atomic<int> m_onTheWay{0};
    Gate m_gate;
    int m_names = -1;
    QSocketNotifier *m_notifier = nullptr;
    QFileSystemWatcher m_signedIn;
    QTimer m_crawlTimer, m_sweepTimer, m_openedTimer;
    QHash<uint, Person> m_people;
    QHash<Handle, Folder> m_folders;
    std::deque<Visit> m_crawl;
    QHash<Place, Held> m_held;
    Ranks m_ranks[2];                 // m_held by rank, [recent]: the lowest go first
    QHash<Place, Away> m_away;        // renamed or deleted a moment ago
    QHash<Handle, qint64> m_linked;   // files that got another name a moment ago
    Pendings m_pending;
    QHash<quint64, std::function<void(const Copied &, qint64)>> m_asked;   // copyHeld()'s answers
    quint64 m_tag = 0;
    qint64 m_rank = 0;
    bool m_paused = false, m_test = false;
};

/** When a file was made (its number on the disk may have been another's before). */
Inode inodeOf(const QByteArray &path);
}
