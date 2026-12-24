// The top bar's order (barlayout.h) and the QML that arranges it
// (../../ui/BarItems.qml) keep the same rules, and the keyboard's flags
// (typingflags.h), and what a plugin may put on the bar (pluginitems.h):
// make tests APP=barlayout
#include "barlayout.h"
#include "pluginitems.h"
#include "typingflags.h"

#include <QFile>
#include <QJsonDocument>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QtTest>

namespace bl = zirah::barlayout;
namespace tf = zirah::typingflags;
namespace pi = zirah::pluginitems;

static QString zones(const QVariantMap &l)
{
    return bl::zoneOf(l, "start").join(' ') + " | " + bl::zoneOf(l, "middle").join(' ') + " | " + bl::zoneOf(l, "end").join(' ');
}

class TestBarLayout : public QObject {
    Q_OBJECT
    QQmlEngine m_engine;
    QObject *m_items = nullptr;
    // BarItems.qml's function `name`, with JSON in and out
    QVariant call(const char *name, const QVariantList &args)
    {
        QVariant out;
        switch (args.size()) {
        case 1: QMetaObject::invokeMethod(m_items, name, Q_RETURN_ARG(QVariant, out), Q_ARG(QVariant, args[0])); break;
        case 3: QMetaObject::invokeMethod(m_items, name, Q_RETURN_ARG(QVariant, out), Q_ARG(QVariant, args[0]), Q_ARG(QVariant, args[1]), Q_ARG(QVariant, args[2])); break;
        case 4: QMetaObject::invokeMethod(m_items, name, Q_RETURN_ARG(QVariant, out), Q_ARG(QVariant, args[0]), Q_ARG(QVariant, args[1]), Q_ARG(QVariant, args[2]), Q_ARG(QVariant, args[3])); break;
        }
        if (out.canConvert<QJSValue>()) out = out.value<QJSValue>().toVariant();
        return out;
    }
    QVariantMap layoutOf(const QVariant &v) { return v.toMap(); }

private slots:
    void initTestCase()
    {
        QFile f(QStringLiteral(BARITEMS_QML));
        QVERIFY(f.open(QIODevice::ReadOnly));
        // (made as a plain object here, not as the module's singleton)
        QByteArray code = f.readAll();
        code.replace("pragma Singleton", "");
        QQmlComponent c(&m_engine);
        c.setData(code, QUrl::fromLocalFile(QStringLiteral(BARITEMS_QML)));
        m_items = c.create();
        QVERIFY2(m_items, qPrintable(c.errorString()));
    }

    void presets()
    {
        QCOMPARE(zones(bl::preset("own")), QStringLiteral("start over |  | lights flag professor sec upd act net sound bt bat alarm bell weather clock power"));
        QCOMPARE(zones(bl::preset("clock")), QStringLiteral("start over | clock | lights flag professor sec upd act net sound bt bat alarm bell weather power"));
        QCOMPARE(zones(bl::preset("basics")), QStringLiteral("start |  | lights sec upd net sound bat bell clock power"));
        for (const char *p : {"own", "clock", "basics"}) {
            QCOMPARE(bl::clean(bl::preset(p)), bl::preset(p));
            // the same in QML
            QCOMPARE(zones(layoutOf(call("preset", {QString::fromLatin1(p)}))), zones(bl::preset(p)));
        }
    }

    void clean()
    {
        // Duplicates, unknown items and a misplaced Start and Power
        const QVariantMap messy = bl::layoutOf({"over", "start", "rocket", "over"}, {"power", "clock"}, {"bell", "clock"});
        // (Security, the network and the lights come back, in Zirah's order)
        QVERIFY(!bl::onBar(messy, "sec"));
        QCOMPARE(zones(bl::clean(messy)), QStringLiteral("start over | clock | lights sec net bell power"));
        const QVariantMap fixed = bl::clean(bl::layoutOf({}, {}, {"bell", "clock"}));
        QCOMPARE(zones(fixed), QStringLiteral("start |  | lights sec net bell clock power"));
    }

    void showAndHide()
    {
        QVariantMap l = bl::preset("own");
        l = bl::withItem(l, "weather", false);
        QVERIFY(!bl::onBar(l, "weather"));
        l = bl::withItem(l, "weather", true);
        QCOMPARE(l, bl::preset("own"));                                    // back before the clock
        QCOMPARE(bl::withItem(l, "sec", false), l);                        // can't leave
        QCOMPARE(bl::withItem(l, "power", false), l);
        l = bl::withItem(bl::withItem(l, "shot", true), "clip", true);     // extras: the start's end
        QCOMPARE(bl::zoneOf(l, "start").join(' '), QStringLiteral("start over shot clip"));
        QCOMPARE(bl::withItem(l, "menus", true), l);                       // (the app's menus left the bar in 0.9.7)
        QCOMPARE(bl::withItem(l, "app", true), l);
        QCOMPARE(bl::withItem(l, "rocket", true), l);
        // The clock in the middle, taken off and put back: its own place at the end
        QVariantMap m = bl::withItem(bl::withItem(bl::preset("clock"), "clock", false), "clock", true);
        QCOMPARE(zones(m), zones(bl::preset("own")));
    }

    void firstLayout()
    {
        QCOMPARE(zones(bl::firstLayout({"weather", "upd"})), QStringLiteral("start over |  | lights flag professor sec act net sound bt bat alarm bell clock power"));
        QCOMPARE(bl::firstLayout({"sec", "net"}), bl::preset("own"));    // those never leave
    }

    // Whatever arranging does in QML, the shell has nothing to put right
    void qmlMovesAreClean()
    {
        const QVariantMap own = bl::preset("own"), clock = bl::preset("clock");
        int tried = 0;
        for (const QVariantMap &start : {own, clock})
            for (const QString &id : bl::items()) {
                if (id == "start" || id == "power") continue;
                QVariantMap from = bl::withItem(start, id, true);
                for (const char *zone : {"start", "middle", "end", ""}) {
                    // (taking off only what may leave: arranging offers no more)
                    if (!*zone && (bl::staysOn().contains(id) || !call("canLeave", {id}).toBool())) continue;
                    for (int at = -1; at < 20; at += 3) {
                        const QVariantMap moved = layoutOf(call("moved", {from, id, QString::fromLatin1(zone), at}));
                        QCOMPARE(zones(bl::clean(moved)), zones(moved));
                        QCOMPARE(bl::onBar(moved, id), *zone != 0);
                        ++tried;
                    }
                }
                for (bool forward : {true, false}) {
                    const QVariantMap stepped = layoutOf(call("stepped", {from, id, forward}));
                    QCOMPARE(zones(bl::clean(stepped)), zones(stepped));
                }
            }
        QVERIFY(tried > 500);
    }

    void qmlSteps()
    {
        // Overview walks from the start into the middle, then on to the end
        QVariantMap l = layoutOf(call("stepped", {bl::preset("own"), "over", true}));
        QCOMPARE(zones(l), QStringLiteral("start | over | lights flag professor sec upd act net sound bt bat alarm bell weather clock power"));
        l = layoutOf(call("stepped", {l, "over", true}));
        QCOMPARE(bl::zoneOf(l, "end").first(), QStringLiteral("over"));
        // Never past Start or Power
        QCOMPARE(zones(layoutOf(call("stepped", {bl::preset("own"), "over", false}))), zones(bl::preset("own")));
        QCOMPARE(zones(layoutOf(call("stepped", {bl::preset("own"), "clock", true}))), zones(bl::preset("own")));
    }

    void flags()
    {
        QCOMPARE(tf::flagFor("keyboard-us", "en_US", "pk"), QStringLiteral("us"));
        QCOMPARE(tf::flagFor("keyboard-pk-urd-crulp", "ur", "pk"), QStringLiteral("pk"));
        QCOMPARE(tf::flagFor("keyboard-latam", "es", "mx"), QString());                    // no country: letters
        QCOMPARE(tf::flagFor("keyboard-ara", "ar", "sa"), QStringLiteral("sa"));             // Arabic: where it's spoken
        QCOMPARE(tf::flagFor("keyboard-ara", "ar", "pk"), QString());
        QCOMPARE(tf::flagFor("m17n_ps_phonetic-pk", "ps", "pk"), QStringLiteral("pk"));
        QCOMPARE(tf::flagFor("pinyin", "zh_CN", "gb"), QStringLiteral("cn"));
        QCOMPARE(tf::flagFor("cangjie", "zh_CN", "gb"), QString());                          // Traditional: letters
        QCOMPARE(tf::flagFor("chewing", "zh_TW", "tw"), QString());
        QCOMPARE(tf::flagFor("mozc", "ja", "gb"), QStringLiteral("jp"));
        QCOMPARE(tf::flagFor("hangul", "ko", "gb"), QStringLiteral("kr"));
    }

    void tags()
    {
        auto way = [](const char *id, const char *lang, const char *shortName) {
            return QVariantMap{{"id", QString::fromLatin1(id)}, {"lang", QString::fromLatin1(lang)}, {"short", QString::fromUtf8(shortName)}};
        };
        // Two from Pakistan, in two languages: the languages
        QVariantList l{way("keyboard-pk-urd-crulp", "ur", "اردو"), way("m17n_ps_phonetic-pk", "ps", "پښ"), way("keyboard-gb", "en", "EN")};
        tf::addFlags(l, "pk");
        QCOMPARE(l[0].toMap().value("tag").toString(), QStringLiteral("UR"));
        QCOMPARE(l[1].toMap().value("tag").toString(), QStringLiteral("PS"));
        QCOMPARE(l[2].toMap().value("tag").toString(), QString());
        QCOMPARE(l[2].toMap().value("flag").toString(), QStringLiteral("gb"));
        // Two US keyboards in English: the plain one has none, the other its kind
        QVariantList u{way("keyboard-us", "en", "EN"), way("keyboard-us-dvorak", "en", "DV")};
        tf::addFlags(u, "us");
        QCOMPARE(u[0].toMap().value("tag").toString(), QString());
        QCOMPARE(u[1].toMap().value("tag").toString(), QStringLiteral("DV"));
    }

    // A plugin's item keeps its place, comes and goes like any item, and never more than 20
    void pluginsOnTheBar()
    {
        QVERIFY(bl::isPlugin("plugin:own/pomodoro"));
        QVERIFY(bl::isPlugin("plugin:script/cpu.5s.sh"));
        QVERIFY(!bl::isPlugin("plugin:"));
        QVERIFY(!bl::isPlugin("plugin:Own/Pomodoro"));
        QVERIFY(!bl::isPlugin("plugin:own/../x"));
        QVERIFY(!bl::isPlugin("rocket"));
        const QVariantMap mid = bl::clean(bl::layoutOf({"start", "over"}, {"plugin:own/pomodoro"}, {"sec", "net", "power"}));
        QCOMPARE(zones(mid), QStringLiteral("start over | plugin:own/pomodoro | lights sec net power"));
        QVariantMap l = bl::withItem(bl::preset("own"), "plugin:own/pomodoro", true);
        QCOMPARE(bl::zoneOf(l, "end").mid(0, 4).join(' '), QStringLiteral("lights flag professor plugin:own/pomodoro"));
        QCOMPARE(bl::withItem(l, "plugin:own/pomodoro", false), bl::preset("own"));
        QStringList many;
        for (int i = 0; i < 25; ++i) many << QStringLiteral("plugin:p%1").arg(i);
        QCOMPARE(bl::clean(bl::layoutOf({}, many, {})).value("middle").toList().size(), 20);
    }

    // What the shell keeps of a plugin's words and symbols
    void pluginWords()
    {
        QCOMPARE(pi::text(QStringLiteral("  18:42 \n left "), 24), QStringLiteral("18:42 left"));
        QCOMPARE(pi::text(QStringLiteral("abcdefghij"), 5), QStringLiteral("abcd\u2026"));
        // Direction-changing and control characters never get through
        QCOMPARE(pi::text(QStringLiteral("a\u202Eb\u2066c\u200Fd\u0007"), 24), QStringLiteral("abcd"));
        QCOMPARE(pi::symbol("tomato"), QStringLiteral("tomato"));
        QCOMPARE(pi::symbol("shield"), QStringLiteral("puzzle"));   // Zirah's own
        QCOMPARE(pi::symbol("lock"), QStringLiteral("puzzle"));
        QCOMPARE(pi::symbol("rocket"), QStringLiteral("puzzle"));
        for (const QString &z : pi::zirahOnly()) QVERIFY(!pi::symbols().contains(z));
        QCOMPARE(pi::id("own/pomodoro"), QStringLiteral("own/pomodoro"));
        QCOMPARE(pi::id("../etc"), QString());
    }

    void pluginLines()
    {
        pi::Line l;
        QVERIFY(pi::read(R"({"t":"item","id":"own/pomodoro","from":"Pomodoro","symbol":"camera","text":"18:42","head":"Pomodoro",)"
                         R"("rows":[{"line":true},{"name":"pause","label":"Pause","symbol":"pause"},{"line":true},{"line":true},)"
                         R"({"name":"m25","label":"25 minutes","radio":true,"on":true},{"line":true}]})", &l));
        QCOMPARE(l.kind, QStringLiteral("item"));
        QCOMPARE(l.value.value("symbol").toString(), QStringLiteral("puzzle"));
        const QVariantList rows = l.value.value("rows").toList();
        // (no line first or last, and never two together)
        QCOMPARE(rows.size(), 3);
        QCOMPARE(rows[0].toMap().value("name").toString(), QStringLiteral("pause"));
        QVERIFY(rows[1].toMap().value("line").toBool());
        QVERIFY(rows[2].toMap().value("radio").toBool());
        QVERIFY(rows[2].toMap().value("on").toBool());
        QVERIFY(pi::read(R"({"t":"gone","id":"own/pomodoro","kind":"tile"})", &l));
        QCOMPARE(l.goneKind, QStringLiteral("tile"));
        QVERIFY(!pi::read(R"({"t":"item","id":"../x"})", &l));
        QVERIFY(!pi::read(R"({"t":"run","id":"own/x","command":"rm"})", &l));
        QVERIFY(!pi::read("not json", &l));
        QVERIFY(!pi::read(QByteArray(9000, ' '), &l));
        QStringList thirteen;
        for (int i = 0; i < 13; ++i) thirteen << QStringLiteral(R"({"name":"r%1","label":"Row %1"})").arg(i);
        QVERIFY(pi::read((R"({"t":"item","id":"x","rows":[)" + thirteen.join(',') + "]}").toUtf8(), &l));
        QCOMPARE(l.value.value("rows").toList().size(), 12);
    }
};

QTEST_MAIN(TestBarLayout)
#include "tst_barlayout.moc"
