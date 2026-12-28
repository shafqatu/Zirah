#pragma once
// How much of the computer's memory the professor's AI may use (0.9.11; the
// user, 28 Dec 2026: "currently the AI model only get half of the RAM in the
// system, I want the user to select how much they want to give up"; board
// AIMemory, way A: a slider in Control Panel › Professor).
//
// The person picks an amount, or leaves it on Automatic: today's rule, half
// the memory and 1 GB, so nothing changes until someone moves it. A model
// fits when it needs at most that much (or fits a graphics card's own
// memory, as before). The amount is the engine's ceiling: past it the kernel
// stops the engine, never the person's apps.
//
//   least    1 GB
//   most     everything but 2.5 GB, which Zirah keeps for itself (never less
//            than Automatic, so small computers keep what they have today)
//   warn     past ¾ of the memory (or past Automatic, whichever is more) the
//            bar turns amber and an administrator's password is asked
//   steps    0.5 GB
//
// Pure functions, for zirah-aid and its tests (tst_ai.cpp).
#include <QtGlobal>

#include <cmath>

namespace memshare {

constexpr double kLeast = 1.0;     // GB
constexpr double kKeep = 2.5;      // GB Zirah always keeps
constexpr double kStep = 0.5;      // GB
constexpr double kWarn = 0.75;     // of the memory

// Automatic: half the memory and 1 GB (the rule before 0.9.11)
inline double autoGB(double mem) { return mem / 2 + 1; }

// The most the person may give: everything but what Zirah keeps, on a step
inline double mostGB(double mem)
{
    const double most = std::floor((mem - kKeep) / kStep + 1e-9) * kStep;
    return qMax(qMax(most, kLeast), autoGB(mem));
}

// Past this an administrator's password is asked (and the bar is amber)
inline double warnGB(double mem) { return qMax(mem * kWarn, autoGB(mem)); }

// A chosen amount as it's kept: on a step, between least and most; 0 is Automatic
inline double tidy(double gb, double mem)
{
    if (!(gb > 0)) return 0;
    const double stepped = std::round(gb / kStep) * kStep;
    return qBound(kLeast, stepped, mostGB(mem));
}

// What the AI may use now: the chosen amount, or Automatic
inline double shareGB(double mem, double chosen)
{
    const double c = tidy(chosen, mem);
    return c > 0 ? c : autoGB(mem);
}

// Whether a chosen amount needs an administrator
inline bool needsAdmin(double gb, double mem) { return tidy(gb, mem) > warnGB(mem) + 1e-9; }

// The engine's ceiling and context for a model on the processor. Automatic
// keeps the rule before 0.9.11: the model's need and room for its context
// (1.5 GB for 8,192 pieces). A chosen amount is a promise: the ceiling never
// goes past it, and when the model's need and its context don't both fit,
// the context gets shorter (to 4,096 pieces at the least: room for a
// question after the instructions and the answer) instead of the engine
// running out of memory.
struct Limits {
    double ceilingGB = 0;
    int ctx = 8192;
};
inline double contextGB(int ctx) { return 1.5 * ctx / 8192.0; }
inline Limits limits(double need, int ctx, double mem, double chosen)
{
    Limits l{need + contextGB(ctx), ctx};
    const double c = tidy(chosen, mem);
    if (c > 0 && l.ceilingGB > c) {
        constexpr int least = 4096;
        const int fit = int(std::floor((c - need) / 1.5 * 8192 / 1024)) * 1024;
        l.ctx = qBound(qMin(least, ctx), fit, ctx);
        l.ceilingGB = qMin(need + contextGB(l.ctx), c);
    }
    // Never more than the computer has less 1 GB
    if (mem > 2) l.ceilingGB = qMin(l.ceilingGB, mem - 1);
    return l;
}

} // namespace memshare
