// SPDX-License-Identifier: GPL-3.0-or-later
// Problem reports' own parts (../CONTRACT.md): what's taken out of a report,
// how a crash's steps are read, the choice and its yes, the limits on reports
// that go by themselves, what's kept and for how long, and the report itself.
//   make tests APP=problems
#include "make.h"
#include "scrub.h"
#include "store.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTest>

using namespace problems;

class TestProblems : public QObject
{
    Q_OBJECT
    QTemporaryDir m_home;

    Scrubber amina() const
    {
        Scrubber s;
        s.home = QStringLiteral("/home/amina");
        s.people = {QStringLiteral("amina"), QStringLiteral("Amina Khan"), QStringLiteral("Khan")};
        s.computers = {QStringLiteral("aminas-laptop")};
        s.networks = {QStringLiteral("Khan family 5G")};
        s.drives = {QStringLiteral("Holiday pictures")};
        return s;
    }

  private slots:
    void initTestCase()
    {
        QVERIFY(m_home.isValid());
        qputenv("ZIRAH_PROBLEMS_HOME", m_home.path().toUtf8());
    }
    void init()
    {
        QDir(m_home.path()).removeRecursively();
        QDir().mkpath(m_home.path());
    }

    // ---- What's taken out -------------------------------------------------------
    void tags() { QCOMPARE(tag(QStringLiteral("home")), QStringLiteral("‹home›")); QCOMPARE(tag(QStringLiteral("taken")), QStringLiteral("‹taken out›")); }

    void homeAndFiles()
    {
        QMap<QString, int> n;
        const QString out = amina().clean(QStringLiteral("can't open /home/amina/Documents/Tax 2026/receipt.pdf: denied"), &n);
        // Standard folders stay readable; the person's own names don't, even with spaces cut at the first one
        QCOMPARE(out, QStringLiteral("can't open ‹home›/Documents/‹file›/‹file›: denied"));
        QCOMPARE(n.value("home"), 1);
        // A file's ending ends its name: the person's words after it stay
        QCOMPARE(amina().clean(QStringLiteral("it vanished after I opened /home/amina/Documents/Tax 2026/receipt.pdf from the dock")),
                 QStringLiteral("it vanished after I opened ‹home›/Documents/‹file›/‹file› from the dock"));
        // …but a version number doesn't: no part of the name is left behind
        QCOMPARE(amina().clean(QStringLiteral("/home/amina/Report v1.2 final/plan")), QStringLiteral("‹home›/‹file›/‹file›"));
        QCOMPARE(n.value("file"), 2);
        // A folder of Zirah's own stays
        QCOMPARE(amina().clean(QStringLiteral("/home/amina/.config/zirah/shell.json")), QStringLiteral("‹home›/.config/zirah/‹file›"));
        // Not a longer name that starts the same
        QCOMPARE(amina().clean(QStringLiteral("/home/aminah/x")), QStringLiteral("/home/aminah/x"));
    }

    void drivesAndTmp()
    {
        QMap<QString, int> n;
        const QString out = amina().clean(QStringLiteral("/media/amina/Holiday pictures/beach.jpg and /tmp/secret-plan.txt"), &n);
        QVERIFY2(out.startsWith(QStringLiteral("/media/‹you›/‹drive›/‹file›")), qPrintable(out));
        QVERIFY(!out.contains(QStringLiteral("beach")) && !out.contains(QStringLiteral("Holiday")) && !out.contains(QStringLiteral("secret")));
        QCOMPARE(amina().clean(QStringLiteral("\"/tmp/a b.txt\" and \"/mnt/c\"")), QStringLiteral("\"/tmp/‹file›\" and \"/mnt/‹file›\""));
        // A drive's label elsewhere in the text
        QCOMPARE(amina().clean(QStringLiteral("mounting Holiday pictures failed")), QStringLiteral("mounting ‹drive› failed"));
    }

    void addresses()
    {
        QMap<QString, int> n;
        const QString out = amina().clean(QStringLiteral("GET https://bank.example/account?id=7 from 192.168.1.20, mail amina@example.org, "
                                                         "card 3c:22:fb:12:9a:01, v6 fe80::1c2b:3cff:fe4d:5e6f, local 127.0.0.1"), &n);
        QVERIFY2(!out.contains(QStringLiteral("bank")) && !out.contains(QStringLiteral("192.168")) && !out.contains(QStringLiteral("@example"))
                 && !out.contains(QStringLiteral("3c:22")) && !out.contains(QStringLiteral("fe80")), qPrintable(out));
        QVERIFY(out.contains(QStringLiteral("127.0.0.1")));       // this computer's own, nobody's
        QCOMPARE(n.value("address"), 5);
        // Version numbers and times aren't addresses
        QCOMPARE(amina().clean(QStringLiteral("Qt 6.8.2 at 14:31:40")), QStringLiteral("Qt 6.8.2 at 14:31:40"));
        // A link to a file is a path, cleaned as one
        QCOMPARE(amina().clean(QStringLiteral("file:///home/amina/Pictures/me.png")), QStringLiteral("‹home›/Pictures/‹file›"));
    }

    void names()
    {
        QMap<QString, int> n;
        const QString out = amina().clean(QStringLiteral("Hello AMINA KHAN on aminas-laptop, joined Khan family 5G; Aminah is someone else"), &n);
        QCOMPARE(out, QStringLiteral("Hello ‹you› on ‹computer›, joined ‹wifi›; Aminah is someone else"));
        QCOMPARE(n.value("you"), 1);
        QCOMPARE(n.value("computer"), 1);
        QCOMPARE(n.value("wifi"), 1);
        // A network's name only as it's written
        QCOMPARE(amina().clean(QStringLiteral("khan FAMILY 5g")), QStringLiteral("‹you› FAMILY 5g"));
    }

    void takenOutByHand()
    {
        int times = 0;
        QCOMPARE(takeOut(QStringLiteral("project Falcon, Falcon again"), QStringLiteral("Falcon"), &times), QStringLiteral("project ‹taken out›, ‹taken out› again"));
        QCOMPARE(times, 2);
        QCOMPARE(takeOut(QStringLiteral("abc"), QString(), &times), QStringLiteral("abc"));
    }

    // ---- Where it failed --------------------------------------------------------
    void frames()
    {
        const QString info = QStringLiteral(
            "           PID: 4242 (zirah-paint)\n"
            "Stack trace of thread 4242:\n"
            "#0  0x0000ffff8a1b2c3d _ZNK6QImage11transformedERK10QTransformN2Qt18TransformationModeE (libQt6Gui.so.6 + 0x2c2f10)\n"
            "#1  0x0000aaaab1234567 n/a (/usr/bin/zirah-paint + 0x1234)\n"
            "#2  0x0000ffff8a000001 QQuickItem::update() (libQt6Quick.so.6 + 0x10)\n"
            "#3  0x0000ffff8a000002 void std::sort<int*>(int*, int*) (libfoo.so + 0x20)\n"
            "\n"
            "Stack trace of thread 4243:\n"
            "#0  0x0000ffff00000000 poll (libc.so.6 + 0x1)\n");
        const QList<Frame> f = parseFrames(info);
        QCOMPARE(f.size(), 4);
        QCOMPARE(f.at(0).name, QStringLiteral("QImage::transformed()"));
        QCOMPARE(f.at(0).module, QStringLiteral("libQt6Gui.so.6"));
        QCOMPARE(f.at(1).name, QStringLiteral("n/a +0x1234"));
        QCOMPARE(f.at(1).module, QStringLiteral("zirah-paint"));
        QCOMPARE(f.at(2).name, QStringLiteral("QQuickItem::update()"));
        QCOMPARE(f.at(3).name, QStringLiteral("void std::sort<int*>()"));
        QCOMPARE(parseFrames(info, 2).size(), 2);
        QVERIFY(parseFrames(QStringLiteral("no stack here")).isEmpty());
    }

    void shortNames()
    {
        QCOMPARE(shortName(QStringLiteral("_ZN7QObject5eventEP6QEvent")), QStringLiteral("QObject::event()"));
        QCOMPARE(shortName(QStringLiteral("main")), QStringLiteral("main"));
        QCOMPARE(shortName(QStringLiteral("QMap<QString, int>::insert(QString const&)")), QStringLiteral("QMap<QString, int>::insert()"));
        QVERIFY(shortName(QString(300, u'a')).size() <= 120);
        QCOMPARE(signalName(11), QStringLiteral("SIGSEGV"));
        QCOMPARE(signalName(3), QStringLiteral("SIGQUIT"));
        QCOMPARE(signalName(40), QStringLiteral("signal 40"));
    }

    // ---- The choice, and its yes ------------------------------------------------
    void choiceAndYes()
    {
        QCOMPARE(choice().mode, QStringLiteral("ask"));            // nothing chosen yet
        QVERIFY(!setChoice(QStringLiteral("always")));
        QVERIFY(setChoice(QStringLiteral("itself")));
        const Choice c = choice();
        QCOMPARE(c.mode, QStringLiteral("itself"));
        QCOMPARE(c.words, kWords);
        QVERIFY(c.since.isValid());
        QVERIFY(qAbs(c.since.secsTo(QDateTime::currentDateTime())) < 60);
        // Chosen again: the first yes stays
        QTest::qWait(1100);
        QVERIFY(setChoice(QStringLiteral("itself")));
        QCOMPARE(choice().since, c.since);
        // "By themselves" without the date or the words of its yes counts as asking
        QFile f(choiceFile());
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(R"({"mode": "itself"})");
        f.close();
        QCOMPARE(choice().mode, QStringLiteral("ask"));
        QVERIFY(setChoice(QStringLiteral("never")));
        QCOMPARE(choice().mode, QStringLiteral("never"));
    }

    void leavingItselfDropsItsWaiting()
    {
        QVERIFY(setChoice(QStringLiteral("itself")));
        QVERIFY(save(QJsonObject{{"id", "20261221-100000-a1"}, {"made", "2026-12-21T10:00:00"}, {"sentBy", "itself"}, {"state", "waiting"}}));
        QVERIFY(save(QJsonObject{{"id", "20261221-100001-a2"}, {"made", "2026-12-21T10:00:01"}, {"sentBy", "person"}, {"state", "waiting"}}));
        QCOMPARE(waiting().size(), 2);
        QVERIFY(setChoice(QStringLiteral("ask")));
        const QList<QJsonObject> left = waiting();
        QCOMPARE(left.size(), 1);
        QCOMPARE(left.first().value("sentBy").toString(), QStringLiteral("person"));
    }

    void ownPrograms()
    {
        QVERIFY(ownProgram(QStringLiteral("/usr/bin/zirah-paint"), {}));
        QVERIFY(ownProgram(QStringLiteral("/usr/libexec/zirah/zirah-weekly"), {}));
        QVERIFY(ownProgram(QStringLiteral("/usr/bin/wayfire"), {}));
        QVERIFY(!ownProgram(QStringLiteral("/usr/bin/firefox"), {}));
        QVERIFY(!ownProgram(QStringLiteral("/usr/lib/zirah/windows/wine64"), {}));
        QVERIFY(!ownProgram(QStringLiteral("/var/lib/flatpak/app/org.gimp.GIMP/x/bin/gimp"), {}));
        QVERIFY(ownProgram({}, QStringLiteral("org.zirah.Paint")));
        QVERIFY(!ownProgram({}, QStringLiteral("org.zirah.Web.netflix")));
        QVERIFY(!ownProgram({}, QStringLiteral("org.gimp.GIMP")));
    }

    // ---- Limits, and what's kept ------------------------------------------------
    void itselfLimits()
    {
        QVERIFY(itselfAllowed(QStringLiteral("a")));
        itselfSent(QStringLiteral("a"));
        QVERIFY(!itselfAllowed(QStringLiteral("a")));               // the same crash once a day
        for (const char *s : {"b", "c", "d", "e"}) { QVERIFY(itselfAllowed(QLatin1String(s))); itselfSent(QLatin1String(s)); }
        QVERIFY(!itselfAllowed(QStringLiteral("f")));               // five a day
    }

    void ids()
    {
        QVERIFY(!save(QJsonObject{{"id", "../escape"}}));
        QVERIFY(load(QStringLiteral("../../etc/passwd")).isEmpty());
        const QString a = newId(), b = newId();
        QVERIFY(a != b);
        QVERIFY(save(QJsonObject{{"id", a}, {"state", "waiting"}}));
        QCOMPARE(load(a).value("state").toString(), QStringLiteral("waiting"));
        QVERIFY(remove(a));
        QVERIFY(load(a).isEmpty());
    }

    void keptForAWhile()
    {
        const QDateTime now = QDateTime::fromString(QStringLiteral("2026-12-21T12:00:00"), Qt::ISODate);
        QVERIFY(save(QJsonObject{{"id", "20261101-120000-aa"}, {"made", "2026-11-01T12:00:00"}, {"state", "waiting"}}));  // 50 days, unsent
        QVERIFY(save(QJsonObject{{"id", "20261201-120000-bb"}, {"made", "2026-12-01T12:00:00"}, {"state", "waiting"}}));  // 20 days, unsent
        QVERIFY(save(QJsonObject{{"id", "20260901-120000-cc"}, {"made", "2026-09-01T12:00:00"}, {"state", "sent"}}));     // 111 days
        QVERIFY(save(QJsonObject{{"id", "20261001-120000-dd"}, {"made", "2026-10-01T12:00:00"}, {"state", "sent"}}));     // 81 days
        tidy(now);
        QStringList left;
        for (const QJsonObject &r : all()) left << r.value("id").toString();
        QCOMPARE(left, (QStringList{QStringLiteral("20261201-120000-bb"), QStringLiteral("20261001-120000-dd")}));
    }

    void asks()
    {
        QVERIFY(ask(4242, QStringLiteral("org.zirah.Paint"), QStringLiteral("Paint")));
        const QList<QJsonObject> got = takeAsks();
        QCOMPARE(got.size(), 1);
        QCOMPARE(got.first().value("pid").toInteger(), 4242);
        // Only reports that go by themselves are asked for: the person's go from the report window
        QCOMPARE(got.first().value("sentBy").toString(), QStringLiteral("itself"));
        QVERIFY(takeAsks().isEmpty());
        QCOMPARE(sentEver(), 0);
        countSent();
        QCOMPARE(sentEver(), 1);
    }

    void foldersOnlyTheirs()
    {
        const QFileDevice::Permissions others = QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup
                                              | QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;
        const QStringList dirs{m_home.path(), m_home.path() + QStringLiteral("/reports"), m_home.path() + QStringLiteral("/asks")};
        // An older folder, open to others as the window made it before 0.9.10, is closed on start
        QVERIFY(QFile::setPermissions(m_home.path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
                                                     | QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther));
        QVERIFY(makeFolders());
        for (const QString &d : dirs) {
            QVERIFY2(QFileInfo(d).isDir(), qPrintable(d));
            QVERIFY2(!(QFile::permissions(d) & others), qPrintable(d));
        }
        // Made by whatever writes first (a report, a crash the desktop noticed, the state): 0700 too
        QDir(m_home.path()).removeRecursively();
        QVERIFY(save(QJsonObject{{"id", "20261226-120000-ee"}, {"made", "2026-12-26T12:00:00"}, {"state", "waiting"}}));
        QVERIFY(ask(4242, QStringLiteral("org.zirah.Paint"), QStringLiteral("Paint")));
        countSent();
        for (const QString &d : dirs) QVERIFY2(!(QFile::permissions(d) & others), qPrintable(d));
        QVERIFY(!(QFile::permissions(m_home.path() + QStringLiteral("/state.json")) & others));
    }

    void receiverFile()
    {
        const QString path = m_home.path() + QStringLiteral("/receiver");
        qputenv("ZIRAH_PROBLEMS_RECEIVER_FILE", path.toUtf8());
        auto write = [&](const QByteArray &line) { QFile f(path); QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate)); f.write(line); };
        QVERIFY(!available());                                       // no file
        write("");
        QVERIFY(!available());                                       // empty: off, as images up to 0.9.9 shipped
        write("https://reports.zirah.org\n");
        QCOMPARE(receiver(), QStringLiteral("https://reports.zirah.org"));
        write("http://reports.zirah.org\n");
        QVERIFY(!available());                                       // plain http only to this computer or a private network
        write("http://10.0.2.2:8787\n");
        QVERIFY(available());
        write("https://x.org/; rm -rf /\n");
        QVERIFY(!available());
        qunsetenv("ZIRAH_PROBLEMS_RECEIVER_FILE");
    }

    // ---- The report -------------------------------------------------------------
    void crashReport()
    {
        Draft d;
        d.appId = QStringLiteral("org.zirah.Paint");
        d.appName = QStringLiteral("Paint");
        d.appVersion = QStringLiteral("0.9.6");
        d.crash.found = true;
        d.crash.signal = 11;
        d.crash.when = QDateTime::fromString(QStringLiteral("2026-12-21T14:32:00"), Qt::ISODate);
        d.crash.frames = {{QStringLiteral("QImage::transformed()"), QStringLiteral("libQt6Gui.so.6")}, {QStringLiteral("Canvas::rotate()"), QStringLiteral("zirah-paint")}};
        d.crash.log = {QStringLiteral("14:31:40  opened /home/amina/Pictures/cat.png")};
        d.facts = Facts{QStringLiteral("0.9.6"), QStringLiteral("arm64"), QStringLiteral("8 GB"), QStringLiteral("panthor"), QStringLiteral("en_GB")};
        d.words = QStringLiteral("I was rotating a picture for Amina Khan");
        QMap<QString, int> n;
        const QString t = text(d, amina(), &n);
        QVERIFY(t.startsWith(QStringLiteral("Zirah problem report · format 1\n")));
        QVERIFY(t.contains(QStringLiteral("SIGSEGV")));
        QVERIFY(t.contains(QStringLiteral("QImage::transformed()")));
        QVERIFY(t.contains(QStringLiteral("0.9.6 · arm64 · 8 GB · panthor · en_GB")));
        QVERIFY2(!t.contains(QStringLiteral("amina"), Qt::CaseInsensitive) && !t.contains(QStringLiteral("cat.png")), qPrintable(t));
        QVERIFY(n.value("you") >= 1);
        // Parts switched off aren't there
        d.withFrames = false;
        d.withLog = false;
        d.withFacts = false;
        const QString less = text(d, amina());
        QVERIFY(!less.contains(QStringLiteral("QImage")) && !less.contains(QStringLiteral("‹file›")) && !less.contains(QStringLiteral("panthor")));
        // What goes: the receiver's format 1
        const QJsonObject b = body(d, less, amina());
        QCOMPARE(b.value("format").toInt(), 1);
        QCOMPARE(b.value("kind").toString(), QStringLiteral("crash"));
        QCOMPARE(b.value("signal").toString(), QStringLiteral("SIGSEGV"));
        QCOMPARE(b.value("text").toString(), less);
        QVERIFY(!b.contains("consent"));
        QVERIFY(QJsonDocument(b).toJson(QJsonDocument::Compact).size() < kMaxBody);
    }

    void itselfReportHasNoWords()
    {
        Draft d;
        d.sentBy = QStringLiteral("itself");
        d.appId = QStringLiteral("org.zirah.Audio");
        d.appName = QStringLiteral("Audio");
        d.crash.signal = 6;
        d.crash.log = {QStringLiteral("14:31:40  playing Secret Song.mp3")};
        d.words = QStringLiteral("my own words");
        d.consent.mode = QStringLiteral("itself");
        d.consent.since = QDateTime::fromString(QStringLiteral("2026-12-21T14:40:00"), Qt::ISODate);
        d.consent.words = 1;
        const QString t = text(d, amina());
        QVERIFY(!t.contains(QStringLiteral("my own words")));
        QVERIFY(!t.contains(QStringLiteral("Secret")));
        QVERIFY(t.contains(QStringLiteral("agreed 2026-12-21 14:40 to the words of version 1")));
        const QJsonObject b = body(d, t, amina());
        QCOMPARE(b.value("sentBy").toString(), QStringLiteral("itself"));
        QVERIFY(b.contains("consent"));
        // The same crash, wherever it happens
        Draft e = d;
        e.crash.pid = 999;
        QCOMPARE(signature(d), signature(e));
    }

    void problemReport()
    {
        Draft d;
        d.kind = QStringLiteral("problem");
        d.problemKind = QStringLiteral("looks-wrong");
        d.appId = QStringLiteral("org.zirah.Files");
        d.appName = QStringLiteral("Files");
        d.happened = QStringLiteral("Names are cut off in the sidebar on aminas-laptop");
        d.expected = QStringLiteral("Whole names");
        d.log = {QStringLiteral("14:00:00  hello")};
        d.takenOut = {QStringLiteral("sidebar")};
        QMap<QString, int> n;
        const QString t = text(d, amina(), &n);
        QVERIFY(t.contains(QStringLiteral("Looks wrong")));
        QVERIFY(t.contains(QStringLiteral("What happened")));
        QVERIFY(t.contains(QStringLiteral("‹computer›")));
        QVERIFY(!t.contains(QStringLiteral("sidebar")));
        QCOMPARE(n.value("taken"), 1);
        QVERIFY(t.contains(QStringLiteral("What Files wrote in the last 10 minutes")));
        // Very long words are cut to fit
        d.happened = QString(100000, u'x');
        QVERIFY(text(d, amina()).size() <= kMaxText);
    }
};

QTEST_GUILESS_MAIN(TestProblems)
#include "tst_problems.moc"
