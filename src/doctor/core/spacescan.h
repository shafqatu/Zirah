// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
/*  Space (board DoctorClean, "Space"): what fills the disk that holds the home
    folder, and three piles, never mixed:

      Can go safely   unused container images (podman image prune --all: fetched
                      again when a box needs one), settings left by apps that were
                      removed (~/.var/app/ID of flatpaks no longer installed: held
                      in the Doctor's log 30 days), the Trash (unticked: for good)
      Look first      Linux boxes not opened this month (Lockers decides), AI models
                      not in use (the AI service removes them, with an administrator's
                      password), exact copies (copyfinder.h), downloads not opened for
                      90 days and build folders not touched for 90 days (to the Trash)
      Never touched   documents, picture previews, the browser's cache, the system,
                      boxes used this month

    Left out on purpose: VM snapshots (deleting one frees nothing inside a qcow2
    file) and the system's logs. The update downloads are the updater's own: it
    removes old ones itself (src/updated/smaller.cpp).

    Sizes are what files take on the disk (blocks), hard links once, never across
    into another file system, as Disks counts them (src/diskusage/scanner.cpp).
    Everything here only reads, and takes its input (a folder, a command's output)
    so the tests can give their own.
*/
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <atomic>
#include <functional>

namespace doctor::space
{
constexpr qint64 kDay = 24 * 3600;

/** The file system a folder is on, as statvfs says */
struct Disk
{
    qint64 total = 0, free = 0, used = 0;
    double percent() const { return total > 0 ? double(used) / double(total) : 0; }
};
Disk diskOf(const QString &path);
/** The file system's device number (st_dev), to tell whether two folders share it */
quint64 deviceOf(const QString &path);

/** A folder's size on the disk, hard links once, its own file system only; and the newest change inside */
struct Size
{
    qint64 bytes = 0, files = 0, newest = 0;
};
Size sizeOf(const QString &path, const std::atomic_bool *stop = nullptr);

// ---- the person's files: one walk of the home folder's own folders ----

struct Found
{
    QString path;
    qint64 bytes = 0;
    qint64 touched = 0;     // the last change or opening
    QString kind;           // a download: "file"; a build folder: "node" | "rust" | "build"
};
struct HomeScan
{
    qint64 files = 0;       // bytes of the person's own folders (not hidden ones, not Lockers' data)
    qint64 count = 0;
    QList<Found> downloads; // in Downloads, not changed nor opened since `before`
    QList<Found> builds;    // node_modules / target / build with their project file beside, untouched since `before`
    bool stopped = false;
};
/** Walks `home`'s own folders (not hidden ones, not `skip`), counting their size, and
 *  notes old downloads and old build folders on the way. `seen` is called now and then
 *  with how many things were looked at. */
HomeScan scanHome(const QString &home, const QString &downloads, const QStringList &skip, qint64 before,
                  const std::function<void(qint64)> &seen = {}, const std::atomic_bool *stop = nullptr);
/** A file browsers are still writing (name.part, name.crdownload…): the temporary files' job, not an old download */
bool isPartial(const QString &name);
/** Which build folder this is, by the project file beside it ("node", "rust", "build"), or "" */
QString buildKind(const QString &name, const QSet<QString> &beside);

// ---- Lockers (rootless Podman) ----

struct Images
{
    bool known = false;
    qint64 unusedBytes = 0;   // what podman image prune --all frees
    int unused = 0;
    qint64 imageBytes = 0, containerBytes = 0, volumeBytes = 0;
    qint64 all() const { return imageBytes + containerBytes + volumeBytes; }
};
/** podman system df --format json: a list of {Type, Total, Active, RawSize, RawReclaimable};
 *  also Podman's API shape ({Images:[{Size, Containers}], Containers:[{RWSize}], Volumes:[{Size}]}) */
Images parseSystemDf(const QByteArray &json);

struct Box
{
    QString name, system;
    bool running = false;
    qint64 lastUsed = 0;      // its last start or stop
    qint64 bytes = 0;         // what it changed in its system (what removing it frees for sure)
};
/** podman ps --all --size --filter label=org.zirah.box=1 --format json */
QList<Box> parseBoxes(const QByteArray &json);
/** Not running, and not started nor stopped since `since` */
bool boxIsOld(const Box &b, qint64 since);

// ---- apps ----

/** flatpak list --app --columns=application: one id a line */
QSet<QString> parseFlatpakList(const QByteArray &out);

struct Leftover
{
    QString id, name, path;
    qint64 bytes = 0;
};
/** ~/.var/app/ID of apps no longer installed: neither in `installed` nor with a folder in
 *  any of `appRoots` (…/flatpak/app). A folder changed in the last two days is left: something still writes there. */
QList<Leftover> findLeftovers(const QString &varApp, const QSet<QString> &installed, const QStringList &appRoots, qint64 now);
/** "org.example.PadTool" → "Pad Tool" */
QString nameFromId(const QString &id);

// ---- the Trash ----

struct Trash
{
    qint64 bytes = 0;
    int count = 0;
    qint64 oldest = 0;        // when the oldest thing went in (its .trashinfo), 0 when unknown
};
/** The Trash folder (~/.local/share/Trash): its files/ and info/ */
Trash readTrash(const QString &trashDir);
/** Empties it for good. Returns false when something stayed. */
bool emptyTrash(const QString &trashDir, QString *why = nullptr);

// ---- AI models ----

struct Model
{
    QString id, name, since;
    qint64 bytes = 0;
};
/** org.zirah.AI1.Status(): the models that are on the computer but not the one in use */
QList<Model> idleModels(const QByteArray &statusJson);

// ---- the bar ----

/** [{ name, bytes, share, kind }] for system | apps | files | lockers | cango, then other (the rest of what's used).
 *  `parts` are (kind, bytes) with what can go already taken out of each. */
QVariantList segments(const Disk &disk, const QList<QPair<QString, qint64>> &parts);
/** The disk's maker and model ("Kestrel NVMe"), from mountinfo and /sys; "" when it can't be told */
QString diskModel(const QString &path, const QString &root = QString());
}
