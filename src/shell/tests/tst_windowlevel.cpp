// How see-through windows are, each look its own (../../common/windowlevel.h):
// looks switched back and forth, 0.9.13's one level moved, and the looks'
// names the same as Theme.qml's styles and the shell's settings. And Glass's
// pane over any wallpaper (0.9.14): how light a picture is (wallpaperLight),
// and the paint its words need over it (../../ui/panetint.js).
// make tests APP=windowlevel
#include "windowlevel.h"
#include <QFile>
#include <QJSEngine>
#include <QRegularExpression>
#include <QtTest>
#include <vector>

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
// every window then gets (Theme.winSee)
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

// A picture as the shell hands it to wallpaperLight: 144 × 90, 0xAARRGGBB, a row's
// pixels STRIDE apart; PAINT gives each pixel's grey
template <typename Paint> std::vector<quint32> picture(int stride, Paint paint)
{
    std::vector<quint32> px(size_t(stride) * wl::softHeight, 0xFF123456u);
    for (int y = 0; y < wl::softHeight; ++y)
        for (int x = 0; x < wl::softWidth; ++x) {
            const quint32 g = quint32(paint(x, y)) & 0xff;
            px[size_t(y) * size_t(stride) + size_t(x)] = 0xFF000000u | g << 16 | g << 8 | g;
        }
    return px;
}

class TestWindowLevel : public QObject {
    Q_OBJECT
    QJSEngine m_js;
    double js(const QString &code)
    {
        const QJSValue v = m_js.evaluate(code);
        if (v.isError()) qWarning() << code << v.toString();
        return v.isNumber() ? v.toNumber() : -100;
    }
private slots:
    void initTestCase()
    {
        QString code = readFile(PANETINT_JS);
        QVERIFY(code.contains(QStringLiteral(".pragma library")));
        code.remove(QStringLiteral(".pragma library"));         // for QML only
        QVERIFY(!m_js.evaluate(code).isError());
        // Glass's colours, as Theme.qml has them: the pane's tint, its words
        m_js.evaluate(QStringLiteral("function c(r, g, b, a) { return [r / 255, g / 255, b / 255, a === undefined ? 1 : a] }\n"
                                     "var day = c(230, 247, 241, 0.13), dayWords = [c(11, 42, 36), c(53, 80, 74)]\n"
                                     "var night = c(10, 20, 18, 0.43), nightWords = [c(238, 247, 244), c(230, 244, 240, 0.74)]\n"
                                     "var side = c(244, 252, 249, 0.5), sideWords = [c(11, 26, 23), c(53, 80, 74)]\n"
                                     "var nightSide = c(14, 24, 22, 0.7), nightSideWords = [c(238, 247, 244), c(230, 244, 240, 0.74)]"));
    }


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
        d.slide(60);
        QCOMPARE(d.see(), 0.6);
        d.look = "Glass";                                    // back: Glass's 70 again, not Gel's 60
        QCOMPARE(d.see(), 0.7);
        d.look = "Gel";
        QCOMPARE(d.see(), 0.6);
        d.look = "Mono";                                     // untouched looks stay at their own
        QCOMPARE(d.see(), -1.0);
        d.look = "Frosted";
        QCOMPARE(d.see(), -1.0);

        d.look = "Glass"; d.slide(0);                        // Solid is a choice of its own, not "the look's own"
        QCOMPARE(d.see(), 0.0);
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
        for (const QString &l : looks) { d.look = l; QCOMPARE(d.see(), 0.0); }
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

    // How light a picture is: the middle of its top 14 rows of 90 (where
    // windows' title rows sit), whatever the rest is; its darkest and
    // lightest tenth anywhere
    void wallpaperLight()
    {
        const int w = wl::softWidth, h = wl::softHeight;
        const auto light = [w, h](const std::vector<quint32> &px, int stride) { return wl::wallpaperLight(px.data(), w, h, stride); };
        const auto black = picture(w, [](int, int) { return 0; });
        QCOMPARE(light(black, w).top, 0.0); QCOMPARE(light(black, w).dark, 0.0); QCOMPARE(light(black, w).light, 0.0);
        const auto white = picture(w, [](int, int) { return 255; });
        QCOMPARE(light(white, w).top, 1.0); QCOMPARE(light(white, w).dark, 1.0); QCOMPARE(light(white, w).light, 1.0);
        const auto darkTop = picture(w, [](int, int y) { return y < 14 ? 0 : 255; });      // a night sky over snow
        QCOMPARE(light(darkTop, w).top, 0.0); QCOMPARE(light(darkTop, w).dark, 0.0); QCOMPARE(light(darkTop, w).light, 1.0);
        const auto lightTop = picture(w, [](int, int y) { return y < 14 ? 255 : 0; });     // a pale sky over a dark lake
        QCOMPARE(light(lightTop, w).top, 1.0); QCOMPARE(light(lightTop, w).dark, 0.0); QCOMPARE(light(lightTop, w).light, 1.0);
        // the middle, not the mean: a third dark, the rest grey 50%
        const auto third = picture(w, [w](int x, int) { return x < w / 3 ? 0 : 188; });
        QVERIFY(qAbs(light(third, w).top - 0.5) < 0.01);
        QCOMPARE(light(third, w).dark, 0.0);
        QVERIFY(qAbs(light(third, w).light - 0.5) < 0.01);
        // rows further apart than the picture is wide (QImage's lines); what's between them unread
        const auto wide = picture(w + 16, [](int, int) { return 255; });
        QCOMPARE(light(wide, w + 16).top, 1.0); QCOMPARE(light(wide, w + 16).dark, 1.0);
        QCOMPARE(wl::wallpaperLight(nullptr, w, h, w).top, -1.0);
        QCOMPARE(wl::wallpaperLight(white.data(), 0, h, w).top, -1.0);
    }

    // Glass's pane: as drawn over a light wallpaper, as strong as the weakest
    // words need over a dark one, never beyond its top (0.85)
    void paneTint()
    {
        // not known yet, or no picture: as drawn
        QCOMPARE(js("alpha(day, dayWords, -1)"), 0.13);
        QCOMPARE(js("alpha(night, nightWords, -1)"), 0.43);
        // day: white keeps the 13%; black, and a dark sea, need more, and get just enough
        QCOMPARE(js("alpha(day, dayWords, 1)"), 0.13);
        QCOMPARE(js("alpha(night, nightWords, 0)"), 0.43);
        for (const char *light : {"0", "0.014", "0.2", "0.445"}) {
            const QString l = QString::fromLatin1(light);
            const double a = js("alpha(day, dayWords, " + l + ")");
            QVERIFY2(a > 0.13 && a <= 0.85, light);
            QVERIFY2(js(QStringLiteral("least(day, dayWords, %1, %2)").arg(l).arg(a)) >= 4.8, light);
            QVERIFY2(js(QStringLiteral("least(day, dayWords, %1, %2)").arg(l).arg(a - 0.02)) < 4.8, light);   // no stronger than it needs
        }
        // night: the smoked pane darker over a light wallpaper
        for (const char *light : {"1", "0.66", "0.445"}) {
            const QString l = QString::fromLatin1(light);
            const double a = js("alpha(night, nightWords, " + l + ")");
            QVERIFY2(a > 0.43 && a <= 0.85, light);
            QVERIFY2(js(QStringLiteral("least(night, nightWords, %1, %2)").arg(l).arg(a)) >= 4.8, light);
        }
        // darker wallpapers, stronger tints
        QVERIFY(js("alpha(day, dayWords, 0)") >= js("alpha(day, dayWords, 0.2)"));
        QVERIFY(js("alpha(day, dayWords, 0.2)") >= js("alpha(day, dayWords, 0.445)"));
        // the panels: a light top over a dark lake (the pane as drawn) makes the
        // sidebar's enamel stronger, just enough for its muted words over the
        // dark; over a dark sea the pane is strong already and it stays as drawn
        const double lake = js("alpha(side, sideWords, over(day, alpha(day, dayWords, 0.66), 0.031))");
        QVERIFY(lake > 0.5 && lake <= 0.85);
        QVERIFY(js(QStringLiteral("least(side, sideWords, over(day, alpha(day, dayWords, 0.66), 0.031), %1)").arg(lake)) >= 4.8);
        QCOMPARE(js("alpha(side, sideWords, over(day, alpha(day, dayWords, 0.011), 0.002))"), 0.5);
        QCOMPARE(js("alpha(side, sideWords, over(day, alpha(day, dayWords, 1), 1))"), 0.5);
        // at night over a bright one
        const double bright = js("alpha(nightSide, nightSideWords, over(night, alpha(night, nightWords, 0.66), 0.8))");
        QVERIFY(bright >= 0.7 && bright <= 0.85);
        QVERIFY(js(QStringLiteral("least(nightSide, nightSideWords, over(night, alpha(night, nightWords, 0.66), 0.8), %1)").arg(bright)) >= 4.8);
        // …and the colours here Glass's own, which Theme.qml gives panetint.js
        const QString theme = readFile(THEME_QML);
        QVERIFY(theme.contains(QStringLiteral("winBg: rgba(230, 247, 241, 0.13), winSolid: \"#DCEFEA\", winText: \"#0B2A24\", winMuted: \"#35504A\"")));
        QVERIFY(theme.contains(QStringLiteral("winBg: rgba(10, 20, 18, 0.43), winSolid: \"#0C1614\", winText: \"#EEF7F4\", winMuted: rgba(230, 244, 240, 0.74)")));
        QVERIFY(theme.contains(QStringLiteral("PaneTint.alpha(pane, [rgba4(t.winText), rgba4(t.winMuted)], wallTone.top)")));
        QVERIFY(theme.contains(QStringLiteral("PaneTint.alpha(rgba4(t.sideBg), [rgba4(t.sideText), rgba4(t.sideMuted)], under)")));
        QVERIFY(theme.contains(QStringLiteral("sideBg: rgba(244, 252, 249, 0.5), sideSolid: \"#EEF8F4\",")));
        QVERIFY(theme.contains(QStringLiteral("sideText: \"#0B1A17\", sideMuted: \"#35504A\"")));
        QVERIFY(theme.contains(QStringLiteral("if (solid) t.winTint = t.winSolid")));
        // the shell writes down how light the pictures are, and every app's Theme gets it
        QVERIFY(readFile(SHELL_CPP).contains(QStringLiteral("{\"wallpaperLight\", QJsonObject::fromVariantMap(m_wallpaperLight)}")));
        const QString app = readFile(ZIRAHAPP_CPP);
        QVERIFY(app.contains(QStringLiteral("o.value(\"wallpaperLight\")")));
        QVERIFY(app.contains(QStringLiteral("theme->setProperty(\"wallLights\", appearance->wallpaperLight())")));
        QVERIFY(app.contains(QStringLiteral("theme->setProperty(\"solid\"")));
    }
};

QTEST_GUILESS_MAIN(TestWindowLevel)
#include "tst_windowlevel.moc"
