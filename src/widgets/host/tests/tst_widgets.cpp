// The widget host's parts without a screen: what a widget file says it may
// do, .zwidget files in and out, widgets.json, what bar scripts print.
// make tests APP=widgets
#include "children.h"
#include "keybox.h"
#include "store.h"
#include "zwidget.h"

#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

using namespace zirah;
using namespace zirah::widgets;

static const char *Pomodoro =
    "import QtQuick\n"
    "import Zirah.Widgets\n"
    "\n"
    "// reads: [\"calendar\"] in a comment counts for nothing\n"
    "Widget {\n"
    "    id: w\n"
    "    title: qsTr(\"Pomodoro\")\n"
    "    size: Widget.Small\n"
    "    reads: [ \"battery\", 'weather', \"camera\", \"battery\" ]   // camera isn't one\n"
    "    online: [\"Scores.Example.org\", \"http://x.org\", \"localhost\", \"192.168.1.1\", \"api.example.org\"]\n"
    "    Column {\n"
    "        // an inner object's lists are not the widget's\n"
    "        Item { property var reads: [\"computer\"] }\n"
    "        Label { text: 'reads: [\"calendar\"]' }\n"
    "    }\n"
    "    BarItem { symbol: \"tomato\"; text: \"18:42\" }\n"
    "}\n";

class TestWidgets : public QObject {
    Q_OBJECT
private slots:
    void scan()
    {
        const zwidget::Lists l = zwidget::scan(QString::fromUtf8(Pomodoro));
        QCOMPARE(l.reads, (QStringList{"battery", "weather"}));
        QCOMPARE(l.online, (QStringList{"scores.example.org", "api.example.org"}));
        QCOMPARE(zwidget::title(QString::fromUtf8(Pomodoro)), QStringLiteral("Pomodoro"));
        QVERIFY(zwidget::hasBarItem(QString::fromUtf8(Pomodoro)));
        QVERIFY(!zwidget::hasTile(QString::fromUtf8(Pomodoro)));
        // An expression can't be read: nothing
        QVERIFY(zwidget::scan("Widget { reads: someList; online: [\"a.org\", b] }").online.isEmpty());
        QCOMPARE(zwidget::title("Widget { title: \"Plain\" }"), QStringLiteral("Plain"));
        QCOMPARE(zwidget::title("Widget { title: qsTranslate(\"x\", \"Other\") }"), QStringLiteral("Other"));
        QCOMPARE(zwidget::title("Widget { subtitle: \"No\" }"), QString());
    }

    void hosts()
    {
        QVERIFY(zwidget::isHost("scores.example.org"));
        QVERIFY(zwidget::isHost("a-b.co"));
        QVERIFY(!zwidget::isHost("localhost"));
        QVERIFY(!zwidget::isHost("192.168.1.1"));
        QVERIFY(!zwidget::isHost("-a.org"));
        QVERIFY(!zwidget::isHost("a..org"));
        QVERIFY(!zwidget::isHost("https://a.org"));
    }

    void names()
    {
        QCOMPARE(zwidget::folderName("Cricket scores!"), QStringLiteral("cricket-scores"));
        QCOMPARE(zwidget::folderName("Café — Menü"), QStringLiteral("cafe-menu"));
        QCOMPARE(zwidget::folderName("کرکٹ"), QStringLiteral("widget"));
        QVERIFY(zwidget::isFolderName("pomodoro"));
        QVERIFY(!zwidget::isFolderName("../x"));
        QVERIFY(!zwidget::isFolderName("Pomodoro"));
        QVERIFY(zwidget::isFileName("ball.png"));
        QVERIFY(!zwidget::isFileName(".."));
        QVERIFY(!zwidget::isFileName("a/b"));
    }

    void package()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.filePath("own/pomodoro");
        QDir().mkpath(dir);
        QFile qml(dir + "/widget.qml");
        QVERIFY(qml.open(QIODevice::WriteOnly));
        qml.write(Pomodoro);
        qml.close();
        QFile png(dir + "/tomato.png");
        QVERIFY(png.open(QIODevice::WriteOnly));
        png.write(QByteArray("\x89PNG\r\n\x1a\n\0\0", 10));
        png.close();
        QString why;
        const QByteArray bytes = zwidget::pack(dir, &why);
        QVERIFY2(!bytes.isEmpty(), qPrintable(why));
        const QJsonObject o = QJsonDocument::fromJson(bytes).object();
        QCOMPARE(o.value("zwidget").toInt(), 1);
        QCOMPARE(o.value("title").toString(), QStringLiteral("Pomodoro"));
        QVERIFY(o.value("files").toObject().value("tomato.png").toString().startsWith("base64:"));

        zwidget::Package p;
        QVERIFY2(zwidget::read(bytes, &p, &why), qPrintable(why));
        QCOMPARE(p.title, QStringLiteral("Pomodoro"));
        QCOMPARE(p.reads, (QStringList{"battery", "weather"}));
        QCOMPARE(p.files.value("tomato.png"), QByteArray("\x89PNG\r\n\x1a\n\0\0", 10));
        const QString out = tmp.filePath("shared/pomodoro");
        QVERIFY2(zwidget::unpack(p, out, &why), qPrintable(why));
        QVERIFY(QFileInfo(out + "/widget.qml").isFile());
        QVERIFY(!QFileInfo(out + "/widget.qml").isExecutable());

        // What the code asks for counts even when the file's lists leave it out
        QJsonObject quiet = o;
        quiet.insert("reads", QJsonArray());
        quiet.insert("online", QJsonArray());
        QVERIFY(zwidget::read(QJsonDocument(quiet).toJson(), &p, &why));
        QCOMPARE(p.online, (QStringList{"scores.example.org", "api.example.org"}));
    }

    void badPackages()
    {
        zwidget::Package p;
        QString why;
        QVERIFY(!zwidget::read("not json", &p, &why));
        QVERIFY(!why.isEmpty());
        QVERIFY(!zwidget::read("{\"zwidget\":2,\"files\":{\"widget.qml\":\"x\"}}", &p, &why));
        QVERIFY(!zwidget::read("{\"zwidget\":1,\"files\":{}}", &p, &why));
        QVERIFY(!zwidget::read("{\"zwidget\":1,\"files\":{\"../widget.qml\":\"x\"}}", &p, &why));
        QVERIFY(!zwidget::read("{\"zwidget\":1,\"files\":{\"widget.qml\":\"x\",\"a.png\":\"base64:!!!\"}}", &p, &why));
        QVERIFY(!zwidget::read(QByteArray(zwidget::MaxFileBytes + 1, ' '), &p, &why));
        QJsonObject many{{"zwidget", 1}};
        QJsonObject files{{"widget.qml", "Widget {}"}};
        for (int i = 0; i < 40; ++i) files.insert(QStringLiteral("f%1.txt").arg(i), "x");
        many.insert("files", files);
        QVERIFY(!zwidget::read(QJsonDocument(many).toJson(), &p, &why));
    }

    void store()
    {
        QTemporaryDir tmp;
        qputenv("ZIRAH_WIDGETS_CONFIG", tmp.filePath("widgets.json").toUtf8());
        Store s;
        s.load();
        QVERIFY(s.placed.isEmpty());
        s.placed << Placement{s.nextId("zirah/clock"), "zirah/clock", "DP-1", 24, 56};
        s.placed << Placement{s.nextId("zirah/clock"), "zirah/clock", "DP-1", 24, 230};
        QCOMPARE(s.placed[1].id, QStringLiteral("zirah/clock#2"));
        s.added.insert("shared/cricket-scores", Added{"Cricket scores", {"battery"}, {"scores.example.org"}, {}, "c.zwidget", "2026-12-21"});
        s.scripts = true;
        QVERIFY(s.save());
        Store t;
        t.load();
        QCOMPARE(t.placed.size(), 2);
        QCOMPARE(t.placed[1].y, 230);
        QCOMPARE(t.added.value("shared/cricket-scores").online, QStringList{"scores.example.org"});
        QVERIFY(t.scripts);
        t.removeWidget("zirah/clock");
        QCOMPARE(t.countOf("zirah/clock"), 0);

        // A hand-edited file: what isn't right is left out
        QFile f(Store::path());
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("{\"version\":1,\"placed\":[{\"id\":\"../x#1\",\"widget\":\"../x\"},{\"id\":\"own/a#1\",\"widget\":\"own/b\"},\n"
            "                    {\"id\":\"own/a#1\",\"widget\":\"own/a\",\"screen\":\"DP-1\",\"x\":-5,\"y\":99999}],\n"
            "                    \"added\":{\"own/x\":{\"title\":\"no\"},\"shared/y\":{\"title\":\"Y\",\"reads\":[\"camera\",\"weather\"],\"online\":[\"localhost\",\"a.org\"]}}}");
        f.close();
        t.load();
        QCOMPARE(t.placed.size(), 1);
        QCOMPARE(t.placed[0].x, 0);
        QCOMPARE(t.placed[0].y, 32000);
        QCOMPARE(t.added.keys(), QStringList{"shared/y"});
        QCOMPARE(t.added.value("shared/y").reads, QStringList{"weather"});
        QCOMPARE(t.added.value("shared/y").online, QStringList{"a.org"});
        QVERIFY(Store::isPlacementId("own/a#12"));
        QVERIFY(!Store::isPlacementId("own/a#0"));
        QVERIFY(!Store::isPlacementId("own/a"));
        qunsetenv("ZIRAH_WIDGETS_CONFIG");
    }

    // Keys for widgets (0.9.7): what a widget asks for, what widgets.json keeps
    void keys()
    {
        const QString qml = "Widget {\n"
                            "    title: \"Train times\"\n"
                            "    online: [\"api.railtime.example\", \"api.aircheck.example\"]\n"
                            "    keys: [\"api.railtime.example Bearer https://railtime.example/keys\", \"api.other.example Bearer\",\n"
                            "           \"api.aircheck.example Cookie\", \"api.railtime.example ?again\"]\n"
                            "}\n";
        const zwidget::Lists l = zwidget::scan(qml);
        // Only agreed hosts, one key each, never Zirah's own headers
        QCOMPARE(l.keys, QStringList{"api.railtime.example Bearer https://railtime.example/keys"});

        // A .zwidget's keys come through, and never a key itself: pack writes only what it asks for
        QTemporaryDir tmp;
        const QString dir = tmp.filePath("own/train-times");
        QDir().mkpath(dir);
        QFile f(dir + "/widget.qml");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(qml.toUtf8());
        f.close();
        QString why;
        const QByteArray bytes = zwidget::pack(dir, &why);
        QVERIFY2(!bytes.isEmpty(), qPrintable(why));
        QCOMPARE(QJsonDocument::fromJson(bytes).object().value("keys").toArray().size(), 1);
        zwidget::Package p;
        QVERIFY(zwidget::read(bytes, &p, &why));
        QCOMPARE(p.keys, l.keys);
        // A file that asks for a key elsewhere than where it goes online: left out
        QJsonObject o = QJsonDocument::fromJson(bytes).object();
        o.insert("keys", QJsonArray{"evil.example Bearer", "api.aircheck.example X-Api-Key"});
        QVERIFY(zwidget::read(QJsonDocument(o).toJson(), &p, &why));
        // (what the file says and what its code asks for, both: the card shows all of it)
        QCOMPARE(p.keys, (QStringList{"api.aircheck.example X-Api-Key", "api.railtime.example Bearer https://railtime.example/keys"}));

        // widgets.json: the agreed keys and their use, never a key
        qputenv("ZIRAH_WIDGETS_CONFIG", tmp.filePath("widgets.json").toUtf8());
        Store s;
        s.load();
        s.added.insert("shared/train-times", Added{"Train times", {}, {"api.railtime.example"}, {"api.railtime.example Bearer"}, "t.zwidget", "2026-12-23"});
        KeyUse u;
        u.set = "2026-12-23";
        u.ending = "7f3a";
        u.count(QDateTime(QDate(2026, 12, 23), QTime(17, 17, 2)));
        u.count(QDateTime(QDate(2026, 12, 23), QTime(17, 18, 0)));
        u.count(QDateTime(QDate(2026, 12, 15), QTime(9, 0, 0)));   // (before the week: dropped by the next count)
        u.count(QDateTime(QDate(2026, 12, 23), QTime(17, 19, 0)));
        s.keys["shared/train-times"]["api.railtime.example"] = u;
        QVERIFY(s.save());
        Store t;
        t.load();
        QCOMPARE(t.added.value("shared/train-times").keys, QStringList{"api.railtime.example Bearer"});
        const KeyUse back = t.keys.value("shared/train-times").value("api.railtime.example");
        QCOMPARE(back.set, QStringLiteral("2026-12-23"));
        QCOMPARE(back.ending, QStringLiteral("7f3a"));
        QCOMPARE(back.last, QStringLiteral("2026-12-23T17:19:00"));
        QCOMPARE(back.week(QDate(2026, 12, 23)), (QList<int>{0, 0, 0, 0, 0, 0, 3}));
        QFile saved(Store::path());
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QVERIFY(!saved.readAll().contains("Bearer sk"));
        // A key that isn't for an agreed host, a hand-made ending: left out
        QFile g(Store::path());
        QVERIFY(g.open(QIODevice::WriteOnly | QIODevice::Truncate));
        g.write("{\"version\":1,\"added\":{\"shared/x\":{\"title\":\"X\",\"online\":[\"a.example\"],\"keys\":[\"b.example Bearer\",\"a.example Bearer\"]}},"
                "\"keys\":{\"shared/x\":{\"a.example\":{\"set\":\"yesterday\",\"ending\":\"a b c d e\",\"days\":{\"2026-12-23\":-4}}},\"../y\":{}}}");
        g.close();
        t.load();
        QCOMPARE(t.added.value("shared/x").keys, QStringList{"a.example Bearer"});
        QVERIFY(t.keys.value("shared/x").value("a.example").set.isEmpty());
        QVERIFY(t.keys.value("shared/x").value("a.example").ending.isEmpty());
        QCOMPARE(t.keys.value("shared/x").value("a.example").days.value("2026-12-23"), 0);
        QCOMPARE(t.keys.size(), 1);
        // Key ids and what's left to forget: kept, and only well-formed ones
        const QString id = "0123456789abcdef0123456789abcdef";
        t.keyIds.insert("shared/x", id);
        t.forget << qMakePair(QStringLiteral("shared/old"), id);
        QVERIFY(t.save());
        Store u2;
        u2.load();
        QCOMPARE(u2.keyIds.value("shared/x"), id);
        QCOMPARE(u2.forget.size(), 1);
        QVERIFY(!Store::isKeyId("../x"));
        QVERIFY(!Store::isKeyId("0123456789ABCDEF0123456789ABCDEF"));
        qunsetenv("ZIRAH_WIDGETS_CONFIG");
        // Each item carries the widget's id: a widget of an old name never finds the old one's
        const QJsonObject a = QJsonDocument::fromJson(KeyBox::attributes("shared/x", id, "a.example")).object();
        QCOMPARE(a.value("xdg:schema").toString(), QStringLiteral("zirah-widget-key"));
        QCOMPARE(a.value("id").toString(), id);
        QVERIFY(!QJsonDocument::fromJson(KeyBox::attributes("shared/x", id, {})).object().contains("host"));
    }

    void scripts()
    {
        QCOMPARE(BarScripts::everyOf("cpu.5s.sh"), 5);
        QCOMPARE(BarScripts::everyOf("cpu.1s.sh"), 2);
        QCOMPARE(BarScripts::everyOf("cpu.sh"), 10);
        QCOMPARE(BarScripts::everyOf("weather.600s"), 600);
        const QVariantMap item = BarScripts::itemFrom("cpu.5s.sh", ":chart: CPU 14%\n---\nTop\n---\n\nKill it\n---\n");
        QCOMPARE(item.value("id").toString(), QStringLiteral("script/cpu.5s.sh"));
        QCOMPARE(item.value("symbol").toString(), QStringLiteral("chart"));
        QCOMPARE(item.value("text").toString(), QStringLiteral("CPU 14%"));
        const QVariantList rows = item.value("rows").toList();
        QCOMPARE(rows.size(), 3);
        QCOMPARE(rows[0].toMap().value("label").toString(), QStringLiteral("Top"));
        QVERIFY(rows[1].toMap().value("line").toBool());
        QVERIFY(BarScripts::itemFrom("x", "\n\n---\nRow").isEmpty());
        QCOMPARE(BarScripts::itemFrom("x", "plain").value("symbol"), QVariant());
    }

    void lines()
    {
        LineReader r;
        QList<QByteArray> got = r.take("{\"a\":1}\n{\"b\"");
        QCOMPARE(got.size(), 1);
        got = r.take(":2}\n");
        QCOMPARE(got, QList<QByteArray>{"{\"b\":2}"});
        QCOMPARE(r.take(QByteArray(9000, 'x') + "\nok\n"), QList<QByteArray>{"ok"});
        QByteArray many;
        for (int i = 0; i < 30; ++i) many += "x\n";
        QCOMPARE(r.take(many).size(), 17);   // 20 a second, 3 already
    }
};

QTEST_GUILESS_MAIN(TestWidgets)
#include "tst_widgets.moc"
