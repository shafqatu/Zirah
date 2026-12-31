// Whether an app's request for the Arrange card holds (../arrangegate.hpp):
// its own window only, only while the person is at it, and not too often.
// make tests APP=arrangegate
#include "arrangegate.hpp"

#include <QtTest>

using namespace zirah_arrange;
using namespace std::chrono_literals;

class TestArrangeGate : public QObject {
    Q_OBJECT
    // Notes' maximize button and the room around it, at rest under the pointer
    static ask_t resting()
    {
        ask_t a;
        a.own = true; a.window = true; a.surface_width = 860;
        a.box = {51, 0, 28, 32};
        a.pointer = true; a.px = 65; a.py = 16;
        return a;
    }
private slots:
    void restingPointer()
    {
        QCOMPARE(judge(resting()), verdict_t::pointer);
        ask_t a = resting();
        a.px = 51 - 2.5; QCOMPARE(judge(a), verdict_t::pointer);      // at its edge
        a.px = 20; QCOMPARE(judge(a), verdict_t::nobody);             // on the close button: no
        a = resting(); a.pointer = false; QCOMPARE(judge(a), verdict_t::nobody);   // the pointer is on another window
        // A finger on it (a 0.5 s press on a touch screen)
        a = resting(); a.pointer = false; a.touch = true; a.tx = 60; a.ty = 10;
        QCOMPARE(judge(a), verdict_t::pointer);
    }
    void someoneElsesWindow()
    {
        ask_t a = resting();
        a.own = false;
        QCOMPARE(judge(a), verdict_t::not_own);
        a.focused = true; a.serial_recent = true;                    // whatever else holds
        QCOMPARE(judge(a), verdict_t::not_own);
        // Its own popup, a part of a window, a panel: not a window
        a = resting(); a.window = false;
        QCOMPARE(judge(a), verdict_t::not_window);
    }
    void fullScreen()
    {
        ask_t a = resting();
        a.fullscreen = true;
        QCOMPARE(judge(a), verdict_t::full_screen);
    }
    void boxes()
    {
        ask_t a = resting();
        a.box = {0, 0, 860, 600}; a.px = 65; a.py = 16;               // the whole window
        QCOMPARE(judge(a), verdict_t::bad_box);
        a.box = {400, 300, 28, 32}; a.px = 410; a.py = 310;           // down in the page
        QCOMPARE(judge(a), verdict_t::bad_box);
        a.box = {850, 0, 28, 32}; a.px = 855; a.py = 10;              // off its right edge
        QCOMPARE(judge(a), verdict_t::bad_box);
        a.box = {-10, 0, 28, 32}; a.px = 0; a.py = 10;
        QCOMPARE(judge(a), verdict_t::bad_box);
        a.box = {51, 0, 0, 32};
        QCOMPARE(judge(a), verdict_t::bad_box);
        a.box = {51, 36, 28, 28}; a.px = 60; a.py = 50;               // the top 64 points: still in
        QCOMPARE(judge(a), verdict_t::pointer);
    }
    void keysAndClicks()
    {
        // ↓ on the focused button: the window has the keyboard and the key's serial is fresh
        ask_t a = resting();
        a.pointer = false; a.focused = true; a.serial_recent = true;
        QCOMPARE(judge(a), verdict_t::key);
        a.focused = false;                                           // another window has the keyboard
        QCOMPARE(judge(a), verdict_t::nobody);
        a.focused = true; a.serial_recent = false;                   // a stale or made-up serial
        QCOMPARE(judge(a), verdict_t::nobody);
    }
    void serials()
    {
        inputs_t in;
        const auto t0 = clock::now();
        in.add(100, 101, t0);                                        // a key: press 100, release 101
        in.add(200, 200, t0 + 1s);                                   // a click
        QVERIFY(in.recent(100, t0 + 1s));
        QVERIFY(in.recent(101, t0 + 1s));
        QVERIFY(!in.recent(102, t0 + 1s));                           // never sent for a key or click
        QVERIFY(!in.recent(99, t0 + 1s));
        QVERIFY(in.recent(200, t0 + 3s));
        QVERIFY(!in.recent(100, t0 + 3s + 1ms));                     // stale: over 3 s old
        QVERIFY(!in.recent(200, t0 + 4s + 1ms));
        QVERIFY(!in.recent(100, t0 - 1s));                           // (a clock that went back)
        // Serials past 2³² go round
        inputs_t round;
        round.add(0xfffffffe, 1, t0);
        QVERIFY(round.recent(0xffffffff, t0));
        QVERIFY(round.recent(0, t0));
        QVERIFY(round.recent(1, t0));
        QVERIFY(!round.recent(2, t0));
        QVERIFY(!round.recent(0xfffffffd, t0));
        // Only the latest few are kept
        inputs_t many;
        for (uint32_t s = 1; s <= 40; ++s) many.add(s, s, t0);
        QVERIFY(many.recent(40, t0));
        QVERIFY(many.recent(25, t0));
        QVERIFY(!many.recent(5, t0));
    }
    void rate()
    {
        rate_t r;
        const auto t0 = clock::now();
        // Four in a row (a pause between each), then no more for now
        QVERIFY(r.take(t0));
        QVERIFY(r.take(t0 + 200ms));
        QVERIFY(r.take(t0 + 400ms));
        QVERIFY(r.take(t0 + 600ms));
        QVERIFY(!r.take(t0 + 800ms));
        // Then about one a second
        QVERIFY(r.take(t0 + 1800ms));
        QVERIFY(!r.take(t0 + 1900ms));
        QVERIFY(r.take(t0 + 3000ms));
        // Never two within 150 ms, even with room left
        rate_t q;
        QVERIFY(q.take(t0));
        QVERIFY(!q.take(t0 + 50ms));
        QVERIFY(!q.take(t0 + 100ms));                                // (and asking on keeps it shut)
        QVERIFY(q.take(t0 + 300ms));
        // One that hammers gets nothing while it does
        rate_t h;
        int took = 0;
        for (int i = 0; i < 200; ++i) took += h.take(t0 + i * 10ms) ? 1 : 0;
        QCOMPARE(took, 1);
        // A long rest fills it again, but no fuller than four
        QVERIFY(h.take(t0 + 60s));
        QVERIFY(h.take(t0 + 60s + 200ms));
        QVERIFY(h.take(t0 + 60s + 400ms));
        QVERIFY(h.take(t0 + 60s + 600ms));
        QVERIFY(!h.take(t0 + 60s + 800ms));
    }
};

QTEST_GUILESS_MAIN(TestArrangeGate)
#include "tst_arrangegate.moc"
