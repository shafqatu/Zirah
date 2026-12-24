// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
/*  Exact copies (board DoctorClean, "Duplicates"; pick P4: exact copies only in
    0.9.7, photos that only look alike later). The same bytes in different places.

    Only the person's own files under home, at least 1 MB: no hidden folders (so
    none of ~/.cache, ~/.local, ~/.var), none of Lockers' data (~/Linux files,
    ~/Virtual machines), nothing on another file system. Symbolic links are
    skipped; hard links are one file in two names, so they are not copies.

    Step by step, each one only on what the last one left:
      1. the same size
      2. the same fingerprint of the first and last 64 KB
      3. the same SHA-256 of the whole file
      4. every byte the same, compared side by side: only then "exact"
    Reading is gentle (idle disk priority on Linux, a nicer processor priority,
    the page cache told to let go) and leaves the files' "last opened" times as
    they were (O_NOATIME), so Space's "not opened for 90 days" stays true.

    One of each group is kept: the one in Pictures; else one that isn't in
    Downloads or on the Desktop (where you filed it); else the oldest.
*/
#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>

namespace doctor::copies
{
constexpr qint64 kLeast = 1000 * 1000;     // 1 MB
constexpr qint64 kEdge = 64 * 1024;

struct File
{
    QString path;
    qint64 size = 0;
    qint64 mtime = 0;
    quint64 dev = 0, ino = 0;
};
struct Group
{
    qint64 size = 0;          // each copy's
    QList<File> files;        // two or more, the same bytes
    int keep = 0;             // which one stays
    qint64 spare() const { return size * (files.size() - 1); }
};

/** How far it is: stage 0 looking (done = files seen, total 0), 1 comparing (done of total) */
using Progress = std::function<void(int stage, qint64 done, qint64 total)>;

/** The files worth comparing under `home` (at least `least` bytes), not in `skip` */
QList<File> candidates(const QString &home, const QStringList &skip, qint64 least = kLeast,
                       const Progress &progress = {}, const std::atomic_bool *stop = nullptr);
/** How many were left after each step (the Copies page draws them) */
struct Counts
{
    qint64 looked = 0, sameSize = 0, sameEdges = 0, sameHash = 0, exact = 0;
};
/** The copies among `files`, the biggest waste first */
QList<Group> findCopies(const QList<File> &files, const QString &home, const Progress &progress = {},
                        const std::atomic_bool *stop = nullptr, Counts *counts = nullptr);

/** The fingerprint of a file's first and last 64 KB (and its size); empty when it can't be read */
QByteArray edgesHash(const QString &path, qint64 size);
/** SHA-256 of the whole file; empty when it can't be read or was stopped */
QByteArray fullHash(const QString &path, const std::atomic_bool *stop = nullptr);
/** Every byte the same */
bool sameBytes(const QString &a, const QString &b, const std::atomic_bool *stop = nullptr);
/** Which copy stays (index into g.files) */
int keepOf(const Group &g, const QString &home);

/** For the reading thread: idle disk priority and a nicer processor priority while it lives (Linux) */
class Gentle
{
public:
    Gentle();
    ~Gentle();
    Gentle(const Gentle &) = delete;
    Gentle &operator=(const Gentle &) = delete;

private:
    int m_ioprio = -1, m_nice = 0;
    bool m_niced = false;
};
}
