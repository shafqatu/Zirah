#pragma once
// An app that closed by itself, told from every other ending (for the diary of
// apps in lockers, src/diary). Plain C++, no Qt: the walls' keeper uses it.
//
// Wine prints a line for a program's unhandled exception, but on the program's
// standard error, and that is /dev/null in the walls (a pipe there stops every
// Electron app, see Keeper::start). How a program ended says nothing either: the
// same fault is 5 in an arm64 program and 84 in an x86-64 one, and 5 is also
// what a program may end with on its own. What can be relied on (measured with
// 11.16-0zirah6): for every unhandled exception, a fault in any thread, a stack
// overflow, a fast fail or C++'s, the failing program starts the runtime's
// "winedbg --auto" and waits for it; both are gone within a moment of each
// other. Both come back to the keeper, so it sees their ends, with their names.
// Nothing the app writes is read.
//
// Not seen: an app with a crash handler of its own, or one that asked for no
// message (SEM_NOGPFAULTERRORBOX), or that calls abort(). They just end.
#include <string>
#include <sys/types.h>
#include <vector>

namespace zirahwindows
{
inline constexpr const char *kDebugger = "winedbg";

class CrashWatch
{
  public:
    using ms = long long;
    static constexpr ms kTogether = 1000;   // what ends this soon after the debugger went with the crash
    static constexpr ms kOnce = 10000;      // what else falls over in this time is the same crash

    struct Crash
    {
        bool first = false;   // a program the person started ended with it
        ms from = 0;          // when it began
        ms gone = 0;          // when the program was gone, and its window with it (or the debugger, for another's)
        ms run = 0;           // when the person started the app
    };

    /** A program the person started (not an installer, not the runtime's own). */
    void started(pid_t pid, ms now)
    {
        m_mine.push_back({pid, now, 0});
        if (m_mine.size() > 64) m_mine.erase(m_mine.begin());
        m_lastRun = now;
        m_quietUntil = 0;   // opened again: a new crash is a new one
    }

    /** One of the walls' processes ended; `born` is when it began. */
    void ended(pid_t pid, const std::string &name, ms born, ms now)
    {
        for (Mine &m : m_mine)
            if (m.pid == pid && !m.ended) m.ended = now;
        if (name != kDebugger || m_stopping || now < m_quietUntil) return;
        if (!m_pending) m_from = born;
        else if (born < m_from) m_from = born;
        m_pending = true;
        m_until = now;
    }

    /** Everything is being ended from outside (Stop, signing out, putting back): nothing counts from here on. */
    void stopping()
    {
        m_stopping = true;
        m_pending = false;
    }

    /** True once for each crash, when it's known what went with it. `last`: nothing runs any more. */
    bool due(ms now, bool last, Crash *c)
    {
        if (!m_pending) return false;
        const Mine *mine = nullptr;
        for (const Mine &m : m_mine)
            if (m.ended && m.ended >= m_from && m.ended <= m_until + kTogether) mine = &m;
        if (!mine && !last && now < m_until + kTogether) return false;
        m_pending = false;
        m_quietUntil = now + kOnce;
        *c = {mine != nullptr, m_from, mine ? mine->ended : m_until, mine ? mine->run : m_lastRun};
        return true;
    }

    /** Milliseconds until due() has an answer, or -1. */
    ms wait(ms now) const { return !m_pending ? -1 : m_until + kTogether > now ? m_until + kTogether - now : 0; }

  private:
    struct Mine { pid_t pid; ms run, ended; };
    std::vector<Mine> m_mine;
    bool m_pending = false, m_stopping = false;
    ms m_from = 0, m_until = 0, m_lastRun = 0, m_quietUntil = 0;
};
}
