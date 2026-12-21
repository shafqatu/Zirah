// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Other apps' downloads, for Zirah Downloads (src/downloads/otherapps.*).
//
// Apps in a Linux box (the Debian apps box, the Fedora box, a box made in
// Lockers) and store apps (Flatpak) write as the person's own account, so a
// file says nothing about who wrote it; only the writing process's cgroup
// does (libpod-<id>.scope, app-flatpak-<id>-<n>.scope). This watches each
// signed-in person's Downloads folder (the files in it, not in folders below)
// with fanotify, by names and file handles, never contents: a file made
// (FAN_CREATE), written and closed (FAN_CLOSE_WRITE), renamed (FAN_RENAME)
// or deleted (FAN_DELETE). A new file's writer is named when it's made, while
// it surely runs (identity.cpp). Files anything else makes (Files copying,
// Paint saving, Firefox, the terminal) are forgotten at once.
//
// A walled app's file that grows past the person's "big" size (Downloads'
// settings: the size Firefox hands over at, 20 MB) is told to Downloads as a
// small note in /run/zirah-downloads/<uid>/, a folder only that person can
// read: "start" (it passed the size while being written), "done" (written
// and closed), "moved" (renamed in Downloads, as browsers do when they
// finish) and "gone" (deleted or moved away). The systemd user unit
// zirah-downloads-others.path starts Downloads when a note is there. Nothing
// is opened into the box or the app: the notes are outside their walls, and
// the app still does its own transfer.
#include "identity.h"

#include <QByteArray>
#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QTimer>

class QSocketNotifier;

class DownloadWatch : public QObject
{
    Q_OBJECT
public:
    explicit DownloadWatch(QObject *parent = nullptr);
    ~DownloadWatch() override;
    /** Starts watching; false when the kernel can't (nothing else changes). */
    bool start();

private:
    struct Folder {
        QString path;
        QByteArray handle;            // the folder's file handle, as events name it
        int fd = -1;                  // the folder (its mark, and its file system for handles)
        qint64 big = 20 * 1000 * 1000;
    };
    struct File {
        uint uid = 0;
        QString path;
        int fd = -1;                  // O_PATH: its size, whatever it's called now
        quint64 dev = 0, ino = 0;
        QJsonObject who;              // the app that made it
        qint64 made = 0;              // ms since the epoch
        qint64 closed = 0;            // written and closed (renames still follow for a moment)
        bool told = false;            // Downloads was told about it
    };
    struct Event {
        quint64 mask = 0;
        uint pid = 0;
        QByteArray file, dir, oldDir, newDir;   // file handles
        QString name, oldName, newName;
    };
    void refreshPeople();
    bool watch(uint uid);
    void forget(uint uid);
    void readEvents();
    void handle(const Event &e);
    void created(const Event &e);
    void renamed(const Event &e);
    void closed(const Event &e);
    void candidate(uint uid, const QByteArray &file, const QString &name, uint pid);
    void drop(QHash<QByteArray, File>::iterator it);
    void poll();
    bool folderOf(const QByteArray &handle, uint *uid) const;
    QJsonObject writer(uint pid, uint uid);
    void tell(const File &f, const QString &event, qint64 size);
    static QString downloadsOf(uint uid);
    static qint64 bigFor(uint uid);

    int m_fd = -1;
    QSocketNotifier *m_notifier = nullptr;
    QFileSystemWatcher m_people;              // /run/user: who is signed in
    QHash<uint, Folder> m_folders;            // uid → their Downloads
    QHash<uint, int> m_tries;                 // uid → looks for a Downloads not made yet
    QHash<QByteArray, File> m_files;          // a walled app's file (its handle) → what's known
    QTimer m_poll;
    Identities m_ids;
    quint64 m_events = 0, m_looked = 0, m_told = 0;   // what it cost, for the log
};
