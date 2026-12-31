// SPDX-License-Identifier: GPL-3.0-or-later
// Ludo's rules, the host's game, the computer players, the wire and the door:
// a Zirah computer joining over TLS on 127.0.0.1, and a phone's page with its
// code word and its Host header.
#include "engine/lines.h"
#include "engine/match.h"
#include "engine/rules.h"
#include "identity.h"
#include "net/finder.h"
#include "net/host.h"
#include "net/link.h"
#include "net/wire.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QSet>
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

// ---- whole games, unattended (soak) ----

// A phone's request answered later (a long-poll): then() runs with the answer
struct Call : QObject
{
    QTcpSocket s;
    QByteArray answer;
    std::function<void(const QJsonObject &, int)> then;
    Call(QObject *parent, quint16 port, const QByteArray &request, std::function<void(const QJsonObject &, int)> f)
        : QObject(parent), then(std::move(f))
    {
        connect(&s, &QTcpSocket::connected, this, [this, request] { s.write(request); });
        connect(&s, &QTcpSocket::readyRead, this, [this] { answer += s.readAll(); });
        connect(&s, &QTcpSocket::disconnected, this, [this] { answer += s.readAll(); done(); });
        connect(&s, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError e) {
            if (e != QAbstractSocket::RemoteHostClosedError) done();
        });
        s.connectToHost(QHostAddress::LocalHost, port);
    }
    ~Call() override
    {
        then = nullptr;
        QObject::disconnect(&s, nullptr, this, nullptr);
    }
    void done()
    {
        if (!then) return;
        auto f = std::move(then);
        then = nullptr;
        const int status = answer.startsWith("HTTP/1.1 ") ? answer.mid(9, 3).toInt() : 0;
        f(QJsonDocument::fromJson(answer.mid(answer.indexOf("\r\n\r\n") + 4)).object(), status);
        deleteLater();
    }
};

// What a player does with the game it's shown: roll, a move (any piece any
// of the rolls moves, as a person might pick), or nothing (not its turn)
QJsonObject decide(const QJsonObject &st, int me, QRandomGenerator &rng)
{
    if (st.value(QLatin1String("turn")).toInt() != me || st.value(QLatin1String("paused")).toBool() || st.value(QLatin1String("computer")).toBool())
        return {};
    const QString phase = st.value(QLatin1String("phase")).toString();
    if (phase == QLatin1String("roll")) return {{"a", "roll"}};
    if (phase != QLatin1String("move")) return {};
    QList<QPair<int, int>> moves;   // roll, piece
    const QJsonArray options = st.value(QLatin1String("options")).toArray();
    for (int i = 0; i < options.size(); ++i)
        for (const QJsonValue p : options.at(i).toObject().value(QLatin1String("movable")).toArray()) moves.append({i, p.toInt()});
    if (moves.isEmpty()) return {};
    const auto [roll, piece] = moves.at(int(rng.bounded(quint32(moves.size()))));
    return {{"a", "move"}, {"piece", piece}, {"roll", roll}, {"left", st.value(QLatin1String("rolls")).toArray().size()}};
}

// How long a person thinks: mostly a moment, now and then longer than the
// wait (1 s here), so the computer moves for them
int think(QRandomGenerator &rng) { return rng.bounded(100) < 3 ? 1300 : int(rng.bounded(5, 70)); }

struct SoakResult { int turns = 0, rolled = 0, slow = 0, away = 0, refused = 0, polls = 0; qint64 ms = 0; QString awayWho; };

// One whole game: red at the host, green a Zirah computer over TLS, yellow a
// phone over HTTP (or the computer), blue the computer; the host's own
// timers run (the computer's pace, the wait for someone slow, the pass)
void soakGame(Rules rules, bool withPhone, quint32 seed, SoakResult *out)
{
    QTemporaryDir hostDir, guestDir;
    Identity hostId, guestId;
    QCOMPARE(hostId.load(hostDir.path()), QString());
    QCOMPARE(guestId.load(guestDir.path()), QString());
    QRandomGenerator rng(seed);
    rules.waitSeconds = 1;
    rules.waitPicked = true;
    Match m;
    m.setPace(15);
    m.setRules(rules);
    m.setSeat(Red, seat("you"));
    Seat open = seat("nearby");
    open.name.clear();
    m.setSeat(Green, open);
    m.setSeat(Yellow, withPhone ? open : seat("computer", Level::Easy));
    m.setSeat(Blue, seat("computer", Level::Clever));
    Host host(&m, &hostId);
    Host::Limits limits;
    limits.perMinute = 1000000;   // (games here run 60 times faster than people play)
    limits.pollMs = 3000;
    host.setLimits(limits);
    host.setInfo(QStringLiteral("Rehan"), QStringLiteral("Living-room PC"));
    QCOMPARE(host.open(QHostAddress::LocalHost, 0), QString());
    const quint16 port = quint16(host.address().section(u':', -1).toInt());

    Link link(&guestId);
    link.connectTo(QHostAddress::LocalHost, port, hostId.fingerprint());
    QTRY_COMPARE_WITH_TIMEOUT(link.status(), QStringLiteral("room"), 8000);
    link.ask(QStringLiteral("Amira"), Green, QString(), QStringLiteral("Zirah laptop"));
    QTRY_COMPARE_WITH_TIMEOUT(host.visitors().size(), 1, 5000);
    host.answer(host.visitors().first().id, true);
    QTRY_COMPARE_WITH_TIMEOUT(link.status(), QStringLiteral("in"), 5000);

    struct Phone { QString token; qint64 version = 0; QJsonObject view; bool acting = false; } phone;
    int calls = 0;
    bool over = false;
    QString stalled;
    QElapsedTimer quiet, took;
    // (last: it goes first, and the timers, connections and requests that
    // use what's above go with it)
    QObject guard;
    const auto call = [&](const QByteArray &request, std::function<void(const QJsonObject &, int)> f) {
        ++calls;
        new Call(&guard, port, request, [&calls, f](const QJsonObject &o, int status) { --calls; f(o, status); });
    };
    if (withPhone) {
        bool asked = false;
        call(post("/api/join", port, {{"name", "Sam"}, {"seat", int(Yellow)}, {"code", host.code()}}), [&](const QJsonObject &o, int) {
            phone.token = o.value(QLatin1String("id")).toString();
            asked = true;
        });
        QTRY_VERIFY_WITH_TIMEOUT(asked, 5000);
        QVERIFY(!phone.token.isEmpty());
        for (const Visitor &v : host.visitors())
            if (v.status == QLatin1String("asking")) host.answer(v.id, true);
        QVERIFY(m.seat(Yellow).filled);
    }

    // Red, at the host: acts on what the window shows, which is the game itself
    bool redWaits = false;
    std::function<void()> red = [&] {
        if (redWaits || over || decide(m.state(), Red, rng).isEmpty()) return;
        redWaits = true;
        QTimer::singleShot(think(rng), &guard, [&] {
            redWaits = false;
            const QJsonObject a = decide(m.state(), Red, rng);
            if (a.value(QLatin1String("a")) == QLatin1String("roll")) m.roll(Red);
            else if (!a.isEmpty() && !m.move(Red, a.value(QLatin1String("piece")).toInt(), a.value(QLatin1String("roll")).toInt())) ++out->refused;
            red();
        });
    };
    // Green, a Zirah computer: acts on the state its link last had; now and
    // then a move is clicked twice before the host answers
    bool greenWaits = false;
    std::function<void()> green = [&] {
        if (greenWaits || over || decide(link.state(), Green, rng).isEmpty()) return;
        greenWaits = true;
        QTimer::singleShot(think(rng), &guard, [&] {
            greenWaits = false;
            const QJsonObject a = decide(link.state(), Green, rng);
            if (a.value(QLatin1String("a")) == QLatin1String("roll")) link.roll();
            else if (!a.isEmpty()) {
                const int times = rng.bounded(100) < 10 ? 2 : 1;
                for (int i = 0; i < times; ++i)
                    link.move(a.value(QLatin1String("piece")).toInt(), a.value(QLatin1String("roll")).toInt(), a.value(QLatin1String("left")).toInt());
            }
        });
    };
    // Yellow, a phone: long-polls, and taps (twice, now and then) on what its page shows
    std::function<void(const QJsonObject &)> show;
    std::function<void()> poll = [&] {
        if (over) return;
        ++out->polls;
        call(get("/api/poll?id=" + phone.token.toLatin1() + "&v=" + QByteArray::number(phone.version), port), [&](const QJsonObject &v, int status) {
            if (status == 200) show(v);
            QTimer::singleShot(status == 200 ? 0 : 300, &guard, poll);
        });
    };
    show = [&](const QJsonObject &v) {
        const qint64 at = qint64(v.value(QLatin1String("v")).toDouble());
        if (at && at < phone.version) return;   // an older answer that came late (page.js does the same)
        phone.version = at ? at : phone.version;
        phone.view = v;
        const QJsonObject st = v.value(QLatin1String("state")).toObject();
        if (phone.acting || over || decide(st, Yellow, rng).isEmpty()) return;
        phone.acting = true;
        QTimer::singleShot(think(rng), &guard, [&] {
            const QJsonObject a = decide(phone.view.value(QLatin1String("state")).toObject(), Yellow, rng);
            if (a.isEmpty()) { phone.acting = false; return; }
            QJsonObject body = a;
            body.insert(QStringLiteral("id"), phone.token);
            const int times = a.value(QLatin1String("a")) == QLatin1String("move") && rng.bounded(100) < 10 ? 2 : 1;
            auto left = std::make_shared<int>(times);
            for (int i = 0; i < times; ++i)
                call(post("/api/act", port, body), [&, left](const QJsonObject &o, int status) {
                    if (--*left == 0) phone.acting = false;
                    if (status == 200) show(o);
                });
        });
    };
    // A dice that moves nothing stays 1.6 s before the turn passes: here
    // the pass comes sooner, but now and then the host's own timer has it
    std::function<void()> passing = [&] {
        if (m.phase() != QLatin1String("pass") || rng.bounded(100) < 5) return;
        const qint64 at = m.serial();
        QTimer::singleShot(20, &guard, [&, at] {
            if (m.phase() == QLatin1String("pass") && m.serial() == at) m.tick();
        });
    };
    QObject::connect(&m, &Match::changed, &guard, [&] {
        quiet.restart();
        red();
        passing();
    });
    QObject::connect(&m, &Match::happened, &guard, [&](const QJsonObject &line) {
        const QString k = line.value(QLatin1String("k")).toString();
        if (k == QLatin1String("slow")) ++out->slow;
        if (k == QLatin1String("away")) {
            // (a Zirah computer here sends more than the host lets one send
            // in 10 s, as the game runs 60 times faster: its link is dropped
            // and comes back, as after a Wi-Fi blip)
            ++out->away;
            out->awayWho += QString::number(line.value(QLatin1String("c")).toInt());
        }
    });
    QObject::connect(&link, &Link::changed, &guard, [&] { green(); });
    // Nothing happening for 6 s with the game on: stuck (the longest wait
    // here is someone slow, 1 s, or a pass, 1.6 s)
    QTimer dog;
    QObject::connect(&dog, &QTimer::timeout, &guard, [&] {
        if (m.phase() != QLatin1String("over") && quiet.elapsed() > 6000 && stalled.isEmpty())
            stalled = QString::fromUtf8(QJsonDocument(m.state()).toJson(QJsonDocument::Compact));
    });

    quiet.start();
    took.start();
    QCOMPARE(m.start(), QString());
    dog.start(250);
    if (withPhone) poll();
    red();
    QTRY_VERIFY_WITH_TIMEOUT(m.phase() == QLatin1String("over") || !stalled.isEmpty(), 900000);
    if (!stalled.isEmpty()) QFAIL(qPrintable(QStringLiteral("stuck for 6 s: ") + stalled.left(3000)));
    out->ms = took.elapsed();
    out->turns = m.state().value(QLatin1String("stats")).toObject().value(QLatin1String("turns")).toInt();
    out->rolled = m.state().value(QLatin1String("stats")).toObject().value(QLatin1String("rolled")).toInt();
    QVERIFY(m.winner() >= 0);
    // Everyone sees the same end
    QTRY_COMPARE_WITH_TIMEOUT(qint64(link.state().value(QLatin1String("v")).toDouble()), m.serial(), 5000);
    QCOMPARE(link.state().value(QLatin1String("phase")).toString(), QStringLiteral("over"));
    if (withPhone) {
        QTRY_COMPARE_WITH_TIMEOUT(phone.view.value(QLatin1String("state")).toObject().value(QLatin1String("phase")).toString(), QStringLiteral("over"), 5000);
        QCOMPARE(qint64(phone.view.value(QLatin1String("state")).toObject().value(QLatin1String("v")).toDouble()), m.serial());
    }
    over = true;
    dog.stop();
    link.leave();
    host.close();
    QTRY_COMPARE_WITH_TIMEOUT(calls, 0, 5000);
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

    // Last moves' lines: a whole sentence for each kind and each player in
    // it. With three computer players the window read "The computer sent The
    // computer’s piece home" (0.9.13's check, 31 Dec 2026), and a piece of
    // yours sent home read with your own name, not "your piece".
    void lines()
    {
        const Who N = Who::Named, Y = Who::You, C = Who::Computer;
        // What each kind says, for everyone it can be about (Match::log)
        const QStringList everyone{"out", "sent", "home", "star", "six", "three", "none", "won", "turn-three", "turn-none"};
        const QStringList nearbyOnly{"away", "back", "slow", "handed"};   // someone on another device
        const auto check = [](const QString &kind, Who who, Who other) {
            const char *s = lineSentence(kind, who, other);
            QVERIFY2(s, qPrintable(kind));
            const QString t = QString::fromUtf8(s);
            const QString what = QStringLiteral("%1 (%2/%3): %4").arg(kind).arg(int(who)).arg(int(other)).arg(t);
            // the one who acted: by name only when they have one
            QVERIFY2(t.contains(QLatin1String("%1")) == (who == N), qPrintable(what));
            if (who == Y) QVERIFY2(t.startsWith(QLatin1String("You")) || t.contains(QLatin1String(" you ")), qPrintable(what));
            if (who == C) QVERIFY2(t.startsWith(QLatin1String("The computer ")), qPrintable(what));
            const bool dice = kind == QLatin1String("turn-none");   // (its %2 is the dice)
            if (kind != QLatin1String("sent") && kind != QLatin1String("away")) QVERIFY2(t.contains(QLatin1String("%2")) == dice, qPrintable(what));
            if (kind == QLatin1String("sent")) {
                QVERIFY2(t.endsWith(QLatin1String(" piece home")), qPrintable(what));
                QVERIFY2(t.contains(QLatin1String("%2")) == (other == N), qPrintable(what));
                if (other == Y) QVERIFY2(t.contains(QLatin1String("your piece")), qPrintable(what));
                if (other == C) QVERIFY2(t.contains(QStringLiteral("computer’s piece")), qPrintable(what));
            }
        };
        for (const QString &kind : everyone)
            for (Who who : {N, Y, C})
                for (Who other : {N, Y, C}) {
                    if (kind == QLatin1String("sent") && who == other && who != N && who != C) continue;   // (never your own)
                    check(kind, who, other);
                    if (QTest::currentTestFailed()) return;
                }
        for (const QString &kind : nearbyOnly)
            for (Who who : {N, Y}) {
                check(kind, who, N);
                if (QTest::currentTestFailed()) return;
            }

        // As the window shows them (no translations here: English)
        QCOMPARE(lineText(QStringLiteral("sent"), C, C, QStringLiteral("The computer"), QStringLiteral("The computer")),
                 QStringLiteral("The computer sent another computer’s piece home"));
        QCOMPARE(lineText(QStringLiteral("sent"), C, Y, QStringLiteral("The computer"), QStringLiteral("Zirah")), QStringLiteral("The computer sent your piece home"));
        QCOMPARE(lineText(QStringLiteral("sent"), Y, C, QStringLiteral("Zirah"), QStringLiteral("The computer")), QStringLiteral("You sent the computer’s piece home"));
        QCOMPARE(lineText(QStringLiteral("sent"), Y, N, QStringLiteral("Zirah"), QStringLiteral("Amira")), QStringLiteral("You sent Amira’s piece home"));
        QCOMPARE(lineText(QStringLiteral("sent"), N, Y, QStringLiteral("Amira"), QStringLiteral("Zirah")), QStringLiteral("Amira sent your piece home"));
        QCOMPARE(lineText(QStringLiteral("sent"), N, C, QStringLiteral("Amira"), QStringLiteral("The computer")), QStringLiteral("Amira sent the computer’s piece home"));
        QCOMPARE(lineText(QStringLiteral("sent"), C, N, QStringLiteral("The computer"), QStringLiteral("Amira")), QStringLiteral("The computer sent Amira’s piece home"));
        QCOMPARE(lineText(QStringLiteral("sent"), N, N, QStringLiteral("Amira"), QStringLiteral("Rehan")), QStringLiteral("Amira sent Rehan’s piece home"));
        QCOMPARE(lineText(QStringLiteral("star"), Y, N, QStringLiteral("Zirah"), QString()), QStringLiteral("You landed on a star: safe"));
        QCOMPARE(lineText(QStringLiteral("won"), C, N, QStringLiteral("The computer"), QString()), QStringLiteral("The computer won the game"));
        QCOMPARE(lineText(QStringLiteral("away"), N, N, QStringLiteral("Amira"), QStringLiteral("Green")), QStringLiteral("Amira went quiet: the computer took Green"));
        QCOMPARE(lineText(QStringLiteral("away"), Y, N, QStringLiteral("Zirah"), QStringLiteral("Green")), QStringLiteral("You went quiet: the computer took your seat"));
        QCOMPARE(lineText(QStringLiteral("handed"), Y, N, QStringLiteral("Zirah"), QString()), QStringLiteral("The computer plays for you now"));
        QCOMPARE(lineText(QStringLiteral("back"), Y, N, QStringLiteral("Zirah"), QString()), QStringLiteral("You’re back"));
        QCOMPARE(lineText(QStringLiteral("stopped"), Y, N, QStringLiteral("Zirah"), QString()), QStringLiteral("The host ended the game"));
        // (an "other" only counts for "sent"; pairs no game has get the sentence with the name)
        QCOMPARE(lineText(QStringLiteral("out"), Y, C, QStringLiteral("Zirah"), QStringLiteral("x")), QStringLiteral("You brought a piece out"));
        QCOMPARE(lineText(QStringLiteral("slow"), C, N, QStringLiteral("Blue"), QString()), QStringLiteral("Blue waited too long: the computer moved"));
        QCOMPARE(lineText(QStringLiteral("sent"), Y, Y, QStringLiteral("Zirah"), QStringLiteral("Zirah")), QStringLiteral("You sent Zirah’s piece home"));
        QCOMPARE(lineText(QStringLiteral("no such line"), Y, N, QStringLiteral("Zirah"), QString()), QString());
        // The turn card while a turn passes
        QCOMPARE(lineText(QStringLiteral("turn-three"), Y, N, QStringLiteral("Zirah"), QStringLiteral("6")), QStringLiteral("You rolled three 6s"));
        QCOMPARE(lineText(QStringLiteral("turn-none"), C, N, QStringLiteral("The computer"), QStringLiteral("3")), QStringLiteral("The computer rolled 3: no piece can move"));
        QCOMPARE(lineText(QStringLiteral("turn-none"), N, N, QStringLiteral("Amira"), QStringLiteral("5")), QStringLiteral("Amira rolled 5: no piece can move"));

        // Names go in once: a name with %2 in it stays as typed; the
        // translations for languages written from the right have %L1
        QCOMPARE(fillNames(QStringLiteral("%1 sent %2’s piece home"), QStringLiteral("A%2"), QStringLiteral("B%1")), QStringLiteral("A%2 sent B%1’s piece home"));
        QCOMPARE(fillNames(QStringLiteral("\u2068%L1\u2069 x \u2068%L2\u2069"), QStringLiteral("a"), QStringLiteral("b")), QStringLiteral("\u2068a\u2069 x \u2068b\u2069"));
        QCOMPARE(fillNames(QStringLiteral("100% %3 %"), QStringLiteral("a"), QStringLiteral("b")), QStringLiteral("100% %3 %"));

        // The phone page's copy: every kind, every player, as lineSentence picks them
        const QJsonObject phone = lineSentences();
        QCOMPARE(phone.size(), 14 * 3 + 9);
        QCOMPARE(phone.value(QLatin1String("turn-none/you/name")).toString(), QStringLiteral("You rolled %2: no piece can move"));
        QCOMPARE(phone.value(QLatin1String("sent/computer/computer")).toString(), QStringLiteral("The computer sent another computer’s piece home"));
        QCOMPARE(phone.value(QLatin1String("sent/name/you")).toString(), QStringLiteral("%1 sent your piece home"));
        QCOMPARE(phone.value(QLatin1String("star/you/name")).toString(), QStringLiteral("You landed on a star: safe"));
        QCOMPARE(phone.value(QLatin1String("away/computer/name")).toString(), QStringLiteral("%1 went quiet: the computer took %2"));
        for (auto it = phone.begin(); it != phone.end(); ++it) QVERIFY2(!it.value().toString().isEmpty(), qPrintable(it.key()));

        // A whole game's lines, read by Red's player (with Green a friend by
        // name, Yellow and Blue computer players): each has its sentence,
        // none pastes "The computer" or a name where "you" belongs
        Match m;
        m.setPace(0);
        quint32 x = 11;
        m.setRandom([&x](quint32 n) { x = x * 1664525u + 1013904223u; return (x >> 8) % n; });
        for (int c = 0; c < 4; ++c) m.setSeat(c, seat("computer"));
        QList<QJsonObject> all;
        connect(&m, &Match::happened, this, [&all](const QJsonObject &l) { all << l; });
        QCOMPARE(m.start(), QString());
        for (int steps = 0; m.phase() != QLatin1String("over") && steps < 40000; ++steps) QVERIFY(m.tick());
        QCOMPARE(m.phase(), QStringLiteral("over"));
        const Who roles[] = {Y, N, C, C};
        const QString names[] = {QStringLiteral("Zirah"), QStringLiteral("Amira"), QStringLiteral("The computer"), QStringLiteral("The computer")};
        QSet<QString> kinds;
        int sent = 0;
        for (const QJsonObject &l : std::as_const(all)) {
            const QString kind = l.value(QLatin1String("k")).toString();
            const int c = l.value(QLatin1String("c")).toInt(), o = l.value(QLatin1String("o")).toInt(-1);
            const bool other = kind == QLatin1String("sent") && o >= 0;
            const QString text = lineText(kind, roles[c], other ? roles[o] : N, names[c], other ? names[o] : QString());
            QVERIFY2(!text.isEmpty(), qPrintable(kind));
            QVERIFY2(!text.contains(QStringLiteral("The computer’s")) && !text.contains(QLatin1String("Zirah")) && !text.contains(u'%'), qPrintable(text));
            QVERIFY2(text.startsWith(QLatin1String(c == 0 ? "You" : c == 1 ? "Amira" : "The computer")), qPrintable(text));
            kinds.insert(kind);
            sent += kind == QLatin1String("sent");
        }
        QVERIFY(sent > 0);
        qInfo("lines: a game of %lld lines, %d of them a piece sent home; kinds %s", qsizetype(all.size()), sent,
              qPrintable(QStringList(kinds.begin(), kinds.end()).join(u' ')));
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
    // ---- whole games, unattended: the host's timers running, a Zirah
    // computer and a phone playing over the network, for stalls (the user,
    // 31 Dec 2026: "sometimes they cannot roll and things get stuck").
    // ZIRAH_LUDO_SOAK=N plays N rounds of every setup (a round takes about
    // 4 min: give QTEST_FUNCTION_TIMEOUT enough); else one quick game.
    void soak()
    {
        if (!QSslSocket::supportsSsl()) QSKIP("no TLS here");
        Rules plain = Rules::classic();
        plain.sixesFirst = false;
        struct Setup { const char *name; Rules rules; bool phone; };
        QList<Setup> setups{{"classic, 6s first, one guest", Rules::classic(), false}, {"classic, 6s first, two guests", Rules::classic(), true},
                            {"classic, two guests", plain, true}, {"quick, two guests", Rules::quickGame(), true}, {"teams, two guests", Rules::teamGame(), true}};
        const int rounds = qEnvironmentVariableIntValue("ZIRAH_LUDO_SOAK");
        if (rounds <= 0) setups = {{"quick, two guests", Rules::quickGame(), true}};
        int games = 0;
        for (int round = 0; round < std::max(1, rounds); ++round)
            for (const Setup &setup : setups) {
                SoakResult r;
                soakGame(setup.rules, setup.phone, quint32(1000 * round + games + 1), &r);
                if (QTest::currentTestFailed()) {
                    qWarning("soak: game %d (%s) failed", games + 1, setup.name);
                    return;
                }
                ++games;
                qInfo("soak: game %d, %s: %d turns, %d rolls, %d slow, %d away (%s), %d refused, %d polls, %lld ms", games, setup.name, r.turns,
                      r.rolled, r.slow, r.away, qPrintable(r.awayWho), r.refused, r.polls, r.ms);
            }
        qInfo("soak: %d whole games, none stuck", games);
    }
};

QTEST_GUILESS_MAIN(TestLudo)
#include "tst_ludo.moc"
