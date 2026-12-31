// SPDX-License-Identifier: GPL-3.0-or-later
#include "match.h"

#include <QDateTime>
#include <QRandomGenerator>

#include <algorithm>

namespace ludo
{
namespace
{
qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }
constexpr int kLogKept = 30;
constexpr int kPassMs = 1600;   // how long a dice that moves nothing stays before the turn passes
}

QString kindName(const Rules &r)
{
    return r.teams ? QStringLiteral("teams") : r.quick ? QStringLiteral("quick") : QStringLiteral("classic");
}

QJsonObject rulesJson(const Rules &r)
{
    return {{"kind", kindName(r)}, {"sixToLeave", r.sixToLeave}, {"sixAgain", r.sixAgain}, {"sixesFirst", r.sixesFirst}, {"safe", r.safeSquares}, {"capture", r.capture},
            {"blocks", r.blocks}, {"exactHome", r.exactHome}, {"wait", r.waitSeconds}, {"waitPicked", r.waitPicked}};
}

Rules rulesFrom(const QJsonObject &o)
{
    const QString kind = o.value(QLatin1String("kind")).toString();
    Rules r = kind == QLatin1String("quick") ? Rules::quickGame() : kind == QLatin1String("teams") ? Rules::teamGame() : Rules::classic();
    r.sixToLeave = o.value(QLatin1String("sixToLeave")).toBool(true);
    r.sixAgain = o.value(QLatin1String("sixAgain")).toBool(true);
    r.sixesFirst = o.value(QLatin1String("sixesFirst")).toBool(true);   // on, also in rules kept from before it was there
    r.safeSquares = o.value(QLatin1String("safe")).toBool(true);
    r.capture = o.value(QLatin1String("capture")).toBool(true);
    r.blocks = o.value(QLatin1String("blocks")).toBool(false);
    r.exactHome = o.value(QLatin1String("exactHome")).toBool(true);
    const int wait = o.value(QLatin1String("wait")).toInt();
    r.waitSeconds = wait == 30 || wait == 60 ? wait : 0;   // Never, 30 s or 1 min
    r.waitPicked = o.value(QLatin1String("waitPicked")).toBool(false);
    return r;
}

Match::Match(QObject *parent)
    : QObject(parent)
{
    m_timer.setSingleShot(true);
    m_slow.setSingleShot(true);
    m_pass.setSingleShot(true);
    connect(&m_pass, &QTimer::timeout, this, [this] { if (m_phase == QLatin1String("pass") && !m_paused) next(); });
    connect(&m_timer, &QTimer::timeout, this, [this] { tick(); });
    connect(&m_slow, &QTimer::timeout, this, [this] { tick(true); });
}

quint32 Match::random(quint32 n) const
{
    if (n == 0) return 0;
    return m_random ? m_random(n) % n : QRandomGenerator::global()->bounded(n);
}

void Match::setRules(const Rules &r)
{
    if (m_phase != QLatin1String("waiting") && m_phase != QLatin1String("over")) return;
    m_rules = r;
    autoWait();
    touch();
}

// Until the host picks it: 1 min when anyone plays from another device (a
// phone, another computer), never when everyone is at this computer
void Match::autoWait()
{
    if (m_rules.waitPicked) return;
    bool far = false;
    for (const Seat &s : std::as_const(m_seats)) far = far || (s.nearby() && s.filled);
    m_rules.waitSeconds = far ? 60 : 0;
}

void Match::setSeat(int colour, const Seat &s)
{
    if (colour < 0 || colour >= kColours) return;
    m_seats[colour] = s;
    if (m_phase == QLatin1String("waiting")) autoWait();
    touch();
    schedule();
}

QString Match::start()
{
    int playing = 0;
    for (const Seat &s : std::as_const(m_seats)) playing += s.playing();
    if (playing < 2) return QStringLiteral("seats");
    if (m_rules.teams && playing < kColours) return QStringLiteral("teams");
    std::array<bool, kColours> on{};
    for (int c = 0; c < kColours; ++c) {
        Seat &s = m_seats[c];
        // An open seat for someone nearby that nobody took: the computer plays it
        if (s.nearby() && !s.filled) {
            s.kind = QStringLiteral("computer");
            s.name.clear();
            s.level = Level::Normal;
            s.via = QStringLiteral("computer");
        }
        on[size_t(c)] = s.playing();
        s.handed = false;
    }
    autoWait();
    m_game.start(m_rules, on);
    m_phase = QStringLiteral("roll");
    m_turn = 0;
    while (!on[size_t(m_turn)]) ++m_turn;
    m_dice = m_sixRun = 0;
    m_rolls.clear();
    m_paused = m_slowNow = false;
    m_log = {};
    m_stats = {};
    m_stats.started = nowMs();
    touch();
    schedule();
    return {};
}

QString Match::again()
{
    for (Seat &s : m_seats) s.awaySince = 0;
    return start();
}

void Match::stop()
{
    if (m_phase == QLatin1String("over")) return;
    const bool running = m_phase != QLatin1String("waiting");
    m_phase = QStringLiteral("over");
    m_stats.ended = nowMs();
    m_timer.stop();
    m_slow.stop();
    m_pass.stop();
    if (running) log(QStringLiteral("stopped"), m_turn);
    touch();
    emit ended(-1);
}

bool Match::roll(int colour)
{
    if (m_phase != QLatin1String("roll") || colour != m_turn || m_paused) return false;
    const int d = int(random(6)) + 1;
    m_dice = d;
    ++m_stats.rolled;
    if (d == 6) ++m_stats.sixes;
    m_sixRun = d == 6 ? m_sixRun + 1 : 0;
    const bool stack = stacking();
    if (stack) m_rolls.append(d);
    else m_rolls = {d};
    if (m_rules.sixAgain && d == 6 && m_sixRun == 3) {
        log(QStringLiteral("three"), colour, -1, computerTurn());
        pass(QStringLiteral("three"));
        return true;
    }
    if (stack) {
        // A 6: roll again before any move; else the rolling is over, and each roll moves a piece
        if (d == 6) {
            log(QStringLiteral("six"), colour, -1, computerTurn());
            m_phase = QStringLiteral("roll");
            touch();
            schedule();
        } else {
            moveOn(false);
        }
        return true;
    }
    if (m_game.movable(colour, d).empty()) {
        log(QStringLiteral("none"), colour, -1, computerTurn());
        if (!(d == 6 && m_rules.sixAgain)) {
            pass(QStringLiteral("none"));
            return true;
        }
        m_phase = QStringLiteral("roll");   // a 6 that can't move still rolls again
    } else {
        m_phase = QStringLiteral("move");
    }
    touch();
    schedule();
    return true;
}

int Match::usable() const
{
    for (int i = 0; i < m_rolls.size(); ++i)
        if (!m_game.movable(m_turn, m_rolls.at(i)).empty()) return i;
    return -1;
}

// Rules::sixesFirst, the rolling over: a move with each roll while one moves
// anything; then the turn passes (moved: some roll was used already)
void Match::moveOn(bool moved)
{
    const int i = usable();
    if (i >= 0) {
        m_dice = m_rolls.at(i);   // what movable and targets in state() are for, as older devices read them
        m_phase = QStringLiteral("move");
        touch();
        schedule();
        return;
    }
    if (moved && m_rolls.isEmpty()) {
        next();
        return;
    }
    if (!moved) log(QStringLiteral("none"), m_turn, -1, computerTurn());
    pass(moved ? QStringLiteral("left") : QStringLiteral("none"));
}

bool Match::move(int colour, int piece, int roll, int left)
{
    if (m_phase != QLatin1String("move") || colour != m_turn || m_paused) return false;
    if (left >= 0 && left != m_rolls.size()) return false;
    const int i = roll >= 0 && roll < m_rolls.size() ? roll : usable();
    if (i < 0) return false;
    const int d = m_rolls.at(i);
    const int who = m_game.mover(colour);
    const int from = piece >= 0 && piece < 4 ? m_game.place[size_t(who)][size_t(piece)] : kYard;
    const bool computer = computerTurn();
    const MoveResult r = m_game.move(colour, piece, d);
    if (!r.ok) return false;
    m_rolls.removeAt(i);
    if (from == kYard) log(QStringLiteral("out"), colour, who != colour ? who : -1, computer);
    for (const Captured &x : r.sent) {
        ++m_stats.sent;
        log(QStringLiteral("sent"), colour, x.colour, computer);
    }
    if (r.reachedHome) log(QStringLiteral("home"), colour, who != colour ? who : -1, computer);
    const int idx = trackIndex(who, r.to);
    if (r.sent.empty() && from != kYard && idx >= 0 && m_rules.safeSquares && std::find(kStars.begin(), kStars.end(), idx) != kStars.end())
        log(QStringLiteral("star"), colour, -1, computer);
    const int won = m_game.winner();
    if (won >= 0) {
        m_phase = QStringLiteral("over");
        m_stats.ended = nowMs();
        m_timer.stop();
        m_slow.stop();
        log(QStringLiteral("won"), won);
        touch();
        emit ended(won);
        return true;
    }
    if (stacking()) {
        moveOn(true);
        return true;
    }
    if (d == 6 && m_rules.sixAgain) {
        log(QStringLiteral("six"), colour, -1, computer);
        m_phase = QStringLiteral("roll");
        touch();
        schedule();
        return true;
    }
    next();
    return true;
}

// Nobody can do anything with this dice: it stays a moment, then the turn passes
void Match::pass(const QString &why)
{
    m_phase = QStringLiteral("pass");
    m_passWhy = why;
    touch();
    schedule();
}

void Match::next()
{
    m_passWhy.clear();
    m_sixRun = 0;
    m_slowNow = false;
    int c = m_turn;
    for (int i = 0; i < kColours; ++i) {
        c = (c + 1) % kColours;
        if (m_game.playing[size_t(c)] && !m_game.finished(m_game.mover(c))) break;
    }
    m_turn = c;
    m_dice = 0;
    m_rolls.clear();
    ++m_stats.turns;
    m_phase = QStringLiteral("roll");
    touch();
    schedule();
}

void Match::setConnected(int colour, bool on)
{
    if (colour < 0 || colour >= kColours) return;
    Seat &s = m_seats[colour];
    if (!s.nearby() || s.connected == on) return;
    s.connected = on;
    const bool running = m_phase == QLatin1String("roll") || m_phase == QLatin1String("move") || m_phase == QLatin1String("pass");
    if (!on) {
        s.awaySince = nowMs();
        if (running) {
            ++m_stats.covered;
            log(QStringLiteral("away"), colour);
        }
    } else {
        s.awaySince = 0;
        if (running) log(QStringLiteral("back"), colour);
        m_paused = false;   // the one we waited for is back
    }
    touch();
    schedule();
}

void Match::setPaused(bool on)
{
    if (m_paused == on) return;
    m_paused = on;
    touch();
    schedule();
}

bool Match::setHanded(int colour, bool on)
{
    if (colour < 0 || colour >= kColours) return false;
    Seat &s = m_seats[colour];
    const bool running = m_phase == QLatin1String("roll") || m_phase == QLatin1String("move") || m_phase == QLatin1String("pass");
    if (!running || !s.playing() || s.computer() || s.handed == on) return false;
    s.handed = on;
    if (on) ++m_stats.covered;
    log(on ? QStringLiteral("handed") : QStringLiteral("back"), colour);
    touch();
    schedule();
    return true;
}

bool Match::computerTurn() const
{
    const Seat &s = m_seats.at(m_turn);
    return s.computer() || s.handed || (s.nearby() && !s.connected) || m_slowNow;
}

bool Match::tick(bool slow)
{
    if (m_phase == QLatin1String("pass") && !m_paused) {
        next();
        return true;
    }
    const bool roll = m_phase == QLatin1String("roll");
    if ((!roll && m_phase != QLatin1String("move")) || m_paused) return false;
    if (slow && !computerTurn()) {
        m_slowNow = true;
        log(QStringLiteral("slow"), m_turn);
    }
    if (!computerTurn()) return false;
    if (roll) return this->roll(m_turn);
    const Seat &s = m_seats.at(m_turn);
    const Level level = s.computer() ? s.level : Level::Normal;
    const std::vector<int> rolls(m_rolls.cbegin(), m_rolls.cend());
    const RollPick pick = chooseRoll(m_game, m_turn, rolls, level, double(random(1000000)) / 1e6);
    return move(m_turn, pick.piece, pick.roll);
}

void Match::schedule()
{
    m_timer.stop();
    m_pass.stop();
    // The wait for someone thinking runs from the start of their roll or move:
    // a reaction, someone joining or a phone coming back doesn't start it again
    const QString slowKey = QStringLiteral("%1/%2/%3/%4/%5").arg(m_stats.turns).arg(m_turn).arg(m_phase).arg(m_stats.rolled).arg(m_rolls.size());
    const bool slowWas = m_slow.isActive() && slowKey == m_slowKey;
    m_slow.stop();
    if (m_phase == QLatin1String("pass") && !m_paused && m_pace > 0) m_pass.start(std::max(kPassMs, m_pace));
    const bool running = m_phase == QLatin1String("roll") || m_phase == QLatin1String("move");
    if (!running || m_paused || m_pace <= 0) return;
    if (computerTurn()) m_timer.start(m_phase == QLatin1String("roll") ? m_pace : m_pace * 4 / 5);
    else if (m_rules.waitSeconds > 0) {
        const qint64 now = nowMs();
        if (!slowWas) m_slowUntil = now + qint64(m_rules.waitSeconds) * 1000;
        m_slowKey = slowKey;
        m_slow.start(int(std::max<qint64>(1, m_slowUntil - now)));
    }
}

void Match::log(const QString &kind, int colour, int other, bool computer)
{
    QJsonObject line{{"k", kind}, {"c", colour}, {"t", nowMs()}, {"n", m_stats.rolled * 100 + m_log.size()}};
    if (other >= 0) line.insert(QStringLiteral("o"), other);
    if (computer) line.insert(QStringLiteral("cpu"), true);
    m_log.append(line);
    while (m_log.size() > kLogKept) m_log.removeFirst();
    emit happened(line);
}

void Match::touch()
{
    ++m_serial;
    emit changed();
}

QList<int> Match::ranking() const
{
    QList<int> out;
    for (int c = 0; c < kColours; ++c)
        if (m_seats.at(c).playing()) out.append(c);
    const int won = m_game.winner();
    std::stable_sort(out.begin(), out.end(), [&](int a, int b) {
        const bool wa = won >= 0 && m_game.friends(a, won), wb = won >= 0 && m_game.friends(b, won);
        if (wa != wb) return wa;
        if (m_game.home(a) != m_game.home(b)) return m_game.home(a) > m_game.home(b);
        return m_game.progress(a) > m_game.progress(b);
    });
    return out;
}

QJsonObject Match::state() const
{
    QJsonArray seats, place, movable, targets, ranks;
    for (int c = 0; c < kColours; ++c) {
        const Seat &s = m_seats.at(c);
        seats.append(QJsonObject{{"kind", s.kind}, {"name", s.name}, {"level", int(s.level)}, {"via", s.via}, {"device", s.device},
                                 {"connected", s.connected}, {"filled", s.filled}, {"away", s.awaySince}, {"handed", s.handed}});
        QJsonArray p;
        if (m_phase == QLatin1String("waiting"))
            for (int i = 0; i < (m_rules.quick ? 2 : 4); ++i) p.append(i == 0 && m_rules.quick && s.playing() ? 0 : kYard);
        else
            for (int i = 0; i < m_game.rules.pieces; ++i) p.append(m_game.place[size_t(c)][size_t(i)]);
        place.append(p);
    }
    const bool running = m_phase == QLatin1String("move");
    if (running)
        for (int p : m_game.movable(m_turn, m_dice)) {
            movable.append(p);
            targets.append(m_game.target(m_turn, p, m_dice));
        }
    // The turn's rolls, and what each would move (the player's device picks a roll, then a piece)
    QJsonArray rolls, options;
    if (running || m_phase == QLatin1String("roll") || m_phase == QLatin1String("pass"))
        for (int d : m_rolls) {
            rolls.append(d);
            QJsonArray m, t;
            if (running)
                for (int p : m_game.movable(m_turn, d)) {
                    m.append(p);
                    t.append(m_game.target(m_turn, p, d));
                }
            options.append(QJsonObject{{"movable", m}, {"targets", t}});
        }
    if (m_phase != QLatin1String("waiting"))
        for (int c : ranking()) ranks.append(c);
    return {{"v", m_serial}, {"phase", m_phase}, {"turn", m_turn}, {"dice", m_dice}, {"mover", m_game.mover(m_turn)},
            {"movable", movable}, {"targets", targets}, {"rolls", rolls}, {"options", options}, {"sixRun", m_sixRun}, {"paused", m_paused}, {"computer", computerTurn()},
            {"slow", m_slowNow}, {"pass", m_passWhy}, {"rules", rulesJson(m_phase == QLatin1String("waiting") ? m_rules : m_game.rules)}, {"seats", seats},
            {"place", place}, {"pieces", m_phase == QLatin1String("waiting") ? (m_rules.quick ? 2 : 4) : m_game.rules.pieces},
            {"log", m_log}, {"winner", m_phase == QLatin1String("over") ? m_game.winner() : -1}, {"ranking", ranks},
            {"stats", QJsonObject{{"rolled", m_stats.rolled}, {"sixes", m_stats.sixes}, {"sent", m_stats.sent}, {"covered", m_stats.covered},
                                  {"turns", m_stats.turns}, {"started", m_stats.started}, {"ended", m_stats.ended}}}};
}
} // namespace ludo
