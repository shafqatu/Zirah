// SPDX-License-Identifier: GPL-3.0-or-later
#include "memtest.h"

#include <QElapsedTimer>
#include <QFile>
#include <QList>

#include <sys/mman.h>

namespace doctor::memtest
{
namespace
{
qint64 meminfo(const char *key)
{
    QFile f(QStringLiteral("/proc/meminfo"));
    if (!f.open(QIODevice::ReadOnly)) return 0;
    const QByteArray want = QByteArray(key) + ':';
    for (const QByteArray &line : f.readAll().split('\n')) {
        if (!line.startsWith(want)) continue;
        const QList<QByteArray> parts = line.mid(want.size()).simplified().split(' ');
        return parts.value(0).toLongLong() * 1024;   // kB
    }
    return 0;
}

// kind 0: the value everywhere; 1: the value, then its inverse, word by word;
// 2: each word's index XOR the value; 3: random numbers from the value as seed
struct Step
{
    int kind;
    quint64 value;
};

QList<Step> steps()
{
    QList<Step> s{{0, 0}, {0, ~0ULL}, {1, 0x5555555555555555ULL}, {1, 0xAAAAAAAAAAAAAAAAULL}, {2, 0}, {2, ~0ULL},
                  {3, 0x9E3779B97F4A7C15ULL}, {3, 0xD1B54A32D192ED03ULL}};
    for (int k = 0; k < 8; ++k) {
        const quint64 one = 0x0101010101010101ULL << k;
        s.append({0, one});
        s.append({0, ~one});
    }
    return s;
}

inline quint64 next(quint64 &x)
{
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    return x;
}

inline quint64 valueAt(const Step &s, qint64 i, quint64 &rng)
{
    switch (s.kind) {
    case 0: return s.value;
    case 1: return (i & 1) ? ~s.value : s.value;
    case 2: return quint64(i) ^ s.value;
    default: return next(rng);
    }
}
}

qint64 available() { return meminfo("MemAvailable"); }
qint64 total() { return meminfo("MemTotal"); }

qint64 sizeFor(qint64 availableBytes, qint64 most)
{
    constexpr qint64 least = 64LL << 20;
    qint64 n = qMin(most, availableBytes / 4);
    n -= n % (1LL << 20);
    return n >= least ? n : 0;
}

Result runOn(quint64 *words, qint64 count, int passes, const std::atomic<bool> &stop, const std::function<void(double)> &progress)
{
    Result r;
    r.allocated = words && count > 0;
    r.bytes = count * qint64(sizeof(quint64));
    if (!r.allocated || passes < 1) return r;
    QElapsedTimer clock;
    clock.start();
    volatile quint64 *w = words;   // every write and read happens, in order
    const QList<Step> all = steps();
    const qint64 chunk = 1 << 20;  // words between looks at the stop and the progress
    const double work = double(passes) * all.size() * 2 * double(count);
    double done = 0;
    for (int pass = 0; pass < passes; ++pass) {
        for (const Step &s : all) {
            for (int phase = 0; phase < 2; ++phase) {
                quint64 rng = s.value;
                for (qint64 from = 0; from < count; from += chunk) {
                    if (stop.load(std::memory_order_relaxed)) {
                        r.stopped = true;
                        r.seconds = clock.elapsed() / 1000;
                        return r;
                    }
                    const qint64 to = qMin(count, from + chunk);
                    if (phase == 0) {
                        for (qint64 i = from; i < to; ++i) w[i] = valueAt(s, i, rng);
                    } else {
                        for (qint64 i = from; i < to; ++i) {
                            const quint64 want = valueAt(s, i, rng);
                            if (w[i] != want) {
                                ++r.errors;
                                if (r.firstBad < 0) r.firstBad = i * qint64(sizeof(quint64));
                            }
                        }
                    }
                    done += double(to - from);
                    if (progress) progress(done / work);
                }
            }
        }
        r.passes = pass + 1;
    }
    r.seconds = clock.elapsed() / 1000;
    return r;
}

Result run(qint64 bytes, int passes, const std::atomic<bool> &stop, const std::function<void(double)> &progress)
{
    Result r;
    if (bytes < qint64(sizeof(quint64))) return r;
    void *p = ::mmap(nullptr, size_t(bytes), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_POPULATE, -1, 0);
    if (p == MAP_FAILED) return r;
    // Kept in memory if the system lets a person do that (it often doesn't: the test goes on anyway)
    const bool locked = ::mlock(p, size_t(bytes)) == 0;
    r = runOn(static_cast<quint64 *>(p), bytes / qint64(sizeof(quint64)), passes, stop, progress);
    if (locked) ::munlock(p, size_t(bytes));
    ::munmap(p, size_t(bytes));
    return r;
}
}
