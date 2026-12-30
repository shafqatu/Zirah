#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// One game as the host keeps it: the seats, whose turn it is, the dice (the
// host rolls every one, L5), the computer's turns, someone who waits too long,
// and a seat whose player dropped off (the computer plays it at Normal until
// they're back, L9). Everyone else only sees state(); a player's device asks
// with roll() and move(), and the host checks each against the rules.
//
// Qt Core only (no windows); tests/tst_ludo.cpp plays whole games with it.
#include "rules.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>

namespace ludo
{
struct Seat
{
    QString kind = QStringLiteral("empty");   // you | here | nearby | computer | empty
    QString name;
    Level level = Level::Normal;   // the computer's (a seat it plays for someone uses Normal)
    QString via;                   // where they play: here | zirah | phone | computer
    QString device;                // "Zirah laptop", "a phone's browser"…
    bool connected = true;         // a nearby player's device is there
    bool filled = false;           // a nearby seat someone took
    qint64 awaySince = 0;          // ms since the epoch, when it dropped
    bool handed = false;           // the host let the computer play for them (they take it back)
    bool playing() const { return kind != QLatin1String("empty"); }
    bool computer() const { return kind == QLatin1String("computer"); }
    bool nearby() const { return kind == QLatin1String("nearby"); }
};

QString kindName(const Rules &r);   // classic | quick | teams
QJsonObject rulesJson(const Rules &r);
Rules rulesFrom(const QJsonObject &o);

class Match : public QObject
{
    Q_OBJECT

public:
    explicit Match(QObject *parent = nullptr);

    // The host's dice: a number 0..n-1 (QRandomGenerator by default; tests
    // give their own to play a game they know)
    void setRandom(std::function<quint32(quint32)> random) { m_random = std::move(random); }
    // The computer's pause before it rolls and moves; 0: only when tick() is called (tests)
    void setPace(int ms) { m_pace = ms; }

    // Before the game: the waiting room
    void setRules(const Rules &r);
    Rules rules() const { return m_rules; }
    void setSeat(int colour, const Seat &s);
    Seat seat(int colour) const { return m_seats.value(colour); }
    QList<Seat> seats() const { return m_seats; }
    // Open seats nobody took go to the computer; "" or why it can't start
    QString start();
    // Again, with the same seats and rules
    QString again();
    void stop();   // the host ended it

    // A player's device asks (the host checks): true when it was allowed.
    // roll: which of the turn's rolls the move uses (rolls()); -1, or one
    // that's gone: the first that moves anything (as older devices ask).
    // left: how many of the turn's rolls the device saw (-1: it doesn't
    // say). A move from a view older than the last move is refused: its roll
    // number points at another roll now (a second tap on a phone, or the
    // computer moved for someone who waited too long)
    bool roll(int colour);
    bool move(int colour, int piece, int roll = -1, int left = -1);
    // A nearby player's device went quiet, or came back
    void setConnected(int colour, bool on);
    // Wait for someone who dropped (no turns while it's paused), or go on
    void setPaused(bool on);
    bool paused() const { return m_paused; }
    // The host lets the computer play a player's seat for them, or gives it
    // back (the player's own device may take it back too)
    bool setHanded(int colour, bool on);

    // The computer's next step when it plays the seat whose turn it is (or
    // for someone who waited too long, slow): true when it did something
    bool tick(bool slow = false);
    // Who plays the seat whose turn it is now: the computer, for some reason?
    bool computerTurn() const;
    // How long the one whose turn it is may still think (ms; -1: no wait running)
    int slowLeftMs() const { return m_slow.isActive() ? m_slow.remainingTime() : -1; }

    // waiting | roll | move | pass (nothing can move, or the third 6: the
    // dice stays a moment, then the turn passes by itself) | over. With
    // Rules::sixesFirst a 6 is a roll again before any move, and the turn
    // then moves once with each of its rolls (rolls(), in any order)
    QString phase() const { return m_phase; }
    int turn() const { return m_turn; }
    int dice() const { return m_dice; }
    QList<int> rolls() const { return m_rolls; }   // the turn's rolls not used yet
    int winner() const { return m_game.winner(); }
    const Game &game() const { return m_game; }
    QList<int> ranking() const;
    QJsonObject state() const;
    qint64 serial() const { return m_serial; }

signals:
    void changed();
    void ended(int winner);
    // Something to say in Last moves (also in state()'s log)
    void happened(const QJsonObject &line);

private:
    void next();
    void pass(const QString &why);
    bool stacking() const { return m_rules.sixAgain && m_rules.sixesFirst; }
    int usable() const;   // the first of m_rolls that moves a piece, or -1
    void moveOn(bool moved);
    void autoWait();
    void log(const QString &kind, int colour, int other = -1, bool computer = false);
    void touch();
    void schedule();
    quint32 random(quint32 n) const;

    Rules m_rules;
    QList<Seat> m_seats{Seat{}, Seat{}, Seat{}, Seat{}};
    Game m_game;
    QString m_phase = QStringLiteral("waiting");
    int m_turn = 0, m_dice = 0, m_sixRun = 0;
    QList<int> m_rolls;   // the turn's rolls not used yet
    bool m_paused = false;
    QString m_passWhy;        // none | three | left (rolls no piece can use), while the turn passes
    bool m_slowNow = false;   // the computer moves for the one whose turn it is (they waited too long)
    QString m_slowKey;        // which roll or move m_slow waits on
    qint64 m_slowUntil = 0;   // when that wait runs out (ms since the epoch)
    QJsonArray m_log;
    struct Stats { int rolled = 0, sixes = 0, sent = 0, covered = 0, turns = 0; qint64 started = 0, ended = 0; } m_stats;
    qint64 m_serial = 1;
    int m_pace = 0;
    QTimer m_timer, m_slow, m_pass;
    std::function<quint32(quint32)> m_random;
};
} // namespace ludo
