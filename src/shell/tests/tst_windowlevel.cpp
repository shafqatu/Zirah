// How see-through windows are, each look its own (../../common/windowlevel.h):
// looks switched back and forth, 0.9.13's one level moved, and the looks'
// names the same as Theme.qml's styles and the shell's settings.
// make tests APP=windowlevel
#include "windowlevel.h"
#include <QFile>
#include <QRegularExpression>
#include <QtTest>

namespace wl = zirah::windowlevel;

namespace {
const QStringList looks{"Frosted", "Glass", "Gel", "Unix Classic", "Gray Classic", "Mono"};

// The shell's settings as normalizePrefs leaves them: every look at its own
QVariantMap fresh()
{
    QVariantMap p;
    for (const QString &k : wl::keys()) p.insert(k, -1);
    p.insert("a11y.solid", false);
    return p;
}

// A person at the Control Panel: a look chosen, its slider moved, and what
// every window then gets (Theme.winSee) and whether the compositor blurs them
struct Desk {
    QVariantMap prefs = fresh();
    QString look = "Frosted";
    void slide(int percent) { prefs.insert(wl::keyFor(look), percent); }     // the card, in this look
    void backToOwn() { prefs.insert(wl::keyFor(look), -1); }                 // "Back to Zirah's own"
    double see() const { return wl::see(prefs, look); }
};

QString readFile(const char *path)
{
    QFile f(QString::fromUtf8(path));
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}
}

class TestWindowLevel : public QObject {
    Q_OBJECT
private slots:
    void lookIds()
    {
        const QStringList ids{"frosted", "glass", "gel", "unix", "gray", "mono"};
        for (int i = 0; i < looks.size(); ++i) {
            QCOMPARE(wl::lookId(looks[i]), ids[i]);
            QCOMPARE(wl::keyFor(looks[i]), "look.window." + ids[i]);
            QCOMPARE(wl::keys()[i], "look.window." + ids[i]);
        }
        QCOMPARE(wl::lookId("Someone's own look"), QStringLiteral("frosted"));   // drawn as Frosted by Theme.qml too
    }

    // Theme.qml's style for each look, which the card and the shell's cards
    // put after "look.window." in QML: the same names as here
    void sameAsTheme()
    {
        const QString theme = readFile(THEME_QML);
        QVERIFY(!theme.isEmpty());
        QHash<QString, QString> styleOf;                  // the variable ("unix") → its style
        const QRegularExpression def("const (\\w+) = Object\\.assign\\(\\{\\}, frosted, \\{\\s*style: \"(\\w+)\"");
        for (auto m = def.globalMatch(theme); m.hasNext();) { const auto g = m.next(); styleOf.insert(g.captured(1), g.captured(2)); }
        QVERIFY(theme.contains(QRegularExpression("const frosted = \\{\\s*style: \"frosted\"")));
        styleOf.insert("frosted", "frosted");
        const QRegularExpression all("const all = \\{([^}]*)\\}");
        const auto table = all.match(theme);
        QVERIFY(table.hasMatch());
        int seen = 0;
        const QRegularExpression pair("\"([^\"]+)\": (\\w+)");
        for (auto m = pair.globalMatch(table.captured(1)); m.hasNext(); ++seen) {
            const auto g = m.next();
            QVERIFY2(styleOf.contains(g.captured(2)), qPrintable(g.captured(2)));
            QCOMPARE(wl::lookId(g.captured(1)), styleOf.value(g.captured(2)));
        }
        QCOMPARE(seen, looks.size());
        // …and the QML that reads and writes them
        QVERIFY(readFile(CARD_QML).contains(QStringLiteral("\"look.window.\" + look")));
        QVERIFY(readFile(SHELL_MAIN_QML).contains(QStringLiteral("seeFor(\"look.window.\" + Theme.t.style)")));
    }

    // Each of them a setting of the shell's, starting at the look's own
    void shellSettings()
    {
        const QString shell = readFile(SHELL_CPP);
        QVERIFY(!shell.isEmpty());
        for (const QString &k : wl::keys()) QVERIFY2(shell.contains("{\"" + k + "\", -1, {}}"), qPrintable(k));
        QVERIFY(!shell.contains(QStringLiteral("{\"look.window\", -1")));
    }

    // The person's words: switching looks brings back that look's level, its
    // own until they change it there
    void switchingBackAndForth()
    {
        Desk d;
        for (const QString &l : looks) { d.look = l; QCOMPARE(d.see(), -1.0); }   // every look at its own

        d.look = "Glass"; d.slide(70);
        QCOMPARE(d.see(), 0.7);
        d.look = "Gel";                                      // Gel never set: its own (Solid)
        QCOMPARE(d.see(), -1.0);
        QVERIFY(!wl::open(d.prefs, d.look));
        d.slide(60);
        QCOMPARE(d.see(), 0.6);
        QVERIFY(wl::open(d.prefs, d.look));
        d.look = "Glass";                                    // back: Glass's 70 again, not Gel's 60
        QCOMPARE(d.see(), 0.7);
        d.look = "Gel";
        QCOMPARE(d.see(), 0.6);
        d.look = "Mono";                                     // untouched looks stay at their own
        QCOMPARE(d.see(), -1.0);
        d.look = "Frosted";
        QCOMPARE(d.see(), -1.0);
        QVERIFY(wl::open(d.prefs, d.look));                  // Frosted's own is 30% open

        d.look = "Glass"; d.slide(0);                        // Solid is a choice of its own, not "the look's own"
        QCOMPARE(d.see(), 0.0);
        QVERIFY(!wl::open(d.prefs, d.look));
        d.look = "Gel";
        QCOMPARE(d.see(), 0.6);

        d.backToOwn();                                       // Back to Zirah's own, in Gel: Gel only
        QCOMPARE(d.see(), -1.0);
        d.look = "Glass";
        QCOMPARE(d.see(), 0.0);

        // Twenty times round every look: nothing drifts
        d.look = "Unix Classic"; d.slide(45);
        const QVariantMap before = d.prefs;
        for (int round = 0; round < 20; ++round)
            for (const QString &l : looks) { d.look = l; d.see(); }
        QCOMPARE(d.prefs, before);
        d.look = "Unix Classic"; QCOMPARE(d.see(), 0.45);
        d.look = "Gray Classic"; QCOMPARE(d.see(), -1.0);
    }

    void reduceTransparency()
    {
        Desk d;
        d.look = "Glass"; d.slide(70);
        d.prefs.insert("a11y.solid", true);
        for (const QString &l : looks) { d.look = l; QCOMPARE(d.see(), 0.0); QVERIFY(!wl::open(d.prefs, l)); }
        d.prefs.insert("a11y.solid", false);                 // off again: each look's own level is still there
        d.look = "Glass"; QCOMPARE(d.see(), 0.7);
        d.look = "Gel"; QCOMPARE(d.see(), -1.0);
    }

    void outOfRange()
    {
        Desk d;
        d.look = "Mono"; d.slide(150);
        QCOMPARE(d.see(), 1.0);                              // Theme holds it to the look's end (Mono's 50%)
        d.prefs.insert(wl::keyFor("Mono"), QStringLiteral("nonsense"));
        QCOMPARE(d.see(), -1.0);
    }

    // 0.9.13's one "look.window": only Frosted and Glass had a slider, and
    // which of them it was set in wasn't noted, so both get it
    void migration()
    {
        QVariantMap p{{"look.window", 45}, {"a11y.solid", false}};
        QVERIFY(wl::migrate(p));
        QVERIFY(!p.contains("look.window"));
        QCOMPARE(p.value("look.window.frosted").toInt(), 45);
        QCOMPARE(p.value("look.window.glass").toInt(), 45);
        for (const char *other : {"gel", "unix", "gray", "mono"}) QVERIFY(!p.contains(QStringLiteral("look.window.") + other));
        QCOMPARE(wl::see(p, "Glass"), 0.45);
        QCOMPARE(wl::see(p, "Gel"), -1.0);                   // every other look starts at its own
        QVERIFY(!wl::migrate(p));                            // once

        QVariantMap own{{"look.window", -1}};                // never chosen (everyone's file had it): nothing moves
        QVERIFY(wl::migrate(own));
        QVERIFY(own.isEmpty());

        QVariantMap zero{{"look.window", 0}};                // Solid was a choice: kept for both
        wl::migrate(zero);
        QCOMPARE(zero.value("look.window.frosted").toInt(), 0);
        QCOMPARE(zero.value("look.window.glass").toInt(), 0);

        QVariantMap both{{"look.window", 45}, {"look.window.gel", 60}};   // already the looks' own: they win
        QVERIFY(wl::migrate(both));
        QVERIFY(!both.contains("look.window") && !both.contains("look.window.glass"));
        QCOMPARE(both.value("look.window.gel").toInt(), 60);

        QVariantMap none{{"a11y.solid", false}};
        QVERIFY(!wl::migrate(none));
    }
};

QTEST_GUILESS_MAIN(TestWindowLevel)
#include "tst_windowlevel.moc"
