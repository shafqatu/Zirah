#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Ludo's rules, without Qt's windows: the board, the pieces, which moves a
// roll allows and what a move does. The host's computer keeps the one true
// game with these (it rolls every dice and checks every move, L5 on the
// Ludo board); the others only show it. Tested on its own (tests/tst_rules.cpp).
//
// The board as drawn: 15×15 squares, a track of 52 around the middle, each
// colour's yard in a corner and its lane of five into the middle. Red starts
// on the track's square 1, green 14, yellow 27, blue 40; the stars on 9, 22,
// 35 and 48, and the start squares, are safe (when that rule is on).
//
// A piece's place, counted from its own start: -1 in the yard, 0–50 on the
// track (51 squares, its own start first), 51–55 in its lane, 56 home.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ludo
{
enum Colour : int { Red = 0, Green = 1, Yellow = 2, Blue = 3 };
constexpr int kColours = 4;
constexpr int kTrack = 52;
constexpr int kLastTrack = 50;   // a piece's last square on the track
constexpr int kHome = 56;
constexpr int kYard = -1;
constexpr std::array<int, kColours> kStart{1, 14, 27, 40};
constexpr std::array<int, 4> kStars{9, 22, 35, 48};

struct Rules
{
    bool sixToLeave = true;    // a 6 to leave the yard (else a 1 or a 6)
    bool sixAgain = true;      // a 6 rolls again; the third 6 in a row passes the turn
    bool sixesFirst = true;    // with sixAgain: all the 6s are rolled first, then each roll
                               // moves a piece, in the order the player picks (the user,
                               // 29 Dec 2026: on unless the host turns it off)
    bool safeSquares = true;   // stars and start squares: nobody is sent home there
    bool capture = true;       // landing on someone sends them home
    bool blocks = false;       // two pieces of one colour on a square: nobody passes
    bool exactHome = true;     // home only with the exact roll
    int pieces = 4;            // 4, or 2 in a quick game
    bool quick = false;        // a quick game: two pieces each, one starts out
    bool teams = false;        // red with yellow, green with blue
    int waitSeconds = 0;       // someone thinking this long: the computer moves for them (0 never)
    bool waitPicked = false;   // the host picked it; else 1 min with anyone on another device, never with everyone here

    static Rules classic() { return {}; }
    static Rules quickGame() { Rules r; r.pieces = 2; r.quick = true; return r; }
    static Rules teamGame() { Rules r; r.teams = true; return r; }
    bool operator==(const Rules &) const = default;
};

// The square a place is on, as the board draws it (row, column 0–14); the
// yard and home have none (row -1)
struct Cell { int row = -1, col = -1; bool operator==(const Cell &) const = default; };
Cell trackCell(int index);           // 0–51
Cell laneCell(int colour, int step);  // 1–5
int trackIndex(int colour, int place);   // the track square of a place 0–50, else -1
bool isSafe(int trackIdx);           // a star or a start square
int partner(int colour);             // in Teams: red ↔ yellow, green ↔ blue

struct Captured { int colour = -1, piece = -1; };

struct MoveResult
{
    bool ok = false;
    int from = kYard, to = kYard;
    std::vector<Captured> sent;   // sent home
    bool reachedHome = false;
};

struct Game
{
    Rules rules;
    std::array<bool, kColours> playing{true, true, true, true};
    std::array<std::array<int, 4>, kColours> place{};   // per colour, per piece (pieces beyond rules.pieces unused)

    // Begin: every piece in the yard, or one out each in a quick game
    void start(const Rules &r, const std::array<bool, kColours> &seats);
    int pieces() const { return rules.pieces; }
    bool finished(int colour) const;   // all its pieces home
    int home(int colour) const;        // how many are home
    int out(int colour) const;         // how many are on the board (not yard, not home)
    int progress(int colour) const;    // the sum of its places (yard = 0), for ranking
    // Whose pieces this colour moves now: its own, or in Teams its partner's
    // once its own are all home
    int mover(int colour) const;
    // Pieces (of mover(colour)) a roll lets move
    std::vector<int> movable(int colour, int dice) const;
    // Where that piece would go: kYard when it can't
    int target(int colour, int piece, int dice) const;
    MoveResult move(int colour, int piece, int dice);
    // The winner (a colour; in Teams, either of the pair), or -1
    int winner() const;
    // Who is on a track square: (colour, piece) pairs
    std::vector<Captured> on(int trackIdx) const;
    bool friends(int a, int b) const { return a == b || (rules.teams && partner(a) == b); }
    bool blocked(int trackIdx, int byColour) const;
};

enum class Level { Easy = 0, Normal = 1, Clever = 2 };
// The computer's choice among the movable pieces (-1 when none). random:
// a number 0..1 the caller gives (the host's own random numbers), so the
// tests can repeat a choice
int choose(const Game &g, int colour, int dice, Level level, double random);
// With the rolls a turn has (all the 6s first): which roll the computer moves
// with, and which piece (-1, -1 when no roll moves anything)
struct RollPick { int roll = -1, piece = -1; };
RollPick chooseRoll(const Game &g, int colour, const std::vector<int> &rolls, Level level, double random);
} // namespace ludo
