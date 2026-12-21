#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Making a removed file unreadable, where it lies: its own blocks are written
// over (random bytes, down to the disk), read back past the memory's copy to
// see that they hold them, and only then does the name go. The kernel wipes a
// name from its folder as it's removed; the journal's copies of names and the
// empty space are the sweep's (zirah-travel-sweep, as root).
//
// What it can't promise is written in ../CONTRACT.md: an SSD keeps spare
// blocks of its own that no program can write to.
#include "files.h"

#include <QHash>
#include <QList>
#include <QPair>

namespace travel
{
struct EraseStats
{
    qint64 files = 0, bytes = 0;
    qint64 moved = 0;                 // written over, but the file system put the new bytes elsewhere (not ext4)
    qint64 sharedElsewhere = 0;       // another name outside the packed folders: only this name went
    QList<WalkProblem> problems;
};

/** Files a program still has open for writing (a lease says so), or at all with `reading`. */
bool inUse(int fd, bool reading);

/**
 * Write over and remove everything under `path` (a folder, a file, a link),
 * and the folder itself. Safe to run again at any point: what's left is done.
 * `progress` gets bytes as they're written; `stop` ends it between files.
 */
bool eraseTree(const QByteArray &path, EraseStats *stats, const std::function<void(qint64)> &progress = {}, const std::function<bool()> &stop = {});

/** One file: written over, checked, removed. `others`: its names that stay elsewhere, then it's only unlinked. */
bool eraseFile(int folder, const QByteArray &name, EraseStats *stats, bool linkedElsewhere, const std::function<void(qint64)> &progress = {});
}
