// Where Back goes in Lockers (trail.js): the page before, never the same one
// twice, and never something that's gone.
//
//   make tests APP=lockerstrail
#include <QFile>
#include <QJSEngine>
#include <QTest>

class LockersTrailTest : public QObject
{
    Q_OBJECT

    QJSEngine m_js;
    QString run(const QString &what)
    {
        const QJSValue v = m_js.evaluate(what);
        return v.isError() ? QStringLiteral("error: ") + v.toString() : v.toString();
    }

  private slots:
    void initTestCase()
    {
        QFile f(QStringLiteral(TRAIL_JS));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QString js = QString::fromUtf8(f.readAll());
        js.remove(QStringLiteral(".pragma library"));   // QML's own line
        const QJSValue v = m_js.evaluate(js);
        QVERIFY2(!v.isError(), qPrintable(v.toString()));
        // "all boxes box:ubuntu" as places, and places as that
        run(QStringLiteral("var p = t => { const a = t.split(':'); return { page: a[0], selected: a[1] || '', tab: a[2] || 'overview' } };"
                           "var ps = t => t === '' ? [] : t.split(' ').map(p);"
                           "var say = l => l.map(s => s.page + (s.selected ? ':' + s.selected : '')).join(' ');"
                           "var gone = [];"
                           "var there = s => !gone.includes(s.selected);"
                           "var step = (t, here) => { const b = back(ps(t), p(here), there); return (b.to ? say([b.to]) : '-') + ' | ' + say(b.places) }"));
        QCOMPARE(run(QStringLiteral("say(ps('all box:a'))")), QStringLiteral("all box:a"));
    }

    void keepsEachPlaceOnce()
    {
        QCOMPARE(run(QStringLiteral("say(tidy(ps('all boxes'), p('box:a')))")), QStringLiteral("all boxes"));
        QCOMPARE(run(QStringLiteral("say(tidy(ps('all boxes boxes'), p('box:a')))")), QStringLiteral("all boxes"));
        QCOMPARE(run(QStringLiteral("say(tidy(ps('all boxes'), p('boxes')))")), QStringLiteral("all"));      // pressed again
        QCOMPARE(run(QStringLiteral("say(tidy(ps('box:a box:b'), p('box:a')))")), QStringLiteral("box:a box:b"));   // two boxes are two places
        QCOMPARE(run(QStringLiteral("tidy(ps(Array(80).fill('all images').join(' ')), p('data')).length")), QStringLiteral("50"));
    }

    void goesBackOneStepAtATime()
    {
        QCOMPARE(run(QStringLiteral("step('all images', 'newContainer')")), QStringLiteral("images | all"));
        QCOMPARE(run(QStringLiteral("step('all', 'images')")), QStringLiteral("all | "));
        QCOMPARE(run(QStringLiteral("step('', 'box:a')")), QStringLiteral("- | "));
        QCOMPARE(run(QStringLiteral("back(ps('all item:web:logs'), p('images'), there).to.tab")), QStringLiteral("logs"));
    }

    void passesWhatIsGone()
    {
        run(QStringLiteral("gone = ['a']"));
        QCOMPARE(run(QStringLiteral("step('all boxes box:a', 'images')")), QStringLiteral("boxes | all"));
        QCOMPARE(run(QStringLiteral("step('boxes box:a', 'boxes')")), QStringLiteral("- | "));   // only where we are is left
        QCOMPARE(run(QStringLiteral("step('all boxes box:a boxes box:a', 'boxes')")), QStringLiteral("all | "));
        run(QStringLiteral("gone = []"));
        QCOMPARE(run(QStringLiteral("say(without(ps('all boxes box:a images box:a'), p('boxes'), p('box:a')))")), QStringLiteral("all boxes images"));
        QCOMPARE(run(QStringLiteral("say(without(ps('all boxes box:a'), p('boxes'), p('box:a')))")), QStringLiteral("all"));
    }

    void forgetsTheFormThatMadeIt()
    {
        QCOMPARE(run(QStringLiteral("say(withoutPage(ps('all boxes newBox'), p('box:new'), 'newBox'))")), QStringLiteral("all boxes"));
        QCOMPARE(run(QStringLiteral("say(withoutPage(ps('boxes newBox images newBox images'), p('box:new'), 'newBox'))")), QStringLiteral("boxes images"));
    }
};

QTEST_GUILESS_MAIN(LockersTrailTest)
#include "tst_lockerstrail.moc"
