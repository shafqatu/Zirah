#pragma once
// What Zirah does by itself: pausing when a bud comes out, the one warning
// when they run low, when the case's card shows, and when to try connecting.
// Plain logic with the time handed in, so the tests can play every case.
#include "state.h"

namespace earbuds
{
/** A bud comes out: pause. Back in: go on, but only what this paused. */
class WearRule
{
  public:
    enum Do { Nothing, Pause, PauseAndLeave, Resume, Return };
    // Pause: one out, show the card. PauseAndLeave: both out, the sound goes to
    // the speakers and stays paused. Resume: back in, go on. Return: in an ear
    // again after both were out, the sound comes back to them, still paused.
    Do worn(int now, bool headset, bool playing, bool wanted);
    /** Something plays or stops: not by this rule, so it's the person. */
    void playingChanged(bool playing);
    /** "Play anyway": with one bud from now on. */
    void playAnyway() { m_paused = false; m_before = m_now; }
    /** A few seconds later: a change that never came isn't waited for any more */
    void settled() { m_expect = false; }
    bool paused() const { return m_paused; }

  private:
    int m_now = -1;          // -1: not told yet
    int m_before = 0;        // how many were in when this paused
    bool m_paused = false, m_left = false, m_expect = false;
};

/** One warning at 10% for each charge, held back during a call or while presenting. */
class LowRule
{
  public:
    static constexpr int kLow = 10, kAgain = 25;
    /** true: warn now. */
    bool level(int lowest, bool charging, bool busy);

  private:
    bool m_warned = false;
};

/** The case's card: once for each time the lid opens, and never for a pair already connected. */
class LidRule
{
  public:
    enum Do { Nothing, Card, Connect, Hide };
    Do seen(bool open, bool known, int count, bool connected, bool bySelf, bool busyElsewhere, int64_t now);
    /** "Not now": quiet until the lid opens again */
    void dismissed() { m_quiet = true; }

  private:
    bool m_open = false, m_quiet = false;
    int m_count = -1;
    int64_t m_last = 0;
};

/** Opening the channel again after it broke while they stayed connected: a few tries, further and
    further apart. (Connecting again after they were out of reach is BlueZ's own.) */
class TryRule
{
  public:
    static constexpr int kTries = 3;
    void lost(bool byPerson) { m_tries = byPerson ? kTries : 0; }
    void connected() { m_tries = 0; }
    /** Seconds until the next try, -1: no more */
    int next() { static const int s[] = {3, 15, 60}; return m_tries < kTries ? s[m_tries++] : -1; }

  private:
    int m_tries = kTries;
};
}
