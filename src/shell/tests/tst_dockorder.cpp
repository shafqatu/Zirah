// Where an app dragged along the dock goes, and the saved list after it
// (../DockOrder.js): make tests APP=dockorder
#include <QFile>
#include <QJSEngine>
#include <QtTest>

class TestDockOrder : public QObject {
    Q_OBJECT
    QJSEngine m_js;
    QString run(const QString &code)
    {
        const QJSValue v = m_js.evaluate(QStringLiteral("JSON.stringify(%1)").arg(code));
        return v.isError() ? QStringLiteral("error: ") + v.toString() : v.toString();
    }
    // A dock of `count` apps, the first `kept` kept, 58 a place: the pointer in
    // the middle of place `over` (counted with the place a guest opens)
    QString place(int over, int count, int kept, int from, bool own)
    {
        const int cells = count + (from < 0 ? 1 : 0), length = 900;
        const double start = (length - ((cells + 2) * 58 + 11)) / 2.0;
        return run(QStringLiteral("placeAt(%1, %2, 58, 11, %3, %4, %5, %6)")
                       .arg(start + over * 58 + 29).arg(length).arg(count).arg(kept).arg(from).arg(own ? "true" : "false"));
    }
private slots:
    void initTestCase()
    {
        QFile f(QStringLiteral(DOCKORDER_JS));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QString code = QString::fromUtf8(f.readAll());
        code.remove(QStringLiteral(".pragma library"));      // for QML only
        QVERIFY(!m_js.evaluate(code).isError());
    }
    void keptApp()
    {
        for (int to = 0; to < 5; ++to) QCOMPARE(place(to, 7, 5, 1, true), QString::number(to));
        QCOMPARE(place(5, 7, 5, 1, true), QStringLiteral("4"));      // past the kept ones: the last of them
        QCOMPARE(place(8, 7, 5, 1, true), QStringLiteral("4"));      // over the Trash's side
        QCOMPARE(run("placeAt(0, 900, 58, 11, 7, 5, 1, true)"), QStringLiteral("0"));
    }
    void openApp()       // open, not kept: only among the kept ones does it change anything
    {
        QCOMPARE(place(2, 7, 5, 6, true), QStringLiteral("2"));
        QCOMPARE(place(5, 7, 5, 6, true), QStringLiteral("-1"));
        QCOMPARE(place(6, 7, 5, 6, true), QStringLiteral("-1"));
    }
    void fromTheLauncher()
    {
        QCOMPARE(place(0, 7, 5, -1, false), QStringLiteral("0"));
        QCOMPARE(place(5, 7, 5, -1, false), QStringLiteral("5"));
        QCOMPARE(place(7, 7, 5, -1, false), QStringLiteral("5"));
        QCOMPARE(place(0, 0, 0, -1, false), QStringLiteral("0"));    // an empty dock
        QCOMPARE(place(6, 7, 5, 6, false), QStringLiteral("5"));     // open already, dragged from there: kept, last
    }
    void crowded()       // squeezed to fit: still the place under the pointer
    {
        // 30 apps of 58 in 800: f = 760 / (32 * 58 + 11), start 20
        const double f = 760.0 / (32 * 58 + 11);
        for (int to : {0, 7, 19, 29})
            QCOMPARE(run(QStringLiteral("placeAt(%1, 800, 58, 11, 30, 30, 3, true)").arg(20 + (to + 0.5) * 58 * f)), QString::number(to));
    }
    void tiles()
    {
        QCOMPARE(run("order(4, -1, -1)"), QStringLiteral("[0,1,2,3]"));
        QCOMPARE(run("order(4, 2, -1)"), QStringLiteral("[0,1,2,3]"));    // held outside the dock: it keeps its place
        QCOMPARE(run("order(4, 0, 2)"), QStringLiteral("[1,2,0,3]"));
        QCOMPARE(run("order(4, 3, 0)"), QStringLiteral("[3,0,1,2]"));
        QCOMPARE(run("order(4, 1, 1)"), QStringLiteral("[0,1,2,3]"));
        QCOMPARE(run("order(3, -1, 1)"), QStringLiteral("[0,-1,1,2]"));   // from the launcher: an open place
    }
    void savedList()
    {
        QCOMPARE(run("reordered(['a','b','c','d'], ['a','b','c','d'], 'a', 2)"), QStringLiteral(R"(["b","c","a","d"])"));
        QCOMPARE(run("reordered(['a','b','c','d'], ['a','b','c','d'], 'd', 0)"), QStringLiteral(R"(["d","a","b","c"])"));
        QCOMPARE(run("reordered(['a','b','c','d'], ['a','b','c','d'], 'b', 1)"), QStringLiteral(R"(["a","b","c","d"])"));
        QCOMPARE(run("reordered(['a','b'], ['a','b'], 'new', 1)"), QStringLiteral(R"(["a","new","b"])"));
        QCOMPARE(run("reordered(['a','b'], ['a','b'], 'new', 2)"), QStringLiteral(R"(["a","b","new"])"));
        QCOMPARE(run("reordered([], [], 'new', 0)"), QStringLiteral(R"(["new"])"));
        // One that isn't on this computer ("gone") keeps its place and doesn't count
        QCOMPARE(run("reordered(['a','gone','b','c'], ['a','','b','c'], 'c', 1)"), QStringLiteral(R"(["a","c","gone","b"])"));
        // The list may name an app another way than the dock does: that stays
        QCOMPARE(run("reordered(['a','Old.Name','c'], ['a','new-name','c'], 'new-name', 0)"), QStringLiteral(R"(["Old.Name","a","c"])"));
    }
};
QTEST_GUILESS_MAIN(TestDockOrder)
#include "tst_dockorder.moc"
