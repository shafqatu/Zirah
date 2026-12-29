// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// How fast a model is on this computer (0.9.12, 29 Dec 2026: Muse Glimmer
// 1.5 30B on the Acer's processor read 6 pieces a second; choosing what to do
// took over two minutes, then its answer was cut off after two minutes of
// reading because llama-server's progress report counted as its first word).
// Measured as the engine reads a question (llama-server's prompt_progress)
// and as it writes (the timings of its last chunk), remembered per model and
// per unit (processor or graphics chip) in state.json ("speeds"), and what
// follows from it: how long the engine may stay quiet while it reads,
// whether there's time to choose what to do first, and about how long an
// answer takes here. Header-only, so the tests reach it.
#include <QJsonObject>
#include <QString>
#include <QtGlobal>

#include <cmath>

namespace aipace {

// The engine units' --batch-size: llama-server reports its progress after
// each batch it reads (and can stop, or hear that the asker left, only then)
constexpr int kBatch = 512;
constexpr double kAnswerPieces = 300;     // a usual answer's length, in pieces
constexpr double kChosenPieces = 40;      // what choosing what to do writes
constexpr int kSlowSecs = 90;             // longer than this: Ask says the model is slow here
constexpr int kChooseSecs = 45;           // choosing first takes longer than this: it's left out

// Pieces read a second, from one progress report: those read for this
// question (not those kept from the last) over the time it has taken; 0 with
// too little to tell
inline double readSpeed(int processed, int cache, qint64 ms)
{
    const int n = processed - qMax(0, cache);
    if (n < 64 || ms < 500) return 0;
    return n * 1000.0 / double(ms);
}

// How long the engine may stay quiet while it reads: four batches' time at
// the pace seen, from two minutes to half an hour; ten minutes while the pace
// isn't known (a long question on a slow processor)
inline int readingLimitMs(double readTps)
{
    if (readTps <= 0) return 10 * 60 * 1000;
    const double ms = 4.0 * kBatch / readTps * 1000.0;
    return int(qBound(2.0 * 60 * 1000, ms, 30.0 * 60 * 1000));
}

// A question's length in pieces, roughly, from its characters: about 3.5 a
// piece in English, fewer in other scripts, so it errs on the long side
inline int piecesOf(qint64 chars) { return int(std::ceil(double(qMax<qint64>(0, chars)) / 3.5)); }

struct Speed {
    double read = 0, write = 0;     // pieces a second
    bool known() const { return read > 0; }
};
inline QString key(const QString &model, bool gpu) { return model + (gpu ? QStringLiteral("|gpu") : QStringLiteral("|cpu")); }
inline Speed speedOf(const QJsonObject &speeds, const QString &k)
{
    const QJsonObject o = speeds.value(k).toObject();
    return {o.value(QLatin1String("read")).toDouble(), o.value(QLatin1String("write")).toDouble()};
}

// Seconds for a step that reads `pieces` and writes `out`; writing not
// measured yet: a third of the reading pace, as on a processor. 0: not known.
inline double secsFor(const Speed &s, double pieces, double out)
{
    if (!s.known()) return 0;
    const double write = s.write > 0 ? s.write : s.read / 3;
    return qMax(0.0, pieces) / s.read + qMax(0.0, out) / write;
}

// Whether the person is told it's slow: the whole wait (so far and still to
// come) past kSlowSecs. The minutes said are those still to come, rounded up.
inline int slowMinutes(double soFarSecs, double toComeSecs)
{
    if (toComeSecs <= 0 || soFarSecs + toComeSecs < kSlowSecs) return 0;
    return qMax(1, int(std::ceil(toComeSecs / 60)));
}

// Too slow to choose what to do first: the answer comes without it (and
// says nothing was done, as when choosing takes over two minutes)
inline bool tooSlowToChoose(const Speed &s, double pieces)
{
    return s.known() && secsFor(s, pieces, kChosenPieces) > kChooseSecs;
}

} // namespace aipace
