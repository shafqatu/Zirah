// SPDX-License-Identifier: GPL-3.0-or-later
// Ludo's rules, the host's game, the computer players, the wire and the door:
// a Zirah computer joining over TLS on 127.0.0.1, and a phone's page with its
// code word and its Host header.
#include "engine/match.h"
#include "engine/rules.h"
#include "identity.h"
#include "net/finder.h"
#include "net/host.h"
#include "net/link.h"
#include "net/wire.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QSslSocket>
#include <QTcpSocket>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QTemporaryDir>
#include <QTest>
#include <QUdpSocket>

#include <memory>

using namespace ludo;

namespace
{
Seat seat(const char *kind, Level level = Level::Normal)
{
    Seat s;
    s.kind = QString::fromLatin1(kind);
    s.level = level;
    s.name = s.kind == QLatin1String("computer") ? QString() : QStringLiteral("P");
    s.via = s.kind == QLatin1String("computer") ? QStringLiteral("computer") : QStringLiteral("here");
    return s;
}

// Dice we choose: each roll takes the next number (1–6)
struct Dice
{
    QList<int> rolls;
    int at = 0;
    void set(const QList<int> &r) { rolls = r; at = 0; }
    std::function<quint32(quint32)> fn()
    {
        return [this](quint32 n) -> quint32 {
            if (n != 6) return 0;   // the computer's own random choices
            const int d = at < rolls.size() ? rolls.at(at++) : 3;
            return quint32(d - 1);
        };
    }
};

// The same, without blocking the host (it lives on this thread): a socket
// that's read as the event loop turns
struct Asker
{
    QTcpSocket s;
    QByteArray answer;
    bool done = false;
    Asker(quint16 port, const QByteArray &request)
    {
        QObject::connect(&s, &QTcpSocket::connected, &s, [this, request] { s.write(request); });
        QObject::connect(&s, &QTcpSocket::readyRead, &s, [this] { answer += s.readAll(); });
        QObject::connect(&s, &QTcpSocket::disconnected, &s, [this] { answer += s.readAll(); done = true; });
        s.connectToHost(QHostAddress::LocalHost, port);
    }
    int status() const { return answer.startsWith("HTTP/1.1 ") ? answer.mid(9, 3).toInt() : 0; }
    QJsonObject json() const { return QJsonDocument::fromJson(answer.mid(answer.indexOf("\r\n\r\n") + 4)).object(); }
};
QByteArray get(const QByteArray &path, quint16 port, const QByteArray &host = {})
{
    return "GET " + path + " HTTP/1.1\r\nHost: " + (host.isEmpty() ? "127.0.0.1:" + QByteArray::number(port) : host) + "\r\n\r\n";
}
QByteArray post(const QByteArray &path, quint16 port, const QJsonObject &body)
{
    const QByteArray b = QJsonDocument(body).toJson(QJsonDocument::Compact);
    return "POST " + path + " HTTP/1.1\r\nHost: 127.0.0.1:" + QByteArray::number(port) + "\r\nContent-Type: application/json\r\nContent-Length: "
         + QByteArray::number(b.size()) + "\r\n\r\n" + b;
}
}

class TestLudo : public QObject
{
    Q_OBJECT

private slots:
    // ---- the board ----
    void board()
    {
        QCOMPARE(trackIndex(Red, 0), 1);
        QCOMPARE(trackIndex(Green, 0), 14);
        QCOMPARE(trackIndex(Blue, 50), (40 + 50) % 52);
        QCOMPARE(trackIndex(Red, 51), -1);   // the lane isn't the track
        for (int s : kStart) QVERIFY(isSafe(s));
        for (int s : kStars) QVERIFY(isSafe(s));
        QVERIFY(!isSafe(5));
        QCOMPARE(partner(Red), int(Yellow));
        QCOMPARE(partner(Blue), int(Green));
        // Every colour's last track square is the one before its lane: 50 squares on
        for (int c = 0; c < kColours; ++c) QCOMPARE((trackIndex(c, 50) + 2) % kTrack, kStart.at(size_t(c)));
    }

    // ---- the rules and their switches ----
    void leaveTheYard()
    {
        Game g;
        g.start(Rules::classic(), {true, true, false, false});
        QCOMPARE(g.place[0][0], kYard);
        QCOMPARE(g.target(Red, 0, 5), kYard);
        QCOMPARE(g.target(Red, 0, 6), 0);
        QCOMPARE(g.movable(Red, 1).size(), size_t(0));
        Rules any = Rules::classic();
        any.sixToLeave = false;
        g.start(any, {true, true, false, false});
        QCOMPARE(g.target(Red, 0, 1), 0);
        QCOMPARE(g.target(Red, 0, 4), kYard);
    }

    void sendHome()
    {
        Game g;
        g.start(Rules::classic(), {true, true, false, false});
        // Green on the track where red lands next: square 1 + 10 = 11 (not safe)
        g.place[Red][0] = 7;    // red's square 8
        g.place[Green][0] = 49; // green's 14 + 49 = 63 → 11
        QCOMPARE(trackIndex(Green, 49), 11);
        QCOMPARE(trackIndex(Red, 10), 11);
        const MoveResult r = g.move(Red, 0, 3);
        QVERIFY(r.ok);
        QCOMPARE(r.to, 10);
        QCOMPARE(r.sent.size(), size_t(1));
        QCOMPARE(g.place[Green][0], kYard);

        // On a star nobody is sent home, unless that switch is off
        g.start(Rules::classic(), {true, true, false, false});
        g.place[Red][0] = 5;           // red's 6
        g.place[Green][0] = 9 - 14 + 52; // green on the star at 9
        QCOMPARE(trackIndex(Green, g.place[Green][0]), 9);
        QVERIFY(g.move(Red, 0, 3).sent.empty());
        QCOMPARE(g.place[Green][0], 47);
        Rules open = Rules::classic();
        open.safeSquares = false;
        g.start(open, {true, true, false, false});
        g.place[Red][0] = 5;
        g.place[Green][0] = 47;
        QCOMPARE(g.move(Red, 0, 3).sent.size(), size_t(1));
        // And with landing-sends-home off, they share the square
        Rules kind = Rules::classic();
        kind.capture = false;
        g.start(kind, {true, true, false, false});
        g.place[Red][0] = 7;
        g.place[Green][0] = 49;
        QVERIFY(g.move(Red, 0, 3).sent.empty());
        QCOMPARE(g.place[Green][0], 49);
    }

    void exactHome()
    {
        Game g;
        g.start(Rules::classic(), {true, true, false, false});
        g.place[Red][0] = 53;
        QCOMPARE(g.target(Red, 0, 4), kYard);   // 57: too far
        QCOMPARE(g.target(Red, 0, 3), kHome);
        const MoveResult r = g.move(Red, 0, 3);
        QVERIFY(r.reachedHome);
        Rules loose = Rules::classic();
        loose.exactHome = false;
        g.start(loose, {true, true, false, false});
        g.place[Red][0] = 53;
        QCOMPARE(g.target(Red, 0, 6), kHome);
    }

    void blocks()
    {
        Rules r = Rules::classic();
        r.blocks = true;
        Game g;
        g.start(r, {true, true, false, false});
        // Two green pieces on track square 11; red at its 8 can't pass them
        g.place[Green][0] = g.place[Green][1] = 49;
        g.place[Red][0] = 7;
        QVERIFY(g.blocked(11, Red));
        QVERIFY(!g.blocked(11, Green));   // a colour isn't blocked by itself
        QCOMPARE(g.target(Red, 0, 2), 9);
        QCOMPARE(g.target(Red, 0, 3), kYard);
        QCOMPARE(g.target(Red, 0, 5), kYard);
        // Off (the default), a pair is passed and landing on it sends both home
        g.start(Rules::classic(), {true, true, false, false});
        g.place[Green][0] = g.place[Green][1] = 49;
        g.place[Red][0] = 7;
        QCOMPARE(g.move(Red, 0, 3).sent.size(), size_t(2));
    }

    void quickAndTeams()
    {
        Game g;
        g.start(Rules::quickGame(), {true, false, true, false});
        QCOMPARE(g.pieces(), 2);
        QCOMPARE(g.place[Red][0], 0);   // one starts out
        QCOMPARE(g.place[Red][1], kYard);
        QCOMPARE(g.movable(Red, 2), std::vector<int>{0});

        g.start(Rules::teamGame(), {true, true, true, true});
        for (int p = 0; p < 4; ++p) g.place[Red][p] = kHome;
        QVERIFY(g.finished(Red));
        QCOMPARE(g.mover(Red), int(Yellow));   // red now moves yellow's pieces
        QCOMPARE(g.winner(), -1);
        g.place[Yellow][0] = 0;
        QCOMPARE(g.movable(Red, 3), std::vector<int>{0});
        QVERIFY(g.move(Red, 0, 3).ok);
        QCOMPARE(g.place[Yellow][0], 3);
        for (int p = 0; p < 4; ++p) g.place[Yellow][p] = kHome;
        QCOMPARE(g.winner(), int(Red));
        QVERIFY(g.friends(Red, Yellow));
        // Partners don't send each other home
        g.start(Rules::teamGame(), {true, true, true, true});
        g.place[Red][0] = 7;
        g.place[Yellow][0] = 36;   // yellow's 27 + 36 = 63 → 11
        QVERIFY(g.move(Red, 0, 3).sent.empty());
    }

    // ---- the computer ----
    void computerChoices()
    {
        Game g;
        g.start(Rules::classic(), {true, true, false, false});
        g.place[Red][0] = 7;    // can send green home with a 3
        g.place[Red][1] = 20;
        g.place[Green][0] = 49;
        for (Level l : {Level::Normal, Level::Clever}) QCOMPARE(choose(g, Red, 3, l, 0.5), 0);
        // Easy still picks a piece that can move
        for (double x : {0.0, 0.3, 0.99}) {
            const int p = choose(g, Red, 3, Level::Easy, x);
            QVERIFY(p == 0 || p == 1);
        }
        // Out of the yard with a 6 when nothing better
        g.start(Rules::classic(), {true, true, false, false});
        g.place[Red][1] = 30;
        QCOMPARE(choose(g, Red, 6, Level::Clever, 0.1), 0);
    }

    void wholeGames()
    {
        // Four computers, each level, every kind of game: a game always ends
        // with a winner, and the order puts the winner first
        Rules eachSix = Rules::classic();
        eachSix.sixesFirst = false;   // a move after each 6, as before "Roll all your 6s first"
        for (const Rules &r : {Rules::classic(), eachSix, Rules::quickGame(), Rules::teamGame()})
            for (Level l : {Level::Easy, Level::Normal, Level::Clever}) {
                Match m;
                m.setPace(0);
                m.setRules(r);
                quint32 x = 7;
                m.setRandom([&x](quint32 n) { x = x * 1664525u + 1013904223u; return (x >> 8) % n; });
                for (int c = 0; c < 4; ++c) m.setSeat(c, seat("computer", l));
                QCOMPARE(m.start(), QString());
                QSignalSpy ended(&m, &Match::ended);
                int steps = 0;
                while (m.phase() != QLatin1String("over") && steps < 40000) {
                    QVERIFY(m.tick());
                    ++steps;
                }
                QCOMPARE(m.phase(), QStringLiteral("over"));
                QCOMPARE(ended.count(), 1);
                const int w = m.winner();
                QVERIFY(w >= 0);
                QVERIFY(m.game().friends(m.ranking().first(), w));
                QCOMPARE(m.state().value(QLatin1String("winner")).toInt(), w);
            }
    }

    // ---- the host's game ----
    void turnsAndSixes()
    {
        Match m;
        m.setPace(0);
        Rules eachSix = Rules::classic();
        eachSix.sixesFirst = false;   // a move after each 6 (sixesFirst() has the rolls first)
        m.setRules(eachSix);
        Dice d;
        m.setRandom(d.fn());
        m.setSeat(Red, seat("you"));
        m.setSeat(Green, seat("here"));
        QCOMPARE(m.start(), QString());
        QCOMPARE(m.turn(), int(Red));
        QVERIFY(!m.roll(Green));   // not green's turn
        d.set({3});
        QVERIFY(m.roll(Red));      // no 6: nothing can leave; the dice stays a moment, then the turn passes
        QCOMPARE(m.phase(), QStringLiteral("pass"));
        QCOMPARE(m.state().value(QLatin1String("pass")).toString(), QStringLiteral("none"));
        QCOMPARE(m.dice(), 3);
        QCOMPARE(m.turn(), int(Red));
        QVERIFY(!m.roll(Red));     // nothing to roll while it passes
        QVERIFY(m.tick());         // (the pause, in a game: by itself)
        QCOMPARE(m.turn(), int(Green));
        QCOMPARE(m.phase(), QStringLiteral("roll"));
        d.set({6});
        QVERIFY(m.roll(Green));
        QCOMPARE(m.phase(), QStringLiteral("move"));
        QVERIFY(!m.move(Red, 0));
        QVERIFY(m.move(Green, 0));
        QCOMPARE(m.turn(), int(Green));   // a 6 rolls again
        QCOMPARE(m.phase(), QStringLiteral("roll"));
        d.set({6});
        QVERIFY(m.roll(Green));
        QVERIFY(m.move(Green, 0));
        d.set({6});
        QVERIFY(m.roll(Green));            // the third 6: the turn passes
        QCOMPARE(m.state().value(QLatin1String("pass")).toString(), QStringLiteral("three"));
        QVERIFY(m.tick());
        QCOMPARE(m.turn(), int(Red));
        const QJsonArray log = m.state().value(QLatin1String("log")).toArray();
        QCOMPARE(log.last().toObject().value(QLatin1String("k")).toString(), QStringLiteral("three"));
        QCOMPARE(m.state().value(QLatin1String("stats")).toObject().value(QLatin1String("sixes")).toInt(), 3);
        // Someone at this computer is never moved by the computer
        QVERIFY(!m.tick());
    }

    // "Roll all your 6s first" (on unless the host turns it off): a 6 rolls
    // again before any move; then each roll moves a piece, in the order the
    // player picks; the third 6 still passes the turn
    void sixesFirst()
    {
        QVERIFY(Rules::classic().sixesFirst);
        QVERIFY(rulesFrom(QJsonObject()).sixesFirst);   // rules kept from before it was there: on
        Rules off = Rules::classic();
        off.sixesFirst = false;
        QVERIFY(!rulesFrom(rulesJson(off)).sixesFirst);

        Match m;
        m.setPace(0);
        Dice d;
        m.setRandom(d.fn());
        m.setSeat(Red, seat("you"));
        m.setSeat(Green, seat("here"));
        QCOMPARE(m.start(), QString());
        d.set({6, 6, 4});
        QVERIFY(m.roll(Red));
        QCOMPARE(m.phase(), QStringLiteral("roll"));   // no move yet
        QVERIFY(!m.move(Red, 0));
        QVERIFY(m.roll(Red));
        QCOMPARE(m.phase(), QStringLiteral("roll"));
        QVERIFY(m.roll(Red));                          // the 4: the rolling is over
        QCOMPARE(m.phase(), QStringLiteral("move"));
        QCOMPARE(m.rolls(), (QList<int>{6, 6, 4}));
        const QJsonObject st = m.state();
        QCOMPARE(st.value(QLatin1String("rolls")).toArray(), (QJsonArray{6, 6, 4}));
        const QJsonArray options = st.value(QLatin1String("options")).toArray();
        QCOMPARE(options.size(), 3);
        QCOMPARE(options.at(0).toObject().value(QLatin1String("movable")).toArray(), (QJsonArray{0, 1, 2, 3}));
        QVERIFY(options.at(2).toObject().value(QLatin1String("movable")).toArray().isEmpty());   // a 4 can't leave the yard
        QCOMPARE(st.value(QLatin1String("dice")).toInt(), 6);   // what movable is for, as older devices read it
        QVERIFY(!m.move(Red, 0, 2));                   // the 4 can't bring a piece out
        QVERIFY(m.move(Red, 0, 1));                    // the second 6 first: piece 0 out
        QCOMPARE(m.rolls(), (QList<int>{6, 4}));
        QVERIFY(m.move(Red, 0, 1));                    // then the 4, for it
        QCOMPARE(m.game().place[Red][0], 4);
        QCOMPARE(m.turn(), int(Red));
        QVERIFY(!m.move(Red, 1, 0, 2));                // from a view one move older (two rolls): no
        QCOMPARE(m.rolls(), (QList<int>{6}));
        QVERIFY(m.move(Red, 1, 7));                    // a roll that isn't there: the first that moves anything
        QCOMPARE(m.game().place[Red][1], 0);
        QCOMPARE(m.turn(), int(Green));                // every roll used: the next player
        QCOMPARE(m.phase(), QStringLiteral("roll"));
        QVERIFY(m.rolls().isEmpty());
        // Three 6s: the turn passes, no move with any of them
        d.set({6, 6, 6});
        QVERIFY(m.roll(Green));
        QVERIFY(m.roll(Green));
        QVERIFY(m.roll(Green));
        QCOMPARE(m.phase(), QStringLiteral("pass"));
        QCOMPARE(m.state().value(QLatin1String("pass")).toString(), QStringLiteral("three"));
        QVERIFY(m.tick());
        QCOMPARE(m.turn(), int(Red));
        QCOMPARE(m.game().out(Green), 0);
        // No 6 and nothing can move: the turn passes, as ever
        d.set({3});
        QVERIFY(m.roll(Red));
        QVERIFY(m.move(Red, 0));
        d.set({2});
        QVERIFY(m.roll(Green));
        QCOMPARE(m.state().value(QLatin1String("pass")).toString(), QStringLiteral("none"));
        QVERIFY(m.tick());

        // A roll left that no piece can use (a 6 with one piece in its lane,
        // the other home): it passes after the move with the other
        Match q;
        q.setPace(0);
        q.setRules(Rules::quickGame());   // two pieces each, one starts out
        Dice e;
        q.setRandom(e.fn());
        q.setSeat(Red, seat("you"));
        q.setSeat(Green, seat("computer"));
        QCOMPARE(q.start(), QString());
        const auto red = [&](const QList<int> &rolls, int piece) {
            e.set(rolls);
            for (int i = 0; i < rolls.size(); ++i) QVERIFY(q.roll(Red));
            while (q.turn() == Red && q.phase() == QLatin1String("move")) QVERIFY(q.move(Red, piece));
        };
        const auto green = [&] {
            e.set({1, 1, 1});
            for (int i = 0; i < 6 && q.turn() == Green; ++i) QVERIFY(q.tick());
            QCOMPARE(q.turn(), int(Red));
        };
        for (int i = 0; i < 11; ++i) { red({5}, 0); green(); }
        red({1}, 0);
        QCOMPARE(q.game().place[Red][0], kHome);
        green();
        red({6, 2}, 1);                                // piece 1 out, and 2 on
        QCOMPARE(q.game().place[Red][1], 2);
        green();
        for (int i = 0; i < 10; ++i) { red({5}, 1); green(); }
        QCOMPARE(q.game().place[Red][1], 52);          // in its lane: a 6 is too many
        e.set({6, 3});
        QVERIFY(q.roll(Red));
        QVERIFY(q.roll(Red));
        QCOMPARE(q.phase(), QStringLiteral("move"));
        QVERIFY(!q.move(Red, 1, 0));
        QVERIFY(q.move(Red, 1, 1));
        QCOMPARE(q.game().place[Red][1], 55);
        QCOMPARE(q.phase(), QStringLiteral("pass"));
        QCOMPARE(q.state().value(QLatin1String("pass")).toString(), QStringLiteral("left"));
        QCOMPARE(q.state().value(QLatin1String("rolls")).toArray(), (QJsonArray{6}));
        QVERIFY(q.tick());
        QCOMPARE(q.turn(), int(Green));

        // The computer picks the roll too: one that moves something
        Game g;
        g.start(Rules::classic(), {true, true, false, false});
        QCOMPARE(chooseRoll(g, Red, {3, 6}, Level::Normal, 0.5).roll, 1);
        QCOMPARE(chooseRoll(g, Red, {3, 6}, Level::Easy, 0.9).roll, 1);
        QCOMPARE(chooseRoll(g, Red, {3, 4}, Level::Clever, 0.5).roll, -1);
        QVERIFY(chooseRoll(g, Red, {6, 6, 2}, Level::Clever, 0.5).piece >= 0);
    }

    void dropAndCome()
    {
        Match m;
        m.setPace(0);
        Dice d;
        m.setRandom(d.fn());
        Seat far = seat("nearby");
        far.filled = true;
        far.via = QStringLiteral("phone");
        m.setSeat(Red, seat("you"));
        m.setSeat(Yellow, far);
        QCOMPARE(m.start(), QString());
        d.set({2});
        m.roll(Red);
        m.tick();   // nothing moves: the turn passes
        QCOMPARE(m.turn(), int(Yellow));
        QVERIFY(!m.computerTurn());
        m.setConnected(Yellow, false);
        QVERIFY(m.computerTurn());   // the computer plays yellow until Sam is back
        d.set({4});
        QVERIFY(m.tick());   // the computer rolls for yellow: nothing moves
        QVERIFY(m.tick());
        QCOMPARE(m.turn(), int(Red));
        QCOMPARE(m.state().value(QLatin1String("stats")).toObject().value(QLatin1String("covered")).toInt(), 1);
        // The host may wait instead: nothing moves while it's paused
        d.set({1});
        m.roll(Red);
        m.setPaused(true);
        QVERIFY(!m.tick());
        m.setConnected(Yellow, true);   // back: the game goes on, theirs again
        QVERIFY(!m.paused());
        QVERIFY(!m.computerTurn());
        // An open seat nobody took goes to the computer
        Match n;
        n.setSeat(Red, seat("you"));
        n.setSeat(Blue, seat("nearby"));
        QCOMPARE(n.start(), QString());
        QVERIFY(n.seat(Blue).computer());
        Match one;
        one.setSeat(Red, seat("you"));
        QCOMPARE(one.start(), QStringLiteral("seats"));
    }

    void tooSlow()
    {
        Match m;
        m.setPace(0);
        Rules r = Rules::classic();
        r.waitSeconds = 30;
        r.waitPicked = true;
        m.setRules(r);
        Dice d;
        m.setRandom(d.fn());
        m.setSeat(Red, seat("you"));
        m.setSeat(Green, seat("computer"));
        m.start();
        d.set({6, 2});
        QVERIFY(m.tick(true));   // red waited too long: the computer rolls for them, a 6: again
        QCOMPARE(m.phase(), QStringLiteral("roll"));
        QVERIFY(m.tick());       // the 2
        QCOMPARE(m.phase(), QStringLiteral("move"));
        QVERIFY(m.tick());       // and moves: the 6 first, as the 2 moves nothing yet
        QCOMPARE(m.game().place[Red][0], 0);
        QVERIFY(m.tick());       // then the 2, with the piece the 6 brought out
        QCOMPARE(m.game().place[Red][0], 2);
        QCOMPARE(m.turn(), int(Green));
        const auto rules = rulesFrom(rulesJson(r));
        QCOMPARE(rules.waitSeconds, 30);
        QJsonObject odd = rulesJson(r);
        odd.insert(QStringLiteral("wait"), 7);
        QCOMPARE(rulesFrom(odd).waitSeconds, 0);   // only never, 30 s or 1 min
        QVERIFY(rulesFrom(rulesJson(r)).waitPicked);
    }

    // The wait runs from the start of a turn: someone coming back (or a
    // reaction) while another thinks doesn't start it again
    void waitKeepsRunning()
    {
        Match m;
        m.setPace(1);
        Rules r = Rules::classic();
        r.waitSeconds = 30;
        r.waitPicked = true;
        m.setRules(r);
        Dice d;
        m.setRandom(d.fn());
        m.setSeat(Red, seat("you"));
        Seat far = seat("nearby");
        far.filled = true;
        far.via = QStringLiteral("phone");
        m.setSeat(Green, far);
        QCOMPARE(m.start(), QString());
        QCOMPARE(m.turn(), int(Red));
        QVERIFY(m.slowLeftMs() > 29000);
        QTest::qWait(600);
        m.setConnected(Green, false);
        m.setConnected(Green, true);
        QVERIFY(m.slowLeftMs() >= 0);
        QVERIFY(m.slowLeftMs() < 29700);   // still the first wait, not a new one
    }

    // The wait sets itself until the host picks it; the host lets the computer
    // play for someone, and they take the seat back
    void handOver()
    {
        Match m;
        m.setPace(0);
        Dice d;
        m.setRandom(d.fn());
        m.setSeat(Red, seat("you"));
        m.setSeat(Green, seat("here"));
        QCOMPARE(m.rules().waitSeconds, 0);    // everyone at this computer: never
        Seat far = seat("nearby");
        far.filled = true;
        far.via = QStringLiteral("phone");
        m.setSeat(Yellow, far);
        QCOMPARE(m.rules().waitSeconds, 60);   // someone on another device: 1 min
        Rules picked = m.rules();
        picked.waitSeconds = 30;
        picked.waitPicked = true;
        m.setRules(picked);
        m.setSeat(Yellow, far);
        QCOMPARE(m.rules().waitSeconds, 30);   // the host's pick stays
        QVERIFY(!m.setHanded(Yellow, true));   // not before the game
        QCOMPARE(m.start(), QString());
        QVERIFY(!m.setHanded(Blue, true));     // nobody there
        d.set({3});
        QVERIFY(m.roll(Red));
        QVERIFY(m.tick());
        QCOMPARE(m.turn(), int(Green));
        QVERIFY(!m.tick());                    // someone at this computer: theirs
        QVERIFY(m.setHanded(Green, true));     // "Let the computer play for …"
        QVERIFY(m.computerTurn());
        QCOMPARE(m.state().value(QLatin1String("log")).toArray().last().toObject().value(QLatin1String("k")).toString(), QStringLiteral("handed"));
        d.set({5});
        QVERIFY(m.tick());                     // it rolls for them; nothing moves
        QVERIFY(m.tick());
        QCOMPARE(m.turn(), int(Yellow));
        QVERIFY(m.state().value(QLatin1String("seats")).toArray().at(Green).toObject().value(QLatin1String("handed")).toBool());
        QVERIFY(m.setHanded(Green, false));    // and back
        QVERIFY(!m.setHanded(Green, false));
        QCOMPARE(m.state().value(QLatin1String("log")).toArray().last().toObject().value(QLatin1String("k")).toString(), QStringLiteral("back"));
        QVERIFY(!m.seat(Green).handed);
    }

    // ---- the wire ----
    void frames()
    {
        const QByteArray a = frame({{"t", "roll"}}), b = frame({{"t", "move"}, {"piece", 2}});
        FrameReader r;
        QList<QJsonObject> got = r.feed(a.left(3));
        QVERIFY(got.isEmpty());
        got = r.feed(a.mid(3) + b);
        QCOMPARE(got.size(), 2);
        QCOMPARE(got.at(1).value(QLatin1String("piece")).toInt(), 2);
        FrameReader big;
        big.feed(QByteArray::fromHex("00100001"));   // a megabyte: no
        QVERIFY(big.failed());
        FrameReader notJson;
        notJson.feed(QByteArray::fromHex("00000003") + "abc");
        QVERIFY(notJson.failed());
    }

    void http()
    {
        HttpReader r;
        QCOMPARE(r.feed("GET /api/poll?id=ab&v=3 HTTP/1.1\r\nHost: 10.0.0.2:8150\r\n"), HttpReader::More);
        QCOMPARE(r.feed("User-Agent: x\r\n\r\n"), HttpReader::Done);
        QCOMPARE(r.request().path, QByteArray("/api/poll"));
        QCOMPARE(r.request().param("v"), QByteArray("3"));
        QCOMPARE(r.request().headers.value("host"), QByteArray("10.0.0.2:8150"));

        HttpReader chunked;
        QCOMPARE(chunked.feed("POST /api/act HTTP/1.1\r\nHost: a\r\nTransfer-Encoding: chunked\r\n\r\n"), HttpReader::Failed);
        QCOMPARE(chunked.status(), 411);
        HttpReader two;
        QCOMPARE(two.feed("POST / HTTP/1.1\r\nHost: a\r\nContent-Length: 2\r\nContent-Length: 3\r\n\r\nab"), HttpReader::Failed);
        HttpReader huge;
        QCOMPARE(huge.feed("POST / HTTP/1.1\r\nHost: a\r\nContent-Length: 99999\r\n\r\n"), HttpReader::Failed);
        HttpReader longHead;
        QCOMPARE(longHead.feed("GET /" + QByteArray(9000, 'a') + " HTTP/1.1\r\n"), HttpReader::Failed);

        const QByteArray resp = httpResponse(200, "text/html", "x");
        QVERIFY(resp.contains("Content-Security-Policy: default-src 'none'"));
        QVERIFY(resp.contains("Cache-Control: no-store"));
    }

    void words()
    {
        QVERIFY(sameText(QStringLiteral("moss"), QStringLiteral("MOSS")));
        QVERIFY(!sameText(QStringLiteral("MOS"), QStringLiteral("MOSS")));
        QCOMPARE(cleanName(QStringLiteral("  Sam\u0000\u202E ")), QStringLiteral("Sam"));
        QCOMPARE(cleanName(QString(40, u'a')).size(), 24);
        for (int i = 0; i < 50; ++i) {
            const QString w = newCodeWord();
            QCOMPARE(w.size(), 4);
            for (QChar ch : w) QVERIFY(QStringLiteral("ABCDEFGHJKLMNPRSTUVWXYZ").contains(ch));
        }
        QVERIFY(isReaction(QStringLiteral("nice")));
        QVERIFY(!isReaction(QStringLiteral("anything typed")));   // reactions only: no chat
    }

    // ---- the door: a Zirah computer over TLS ----
    void zirahJoins()
    {
        if (!QSslSocket::supportsSsl()) QSKIP("no TLS here");
        QTemporaryDir hostDir, guestDir;
        Identity hostId, guestId;
        QCOMPARE(hostId.load(hostDir.path()), QString());
        QCOMPARE(guestId.load(guestDir.path()), QString());
        Match m;
        m.setPace(0);
        m.setSeat(Red, seat("you"));
        Seat open = seat("nearby");
        open.name.clear();
        m.setSeat(Green, open);
        Host host(&m, &hostId);
        host.setInfo(QStringLiteral("Rehan"), QStringLiteral("Living-room PC"));
        QCOMPARE(host.open(QHostAddress::LocalHost, 0), QString());
        const quint16 port = quint16(host.address().section(u':', -1).toInt());
        QVERIFY(port > 0);

        // The wrong host (another key than the one announced): no
        {
            QTemporaryDir otherDir;
            Identity other;
            QCOMPARE(other.load(otherDir.path()), QString());
            Link bad(&guestId);
            bad.connectTo(QHostAddress::LocalHost, port, other.fingerprint());
            QTRY_COMPARE_WITH_TIMEOUT(bad.status(), QStringLiteral("failed"), 8000);
            QCOMPARE(bad.why(), QStringLiteral("wrong"));
        }

        Link link(&guestId);
        link.connectTo(QHostAddress::LocalHost, port, hostId.fingerprint());
        QTRY_COMPARE_WITH_TIMEOUT(link.status(), QStringLiteral("room"), 8000);
        QCOMPARE(link.room().value(QLatin1String("name")).toString(), QStringLiteral("Rehan"));
        QSignalSpy asked(&host, &Host::asked);
        link.ask(QStringLiteral("Amira"), Green, QString(), QStringLiteral("Zirah laptop"));
        QTRY_COMPARE_WITH_TIMEOUT(link.status(), QStringLiteral("asking"), 5000);
        QCOMPARE(asked.count(), 1);
        QCOMPARE(host.visitors().size(), 1);
        host.answer(host.visitors().first().id, true);
        QTRY_COMPARE_WITH_TIMEOUT(link.status(), QStringLiteral("in"), 5000);
        QCOMPARE(link.you(), int(Green));
        QVERIFY(m.seat(Green).filled);
        QCOMPARE(m.seat(Green).name, QStringLiteral("Amira"));

        // The game: the host rolls for green when green asks, and nobody else's
        QCOMPARE(m.start(), QString());
        Dice d;
        m.setRandom(d.fn());
        d.set({6, 6});
        m.roll(Red);   // two 6s: red rolls on before any move
        m.roll(Red);
        QTRY_COMPARE_WITH_TIMEOUT(link.state().value(QLatin1String("rolls")).toArray().size(), 2, 5000);
        QCOMPARE(link.state().value(QLatin1String("phase")).toString(), QStringLiteral("roll"));
        d.set({2});
        link.roll();   // not green's turn yet: the host says no
        QTest::qWait(300);
        QCOMPARE(m.turn(), int(Red));
        QVERIFY(m.roll(Red));   // red rolls the 2: a move with each roll now
        QCOMPARE(m.phase(), QStringLiteral("move"));
        QVERIFY(m.move(Red, 0, 0));
        QVERIFY(m.move(Red, 1, 0));
        QVERIFY(m.move(Red, 0, 0));
        QCOMPARE(m.turn(), int(Green));
        d.set({6, 3});
        link.roll();
        QTRY_COMPARE_WITH_TIMEOUT(m.rolls().size(), 1, 5000);
        QTRY_COMPARE_WITH_TIMEOUT(link.state().value(QLatin1String("rolls")).toArray().size(), 1, 5000);
        link.roll();
        QTRY_COMPARE_WITH_TIMEOUT(m.phase(), QStringLiteral("move"), 5000);
        link.move(0, 1);   // the 3 can't bring a piece out: the host says no
        QTest::qWait(300);
        QCOMPARE(m.rolls(), (QList<int>{6, 3}));
        link.move(0, 0, 2);   // the 6 can
        QTRY_COMPARE_WITH_TIMEOUT(m.game().place[Green][0], 0, 5000);
        // The same click again, from the view with both rolls (it came before
        // the host's answer): roll 0 is the 3 now, and the host says no
        link.move(0, 0, 2);
        QTest::qWait(300);
        QCOMPARE(m.game().place[Green][0], 0);
        QCOMPARE(m.rolls(), (QList<int>{3}));
        link.move(0);      // and the roll left, the 3, moves it on
        QTRY_COMPARE_WITH_TIMEOUT(m.game().place[Green][0], 3, 5000);
        // A reaction goes round; typed words don't
        link.say(QStringLiteral("nice"));
        QTRY_COMPARE_WITH_TIMEOUT(host.says().size(), 1, 5000);
        link.say(QStringLiteral("hello there"));
        QTest::qWait(1700);
        QCOMPARE(host.says().size(), 1);

        // Dropping off: the computer covers; the same computer comes back to its seat
        link.leave();
        QTRY_VERIFY_WITH_TIMEOUT(!m.seat(Green).connected, 5000);
        host.close();
        QVERIFY(!host.listening());
    }

    // ---- the door: a phone's page ----
    void phoneJoins()
    {
        QTemporaryDir dir;
        Identity id;
        QCOMPARE(id.load(dir.path()), QString());
        Match m;
        m.setPace(0);
        m.setSeat(Red, seat("you"));
        Seat open = seat("nearby");
        open.name.clear();
        m.setSeat(Yellow, open);
        Host host(&m, &id);
        host.setInfo(QStringLiteral("Rehan"), QStringLiteral("Living-room PC"));
        host.setWords({{"Ask to join", "Frag mitzuspielen"}});
        QCOMPARE(host.open(QHostAddress::LocalHost, 0), QString());
        const quint16 port = quint16(host.address().section(u':', -1).toInt());

        auto run = [&](const QByteArray &request) {
            auto *a = new Asker(port, request);
            (void)QTest::qWaitFor([a] { return a->done; }, 5000);   // not done: its status() fails the check
            return std::unique_ptr<Asker>(a);
        };
        // The page, with its walls
        auto page = run(get("/", port));
        QCOMPARE(page->status(), 200);
        QVERIFY(page->answer.contains("Content-Security-Policy"));
        QVERIFY(page->answer.contains("/page.js"));
        for (const char *path : {"/page.js", "/page.css", "/mark.svg"}) QCOMPARE(run(get(path, port))->status(), 200);
        // Another name for this computer (a page elsewhere rebinding its own name here): no
        QCOMPARE(run(get("/", port, "evil.example:8150"))->status(), 403);
        QCOMPARE(run(get("/api/words", port))->json().value(QLatin1String("Ask to join")).toString(), QStringLiteral("Frag mitzuspielen"));
        QCOMPARE(run(get("/api/room", port))->json().value(QLatin1String("name")).toString(), QStringLiteral("Rehan"));

        // The wrong code word: no; the right one: asking
        QCOMPARE(run(post("/api/join", port, {{"name", "Sam"}, {"seat", 2}, {"code", "XXXX"}}))->status(), 403);
        auto joined = run(post("/api/join", port, {{"name", "Sam"}, {"seat", 2}, {"code", host.code().toLower()}}));
        QCOMPARE(joined->status(), 200);
        const QString token = joined->json().value(QLatin1String("id")).toString();
        QVERIFY(token.size() >= 20);
        QCOMPARE(host.visitors().size(), 1);
        QCOMPARE(host.visitors().first().status, QStringLiteral("asking"));
        // A seat that's taken can't be asked for
        QCOMPARE(run(post("/api/join", port, {{"name", "Zed"}, {"seat", 0}, {"code", host.code()}}))->status(), 409);

        // Let in: the poll says so, with the game
        host.answer(host.visitors().first().id, true);
        auto polled = run(get("/api/poll?id=" + token.toLatin1() + "&v=0", port));
        QCOMPARE(polled->json().value(QLatin1String("status")).toString(), QStringLiteral("in"));
        QCOMPARE(polled->json().value(QLatin1String("you")).toInt(), int(Yellow));
        QVERIFY(polled->json().contains(QLatin1String("state")));
        // Someone without the token can't act for Sam
        QCOMPARE(run(post("/api/act", port, {{"id", "not-a-token"}, {"a", "roll"}}))->status(), 404);

        // The same browser comes back with its token: its seat
        auto back = run(post("/api/join", port, {{"id", token}}));
        QCOMPARE(back->json().value(QLatin1String("id")).toString(), token);

        // Playing from the page: Sam rolls and moves; the host lets the
        // computer play for Sam, and Sam takes the seat back from the page
        QCOMPARE(m.start(), QString());
        QCOMPARE(m.rules().waitSeconds, 60);   // someone on another device: 1 min
        Dice d;
        m.setRandom(d.fn());
        d.set({3});
        QVERIFY(m.roll(Red));
        QVERIFY(m.tick());
        QCOMPARE(m.turn(), int(Yellow));
        d.set({6, 4});
        auto rolled = run(post("/api/act", port, {{"id", token}, {"a", "roll"}}));
        QCOMPARE(rolled->status(), 200);
        QCOMPARE(m.phase(), QStringLiteral("roll"));   // a 6: again, before any move
        rolled = run(post("/api/act", port, {{"id", token}, {"a", "roll"}}));
        QCOMPARE(m.phase(), QStringLiteral("move"));
        const QJsonObject seen = rolled->json().value(QLatin1String("state")).toObject();
        QCOMPARE(seen.value(QLatin1String("rolls")).toArray(), (QJsonArray{6, 4}));
        QCOMPARE(seen.value(QLatin1String("dice")).toInt(), 6);
        QCOMPARE(run(post("/api/act", port, {{"id", token}, {"a", "move"}, {"piece", 0}, {"roll", 1}}))->status(), 200);
        QCOMPARE(m.game().place[Yellow][0], kYard);    // the 4 can't bring it out
        QCOMPARE(run(post("/api/act", port, {{"id", token}, {"a", "move"}, {"piece", 0}, {"roll", 0}, {"left", 2}}))->status(), 200);
        QCOMPARE(m.game().place[Yellow][0], 0);
        QCOMPARE(m.rolls(), (QList<int>{4}));
        // A second tap on the same piece, from the page that still showed
        // both rolls: its roll 0 is the 4 now, and the host refuses it
        // (it moved the piece on with the 4 before, and the turn passed)
        QCOMPARE(run(post("/api/act", port, {{"id", token}, {"a", "move"}, {"piece", 0}, {"roll", 0}, {"left", 2}}))->status(), 200);
        QCOMPARE(m.game().place[Yellow][0], 0);
        QCOMPARE(m.rolls(), (QList<int>{4}));          // still Yellow's turn, the 4 to use
        QVERIFY(m.setHanded(Yellow, true));
        QVERIFY(m.computerTurn());
        QCOMPARE(run(post("/api/act", port, {{"id", token}, {"a", "back"}}))->status(), 200);
        QVERIFY(!m.seat(Yellow).handed);
        QVERIFY(!m.computerTurn());

        // Unknown paths and methods
        QCOMPARE(run(get("/etc/passwd", port))->status(), 404);
        QCOMPARE(run("DELETE / HTTP/1.1\r\nHost: 127.0.0.1:" + QByteArray::number(port) + "\r\n\r\n")->status(), 405);

        // The door shut: the page is gone
        host.shut();
        QVERIFY(!host.listening());
        QTcpSocket s;
        s.connectToHost(QHostAddress::LocalHost, port);
        // (refused; macOS may say "connected" to a refused port, but nothing answers)
        if (s.waitForConnected(1000)) {
            s.write(get("/", port));
            QVERIFY(!s.waitForReadyRead(1000));
        }
    }

    // ---- a long-poll waits until something happens ----
    void pollWaits()
    {
        QTemporaryDir dir;
        Identity id;
        QCOMPARE(id.load(dir.path()), QString());
        Match m;
        m.setPace(0);
        m.setSeat(Red, seat("you"));
        Seat open = seat("nearby");
        open.name.clear();
        m.setSeat(Blue, open);
        Host host(&m, &id);
        host.setInfo(QStringLiteral("Rehan"), QString());
        QCOMPARE(host.open(QHostAddress::LocalHost, 0), QString());
        const quint16 port = quint16(host.address().section(u':', -1).toInt());
        Asker join(port, post("/api/join", port, {{"name", "Sam"}, {"seat", 3}, {"code", host.code()}}));
        QTRY_VERIFY_WITH_TIMEOUT(join.done, 5000);
        const QByteArray token = join.json().value(QLatin1String("id")).toString().toLatin1();
        Asker first(port, get("/api/poll?id=" + token + "&v=0", port));
        QTRY_VERIFY_WITH_TIMEOUT(first.done, 5000);
        const qint64 v = qint64(first.json().value(QLatin1String("v")).toDouble());
        Asker wait(port, get("/api/poll?id=" + token + "&v=" + QByteArray::number(v), port));
        QTest::qWait(600);
        QVERIFY(!wait.done);   // nothing new yet: it waits
        host.answer(host.visitors().first().id, true);
        QTRY_VERIFY_WITH_TIMEOUT(wait.done, 5000);
        QCOMPARE(wait.json().value(QLatin1String("status")).toString(), QStringLiteral("in"));
        host.close();
    }

    // ---- a phone waiting for news isn't taken for gone the moment it gets it ----
    void phoneStaysWhileItWaits()
    {
        QTemporaryDir dir;
        Identity id;
        QCOMPARE(id.load(dir.path()), QString());
        Match m;
        m.setPace(0);
        Dice d;
        m.setRandom(d.fn());
        m.setSeat(Red, seat("you"));
        Seat open = seat("nearby");
        open.name.clear();
        m.setSeat(Blue, open);
        Host host(&m, &id);
        Host::Limits limits;
        limits.awayMs = 1500;
        limits.pollMs = 4000;
        host.setLimits(limits);
        host.setInfo(QStringLiteral("Rehan"), QString());
        QCOMPARE(host.open(QHostAddress::LocalHost, 0), QString());
        const quint16 port = quint16(host.address().section(u':', -1).toInt());
        Asker join(port, post("/api/join", port, {{"name", "Sam"}, {"seat", 3}, {"code", host.code()}}));
        QTRY_VERIFY_WITH_TIMEOUT(join.done, 5000);
        const QByteArray token = join.json().value(QLatin1String("id")).toString().toLatin1();
        host.answer(host.visitors().first().id, true);
        QCOMPARE(m.start(), QString());
        Asker first(port, get("/api/poll?id=" + token + "&v=0", port));
        QTRY_VERIFY_WITH_TIMEOUT(first.done, 5000);
        const qint64 v = qint64(first.json().value(QLatin1String("v")).toDouble());
        Asker wait(port, get("/api/poll?id=" + token + "&v=" + QByteArray::number(v), port));
        QTest::qWait(2000);              // longer than awayMs, but it's waiting: still here
        QVERIFY(m.seat(Blue).connected);
        d.set({3});
        QVERIFY(m.roll(Red));            // news: the wait is answered
        QTRY_VERIFY_WITH_TIMEOUT(wait.done, 5000);
        QTest::qWait(1200);              // before its next ask: still here, not "went quiet"
        QVERIFY(m.seat(Blue).connected);
        host.close();
    }

    // Looking for games nearby only listens (Network Monitor showed Ludo
    // sending with nearby join off): a host's word is still heard
    void lookingSendsNothing()
    {
        const quint16 port = 18150 + quint16(QCoreApplication::applicationPid() % 500);
        QUdpSocket ear;
        QVERIFY(ear.bind(QHostAddress::AnyIPv4, port, QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint));
        bool joined = false;
        for (const QNetworkInterface &i : QNetworkInterface::allInterfaces())
            if ((i.flags() & QNetworkInterface::IsUp) && (i.flags() & QNetworkInterface::CanMulticast)) joined = ear.joinMulticastGroup(Finder::group(), i) || joined;
        if (!joined) QSKIP("no network here that carries multicast");
        Finder looker;
        looker.setPort(port);
        QVERIFY(looker.look());
        QTest::qWait(4500);   // two of its rounds
        QVERIFY(!ear.hasPendingDatagrams());
        Finder host;
        host.setPort(port);
        const QString fp(64, u'A');
        QVERIFY(host.host([&] { return QJsonObject{{"id", "g1"}, {"name", "Rehan"}, {"kind", "classic"}, {"fp", fp}, {"open", 2}, {"port", 8150}}; }));
        QTRY_VERIFY_WITH_TIMEOUT(ear.hasPendingDatagrams(), 4000);
        QTRY_COMPARE_WITH_TIMEOUT(looker.games().size(), 1, 4000);
        QCOMPARE(looker.games().first().name, QStringLiteral("Rehan"));
        QCOMPARE(looker.games().first().open, 2);
        host.stop();   // "gone"
        QTRY_VERIFY_WITH_TIMEOUT(looker.games().isEmpty(), 4000);
    }
};

QTEST_GUILESS_MAIN(TestLudo)
#include "tst_ludo.moc"
