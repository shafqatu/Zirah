// Which little screens the Arrange card offers on which screen, where their
// parts put a window, and moving through them with the keys (../Arrange.js):
// make tests APP=arrange
#include <QFile>
#include <QJSEngine>
#include <QtTest>

class TestArrange : public QObject {
    Q_OBJECT
    QJSEngine m_js;
    QString run(const QString &code)
    {
        const QJSValue v = m_js.evaluate(QStringLiteral("JSON.stringify(%1)").arg(code));
        return v.isError() ? QStringLiteral("error: ") + v.toString() : v.toString();
    }
    QString set(int w, int h) { return run(QStringLiteral("setFor(%1, %2).join(' ')").arg(w).arg(h)); }
private slots:
    void initTestCase()
    {
        QFile f(QStringLiteral(ARRANGE_JS));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QString code = QString::fromUtf8(f.readAll());
        code.remove(QStringLiteral(".pragma library"));      // for QML only
        m_js.installExtensions(QJSEngine::TranslationExtension);   // (the names' QT_TRANSLATE_NOOP)
        const QJSValue r = m_js.evaluate(code);
        QVERIFY2(!r.isError(), qPrintable(r.toString()));
    }
    // The one rule, on the board's screens (their free area: 32 points less for the top bar)
    void layoutsPerScreen()
    {
        // Small: 1280 × 800 and 1366 × 768 (thirds would be under 460 wide)
        QCOMPARE(set(1280, 768), QStringLiteral("\"halves quarters fill\""));
        QCOMPARE(set(1366, 736), QStringLiteral("\"halves quarters fill\""));
        // 1440 × 900: six
        QCOMPARE(set(1440, 868), QStringLiteral("\"halves thirds wideL wideR quarters fill\""));
        // 2560 × 1600 at 125%: 2048 wide, eight
        QCOMPARE(set(2048, 1248), QStringLiteral("\"halves thirds wideL wideR quarters centre four fill\""));
        // ¼ + ½ + ¼ and four across from 1840 (460 each)
        QVERIFY(set(1840, 1048).contains(QStringLiteral("four")));
        QVERIFY(!set(1839, 1048).contains(QStringLiteral("four")));
        QVERIFY(!set(1839, 1048).contains(QStringLiteral("centre")));
        // Upright, 1080 × 1920: top and bottom first
        QCOMPARE(set(1080, 1888), QStringLiteral("\"stack2 stack3 halves fill\""));
        // 1380 is just wide enough for thirds (460 each)
        QVERIFY(set(1380, 868).contains(QStringLiteral("thirds")));
        QVERIFY(!set(1379, 868).contains(QStringLiteral("thirds")));
        // Quarters need 680 of height (340 each)
        QVERIFY(set(1440, 680).contains(QStringLiteral("quarters")));
        QVERIFY(!set(1440, 679).contains(QStringLiteral("quarters")));
        // A tiny screen still has the whole screen
        QCOMPARE(set(800, 568), QStringLiteral("\"fill\""));
    }
    // Every part of every layout offered is at least 460 × 340, on many sizes
    void everyPartFits()
    {
        for (int w = 640; w <= 3840; w += 37)
            for (int h = 400; h <= 2400; h += 41) {
                const QString bad = run(QStringLiteral(
                    "setFor(%1, %2).filter(id => layouts[id].parts.some((p, i) => { const b = partBox(id, i, {x: 0, y: 32, width: %1, height: %2}); "
                    "return b.width < 459 || b.height < 339 })).join(' ')").arg(w).arg(h));
                QVERIFY2(bad == QStringLiteral("\"\""), qPrintable(QStringLiteral("%1 × %2: %3").arg(w).arg(h).arg(bad)));
            }
    }
    void partBoxes()
    {
        // The board's "Left two-thirds, 960 × 868 points", under the top bar
        QCOMPARE(run("partBox('wideL', 0, {x: 0, y: 32, width: 1440, height: 868})"),
                 QStringLiteral("{\"x\":0,\"y\":32,\"width\":960,\"height\":868}"));
        QCOMPARE(run("partBox('wideL', 1, {x: 0, y: 32, width: 1440, height: 868})"),
                 QStringLiteral("{\"x\":960,\"y\":32,\"width\":480,\"height\":868}"));
        // Thirds of an odd width meet exactly and fill it
        QCOMPARE(run("[0, 1, 2].map(i => partBox('thirds', i, {x: 0, y: 0, width: 1367, height: 700}))"
                     ".map(b => b.x + '+' + b.width).join(' ')"),
                 QStringLiteral("\"0+456 456+455 911+456\""));
        QCOMPARE(run("partBox('quarters', 3, {x: 10, y: 32, width: 1441, height: 869})"),
                 QStringLiteral("{\"x\":731,\"y\":467,\"width\":720,\"height\":434}"));
        QCOMPARE(run("partBox('halves', 5, {x: 0, y: 0, width: 10, height: 10})"), QStringLiteral("null"));
        QCOMPARE(run("partBox('nothing', 0, {x: 0, y: 0, width: 10, height: 10})"), QStringLiteral("null"));
    }
    // Which part a window takes now: ringed on the card
    void partOfAWindow()
    {
        const QString area = QStringLiteral("{x: 0, y: 32, width: 1440, height: 868}");
        const QString six = QStringLiteral("setFor(1440, 868)");
        QCOMPARE(run(QStringLiteral("partOf({x: 0, y: 32, width: 720, height: 868}, %1, %2)").arg(area, six)),
                 QStringLiteral("{\"layout\":\"halves\",\"part\":0}"));
        // A left third is the Thirds' one, the first in the card's order
        QCOMPARE(run(QStringLiteral("partOf({x: 1, y: 33, width: 479, height: 867}, %1, %2)").arg(area, six)),
                 QStringLiteral("{\"layout\":\"thirds\",\"part\":0}"));
        QCOMPARE(run(QStringLiteral("partOf({x: 960, y: 32, width: 480, height: 868}, %1, %2)").arg(area, six)),
                 QStringLiteral("{\"layout\":\"thirds\",\"part\":2}"));
        QCOMPARE(run(QStringLiteral("partOf({x: 0, y: 32, width: 1440, height: 868}, %1, %2)").arg(area, six)),
                 QStringLiteral("{\"layout\":\"fill\",\"part\":0}"));
        // Floating: none
        QCOMPARE(run(QStringLiteral("partOf({x: 60, y: 88, width: 860, height: 560}, %1, %2)").arg(area, six)), QStringLiteral("null"));
        // Not one the card offers on this screen: none either
        QCOMPARE(run(QStringLiteral("partOf({x: 0, y: 32, width: 360, height: 868}, %1, %2)").arg(area, six)), QStringLiteral("null"));
        // Beside Firefox at 150 % (it took 22 of the left half) Notes is still in the right half,
        // and Firefox, 22 wider than its half, in the left one
        const QString small = QStringLiteral("{x: 0, y: 34, width: 960, height: 566}");
        QCOMPARE(run(QStringLiteral("partOf({x: 502, y: 34, width: 458, height: 566}, %1, ['halves', 'fill'])").arg(small)),
                 QStringLiteral("{\"layout\":\"halves\",\"part\":1}"));
        QCOMPARE(run(QStringLiteral("partOf({x: 0, y: 34, width: 502, height: 566}, %1, ['halves', 'fill'])").arg(small)),
                 QStringLiteral("{\"layout\":\"halves\",\"part\":0}"));
        // Not a window a third narrower than its half
        QCOMPARE(run(QStringLiteral("partOf({x: 0, y: 34, width: 320, height: 566}, %1, ['halves', 'fill'])").arg(small)), QStringLiteral("null"));
    }
    void gridSlots()
    {
        QCOMPARE(run("slotOf('halves', 1)"), QStringLiteral("\"r\""));
        QCOMPARE(run("slotOf('quarters', 2)"), QStringLiteral("\"bl\""));
        QCOMPARE(run("slotOf('fill', 0)"), QStringLiteral("\"c\""));
        QCOMPARE(run("slotOf('thirds', 0)"), QStringLiteral("\"\""));
        QCOMPARE(run("slotOf('stack2', 0)"), QStringLiteral("\"\""));
        QCOMPARE(run("rest('thirds', [0])"), QStringLiteral("[1,2]"));
        QCOMPARE(run("rest('quarters', [1, 2])"), QStringLiteral("[0,3]"));
        QCOMPARE(run("rest('fill', [0])"), QStringLiteral("[]"));
    }
    // Fill the rest asks only for parts no other window fills (c-26 in out/fixes-0913-qemu: Notes to
    // the right half asked for the left one, where Firefox already was)
    void filledParts()
    {
        const QString area = QStringLiteral("{x: 0, y: 32, width: 1440, height: 868}");
        auto filled = [&](const QString &windows, const QString &layout = QStringLiteral("halves"),
                          const QString &skip = QStringLiteral("[7]")) {
            return run(QStringLiteral("filled('%1', %2, %3, %4)").arg(layout, area, windows, skip));
        };
        // Firefox snapped in the left half (tiled 7: top, bottom, left), Notes (7) just placed in the right one
        const QString firefox = QStringLiteral("{id: 3, tiled: 7, x: 0, y: 32, width: 720, height: 868}");
        const QString notes = QStringLiteral("{id: 7, tiled: 11, x: 720, y: 32, width: 720, height: 868}");
        QCOMPARE(filled(QStringLiteral("[%1, %2]").arg(firefox, notes)), QStringLiteral("{\"parts\":[0],\"ids\":[3]}"));
        QCOMPARE(run(QStringLiteral("rest('halves', [1].concat(filled('halves', %1, [%2, %3], [7]).parts))").arg(area, firefox, notes)),
                 QStringLiteral("[]"));
        // One that only reaches in (Firefox at 150 % is 20 wider than its half) doesn't fill the other half
        const QString wide = QStringLiteral("{x: 0, y: 32, width: 960, height: 568}");
        QCOMPARE(run(QStringLiteral("filled('halves', %1, [{id: 3, tiled: 7, x: 0, y: 32, width: 500, height: 568}], [])").arg(wide)),
                 QStringLiteral("{\"parts\":[0],\"ids\":[3]}"));
        // Floating, maximized, put away or full screen: no part is filled
        QCOMPARE(filled(QStringLiteral("[{id: 3, tiled: 0, x: 0, y: 32, width: 720, height: 868}]")), QStringLiteral("{\"parts\":[],\"ids\":[]}"));
        QCOMPARE(filled(QStringLiteral("[{id: 3, tiled: 15, x: 0, y: 32, width: 1440, height: 868}]")), QStringLiteral("{\"parts\":[],\"ids\":[]}"));
        QCOMPARE(filled(QStringLiteral("[{id: 3, tiled: 7, minimized: true, x: 0, y: 32, width: 720, height: 868}]")), QStringLiteral("{\"parts\":[],\"ids\":[]}"));
        QCOMPARE(filled(QStringLiteral("[{id: 3, tiled: 7, fullscreen: true, x: 0, y: 32, width: 720, height: 868}]")), QStringLiteral("{\"parts\":[],\"ids\":[]}"));
        // Thirds: a window in the left two-thirds fills the left and the middle third; one in the left
        // half covers only half of the middle third, so that one is still asked for
        QCOMPARE(filled(QStringLiteral("[{id: 3, tiled: 7, x: 0, y: 32, width: 960, height: 868}]"), QStringLiteral("thirds"), QStringLiteral("[]")),
                 QStringLiteral("{\"parts\":[0,1],\"ids\":[3]}"));
        QCOMPARE(filled(QStringLiteral("[%1]").arg(firefox), QStringLiteral("thirds"), QStringLiteral("[]")),
                 QStringLiteral("{\"parts\":[0],\"ids\":[3]}"));
        // A window under the part just filled is still offered: Notes to the left two-thirds over
        // Firefox in the left half, Firefox may go to the right third
        QCOMPARE(filled(QStringLiteral("[%1]").arg(firefox), QStringLiteral("wideL"), QStringLiteral("[7], [0]")),
                 QStringLiteral("{\"parts\":[],\"ids\":[]}"));
        QCOMPARE(filled(QStringLiteral("[%1]").arg(firefox), QStringLiteral("wideL"), QStringLiteral("[7]")),
                 QStringLiteral("{\"parts\":[0],\"ids\":[3]}"));
        // Quarters: one in the top right
        QCOMPARE(filled(QStringLiteral("[{id: 5, tiled: 9, x: 720, y: 32, width: 720, height: 434}]"), QStringLiteral("quarters"), QStringLiteral("[]")),
                 QStringLiteral("{\"parts\":[1],\"ids\":[5]}"));
    }
    // The keys: part to part, little screen to little screen, into the foot and back
    void keys()
    {
        const QString six = QStringLiteral("setFor(1440, 868)");      // halves thirds wideL / wideR quarters fill
        auto mv = [&](const QString &at, const char *key) {
            return run(QStringLiteral("move(%1, %2, '%3', 3, 2)").arg(six, at, QLatin1String(key)));
        };
        QCOMPARE(mv("null", "right"), QStringLiteral("{\"tile\":0,\"part\":0}"));
        QCOMPARE(mv("{tile: 0, part: 0}", "right"), QStringLiteral("{\"tile\":0,\"part\":1}"));
        QCOMPARE(mv("{tile: 0, part: 1}", "right"), QStringLiteral("{\"tile\":1,\"part\":0}"));     // on into Thirds
        QCOMPARE(mv("{tile: 1, part: 0}", "left"), QStringLiteral("{\"tile\":0,\"part\":1}"));
        QCOMPARE(mv("{tile: 0, part: 0}", "left"), QStringLiteral("{\"tile\":0,\"part\":0}"));     // the first stays
        QCOMPARE(mv("{tile: 1, part: 2}", "down"), QStringLiteral("{\"tile\":4,\"part\":2}"));     // Thirds' right one → Quarters' 3rd
        QCOMPARE(mv("{tile: 2, part: 1}", "down"), QStringLiteral("{\"tile\":5,\"part\":0}"));     // → Fill's one part
        QCOMPARE(mv("{tile: 4, part: 0}", "down"), QStringLiteral("{\"foot\":1}"));
        QCOMPARE(mv("{foot: 1}", "left"), QStringLiteral("{\"foot\":0}"));
        QCOMPARE(mv("{foot: 1}", "right"), QStringLiteral("{\"foot\":1}"));
        QCOMPARE(mv("{foot: 0}", "up"), QStringLiteral("{\"tile\":3,\"part\":0}"));
        QCOMPARE(mv("{tile: 0, part: 0}", "up"), QStringLiteral("{\"tile\":0,\"part\":0}"));
        // Three little screens in one row: down goes straight to the foot
        QCOMPARE(run("move(setFor(1280, 768), {tile: 1, part: 3}, 'down', 3, 1)"), QStringLiteral("{\"foot\":0}"));
        // Four (an upright screen), the fourth alone in its row
        QCOMPARE(run("move(setFor(1080, 1888), {tile: 1, part: 2}, 'down', 3, 1)"), QStringLiteral("{\"tile\":3,\"part\":0}"));
        QCOMPARE(run("move(setFor(1080, 1888), {tile: 0, part: 1}, 'down', 3, 1)"), QStringLiteral("{\"tile\":3,\"part\":0}"));
        // No foot: the last row's down goes nowhere
        QCOMPARE(run("move(setFor(1080, 1888), {tile: 3, part: 0}, 'down', 3, 0)"), QStringLiteral("{\"tile\":3,\"part\":0}"));
    }
};

QTEST_GUILESS_MAIN(TestArrange)
#include "tst_arrange.moc"
