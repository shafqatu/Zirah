// SPDX-License-Identifier: GPL-3.0-or-later
#include "rules.h"

#include <algorithm>
#include <cmath>

namespace ludo
{
namespace
{
// The track as drawn: from row 6's left end, round clockwise
std::array<Cell, kTrack> makeTrack()
{
    std::array<Cell, kTrack> t{};
    int i = 0;
    for (int c = 0; c < 6; ++c) t[i++] = {6, c};
    for (int r = 5; r >= 0; --r) t[i++] = {r, 6};
    t[i++] = {0, 7};
    for (int r = 0; r < 6; ++r) t[i++] = {r, 8};
    for (int c = 9; c < 15; ++c) t[i++] = {6, c};
    t[i++] = {7, 14};
    for (int c = 14; c > 8; --c) t[i++] = {8, c};
    for (int r = 9; r < 15; ++r) t[i++] = {r, 8};
    t[i++] = {14, 7};
    for (int r = 14; r > 8; --r) t[i++] = {r, 6};
    for (int c = 5; c >= 0; --c) t[i++] = {8, c};
    t[i++] = {7, 0};
    return t;
}
const std::array<Cell, kTrack> kTrackCells = makeTrack();
} // namespace

Cell trackCell(int index) { return index >= 0 && index < kTrack ? kTrackCells[size_t(index)] : Cell{}; }

Cell laneCell(int colour, int step)
{
    if (step < 1 || step > 5) return {};
    switch (colour) {
    case Red: return {7, step};
    case Green: return {step, 7};
    case Yellow: return {7, 14 - step};
    case Blue: return {14 - step, 7};
    }
    return {};
}

int trackIndex(int colour, int place)
{
    if (colour < 0 || colour >= kColours || place < 0 || place > kLastTrack) return -1;
    return (kStart[size_t(colour)] + place) % kTrack;
}

bool isSafe(int idx)
{
    return std::find(kStars.begin(), kStars.end(), idx) != kStars.end()
        || std::find(kStart.begin(), kStart.end(), idx) != kStart.end();
}

int partner(int colour) { return (colour + 2) % kColours; }

void Game::start(const Rules &r, const std::array<bool, kColours> &seats)
{
    rules = r;
    rules.pieces = std::clamp(rules.pieces, 1, 4);
    if (rules.quick) rules.pieces = 2;
    playing = seats;
    for (int c = 0; c < kColours; ++c)
        for (int p = 0; p < 4; ++p) place[size_t(c)][size_t(p)] = kYard;
    if (rules.quick)
        for (int c = 0; c < kColours; ++c)
            if (playing[size_t(c)]) place[size_t(c)][0] = 0;
}

bool Game::finished(int colour) const { return home(colour) == rules.pieces; }

int Game::home(int colour) const
{
    int n = 0;
    for (int p = 0; p < rules.pieces; ++p) n += place[size_t(colour)][size_t(p)] == kHome;
    return n;
}

int Game::out(int colour) const
{
    int n = 0;
    for (int p = 0; p < rules.pieces; ++p) {
        const int at = place[size_t(colour)][size_t(p)];
        n += at != kYard && at != kHome;
    }
    return n;
}

int Game::progress(int colour) const
{
    int n = 0;
    for (int p = 0; p < rules.pieces; ++p) n += place[size_t(colour)][size_t(p)] + 1;
    return n;
}

int Game::mover(int colour) const
{
    if (rules.teams && finished(colour) && playing[size_t(partner(colour))] && !finished(partner(colour))) return partner(colour);
    return colour;
}

std::vector<Captured> Game::on(int idx) const
{
    std::vector<Captured> out;
    for (int c = 0; c < kColours; ++c) {
        if (!playing[size_t(c)]) continue;
        for (int p = 0; p < rules.pieces; ++p)
            if (trackIndex(c, place[size_t(c)][size_t(p)]) == idx) out.push_back({c, p});
    }
    return out;
}

// Two (or more) pieces of one colour, not of the mover's side, on a track square
bool Game::blocked(int idx, int byColour) const
{
    if (!rules.blocks) return false;
    std::array<int, kColours> count{};
    for (const Captured &x : on(idx)) ++count[size_t(x.colour)];
    for (int c = 0; c < kColours; ++c)
        if (count[size_t(c)] >= 2 && !friends(c, byColour)) return true;
    return false;
}

int Game::target(int colour, int piece, int dice) const
{
    const int who = mover(colour);
    if (dice < 1 || dice > 6 || piece < 0 || piece >= rules.pieces || !playing[size_t(who)]) return kYard;
    const int at = place[size_t(who)][size_t(piece)];
    if (at == kHome) return kYard;
    if (at == kYard) {
        const bool may = rules.sixToLeave ? dice == 6 : (dice == 6 || dice == 1);
        if (!may) return kYard;
        if (blocked(trackIndex(who, 0), who)) return kYard;
        return 0;
    }
    int to = at + dice;
    if (to > kHome) {
        if (rules.exactHome) return kYard;
        to = kHome;
    }
    // Blocks stop a piece passing or landing (on the track only)
    if (rules.blocks)
        for (int s = at + 1; s <= std::min(to, kLastTrack); ++s)
            if (blocked(trackIndex(who, s), who)) return kYard;
    return to;
}

std::vector<int> Game::movable(int colour, int dice) const
{
    std::vector<int> out;
    for (int p = 0; p < rules.pieces; ++p)
        if (target(colour, p, dice) != kYard) out.push_back(p);
    return out;
}

MoveResult Game::move(int colour, int piece, int dice)
{
    MoveResult r;
    const int who = mover(colour);
    const int to = target(colour, piece, dice);
    if (to == kYard) return r;
    r.ok = true;
    r.from = place[size_t(who)][size_t(piece)];
    r.to = to;
    place[size_t(who)][size_t(piece)] = to;
    r.reachedHome = to == kHome;
    const int idx = trackIndex(who, to);
    if (idx >= 0 && rules.capture && !(rules.safeSquares && isSafe(idx))) {
        for (const Captured &x : on(idx)) {
            if (friends(x.colour, who)) continue;
            // A block can't be landed on (target() refused it); a lone piece goes home
            place[size_t(x.colour)][size_t(x.piece)] = kYard;
            r.sent.push_back(x);
        }
    }
    return r;
}

int Game::winner() const
{
    for (int c = 0; c < kColours; ++c) {
        if (!playing[size_t(c)] || !finished(c)) continue;
        if (!rules.teams || !playing[size_t(partner(c))] || finished(partner(c))) return c;
    }
    return -1;
}

// ---- the computer --------------------------------------------------------------

namespace
{
// How many enemy pieces could reach this track square with one roll (1–6)
int danger(const Game &g, int colour, int idx)
{
    if (idx < 0 || (g.rules.safeSquares && isSafe(idx))) return 0;
    int n = 0;
    for (int c = 0; c < kColours; ++c) {
        if (!g.playing[size_t(c)] || g.friends(c, colour)) continue;
        for (int p = 0; p < g.rules.pieces; ++p) {
            const int at = g.place[size_t(c)][size_t(p)];
            if (at < 0 || at > kLastTrack) {
                // A piece in the yard threatens its own start square on a 6
                if (at == kYard && trackIndex(c, 0) == idx) ++n;
                continue;
            }
            for (int d = 1; d <= 6; ++d)
                if (at + d <= kLastTrack && trackIndex(c, at + d) == idx) { ++n; break; }
        }
    }
    return n;
}

double score(const Game &g, int colour, int piece, int dice, Level level)
{
    const int who = g.mover(colour);
    const int from = g.place[size_t(who)][size_t(piece)];
    const int to = g.target(colour, piece, dice);
    Game after = g;
    const MoveResult r = after.move(colour, piece, dice);
    double s = 0;
    for (const Captured &x : r.sent) s += 40 + g.place[size_t(x.colour)][size_t(x.piece)];   // sending far pieces home is worth more
    if (r.reachedHome) s += 35;
    if (from == kYard) s += 25;
    if (to > kLastTrack && from <= kLastTrack) s += 15;   // into the lane: safe from now on
    s += to * 0.3;
    if (level == Level::Clever) {
        const int idxFrom = trackIndex(who, from), idxTo = trackIndex(who, to);
        s += 18 * danger(g, who, idxFrom);      // leaving danger
        s -= 22 * danger(after, who, idxTo);    // walking into it
        if (idxTo >= 0 && g.rules.safeSquares && isSafe(idxTo)) s += 8;
        if (g.rules.blocks && idxTo >= 0) {
            int mine = 0;
            for (const Captured &x : after.on(idxTo)) mine += x.colour == who;
            if (mine >= 2) s += 6;
        }
    } else {
        // Normal: only what's in front of it
        const int idxTo = trackIndex(who, to);
        if (idxTo >= 0 && g.rules.safeSquares && isSafe(idxTo)) s += 6;
    }
    return s;
}
} // namespace

int choose(const Game &g, int colour, int dice, Level level, double random)
{
    const std::vector<int> moves = g.movable(colour, dice);
    if (moves.empty()) return -1;
    if (moves.size() == 1) return moves.front();
    random = std::clamp(random, 0.0, 0.999999);
    if (level == Level::Easy) return moves[size_t(random * double(moves.size()))];
    int best = moves.front();
    double bestScore = -1e9;
    for (size_t i = 0; i < moves.size(); ++i) {
        double s = score(g, colour, moves[i], dice, level);
        // Normal isn't always right: a little noise, the same for a given random
        if (level == Level::Normal) s += 10.0 * std::fmod(random * double(i + 1) * 7.31, 1.0);
        if (s > bestScore) { bestScore = s; best = moves[i]; }
    }
    return best;
}

RollPick chooseRoll(const Game &g, int colour, const std::vector<int> &rolls, Level level, double random)
{
    std::vector<int> usable;
    for (size_t i = 0; i < rolls.size(); ++i)
        if (!g.movable(colour, rolls[i]).empty()) usable.push_back(int(i));
    if (usable.empty()) return {};
    random = std::clamp(random, 0.0, 0.999999);
    if (level == Level::Easy) {
        const int i = usable[size_t(random * double(usable.size()))];
        return {i, choose(g, colour, rolls[size_t(i)], level, random)};
    }
    // The roll whose best move is worth most; on a tie the earlier roll (a 6
    // first: a piece out, then the small roll may move it)
    RollPick best;
    double bestScore = -1e9;
    for (const int i : usable) {
        const int piece = choose(g, colour, rolls[size_t(i)], level, random);
        const double s = score(g, colour, piece, rolls[size_t(i)], level);
        if (s > bestScore) { bestScore = s; best = {i, piece}; }
    }
    return best;
}
} // namespace ludo
