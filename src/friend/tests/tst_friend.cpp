// SPDX-License-Identifier: GPL-3.0-or-later
// Help from a friend, the desktop's side (make tests APP=friend): the code's
// pictures, the messages with garbage, the line's pipe with a line that
// misbehaves, what a friend may reach, the record of a visit, the settings.
// The proof, the meeting point and the connection are tested in go/ (goParts, below).
#include "friendwire.h"
#include "line.h"
#include "pictures.h"
#include "rules.hpp"
#include "settings.h"
#include "visits.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QProcess>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

#include <cstdio>
#include <cstring>
#include <unistd.h>

using friendwire::From;
using friendwire::right;

namespace
{
QJsonObject js(const char *text)
{
    QJsonParseError e;
    const QJsonDocument d = QJsonDocument::fromJson(text, &e);
    if (e.error != QJsonParseError::NoError) qFatal("the test's own JSON: %s", text);
    return d.object();
}

// ---- a line that does what the test says (this program, started by FriendLine) ----
void out(char kind, const QByteArray &body)
{
    QByteArray head(5, kind);
    qToLittleEndian<quint32>(quint32(body.size() + 1), head.data());
    const QByteArray all = head + body;
    for (qsizetype at = 0; at < all.size();) {
        const ssize_t n = ::write(1, all.constData() + at, size_t(all.size() - at));
        if (n <= 0) ::_exit(0);
        at += n;
    }
}

bool in(char *to, size_t n)
{
    for (size_t at = 0; at < n;) {
        const ssize_t got = ::read(0, to + at, n - at);
        if (got <= 0) return false;
        at += size_t(got);
    }
    return true;
}

int fakeLine()
{
    char head[4];
    if (!in(head, 4)) return 1;
    QByteArray first(qFromLittleEndian<quint32>(head), 0);
    if (!in(first.data(), size_t(first.size()))) return 1;
    const QJsonObject how = QJsonDocument::fromJson(first.mid(1)).object();
    const QString what = how[u"name"].toString();
    if (how[u"do"].toString() == u"tidy") {
        // The mailbox a crashed line left open
        QFile f(qEnvironmentVariable("HOME") + QStringLiteral("/tidied"));
        if (f.open(QIODevice::WriteOnly)) f.write(QJsonDocument(how).toJson(QJsonDocument::Compact));
        return 0;
    }
    if (what == u"good") {
        out('j', R"({"is":"mailbox","number":"7","side":"abcd","mailbox":"m1"})");
        out('j', R"({"is":"code","number":"7","far":true,"near":true})");
        out('j', R"({"is":"proved","name":"Sam","near":true})");
        out('j', R"({"is":"linked"})");
        out('j', R"({"is":"said","m":{"t":"at","x":0.5,"y":0.25}})");
        out('j', R"({"is":"said","m":{"t":"may","may":"use"}})");            // not the friend's to say
        out('j', R"({"is":"said","m":{"t":"at","x":0.5,"y":7}})");            // off the picture
        out('j', R"({"is":"said","m":{"t":"at","x":0.5,"y":0.1,"z":1}})");    // something more in it
        out('f', "hello");
        out('v', QByteArray(40, 'x'));                                         // pictures don't come from this side
        out('j', R"({"is":"over","why":"bye"})");
        return 0;
    }
    if (what == u"crash") {
        out('j', R"({"is":"mailbox","number":"7","side":"abcd","mailbox":"m1"})");
        ::_exit(3);
    }
    if (what == u"huge") {
        char h[5];
        qToLittleEndian<quint32>(0x7fffffff, h);
        h[4] = 'j';
        [[maybe_unused]] const ssize_t n = ::write(1, h, 5);
        ::sleep(30);
        return 0;
    }
    if (what == u"badname") {
        out('j', R"({"is":"proved","name":"<b>Sam"})");
        ::sleep(30);
        return 0;
    }
    if (what == u"badcode") {
        out('j', R"({"is":"code","number":"7; rm"})");
        ::sleep(30);
        return 0;
    }
    // garbage, with a little that looks right
    QRandomGenerator r(42);
    for (int i = 0; i < 4000; ++i) {
        QByteArray junk(int(r.bounded(300)), 0);
        for (char &c : junk) c = char(r.bounded(256));
        out("jvfqz\0"[r.bounded(3)], junk);
    }
    out('j', R"({"is":"over","why":"made up <b>"})");
    return 0;
}
}

class FriendTests : public QObject
{
    Q_OBJECT
    QTemporaryDir m_home;

    // Starts a fake line by this name; what came from it
    struct Heard {
        QStringList told;
        QList<QJsonObject> said;
        QByteArray bytes;
        int pictures = 0;
        QStringList over;
    };
    Heard hear(const QString &name)
    {
        Heard h;
        FriendLine line(From::Friend);
        connect(&line, &FriendLine::told, this, [&](const QJsonObject &o) { h.told << o[u"is"].toString(); });
        connect(&line, &FriendLine::said, this, [&](const QJsonObject &o) { h.said << o; });
        connect(&line, &FriendLine::bytesCame, this, [&](const QByteArray &b) { h.bytes += b; });
        connect(&line, &FriendLine::pictureCame, this, [&] { ++h.pictures; });
        connect(&line, &FriendLine::over, this, [&](const QString &why) { h.over << why; });
        line.start({{"do", "host"}, {"name", name}, {"meeting", "ws://localhost:1/v1"}});
        (void)QTest::qWaitFor([&] { return !h.over.isEmpty() && !line.running(); }, 12000);
        return h;
    }

private slots:
    void initTestCase()
    {
        qputenv("HOME", QFile::encodeName(m_home.path()));
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(m_home.path() + QStringLiteral("/config")));
        qputenv("XDG_DATA_HOME", QFile::encodeName(m_home.path() + QStringLiteral("/data")));
        // (this program under another name: fakeLine)
        const QString fake = m_home.path() + QStringLiteral("/ferrix-friend-line");
        QVERIFY(QFile::link(QCoreApplication::applicationFilePath(), fake));
        qputenv("FERRIX_FRIEND_LINE", QFile::encodeName(fake));
    }

    // ---- the code ----

    void threePictures()
    {
        QSet<QString> ids, english;
        for (const auto &n : friendpictures::kNames) {
            ids << QString::fromLatin1(n.id);
            english << QString::fromUtf8(n.english).toLower();
        }
        QCOMPARE(ids.size(), 256);
        QCOMPARE(english.size(), 256);
        QSet<QString> seen;
        for (int i = 0; i < 4000; ++i) {
            const QStringList three = friendpictures::three();
            QCOMPARE(three.size(), 3);
            for (const QString &id : three) {
                QVERIFY(friendpictures::known(id));
                seen << id;
            }
        }
        QCOMPARE(seen.size(), 256);   // (every picture comes up; 12,000 draws)
    }

    void typedCodes()
    {
        const QStringList code{"42", "teapot", "lantern", "anchor"};
        QCOMPARE(friendpictures::code("42 teapot lantern anchor"), code);
        QCOMPARE(friendpictures::code("42-teapot-lantern-anchor"), code);
        QCOMPARE(friendpictures::code("  42, Teapot,  LANTERN; anchor. "), code);
        // (the page's whole link, as a friend sends it on)
        QCOMPARE(friendpictures::code("https://shafqatu.github.io/Ferrix/help.html#42-teapot-lantern-anchor"), code);
        QCOMPARE(friendpictures::code("Here: 42-teapot-lantern-anchor\n"), code);
        QCOMPARE(friendpictures::code("https://shafqatu.github.io/Ferrix/help.html#42-teapot-lantern-nosuch"), QStringList());
        QCOMPARE(friendpictures::code("https://shafqatu.github.io/Ferrix/help.html#1234567-teapot-lantern-anchor"), QStringList());
        QCOMPARE(friendpictures::code("teapot lantern anchor"), QStringList());
        QCOMPARE(friendpictures::code("42 teapot lantern"), QStringList());
        QCOMPARE(friendpictures::code("42 teapot lantern nosuch"), QStringList());
        QCOMPARE(friendpictures::code(QString(5000, u'4')), QStringList());
        QCOMPARE(friendpictures::exactly("teapot"), QStringLiteral("teapot"));
        QCOMPARE(friendpictures::exactly("nosuch"), QString());
    }

    // ---- what the two may say ----

    void friendsMessages()
    {
        for (const char *good : {R"({"t":"at","x":0,"y":1})", R"({"t":"away"})", R"({"t":"draw","id":1,"p":[0.1,0.2,0.3,0.4]})", R"({"t":"ring","id":1048575,"x":0.5,"y":0.5})",
                                 R"({"t":"note","id":2,"x":0.5,"y":0.5,"s":"Here it is.\nPick A4."})", R"({"t":"clear"})", R"({"t":"ask"})", R"({"t":"give"})", R"({"t":"move","x":0.2,"y":0.2})",
                                 R"({"t":"button","n":1,"on":true})", R"({"t":"wheel","x":0,"y":-1})", R"({"t":"key","n":30,"on":true,"s":"a"})", R"({"t":"key","n":57,"on":false,"s":" "})",
                                 R"({"t":"file","id":3,"s":"driver.pdf","len":2400000})", R"({"t":"file-end","id":3})"})
            QVERIFY2(right(js(good), From::Friend), good);
        for (const char *bad : {R"({})", R"({"t":5})", R"({"t":"rm"})", R"({"t":"at","x":1.01,"y":0})", R"({"t":"at","x":-0.1,"y":0})", R"({"t":"at","x":"0","y":0})", R"({"t":"at","x":0})",
                                R"({"t":"away","x":1})", R"({"t":"draw","id":1,"p":[]})", R"({"t":"draw","id":1,"p":[0.1]})", R"({"t":"draw","id":1,"p":[0.1,"a"]})", R"({"t":"draw","id":-1,"p":[0.1,0.2]})",
                                R"({"t":"ring","id":1.5,"x":0.5,"y":0.5})", R"({"t":"note","id":2,"x":0.5,"y":0.5,"s":""})", R"({"t":"note","id":2,"x":0.5,"y":0.5,"s":"a\u202eb"})",
                                R"({"t":"note","id":2,"x":0.5,"y":0.5,"s":"a\u0007b"})", R"({"t":"button","n":4,"on":true})", R"({"t":"button","n":1,"on":1})", R"({"t":"wheel","x":0,"y":1e9})",
                                R"({"t":"key","n":0,"on":true})", R"({"t":"key","n":249,"on":true})", R"({"t":"key","n":30,"on":true,"s":"ab"})", R"({"t":"key","n":30,"on":true,"s":"\n"})",
                                R"({"t":"file","id":3,"s":"../x","len":5})", R"({"t":"file","id":3,"s":".bashrc","len":5})", R"({"t":"file","id":3,"s":"a/b","len":5})",
                                R"({"t":"file","id":3,"s":"-rf","len":5})", R"({"t":"file","id":3,"s":"x","len":0})", R"({"t":"file","id":3,"s":"x","len":104857601})",
                                // what only the one who is helped may say
                                R"({"t":"hello","s":"Sam","may":"use"})", R"({"t":"may","may":"use"})", R"({"t":"covered","r":[]})", R"({"t":"file-yes","id":3})"})
            QVERIFY2(!right(js(bad), From::Friend), bad);
        QJsonArray many;
        for (int i = 0; i < 130; ++i) many << 0.5;
        QVERIFY(!right({{"t", "draw"}, {"id", 1}, {"p", many}}, From::Friend));
        QVERIFY(!right({{"t", "note"}, {"id", 1}, {"x", 0}, {"y", 0}, {"s", QString(281, u'a')}}, From::Friend));
    }

    void helpedMessages()
    {
        for (const char *good : {R"({"t":"hello","s":"Anna","may":"point"})", R"({"t":"may","may":"no"})", R"({"t":"may","may":"use","len":600})", R"({"t":"paused","on":true})",
                                 R"({"t":"covered","r":[0,0,0.5,0.5]})", R"({"t":"covered","r":[]})", R"({"t":"size","x":1440,"y":900})", R"({"t":"file-done","id":1})"})
            QVERIFY2(right(js(good), From::Helped), good);
        for (const char *bad : {R"({"t":"hello","s":"Anna","may":"no"})", R"({"t":"hello","s":"<img>","may":"see"})", R"({"t":"hello","s":"","may":"see"})", R"({"t":"may","may":"all"})",
                                R"({"t":"may","may":"use","len":99999})", R"({"t":"covered","r":[0,0,0.5]})", R"({"t":"covered","r":"all"})", R"({"t":"size","x":1,"y":900})",
                                R"({"t":"move","x":0.2,"y":0.2})", R"({"t":"key","n":30,"on":true})"})
            QVERIFY2(!right(js(bad), From::Helped), bad);
    }

    // Right messages, changed at random: never a crash, and what gets through keeps the rules
    void garbageMessages()
    {
        const QList<QJsonObject> seeds{js(R"({"t":"at","x":0.5,"y":0.5})"), js(R"({"t":"draw","id":1,"p":[0.1,0.2]})"), js(R"({"t":"note","id":2,"x":0.5,"y":0.5,"s":"x"})"),
                                       js(R"({"t":"key","n":30,"on":true,"s":"a"})"), js(R"({"t":"file","id":3,"s":"a.pdf","len":9})")};
        const QList<QJsonValue> odd{QJsonValue(), true, -1, 1e300, 0.5, 1.5, "x", QString(QChar(0x202e)), QString(QChar(0xd800)), QString(5000, u'a'), QJsonArray{1, 2}, QJsonObject{{"a", 1}}, "../../etc"};
        QRandomGenerator r(7);
        int through = 0;
        for (int i = 0; i < 60000; ++i) {
            QJsonObject m = seeds[r.bounded(seeds.size())];
            const QStringList keys = m.keys();
            for (int n = r.bounded(3); n >= 0; --n) {
                if (r.bounded(4) == 0) m.remove(keys[r.bounded(keys.size())]);
                else m.insert(r.bounded(6) ? keys[r.bounded(keys.size())] : QStringLiteral("extra"), odd[r.bounded(odd.size())]);
            }
            if (!right(m, From::Friend)) continue;
            ++through;
            QVERIFY(!m.contains(u"extra"));
            if (m.contains(u"x") && m[u"t"].toString() != u"wheel") QVERIFY(m[u"x"].toDouble(-1) >= 0 && m[u"x"].toDouble() <= 1);
            if (m.contains(u"s")) QVERIFY(!m[u"s"].toString().contains(QChar(0x202e)) && m[u"s"].toString().size() <= 280);
            if (m[u"t"].toString() == u"file") QVERIFY(!m[u"s"].toString().contains(u'/') && !m[u"s"].toString().startsWith(u'.'));
        }
        QVERIFY(through > 100);
    }

    // ---- the line's pipe ----

    void lineThatSpeaksRight()
    {
        const Heard h = hear(QStringLiteral("good"));
        QCOMPARE(h.told, QStringList({"code", "proved", "linked"}));
        QCOMPARE(h.said.size(), 1);
        QCOMPARE(h.said[0][u"x"].toDouble(), 0.5);
        QCOMPARE(h.bytes, QByteArray("hello"));
        QCOMPARE(h.pictures, 0);
        QCOMPARE(h.over, QStringList({"bye"}));
        QVERIFY(!QFile::exists(m_home.path() + QStringLiteral("/tidied")));
    }

    void lineThatCrashes()
    {
        const Heard h = hear(QStringLiteral("crash"));
        QCOMPARE(h.over, QStringList({"crashed"}));
        // Its mailbox is closed for it
        QTRY_VERIFY(QFile::exists(m_home.path() + QStringLiteral("/tidied")));
        QFile f(m_home.path() + QStringLiteral("/tidied"));
        QTRY_VERIFY(f.size() > 10);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        QCOMPARE(o[u"mailbox"].toString(), QStringLiteral("m1"));
        QCOMPARE(o[u"number"].toString(), QStringLiteral("7"));
        QCOMPARE(o[u"meeting"].toString(), QStringLiteral("ws://localhost:1/v1"));
    }

    void lineThatLies_data()
    {
        QTest::addColumn<QString>("how");
        for (const char *how : {"huge", "badname", "badcode", "garbage"}) QTest::newRow(how) << QString::fromLatin1(how);
    }
    void lineThatLies()
    {
        QFETCH(QString, how);
        const Heard h = hear(how);
        QCOMPARE(h.over.size(), 1);
        QVERIFY2(h.over[0] == u"crashed" || h.over[0] == u"lost", qPrintable(h.over[0]));
        for (const QString &t : h.told) QVERIFY(t != u"proved" && t != u"code" && t != u"linked");
        QVERIFY(h.said.isEmpty());
    }

    // ---- what the friend reaches with the mouse they're lent ----

    void coveredPlaces()
    {
        using ferrix_friend::reachable;
        QVERIFY(reachable("org.ferrix.Files", false));
        QVERIFY(reachable("firefox-esr", false));
        QVERIFY(reachable("ferrix-dock", false));
        QVERIFY(reachable("ferrix-panel", false));
        QVERIFY(!reachable("ferrix-panel", true));          // the clock's, with the notifications
        QVERIFY(!reachable("org.ferrix.Passwords", true));
        for (const char *never : {"ferrix-overlay", "ferrix-security", "ferrix-capture-hidden-friend-bar", "ferrix-capture-hidden-friend-ask", "ferrix-keyring-prompt", "ferrix-keyring",
                                  "ferrix-clipboard", "ferrix-lock", "org.ferrix.Friend"})
            QVERIFY2(!reachable(never, false), never);
    }

    void forbiddenKeys()
    {
        using ferrix_friend::key_allowed;
        for (int code : {1, 28, 30, 42, 57, 103, 104, 111, 59, 88}) QVERIFY2(key_allowed(code, false, false), qPrintable(QString::number(code)));
        QVERIFY(key_allowed(59, false, true));              // Alt+F1
        for (int code : {0, -5, 249, 100000, 99, 116, 125, 126, 142, 143, 152, 205}) QVERIFY2(!key_allowed(code, false, false), qPrintable(QString::number(code)));
        for (int code : {59, 60, 68, 87, 88, 111, 14}) QVERIFY2(!key_allowed(code, true, true), qPrintable(QString::number(code)));
        QVERIFY(key_allowed(30, true, true));
    }

    void ownMouse()
    {
        ferrix_friend::shake_t s;
        QVERIFY(!s.mine(1, 1, 1000));                       // a desk that shakes
        QVERIFY(!s.mine(2, -2, 1100));
        QVERIFY(!s.mine(1, 1, 5000));
        QVERIFY(s.mine(9, 4, 5100));
        ferrix_friend::shake_t b;
        QVERIFY(b.mine(100, 0, 0));                         // a button
    }

    // ---- the record ----

    void visit()
    {
        using namespace friendhelp;
        const qint64 t = QDateTime::currentSecsSinceEpoch() - 2000;
        Visit v;
        v.id = QStringLiteral("20261218-150400-abc");
        v.name = QStringLiteral("Sam");
        v.start = t;
        v.mark("in", t);
        v.part("point", t);
        v.part("use", t + 300);
        v.part("point", t + 420);      // (put down and paused in the same second: one part)
        v.part("pause", t + 420);
        v.part("point", t + 500);
        v.row({t + 10, false, "opened", {"Control Panel"}, {}, false, false});
        v.row({t + 310, true, "set", {"theme", "Frosted", "Glass"}, js(R"({"key":"theme","value":"Frosted"})"), false, false});
        v.row({t + 320, true, "set", {"theme", "Glass", "Mono"}, js(R"({"key":"theme","value":"Glass"})"), false, false});
        v.row({t + 330, true, "set", {"dark", "off", "on"}, js(R"({"key":"dark","value":"off"})"), false, false});
        v.row({t + 335, true, "set", {"dark", "on", "off"}, js(R"({"key":"dark","value":"on"})"), false, false});    // and back: nothing changed
        v.row({t + 600, false, "opened", {"Passwords"}, {}, true, false});
        v.end = t + 1000;
        QCOMPARE(v.parts.size(), 4);
        QCOMPARE(v.rows.size(), 3);
        QCOMPARE(v.rows[1].words, QStringList({"theme", "Frosted", "Mono"}));
        QCOMPARE(v.rows[1].back[u"value"].toString(), QStringLiteral("Frosted"));   // back to what it was before the friend
        QCOMPARE(v.changes(), 1);
        const QVariantMap w = v.view();
        QCOMPARE(w["minutes"].toInt(), 17);
        QCOMPARE(w["used"].toInt(), 2);
        QCOMPARE(w["spans"].toList().size(), 4);
        QCOMPARE(w["spans"].toList().last().toMap()["to"].toDouble(), 1.0);
        QCOMPARE(w["rows"].toList()[0].toMap()["text"].toString(), QStringLiteral("You opened Control Panel"));
        QCOMPARE(w["rows"].toList()[1].toMap()["text"].toString(), QStringLiteral("Sam changed “Theme” from Frosted to Mono"));
        QCOMPARE(w["rows"].toList()[2].toMap()["note"].toString(), QStringLiteral("It was covered"));
        // Written down and read again
        QVERIFY(VisitBook::save(v, t + 1000));
        QCOMPARE(int(QFile::permissions(VisitBook::path()) & 0x077), 0);
        QList<Visit> all = VisitBook::load(t + 1000);
        QCOMPARE(all.size(), 1);
        QCOMPARE(all[0].json(), v.json());
        v.rows[1].wasBack = true;
        QVERIFY(VisitBook::save(v, t + 1000));
        all = VisitBook::load(t + 1000);
        QCOMPARE(all.size(), 1);
        QVERIFY(all[0].rows[1].wasBack);
        QVERIFY(!all[0].view()["rows"].toList()[1].toMap()["back"].toBool());
        // It was written down while it went on, and then the desktop went down: it says so,
        // at the time it was last heard of, and only once
        QVERIFY(!all[0].over());
        VisitBook::finish(t + 5000);
        VisitBook::finish(t + 6000);
        all = VisitBook::load(t + 6000);
        QVERIFY(all[0].over());
        QCOMPARE(all[0].marks.size(), 2);
        QCOMPARE(all[0].marks.last().what, QStringLiteral("crash"));
        QCOMPARE(all[0].end, t + 1000);
        QVERIFY(all[0].view()["marks"].toList().last().toMap()["text"].toString().contains(QStringLiteral("the desktop stopped by itself")));
        // One that ended by itself is left as it is, and how it ended fits even in a full one
        v.mark("stop", t + 1000);
        QVERIFY(VisitBook::save(v, t + 1000));
        VisitBook::finish(t + 5000);
        QCOMPARE(VisitBook::load(t + 5000)[0].marks.last().what, QStringLiteral("stop"));
        Visit full;
        for (int i = 0; i < 500; ++i) full.mark("pause", t + i);
        full.mark("lost", t + 900);
        QVERIFY(full.over());
        // After 30 days it's gone
        QVERIFY(VisitBook::load(t + 31LL * 24 * 3600).isEmpty());
    }

    void damagedVisits()
    {
        using namespace friendhelp;
        Visit v;
        QVERIFY(!Visit::read(js(R"({})"), &v));
        QVERIFY(!Visit::read(js(R"({"id":"../x","name":"Sam","start":5,"end":9})"), &v));
        QVERIFY(!Visit::read(js(R"({"id":"a","name":"<b>","start":5,"end":9})"), &v));
        QVERIFY(!Visit::read(js(R"({"id":"a","name":"Sam","start":9,"end":5})"), &v));
        QVERIFY(Visit::read(js(R"({"id":"a","name":"Sam","start":5,"end":9,"rows":[{"what":"rm","words":["x"]},{"what":"set","words":["x"]},{"at":6,"what":"opened","words":["Files"]}]})"), &v));
        QCOMPARE(v.rows.size(), 1);
        QDir().mkpath(QFileInfo(VisitBook::path()).path());
        QFile f(VisitBook::path());
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{\"visits\": [5, {\"id\":");
        f.close();
        QVERIFY(VisitBook::load(100).isEmpty());
    }

    // ---- the settings ----

    void settings()
    {
        using namespace friendhelp;
        QFile::remove(settingsPath());
        Settings s = load();
        QVERIFY(s.apart);
        QCOMPARE(s.meeting, kMeeting);
        QVERIFY(friendwire::goodName(s.name));
        s.apart = false;
        s.meeting = QStringLiteral("wss://meet.example.org/v1");
        s.name = QStringLiteral("Anna");
        QVERIFY(save(s));
        const Settings r = load();
        QVERIFY(!r.apart);
        QCOMPARE(r.meeting, s.meeting);
        QCOMPARE(r.name, s.name);
        for (const char *bad : {"", "http://x", "wss://", "wss://u:p@x/", "ftp://x", "wss://x/?a=1", "x"}) QVERIFY2(!goodMeeting(QString::fromLatin1(bad)), bad);
        for (const char *bad : {"x", "x:0", "x:99999", ":5", "a b:3", "http://x:3"}) QVERIFY2(!goodFinder(QString::fromLatin1(bad)), bad);
        s.meeting = QStringLiteral("http://x");
        QVERIFY(!save(s));
        // The page for a friend without Ferrix
        s = r;
        QCOMPARE(s.page, kPage);
        for (const char *good : {"", "https://shafqatu.github.io/Ferrix/help.html", "http://localhost/help.html"}) QVERIFY2(goodPage(QString::fromLatin1(good)), good);
        for (const char *bad : {"http://x/help.html", "javascript:alert(1)", "https://x/?a=b", "https://x/#a", "https://u:p@x/", "https://x/help4.html", "help.html"}) QVERIFY2(!goodPage(QString::fromLatin1(bad)), bad);
        s.page = QStringLiteral("https://meet.example.org/help.html");
        QVERIFY(save(s));
        QCOMPARE(load().page, s.page);
        s.page = QStringLiteral("http://x/");
        QVERIFY(!save(s));
        // A file someone broke: the defaults
        QFile f(settingsPath());
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(R"x({"apart": "no", "meeting": "javascript:alert(1)", "finder": 5, "name": "a<b"})x");
        f.close();
        QVERIFY(load().apart);
        QCOMPARE(load().meeting, kMeeting);
        QCOMPARE(load().finder, kFinder);
    }

    // ---- the proof, the meeting point (one of our own, here), the connection ----

    void goParts()
    {
#ifdef FERRIX_FRIEND_GO
        QProcess go;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("GO111MODULE", "off");
        env.insert("GOPATH", FERRIX_FRIEND_GOPATH);
        env.insert("GOCACHE", FERRIX_FRIEND_GOCACHE);
        env.insert("GOPROXY", "off");
        env.insert("GOTOOLCHAIN", "local");
        env.insert("CGO_ENABLED", "0");
        go.setProcessEnvironment(env);
        go.setProcessChannelMode(QProcess::MergedChannels);
        go.start(FERRIX_FRIEND_GO, {"test", "ferrix.local/friend/proof", "ferrix.local/friend/mailbox", "ferrix.local/friend/near", "ferrix.local/friend/wire", "ferrix.local/friend/visit"});
        QVERIFY(go.waitForFinished(540000));
        const QByteArray said = go.readAll();
        QVERIFY2(go.exitCode() == 0, said.constData());
        for (const QByteArray &line : said.split('\n'))
            if (!line.isEmpty()) qInfo("%s", line.constData());
        // The security fixes put into pion's libraries (fixes/): a forged certificate's proof and so on
        QProcess fixes;
        fixes.setProcessEnvironment(env);
        fixes.setProcessChannelMode(QProcess::MergedChannels);
        fixes.start(FERRIX_FRIEND_GO, {"test", "-vet=off", "-run", "Ferrix", "github.com/pion/dtls/v2", "github.com/pion/stun"});
        QVERIFY(fixes.waitForFinished(540000));
        const QByteArray fixed = fixes.readAll();
        QVERIFY2(fixes.exitCode() == 0 && !fixed.contains("no tests to run"), fixed.constData());
#else
        QSKIP("no Go here");
#endif
    }
};

int main(int argc, char *argv[])
{
    // Started by FriendLine as a line
    if (QByteArray(argv[0]).endsWith("/ferrix-friend-line")) return fakeLine();
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    FriendTests t;
    return QTest::qExec(&t, argc, argv);
}

#include "tst_friend.moc"
