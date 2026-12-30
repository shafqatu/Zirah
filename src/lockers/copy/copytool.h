#pragma once
// zirah-lockers-copy: Lockers' copies of Linux boxes, containers, projects
// and virtual machines, in Zirah Backup (13 December 2026). Started as
//   zirah-lockers backup [NAME…]       copy these lockers now (by the Jobs
//                                       job "Back up lockers", or Back up now)
//   zirah-lockers copies [--json]      the copies, per locker
//   zirah-lockers copy-settings NAME COPY
//                                       what a copy holds (its settings.json)
//   zirah-lockers restore NAME COPY [--as NEW | --in-place]
//                                       put a copy back: beside the locker (a
//                                       new name, the default), or in its place
// (zirah-lockers, Lockers' window, hands these to this program.)
//
// Everything goes through `zirah-backup locker …` (src/backup/main.cpp),
// the one program the backup's password is given to; restic never sees a
// command or file of this program's choosing.
//
// How each kind is copied (copy.cpp) and put back (putback.cpp):
//   box        system  podman export (while it runs; waits while apt or dnf
//                      installs), into the backup as it's read
//              home    ~/Linux files/NAME and its app icons
//   container  data    each saved data (podman volume export), paused for
//                      the few seconds that takes (or running, or stopped
//                      and started: per container, in Lockers)
//              image   only if it was built here (or asked for): podman save;
//                      others come back from their registry by digest
//              system  its changes outside saved data, if asked for
//   project    files   its folder (the compose file and what's beside it)
//              data    its saved data, its containers paused
//   vm         files   its folder; a running VM's without its disk
//              disk    a running VM's disk, read from a still picture QEMU
//                      holds while the VM carries on (fleecing, over NBD),
//                      the system inside asked to finish writing first
//   every one  settings  settings.json, last: what it is and where each part is
#include <QByteArray>
#include <QJsonObject>
#include <QProcess>
#include <QString>
#include <QStringList>

#include <functional>

namespace lockers::copytool
{
struct Ran
{
    int code = -1;
    QByteArray out, err;
    QString lastError() const;
};
Ran run(const QString &program, const QStringList &args, int waitMs = 600000, const QByteArray &input = {});
// `podman start NAME` in a unit of its own (zirah-locker-start): this tool runs as a
// unit that ends, and the box's network would end with it
Ran startLocker(const QString &name);

QString home();
QString stateFile();      // ~/.local/state/zirah/lockers-copies.json
QString settingsFile();   // ~/.config/zirah/lockers/copies.json (per locker: how, image, changes, leaveOut)
QString progressFile();   // $XDG_RUNTIME_DIR/zirah-lockers/copy-progress.json
QJsonObject readJson(const QString &path);
bool writeJson(const QString &path, const QJsonObject &o);

// A line for the log (the job's history keeps the last few; the whole run is
// in ~/.local/state/zirah/lockers-copies.log): "02:03:02  postgres  paused 3 s…"
void say(const QString &locker, const QString &text);
QString sizeWords(qint64 bytes);
QString secondsWords(qint64 secs);

// What's happening now, for Lockers' window (written at most once a second)
struct Progress
{
    QJsonObject o;
    void set(const QString &key, const QJsonValue &v) { o.insert(key, v); }
    void write(bool force = false);
    void clear();
};
Progress &progress();

// zirah-backup locker put …, fed from this program (or a folder's paths)
class Upload
{
public:
    Upload(const QString &locker, const QString &part, const QString &copy, const QString &kind);
    ~Upload();
    bool startStdin(const QString &file);
    bool startPaths(const QStringList &paths, const QStringList &excludes);
    bool write(const char *data, qint64 length);
    bool write(const QByteArray &data) { return write(data.constData(), data.size()); }
    // Pass a program's output on (false when it fails: nothing is kept)
    bool relay(QProcess &producer, const std::function<void(qint64)> &read = {});
    bool finish();     // the part is kept: its snapshot id, sizes
    void abort();      // nothing is kept (restic stops without a snapshot)
    QString snapshot() const { return m_snapshot; }
    qint64 added() const { return m_added; }
    qint64 bytes() const { return m_bytes; }
    QString why() const { return m_why; }
    int code() const { return m_code; }

private:
    void pump();
    QProcess m_p;
    QString m_locker, m_part, m_copy, m_kind, m_snapshot, m_why;
    QByteArray m_buffer;
    qint64 m_added = 0, m_bytes = 0, m_done = 0;
    int m_code = -1;
};

// zirah-backup's exit codes (src/backup/backupcore.h)
enum BackupCode { DriveMissing = 20, NotSetUp = 21, NoPassword = 22, NoRestic = 23 };

// Container and box names, VM names
bool validName(const QString &name);

// Backing up (copy.cpp)
int backupMain(const QStringList &args);
int copiesMain(const QStringList &args);
int settingsMain(const QStringList &args);
// Putting back (putback.cpp)
int restoreMain(const QStringList &args);
}
