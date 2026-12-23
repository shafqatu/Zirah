// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
/*  The memory test of the repair shop's Hardware page (Lend it safely, the
    Repair shop preset): a few hundred MB the system gives a program, written
    with patterns and read back, without root. It tests the memory under those
    pages only, not every chip, and the page says so in as many words.

    A pass is every step once; a step writes the whole block, then reads it
    back: all zeros, all ones, alternating 01/10, each word's own address (and
    its inverse), two runs of random numbers, and a one-bit-per-byte pattern
    moved through the eight bit places (and its inverse).
*/
#include <QtGlobal>

#include <atomic>
#include <functional>

namespace doctor::memtest
{
struct Result
{
    bool allocated = false;   // the system gave the memory
    qint64 bytes = 0;         // tested
    int passes = 0;           // whole passes done
    qint64 errors = 0;        // 64-bit words that came back wrong
    qint64 firstBad = -1;     // the first wrong word, its offset in bytes
    qint64 seconds = 0;
    bool stopped = false;
};

/** /proc/meminfo's MemAvailable and MemTotal, in bytes (0 when unknown) */
qint64 available();
qint64 total();
/** How much to test: a quarter of what's available, at most `most`, at least 64 MB; 0 when there isn't that much. */
qint64 sizeFor(qint64 availableBytes, qint64 most = 512LL << 20);

/** Allocates `bytes` and runs `passes` passes over it; progress (0–1) now and then; ends early when `stop` is set. */
Result run(qint64 bytes, int passes, const std::atomic<bool> &stop, const std::function<void(double)> &progress = {});
/** The same over words someone else holds (tests). */
Result runOn(quint64 *words, qint64 count, int passes, const std::atomic<bool> &stop, const std::function<void(double)> &progress = {});
}
