#pragma once
// What Files does to files: open them safely, make folders, rename, trash,
// restore, copy and move (by the clipboard or by dragging). Also the
// sidebar's places, the drives that are plugged in (and ejecting them), and
// the disk's status.
#include <QDBusMessage>
#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include "jobs.h"
#include <QFutureWatcher>
#include <QHash>
#include <QObject>
#include <functional>
#include <memory>
#include <optional>
#include <QQmlEngine>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

class FileOps : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantList places READ places CONSTANT)
    // Folders pinned to the sidebar (places.cpp): [{ label, path, missing, … }]
    Q_PROPERTY(QVariantList pins READ pins NOTIFY pinsChanged)
    // Colour tags (tags.cpp): [{ key, label, color }]
    Q_PROPERTY(QVariantList tagColors READ tagColors CONSTANT)
    Q_PROPERTY(QString homePath READ homePath CONSTANT)
    Q_PROPERTY(QString trashPath READ trashPath CONSTANT)
    Q_PROPERTY(bool diskEncrypted READ diskEncrypted CONSTANT)
    // Zirah for Mac (src/mac): the folders the Mac shares, [{ label, path, readOnly, … }] as
    // places are, and whether FileVault protects the Mac's disk (Zirah's disk is a file on it)
    Q_PROPERTY(bool onMac READ onMac CONSTANT)
    Q_PROPERTY(QVariantList macFolders READ macFolders NOTIFY macChanged)
    Q_PROPERTY(bool macFileVault READ macFileVault NOTIFY macChanged)
    Q_PROPERTY(bool canPaste READ canPaste NOTIFY clipboardChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    // Copies and moves that begin when the one now is done: what each is, in words
    Q_PROPERTY(QStringList nextJobs READ nextJobs NOTIFY nextJobsChanged)
    Q_PROPERTY(QString busyText READ busyText NOTIFY jobChanged)
    // The long job running now (copying, moving, unpacking, zipping), for its
    // panel: { active, kind, title, fraction, amount, speed, left, current,
    // paused, counting, finishing, seconds, items: "3 of 4", flying: [how the
    // first few look] } (JobPanel.qml, JobStrip.qml)
    Q_PROPERTY(QVariantMap job READ job NOTIFY jobChanged)
    // What Ctrl+Z would undo ("Undo Rename"), or ""
    Q_PROPERTY(QString undoText READ undoText NOTIFY undoChanged)
    // Counts up with each thing that can be undone (so a message can offer Undo)
    Q_PROPERTY(int undoSerial READ undoSerial NOTIFY undoChanged)
    Q_PROPERTY(bool trashEmpty READ trashEmpty NOTIFY trashChanged)
    // Drives plugged in (fileops-drives.cpp): [{ key, state, name, path, device, fsText, driveText,
    // total, free, freeText, totalText, used, readOnly, busy, others, canFormat, label }]
    // state "open": mounted for you under /media/$USER or /run/media/$USER (key = path);
    // "closed": a file system that isn't mounted yet, e.g. ext4, which isn't
    // mounted by itself (key = device; open it with openDrive); "locked": a
    // password-protected drive (key = device; unlockDrive); "blank": a drive
    // with nothing on it, to format. encrypted: protected with a password.
    // busy: "", "opening", "ejecting" or "formatting".
    Q_PROPERTY(QVariantList drives READ drives NOTIFY drivesChanged)
    // Computers working at this Zirah with Zirah Remote whose app takes files
    // (the shell's org.zirah.Shell.Remote): [{ id, name }], for Send to <name>
    Q_PROPERTY(QVariantList remoteComputers READ remoteComputers NOTIFY remoteComputersChanged)
    // The disk your home folder is on: { total, free, freeText, totalText, used }, and its health
    // when it needs care (Zirah's disk watcher): health (warn | bad), healthText, healthKey. A
    // plugged-in drive's row carries the same three.
    Q_PROPERTY(QVariantMap disk READ disk NOTIFY drivesChanged)

  public:
    explicit FileOps(QObject *parent = nullptr);

    QVariantList places() const;
    bool onMac() const { return m_onMac; }
    QVariantList macFolders() const { return m_macFolders; }
    bool macFileVault() const { return m_macFileVault; }
    QVariantList pins() const;
    QVariantList tagColors() const;

    // ---- colour tags and renaming many (tags.cpp) ----
    /** The tags all of these have */
    Q_INVOKABLE QStringList tagsOf(const QStringList &paths) const;
    /** Tag them with a colour, or take it off; "" or why not */
    Q_INVOKABLE QString setTag(const QStringList &paths, const QString &color, bool on);
    /** What renaming them would give: [{ from, to, same, clash }]; @spec: { mode: replace|number|add,
     *  find, replace, matchCase, base, start, digits, text, where: before|after } */
    Q_INVOKABLE QVariantList renamePreview(const QStringList &paths, const QVariantMap &spec) const;
    /** Rename them so (Undo puts them back); "" or why not */
    Q_INVOKABLE QString renameMany(const QStringList &paths, const QVariantMap &spec);

    // ---- pins, Recent, Terminal, Open With (places.cpp) ----
    /** Pin a folder to the sidebar / take it off; "" or why not */
    Q_INVOKABLE QString pin(const QString &path);
    Q_INVOKABLE QString unpin(const QString &path);
    /** Forget the Recent list */
    Q_INVOKABLE void clearRecent();
    /** A Terminal window in this folder; "" or why not */
    Q_INVOKABLE QString openInTerminal(const QString &dir);
    /** A folder with Markdown files in it (README.md, SUMMARY.md, chapters): one Notes can read as a book. */
    Q_INVOKABLE bool hasMarkdown(const QString &dir) const;
    /** The folder as one book in Notes. Returns "" or why not. */
    Q_INVOKABLE QString readInNotes(const QString &dir);
    /** The apps that open this file: { mime, kind, apps: [{ id, name, icon, isDefault }] } */
    Q_INVOKABLE QVariantMap appsFor(const QString &path) const;
    /** Open it with that app (and make it the default for its kind if @always); "" or why not */
    Q_INVOKABLE QString openWith(const QString &path, const QString &appId, bool always);
    QString homePath() const;
    QString trashPath() const;
    bool diskEncrypted() const { return m_encrypted; }
    bool canPaste() const;
    bool busy() const { return m_busy; }
    QStringList nextJobs() const;
    QString busyText() const;
    QVariantMap job() const { return m_jobInfo; }
    QString undoText() const { return m_undo.isEmpty() ? QString() : m_undo.last().label; }
    int undoSerial() const { return m_undoSerial; }

    /** Pause or carry on with the job; stop it (what's half-copied goes). */
    Q_INVOKABLE void pauseJob(bool pause);
    Q_INVOKABLE void stopJob();
    /** Undo the last rename, move, copy, new folder or move to the Trash; what happened, for the person. */
    Q_INVOKABLE QString undo();
    bool trashEmpty() const;
    QVariantList drives() const { return m_drives; }
    QVariantMap disk() const { return m_disk; }
    /** Control Panel › Hardware › Storage, at that disk's readings */
    Q_INVOKABLE void healthDetails(const QString &key) const;

    /** Make a picture the desktop's wallpaper (the shell copies it into your wallpapers); "" or why not. */
    Q_INVOKABLE QString setAsWallpaper(const QString &path);
    /** Open a file with its app. Returns a message for the person, or "". */
    Q_INVOKABLE QString open(const QString &path);
    /** A choice in the menu: this file in a locker of its own, thrown away when it closes
        (src/once)? Reads a little of it, so only for the one that's chosen. */
    Q_INVOKABLE bool canOpenOnce(const QString &path) const;
    /** Open it just this once (zirah-once shows what happens from there); "" or why not. */
    Q_INVOKABLE QString openOnce(const QString &path);
    /** "Check for viruses" (src/viruscheck) is here; and: compare these with the list of known
        viruses, in a window of its own. "" or why not. */
    Q_INVOKABLE bool canCheckViruses() const;
    Q_INVOKABLE QString checkForViruses(const QStringList &paths);
    /** Where a file came from, by its marks (origin.h): { known, kind: "web" | "mail" | "nearby" | "",
        site, url, page, by, when, check, from, newSender, line: "tinytasks.example, saved by Firefox" } */
    Q_INVOKABLE QVariantMap cameFrom(const QString &path) const;
    /** Take those marks off it; "" or why not. */
    Q_INVOKABLE QString forgetOrigin(const QString &path);
    /** Make "New folder" (or "New folder 2"…) in @dir; returns its name, or "" on failure. */
    Q_INVOKABLE QString newFolder(const QString &dir);
    /** Rename; returns an error message, or "". */
    Q_INVOKABLE QString rename(const QString &path, const QString &newName);
    Q_INVOKABLE QString moveToTrash(const QStringList &paths);
    Q_INVOKABLE QString restore(const QStringList &trashedPaths);
    Q_INVOKABLE QString deleteForever(const QStringList &trashedPaths);
    Q_INVOKABLE QString emptyTrash();
    Q_INVOKABLE void copy(const QStringList &paths);
    /** Copy Path: the paths on the clipboard as text, one per line. */
    Q_INVOKABLE void copyPaths(const QStringList &paths);
    /** What a typed path means, from @base (relative to it; ~ is your home
     *  folder): { path, exists, isDir } */
    Q_INVOKABLE QVariantMap resolvePath(const QString &text, const QString &base) const;
    /** Where a typed path could go on to: { dir, prefix, items: [{ name, path, isDir }] },
     *  the names in its folder that start with what's typed after the last
     *  "/", folders first; hidden ones only once a "." is typed. */
    Q_INVOKABLE QVariantMap complete(const QString &text, const QString &base, int max = 8) const;
    /** Quick Look: what a file is and what's in it: { kind (image, pdf, text, video,
     *  audio, folder, other), name, mime, sizeText, modified, pages, text, cut } (quicklook.cpp) */
    Q_INVOKABLE QVariantMap peek(const QString &path) const;
    /** Zip, tar.gz, rar…: can Files unpack it (archives.cpp)? */
    Q_INVOKABLE bool isArchive(const QString &path) const;
    /** …and does opening it (a double-click) unpack it? (not a disc image) */
    Q_INVOKABLE bool unpacksOnOpen(const QString &path) const;
    /** Unpack next to it, as a job; "" or why not */
    Q_INVOKABLE QString unpack(const QString &path);
    /** Make a .zip of @paths beside them, as a job; "" or why not */
    Q_INVOKABLE QString compress(const QStringList &paths);
    Q_INVOKABLE void cut(const QStringList &paths);
    /** Paste into @dir. Runs in the background; done() reports the result. */
    Q_INVOKABLE void paste(const QString &dir);
    /** Copy / move these into @dir, as a job (the other side, side by side); "" or why not */
    Q_INVOKABLE QString copyTo(const QStringList &paths, const QString &dir);
    Q_INVOKABLE QString moveTo(const QStringList &paths, const QString &dir);
    /** Files dropped on a folder: moved there on the same disk, copied from
     *  another (Ctrl copies always). In the background; "" or why not. */
    Q_INVOKABLE QString transfer(const QStringList &paths, const QString &dir);
    /** The answer to asked(): @all for what's there already ("replace", "both", "skip"),
     *  @each for the ones told apart ({ source path: answer }). Starts the job. */
    Q_INVOKABLE void answer(const QString &all, const QVariantMap &each);
    /** Not that one after all: the @index-th of nextJobs. */
    Q_INVOKABLE void dropNext(int index);
    /** The question was closed without one: nothing is copied or moved. */
    Q_INVOKABLE void cancelAnswer();
    /** Where a folder is, for the head of one side (SideBySide.qml): { kind: home|computer|drive|server,
     *  place: whose or which, net: sftp|smb, root, name, crumbs: [{ label, path }] }. A crumb without
     *  a path is above what this computer may open on that server. */
    /** On a server: nothing there goes to a Trash */
    Q_INVOKABLE bool hasNoTrash(const QString &path) const;
    /** Delete for good what's on a server; "" if it has begun, else why not */
    Q_INVOKABLE QString deleteOnServer(const QStringList &paths);
    Q_INVOKABLE QVariantMap sideOf(const QString &path) const;
    /** Can these be dropped into @dir (not into itself, not where they are)? */
    Q_INVOKABLE bool canTransfer(const QStringList &paths, const QString &dir) const;
    Q_INVOKABLE bool isDir(const QString &path) const;
    /** Free space where @path is: { free, total, freeText, used } */
    Q_INVOKABLE QVariantMap volumeOf(const QString &path) const;
    Q_INVOKABLE QString sizeText(double bytes) const;
    /** Unmount a drive (all of it) and power it off so it can be pulled out; ejected() says how it went. "" or why not. */
    Q_INVOKABLE QString eject(const QString &key);
    /** Mount a drive that isn't open yet; driveOpened() says where. "" or why not. */
    Q_INVOKABLE QString openDrive(const QString &key);
    /** Erase the whole drive @key is on and make one file system on it: @type
     *  "exfat", "vfat" or "ext4", named @label; formatted() says how it went. "" or why not. */
    Q_INVOKABLE QString format(const QString &key, const QString &type, const QString &label, const QString &password = QString());
    /** Unlock a password-protected drive and open it; driveOpened() says where. "" or why not. */
    Q_INVOKABLE QString unlockDrive(const QString &key, const QString &password);

    // ---- Applications and software packages ----
    /** The software packages among dropped files (local paths), for the Applications drop targets. */
    Q_INVOKABLE QStringList packagesIn(const QList<QUrl> &urls) const;
    /** Local paths of dropped files. */
    Q_INVOKABLE QStringList localPaths(const QList<QUrl> &urls) const;
    /** Ask about installing a package (the installer's question); "" or why not. */
    Q_INVOKABLE QString installPackage(const QString &path);
    /** Start an installed app by its desktop id; "" or why not. */
    Q_INVOKABLE QString openApp(const QString &appId);
    /** Nearby Share with these files ready to send (its window picks the device). "" or why not. */
    Q_INVOKABLE QString sendNearby(const QStringList &paths);
    /** These files to the Downloads of a computer working here with Zirah Remote
     *  (remoteComputers' id): what to say (they're on their way, or why some aren't). */
    Q_INVOKABLE QString sendToComputer(const QString &id, const QStringList &paths);
    QVariantList remoteComputers() const { return m_remote; }
    /** Ask the shell to uninstall an app (its dialog asks first); "" or why not. */
    Q_INVOKABLE QString uninstallApp(const QString &appId);

  signals:
    void remoteComputersChanged();
    void clipboardChanged();
    void busyChanged();
    void trashChanged();
    void drivesChanged();
    void done(const QString &message);
    void nextJobsChanged();
    /** These weren't copied or moved after all, none of them (the question was closed, they were
     *  taken out of the line, there isn't room): they can be chosen again */
    void notSent(const QStringList &paths);
    /** Some of it is there already, and nothing has been copied yet (ReplaceDialog.qml): { where, moving,
     *  count, others, trash, items: [{ from, name, both, folder, canReplace, newer: new|old|same|"",
     *  files, there, newerThere, atLeast, here: { … }, coming: { path, kind, thumb, modified, sizeText, whenText } }] } */
    void asked(const QVariantMap &question);
    void jobChanged();
    void pinsChanged();
    void macChanged();
    void undoChanged();
    /** Something that can be undone just happened (the panel offers Undo) */
    void undoable(const QString &message);
    /** A job made this (an unpacked folder, a zip): show it */
    void reveal(const QString &path);
    void ejected(const QString &path, const QString &message);
    void driveOpened(const QString &key, const QString &path, const QString &message);
    void formatted(const QString &key, const QString &path, const QString &message);

  private slots:
    void udisksChanged();
    void readRemoteComputers();

  private:
    QVariantList m_remote;   // remoteComputers
    // What udisks2 knows (fileops-drives.cpp)
    struct UdBlock {
        QString object, device, drive, table, label, fsType, usage;
        QString backing;     // an unlocked drive's file system: the locked block it comes from
        QString cleartext;   // a locked (encrypted) block: its unlocked block, or "" while locked
        bool encrypted = false;
        qint64 size = 0;
        bool system = false, ignore = false, autoMount = false, partition = false, hasTable = false, hasFs = false;
        QStringList mounts;
    };
    struct UdDrive {
        QString object, vendor, model;
        qint64 size = 0;
        bool media = true;
    };
    void refreshUdisks();
    void rebuildDrives();
    QVariantMap findDrive(const QString &key) const;
    QString wholeDiskOf(const QString &drive) const;
    void udCall(const QString &object, const QString &interface, const QString &method, const QVariantList &args,
                std::function<void(const QDBusMessage &)> then, int timeout = 25000);
    void unmountAll(const QString &drive, const QString &name, std::function<void(const QString &)> then);
    void lockAll(const QString &drive, std::function<void()> then);
    void mountObject(const QString &object, std::function<void(const QString &path, const QString &error)> then);
    QList<UdBlock> m_blocks;
    QHash<QString, UdDrive> m_udDrives;
    bool m_udAsking = false;
    QHash<QString, qint64> m_closedSince;   // when an auto-mounted drive was first seen not mounted
    QHash<QString, QString> m_driveBusy;    // drive object -> "opening", "ejecting", "formatting"
    QHash<QString, QString> m_formatName;   // drive object -> its name, while it's being formatted
    QTimer m_udSoon;

    struct UndoStep {
        QString kind, label;
        QList<QPair<QString, QString>> pairs;   // (where it is now, where it was)
        QStringList made;
        QList<QPair<QString, QString>> replaced = {};   // (in the Trash, where it was): put back after the rest
        QHash<QString, QString> from = {};      // what each of those made is a copy of
        bool lost = false;                      // some of what was replaced is gone for good
    };
    QString undoStep(const UndoStep &step);
    QString putBackReplaced(const UndoStep &step);
    void pushUndo(const UndoStep &step);
    QString moveToTrashQuiet(const QStringList &paths);   // (not itself undoable)
    void watchPins();
    QFileSystemWatcher m_pinWatch;
    QFileSystemWatcher m_macWatch;   // /run/zirah-mac, where host.json is replaced
    void readMac();
    bool m_onMac = false, m_macFileVault = false;
    QVariantList m_macFolders;
    bool m_pinsWired = false;   // its signals are connected (once)
    QList<UndoStep> m_undo;
    /** Run a long job (one at a time) with its panel */
    void runJob(const QString &kind, const QString &title, const QString &doneText, std::function<JobResult(JobState *)> work,
                std::function<void(const JobResult &)> after = {});
    QString m_jobDone;   // said when it finishes without a word of its own
    int m_undoSerial = 0;
    void updateJob();
    std::shared_ptr<JobState> m_jobState;
    QString m_jobKind, m_jobTitle;
    QVariantMap m_jobInfo;
    bool takesThings(const QString &dir) const;
    QVariantList m_jobFlying;   // the first few that are copied or moved, as they look
    QTimer m_jobTimer;
    QElapsedTimer m_jobClock;
    QList<QPair<qint64, qint64>> m_jobSamples;   // (ms, bytes done), for the speed
    std::function<void(const JobResult &)> m_jobAfter;
    void putOnClipboard(const QStringList &paths, bool cut);
    // A copy or a move: looked at first for what's there already, then begun
    struct Transfer {
        QStringList sources;
        QString target;
        TransferMode mode = TransferMode::Copy;
        bool cut = false;                       // from the clipboard: it goes back there if it isn't done
        QList<Clash> clashes = {};
    };
    void startJob(const QStringList &sources, const QString &dir, TransferMode mode, bool cut = false);
    void runTransfer(const Transfer &t, const QHash<QString, Answer> &answers, bool ask);
    QVariantMap questionOf(const Transfer &t) const;
    static QVariantMap placeLook(const QString &dir);   // { name, on, kind: home|folder|drive|server }
    static QVariantMap looksOf(const QString &path, bool folder, qint64 size, qint64 time);
    void startNext();
    std::optional<Transfer> m_waiting;          // until answer() or cancelAnswer()
    QList<Transfer> m_next;                     // asked for meanwhile: each begins when the last one ends
    void pollDrives();
    static bool rootIsEncrypted();
    bool m_encrypted = false;
    bool m_busy = false;
    QFutureWatcher<JobResult> m_job;
    QVariantList m_drives;
    QVariantMap m_disk;
    QTimer m_drivePoll;
};
