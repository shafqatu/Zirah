// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// What a friend who helps may reach with "Use it with you" (../CONTRACT.md,
// "What the friend never sees or reaches"): plain decisions, the same ones in
// the compositor (hand.cpp) and in the tests.
#include <array>
#include <string>
#include <string_view>

namespace zirah_friend
{
// The desktop's own places that only the person at the computer answers: the
// visit's bar, questions and marks; administrator questions, passwords and the
// power question (the overlay); security questions and notifications; the
// clipboard's history; the lock screen; and this feature's window
constexpr std::array<std::string_view, 8> never_prefixes = {
    "zirah-friend", "zirah-capture-hidden", "zirah-overlay", "zirah-security",
    "zirah-keyring", "zirah-clipboard", "zirah-lock", "org.zirah.Friend",
};

/** May the friend's clicks and keys go to a window or layer with this app id?
 *  covered: it is black in the friend's picture just now. */
inline bool reachable(std::string_view app_id, bool covered)
{
    if (covered)
    {
        return false;
    }

    for (const auto& p : never_prefixes)
    {
        if (app_id.substr(0, p.size()) == p)
        {
            return false;
        }
    }

    return true;
}

/** Keys (evdev codes) the friend has: not the desktop's own (Super: search,
 *  locking, the clipboard, stopping the visit), nor those that switch
 *  consoles, sleep, shut down or talk to the kernel. */
inline bool key_allowed(int code, bool ctrl, bool alt)
{
    if ((code < 1) || (code > 248))
    {
        return false;
    }

    switch (code)
    {
      case 99:    // SysRq
      case 116:   // power
      case 125:   // Super, left and right
      case 126:
      case 142:   // sleep
      case 143:   // wake
      case 152:   // lock the screen
      case 205:   // suspend
      case 212:   // camera
      case 224:   // brightness, so the person can always see what happens
      case 225:
      case 247:   // radio off
        return false;

      default:
        break;
    }

    // Ctrl+Alt with F1…F12, Delete, Backspace: consoles, the end of the session
    if (ctrl && alt && (((code >= 59) && (code <= 68)) || (code == 87) || (code == 88) || (code == 111) || (code == 14)))
    {
        return false;
    }

    return true;
}

/** Moving one's own mouse takes it back; a desk that shakes doesn't. */
struct shake_t
{
    double moved = 0;
    long long since = 0;   // ms

    bool mine(double dx, double dy, long long now)
    {
        if (now - since > 700)
        {
            moved = 0;
            since = now;
        }

        moved += (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
        return moved >= 12;
    }
};
}
