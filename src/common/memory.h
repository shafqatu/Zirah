// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
/*  The computer's memory, counted one way everywhere: Task Manager, the top
    bar's meters and Control Panel (20 Dec 2026: a 32 GB laptop said 33 GB in
    one and 31 GB in the other, and the parts added up to more than the whole).

    - Sizes are written as memory is sold: 1 GB is 1024 × 1024 × 1024 bytes.
      (Disks and files stay at 1000 × 1000 × 1000, as disks are sold.)
    - installed: what's in the computer. The kernel never sees all of it as
      usable: the firmware, the graphics chip and the kernel itself set some
      aside at start-up ("MemTotal" is what's left: total).
    - used + cached + free = total. "used" is what programs and the kernel
      hold; "cached" is files kept ready, given back when needed. MemAvailable
      is the kernel's own guess at what a new program could get. It keeps a
      reserve back (about 1% on a big computer), so total − available counts
      memory nobody uses.  */
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QLocale>
#include <QString>
#include <QtGlobal>

namespace ferrix
{
struct Memory
{
    // in bytes
    qint64 total = 0, used = 0, cached = 0, free = 0, available = 0, installed = 0;
    qint64 swapTotal = 0, swapUsed = 0, committed = 0;
    double percent() const { return total > 0 ? qBound(0.0, 100.0 * double(used) / double(total), 100.0) : 0; }
    qint64 setAside() const { return qMax<qint64>(0, installed - total); }
};

/** What's in the computer, from the blocks the kernel found (bytes; 0 when it doesn't say). */
inline qint64 memoryBlocks(const QString &root = QStringLiteral("/sys/devices/system/memory"))
{
    QFile size(root + QStringLiteral("/block_size_bytes"));
    if (!size.open(QIODevice::ReadOnly)) return 0;
    bool ok = false;
    const qint64 each = size.readAll().trimmed().toLongLong(&ok, 16);
    if (!ok || each <= 0) return 0;
    qint64 n = 0;
    const QStringList blocks = QDir(root).entryList({QStringLiteral("memory*")}, QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &b : blocks) {
        QFile on(root + u'/' + b + QStringLiteral("/online"));
        if (on.open(QIODevice::ReadOnly) && on.readAll().trimmed() == "1") ++n;
    }
    return n * each;
}

/** /proc/meminfo's text worked out; blocks is memoryBlocks() (0: not known). */
inline Memory readMemory(const QByteArray &meminfo, qint64 blocks)
{
    Memory m;
    qint64 buffers = 0, pages = 0, slab = 0, shared = 0, swapFree = 0;
    const QList<QByteArray> lines = meminfo.split('\n');
    for (const QByteArray &line : lines) {
        const int colon = line.indexOf(':');
        if (colon < 0) continue;
        const QByteArray name = line.left(colon);
        const qint64 v = line.mid(colon + 1).trimmed().split(' ').value(0).toLongLong() * 1024;
        if (name == "MemTotal") m.total = v;
        else if (name == "MemFree") m.free = v;
        else if (name == "MemAvailable") m.available = v;
        else if (name == "Buffers") buffers = v;
        else if (name == "Cached") pages = v;
        else if (name == "SReclaimable") slab = v;
        else if (name == "Shmem") shared = v;             // counted in Cached, but nobody can drop it
        else if (name == "SwapTotal") m.swapTotal = v;
        else if (name == "SwapFree") swapFree = v;
        else if (name == "Committed_AS") m.committed = v;
    }
    m.free = qMin(m.free, m.total);
    m.cached = qBound<qint64>(0, pages + buffers + slab - shared, m.total - m.free);
    m.used = m.total - m.free - m.cached;
    m.swapUsed = qMax<qint64>(0, m.swapTotal - swapFree);
    // Blocks are whole (128 MB or more), so a computer with a hole in one can be a little
    // over: to the nearest half GB from 4 GB on. Anything implausible: the kernel's own total.
    constexpr qint64 half = 512LL * 1024 * 1024;
    qint64 in = blocks;
    if (in >= 8 * half) in = (in + half / 2) / half * half;
    m.installed = in >= m.total && in <= m.total + qMax<qint64>(4 * half, m.total / 4) ? in : m.total;
    return m;
}

/** The memory as it is now. */
inline Memory memoryNow()
{
    static const qint64 blocks = memoryBlocks();       // memory isn't added while the computer runs
    QFile f(QStringLiteral("/proc/meminfo"));
    // /proc files report a size of 0, so read them whole
    return readMemory(f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(), blocks);
}

/** "1.8 GB", "32 GB", "317 MB": memory as it's sold (1024s); "4 GB" only when it's exactly that. */
inline QString memorySize(qint64 bytes)
{
    constexpr double kB = 1024, MB = 1024 * kB, GB = 1024 * MB;
    const QLocale here;
    const double b = double(qMax<qint64>(0, bytes));
    if (b >= 999.5 * MB) {
        const double g = b / GB;
        return here.toString(g, 'f', g >= 9.95 || bytes % qint64(GB) == 0 ? 0 : 1) + QStringLiteral(" GB");
    }
    if (b >= 999.5 * kB) {
        const double m = b / MB;
        return here.toString(m, 'f', m < 9.95 ? 1 : 0) + QStringLiteral(" MB");
    }
    return here.toString(qRound(b / kB)) + QStringLiteral(" kB");
}
}
