// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// When the desktop is started again after it stopped, and when no more
// (zirah-desktop-keeper, keeper.cpp). Plain C++, for its tests too.
#include <vector>

namespace zirahkeeper
{
class Rules
{
  public:
    using ms = long long;
    static constexpr ms kWhile = 5 * 60 * 1000;   // stops further apart than this have nothing to do with each other
    static constexpr int kTries = 3;              // this many starts again in that time; the next stop is the last

    /** It stopped at `now`: milliseconds until it's started again, or -1 to leave it and tell the person. */
    ms stopped(ms now)
    {
        std::erase_if(m_stops, [now](ms at) { return now - at > kWhile; });
        m_stops.push_back(now);
        switch (m_stops.size()) {
        case 1: return 500;      // (a moment, to see whether the whole session is ending)
        case 2: return 2000;
        case 3: return 5000;
        default: return -1;
        }
    }

    /** The last try is drawn without the graphics chip: its driver is what often stops a desktop again and again. */
    bool plainly() const { return m_stops.size() == kTries; }

    /** The person asked for it: from the beginning. */
    void again() { m_stops.clear(); }

  private:
    std::vector<ms> m_stops;
};
}
