#pragma once
// Zirah Remote's covered screen (remotecover.h): its rules, on their own so
// they can be tried without a compositor (tests/tst_remotecover.cpp).
#include <QString>

namespace zirah::cover
{
// Nobody has touched this computer this long: someone signing in from a
// paired computer covers it (decided 30 Dec 2026)
constexpr qint64 idleSeconds = 5 * 60;

enum class Way {
    AsBefore,      // in use here, lent, or shared already uncovered: nothing covered (0.9.12's way)
    StaysLocked,   // lent and locked: not opened for them (Lend's own rules)
    Share,         // covered already for someone else: theirs too
    ShareUnlock,   // covered, and it locked meanwhile: opened again, theirs too
    Cover,         // locked, or nobody here for 5 minutes: covered for them
};

// What a sign-in with the right password does, by what the compositor says.
// orphan: covered by a shell that went (it's being locked, then uncovered);
// sharedHere: someone else is in already, uncovered (they'd see the cover)
inline Way way(bool lent, bool covered, bool orphan, bool locked, qint64 idle, bool sharedHere = false)
{
    if (lent) return locked ? Way::StaysLocked : Way::AsBefore;
    if (sharedHere && !covered) return Way::AsBefore;
    if (covered && !orphan) return locked ? Way::ShareUnlock : Way::Share;
    if (locked || idle >= idleSeconds) return Way::Cover;
    return Way::AsBefore;
}

// While someone is in covered: the lock up by itself (nothing typed for its
// lock time, or locked from the menu) ends their sessions, as "relocked"
// (CONTRACT.md "Long days"). busy: someone's being let in, a lock screen
// is being opened for them, it's being locked again to be uncovered or
// uncovered, or someone here came back: none of those is the lock by itself
inline bool lockedByItself(bool covered, bool anyoneIn, bool locked, bool busy)
{
    return covered && anyoneIn && locked && !busy;
}

// The cover's password field: one key, as the compositor hands it over
// ("text" with its text, "back", "escape"); false: nothing changed.
// Backspace takes a whole character (both halves of one outside the BMP)
inline bool edit(QString &typed, const QString &key, const QString &text, int most)
{
    if (key == QLatin1String("text")) {
        if (text.isEmpty() || typed.size() + text.size() > most) return false;
        typed += text;
        return true;
    }
    if (key == QLatin1String("back")) {
        if (typed.isEmpty()) return false;
        const int n = typed.size() >= 2 && typed.at(typed.size() - 1).isLowSurrogate() && typed.at(typed.size() - 2).isHighSurrogate() ? 2 : 1;
        for (int i = typed.size() - n; i < typed.size(); ++i) typed[i] = QChar(u'\0');
        typed.chop(n);
        return true;
    }
    if (key == QLatin1String("escape")) {
        if (typed.isEmpty()) return false;
        typed.fill(QChar(u'\0'));
        typed.clear();
        return true;
    }
    return false;
}
}   // namespace zirah::cover
