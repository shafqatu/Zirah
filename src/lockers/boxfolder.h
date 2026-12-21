#pragma once
// A project folder of the person's, open in a running Linux box only while a
// command there needs it (boxanswers.h; built 18 December 2026).
//
// How: the same way a USB device goes in (nsbind.h), without help from root.
// A child of ours joins Podman's user and mount namespaces, clones the folder
// there as a mount that isn't attached anywhere yet, joins the box's mount
// namespace and attaches it at the same path. Nothing in it can become a
// program with more rights (nosuid, nodev).
//
// Its .git goes in read only, unless the box is the one that answers git:
// git runs programs a repository's settings name, and Zirah's own git (and
// the prompt in Terminal) would run those outside the box.
//
// Who still needs it: each command holds a shared lock on the folder's record
// ($XDG_RUNTIME_DIR/zirah-lockers/open/BOX/HASH.json). The kernel drops the
// lock when its holder ends, also if it's killed, and whoever finds a record
// nobody holds takes the folder out (tidy()). The record has the mount's ID,
// so it's found again where a box has moved a folder above it. The empty
// folders it made in the box's home to have a place for it go too.
#include <QHash>
#include <QString>
#include <QStringList>
#include <sys/types.h>

namespace lockers
{
class BoxFolders
{
  public:
    BoxFolders(const QString &box, pid_t boxPid, const QString &boxHome);
    ~BoxFolders();
    BoxFolders(const BoxFolders &) = delete;

    enum Result { In, Already, Failed };   // Already: one the box was given when it was made
    /** `what` is the command it's for, to show in Lockers. `folder` must be one answers::allowed() lets in, as the kernel knows it. */
    Result open(const QString &folder, bool gitToo, const QString &what, QString *error);
    /** Gives up what this holds and takes out what nobody needs any more. */
    void close();
    /** The locks this holds, for the program that keeps them (they go with it). */
    QList<int> holds() const { return m_holds; }
    /** Was the last Already folder only for reading there? */
    bool readOnly() const { return m_readOnly; }

    /** Folders open in a box now, and the last command each was opened for (Lockers shows them). */
    static QHash<QString, QString> openNow(const QString &box);

  private:
    void tidy();
    QString m_box, m_home, m_dir;
    pid_t m_pid, m_conmon = 0;
    QList<int> m_holds;
    bool m_readOnly = false;
};
}
