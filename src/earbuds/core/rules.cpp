#include "rules.h"

#include <algorithm>

namespace earbuds
{
WearRule::Do WearRule::worn(int now, bool headset, bool playing, bool wanted)
{
    const int was = m_now;
    m_now = now;
    if (was < 0 || now == was) return Nothing;
    if (!wanted) { m_paused = m_left = false; return Nothing; }
    if (now < was) {
        const bool none = now == 0;
        if (none) {
            // Both out: whatever was paused stays so
            const bool act = playing || m_paused;
            m_paused = headset && playing;        // a headset taken off and put on again goes on
            m_before = headset ? was : 0;
            m_left = true;
            m_expect = playing;
            return act ? PauseAndLeave : Nothing;
        }
        if (!playing) return Nothing;
        m_paused = m_expect = true;
        m_before = was;
        return Pause;
    }
    // One more is in
    if (m_left) {
        m_left = false;
        if (headset && m_paused) { m_paused = false; m_expect = true; return Resume; }
        return Return;
    }
    if (m_paused && now >= m_before) {
        m_paused = false;
        m_expect = true;
        return Resume;
    }
    return Nothing;
}

void WearRule::playingChanged(bool)
{
    // The change this rule just asked for comes back once; any other is the person's
    if (m_expect) { m_expect = false; return; }
    m_paused = false;
}

bool LowRule::level(int lowest, bool charging, bool busy)
{
    if (lowest < 0) return false;
    if (charging || lowest >= kAgain) { m_warned = false; return false; }
    if (m_warned || lowest > kLow || busy) return false;
    m_warned = true;
    return true;
}

LidRule::Do LidRule::seen(bool open, bool known, int count, bool connected, bool bySelf, bool busyElsewhere, int64_t now)
{
    if (!known) return Nothing;
    const bool fresh = now - m_last > 60000 || count != m_count;     // a lid opened while nobody listened counts as opening
    m_last = now;
    if (!open) {
        const bool was = m_open;
        m_open = false;
        m_quiet = false;
        m_count = count;
        return was ? Hide : Nothing;
    }
    if (m_open && !fresh) return Nothing;
    m_open = true;
    m_count = count;
    if (fresh) m_quiet = false;
    if (connected || m_quiet || busyElsewhere) return Nothing;
    return bySelf ? Connect : Card;
}
}
