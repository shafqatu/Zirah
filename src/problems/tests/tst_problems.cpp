// SPDX-License-Identifier: GPL-3.0-or-later
// Problem reports' own parts (../CONTRACT.md): what's taken out of a report,
// how a crash's steps are read, the choice and its yes, the limits on reports
// that go by themselves, what's kept and for how long, and the report itself;
// Zirah Doctor's check of a computer, read from its file and sent as a report.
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

    // An account called "dev", "run", "home" or "user": its name is taken out where it is the
    // name, and system paths and units' names stay as they are (the combined check, 26 Dec)
    void accountNamedLikeTheSystem_data()
    {
        QTest::addColumn<QString>("name");
        for (const char *n : {"dev", "run", "home", "user"}) QTest::newRow(n) << QString::fromLatin1(n);
    }
    void accountNamedLikeTheSystem()
    {
        QFETCH(QString, name);
        // As Scrubber::here() has it ("user" and "home" are no one's name: only their folder goes)
        Scrubber s = Scrubber::forAccount(name, QString(), QStringLiteral("/home/") + name);
        QCOMPARE(s.people.isEmpty(), name == QLatin1String("user") || name == QLatin1String("home"));
        Scrubber computer;            // a computer called the same
        computer.computers = s.people;
        const QStringList stay{
            QStringLiteral("failed to open /dev/dri/card0: Permission denied"),
            QStringLiteral("wayland socket /run/user/1000/wayland-0 is gone"),
            QStringLiteral("user@1000.service: Main process exited, code=killed, status=9/KILL"),
            QStringLiteral("Stopped user-runtime-dir@1000.service - User Runtime Directory /run/user/1000."),
            QStringLiteral("dev-hugepages.mount: Deactivated successfully."),
            QStringLiteral("run-user-1000.mount: Succeeded."),
            QStringLiteral("Unmounting 'home.mount'..."),
            QStringLiteral("Starting systemd-fsck@dev-disk-by\\x2dlabel-ESP.service - File System Check"),
            QStringLiteral("Checking /usr/home/share and /var/run/user"),
        };
        for (const QString &line : stay) {
            QMap<QString, int> n;
            QCOMPARE(s.clean(line, &n), line);
            QCOMPARE(computer.clean(line, &n), line);
            QVERIFY2(n.isEmpty(), qPrintable(line));
        }
        // …the account's folder always goes…
        QCOMPARE(s.clean(QStringLiteral("can't read /home/") + name + QStringLiteral("/Documents/plan.txt")), QStringLiteral("can't read ‹home›/Documents/‹file›"));
        QCOMPARE(s.clean(QStringLiteral("cd /home/") + name), QStringLiteral("cd ‹home›"));
        // …and the name where it is the name
        if (s.people.isEmpty()) return;
        QCOMPARE(s.clean(QStringLiteral("pam_unix(login:session): session opened for user ") + name + QStringLiteral("(uid=1000)")),
                 QStringLiteral("pam_unix(login:session): session opened for user ‹you›(uid=1000)"));
        QCOMPARE(s.clean(QStringLiteral("USER=") + name + QStringLiteral(" SHELL=/bin/zsh")), QStringLiteral("USER=‹you› SHELL=/bin/zsh"));
        QCOMPARE(s.clean(QStringLiteral("I am ") + name + QStringLiteral(".")), QStringLiteral("I am ‹you›."));
        QCOMPARE(computer.clean(QStringLiteral("Dec 26 21:47:08 ") + name + QStringLiteral(" systemd[1]: Started")), QStringLiteral("Dec 26 21:47:08 ‹computer› systemd[1]: Started"));
    }

    void namesInSystemPlaces()
    {
        // The account's folder by its name, wherever the home folder is; units named after the
        // person's places say the name; a mail address is still one
        Scrubber s = amina();
        s.home = QStringLiteral("/var/home/amina");
        QCOMPARE(s.clean(QStringLiteral("/home/amina/Music/song.ogg")), QStringLiteral("‹home›/Music/‹file›"));
        QCOMPARE(s.clean(QStringLiteral("/var/home/amina/x")), QStringLiteral("‹home›/‹file›"));
        QCOMPARE(amina().clean(QStringLiteral("home-amina.mount: Succeeded.")), QStringLiteral("home-‹you›.mount: Succeeded."));
        QCOMPARE(amina().clean(QStringLiteral("run-media-amina-Backup.mount")), QStringLiteral("run-media-‹you›-Backup.mount"));
        QCOMPARE(amina().clean(QStringLiteral("write to amina@example.org.")), QStringLiteral("write to ‹address›."));
        // A name in a path that isn't the person's own stays: it's the system's
        QCOMPARE(amina().clean(QStringLiteral("/usr/share/amina-theme/x")), QStringLiteral("/usr/share/amina-theme/x"));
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
        // A check sent for the public list keeps its key here past the 90 days: its row there
        // stays until the key removes it. One sent without the second tick goes as any other.
        const QJsonObject listed{{"check", QJsonObject{{"list", true}}}}, quiet{{"check", QJsonObject{{"list", false}}}};
        QVERIFY(save(QJsonObject{{"id", "20260902-120000-ee"}, {"made", "2026-09-02T12:00:00"}, {"state", "sent"}, {"kind", "check"}, {"body", listed}}));
        QVERIFY(save(QJsonObject{{"id", "20260903-120000-ff"}, {"made", "2026-09-03T12:00:00"}, {"state", "sent"}, {"kind", "check"}, {"body", quiet}}));
        QVERIFY(save(QJsonObject{{"id", "20261102-120000-gg"}, {"made", "2026-11-02T12:00:00"}, {"state", "waiting"}, {"kind", "check"}, {"body", listed}}));
        tidy(now);
        QStringList left;
        for (const QJsonObject &r : all()) left << r.value("id").toString();
        left.sort();
        QCOMPARE(left, (QStringList{QStringLiteral("20260902-120000-ee"), QStringLiteral("20261001-120000-dd"), QStringLiteral("20261201-120000-bb")}));
    }

    void asks()
    {
        QVERIFY(!ask(4242, QStringLiteral("org.zirah.Paint"), QStringLiteral("Paint")).isEmpty());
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

    // The card says "will be sent when it can be" while its ask or report waits, "was sent" only
    // once the receiver has it, and nothing when none was made
    void askFollowed()
    {
        const QString id = ask(4242, QStringLiteral("org.zirah.Paint"), QStringLiteral("Paint"));
        QVERIFY(!id.isEmpty());
        QCOMPARE(askState(id), QStringLiteral("waiting"));
        const QList<QJsonObject> got = asksWaiting();
        QCOMPARE(got.size(), 1);
        QCOMPARE(got.first().value("ask").toString(), id);
        QCOMPARE(askState(id), QStringLiteral("waiting"));          // read, not handled yet: still there
        QJsonObject r{{"id", "20261227-120000-ab"}, {"made", "2026-12-27T12:00:00"}, {"state", "waiting"}, {"sentBy", "itself"}, {"ask", id}};
        QVERIFY(save(r));
        doneAsk(id);
        QVERIFY(asksWaiting().isEmpty());
        QCOMPARE(askState(id), QStringLiteral("waiting"));          // its report waits to go (offline)
        r["state"] = QStringLiteral("sent");
        QVERIFY(save(r));
        QCOMPARE(askState(id), QStringLiteral("sent"));
        // None made for it (the same crash went today): nothing to say any more
        const QString other = ask(4243, QStringLiteral("org.zirah.Paint"), QStringLiteral("Paint"));
        QVERIFY(!other.isEmpty() && other != id);
        doneAsk(other);
        QCOMPARE(askState(other), QString());
        QCOMPARE(askState(QStringLiteral("../state")), QString());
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
        QVERIFY(!ask(4242, QStringLiteral("org.zirah.Paint"), QStringLiteral("Paint")).isEmpty());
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

    // ---- The versions when it happened --------------------------------------------
    void bootIds()
    {
        const QString info = QStringLiteral(
            "           PID: 9400 (zirah-browser-s)\n"
            "        Signal: 11 (SEGV)\n"
            "       Boot ID: 2B7C1D7E5A8F4F2F9B2A8D7E1C3F4A5B\n"
            "    Machine ID: 0123456789abcdef0123456789abcdef\n");
        QCOMPARE(parseBootId(info), QStringLiteral("2b7c1d7e5a8f4f2f9b2a8d7e1c3f4a5b"));
        QVERIFY(parseBootId(QStringLiteral("PID: 1\n")).isEmpty());
        // /proc's form (dashes) and the journal's are the same start; anything else is none
        QCOMPARE(bootKey(QStringLiteral("2b7c1d7e-5a8f-4f2f-9b2a-8d7e1c3f4a5b\n")), QStringLiteral("2b7c1d7e5a8f4f2f9b2a8d7e1c3f4a5b"));
        QVERIFY(bootKey(QStringLiteral("2b7c1d7e")).isEmpty());
        QVERIFY(bootKey(QStringLiteral("zz7c1d7e5a8f4f2f9b2a8d7e1c3f4a5b")).isEmpty());
    }

    void versionsWhenItStopped()
    {
        // Zirah Doctor's record of starts: two earlier starts, one before an update
        const QString starts = m_home.path() + QStringLiteral("/starts.json");
        QFile f(starts);
        QVERIFY(f.open(QIODevice::WriteOnly));
        // As Doctor writes it (src/doctor/core/starts.cpp): {"starts": [...]}
        f.write(R"({"starts":[{"boot":"aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa","when":1767100000,"version":"0.9.11"},
                    {"boot":"bbbbbbbb-bbbb-bbbb-bbbb-bbbbbbbbbbbb","when":1767000000,"version":"0.9.10"},
                    {"boot":"cccccccc-cccc-cccc-cccc-cccccccccccc","when":1766900000,"version":"not a version!"},
                    {"boot":"eeeeeeee-eeee-eeee-eeee-eeeeeeeeeeee","when":1766800000,"version":"0.0.1"}]})");
        f.close();
        QCOMPARE(zirahIn(QStringLiteral("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"), starts), QStringLiteral("0.9.10"));
        QVERIFY(zirahIn(QStringLiteral("cccccccccccccccccccccccccccccccc"), starts).isEmpty());
        QVERIFY(zirahIn(QStringLiteral("dddddddddddddddddddddddddddddddd"), starts).isEmpty());
        QVERIFY(zirahIn(QStringLiteral("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"), m_home.path() + QStringLiteral("/none.json")).isEmpty());
        // A bare list is read too
        const QString bare = m_home.path() + QStringLiteral("/bare.json");
        QFile b(bare);
        QVERIFY(b.open(QIODevice::WriteOnly));
        b.write(R"([{"boot":"bbbbbbbb-bbbb-bbbb-bbbb-bbbbbbbbbbbb","version":"0.9.10"}])");
        b.close();
        QCOMPARE(zirahIn(QStringLiteral("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"), bare), QStringLiteral("0.9.10"));

        Start now;
        now.boot = QStringLiteral("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
        now.zirah = QStringLiteral("0.9.11");
        now.recorded = now.zirah;
        now.startsFile = starts;
        now.began = QDateTime::fromString(QStringLiteral("2026-12-28T09:00:00"), Qt::ISODate);
        int asked = 0;
        const auto dpkg = [&]() { ++asked; return QStringLiteral("1:7.1-2"); };
        Crash c;
        c.found = true;
        // In this start: today's versions
        c.bootId = QStringLiteral("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
        Then t = versionsAt(c, true, now, dpkg);
        QVERIFY(!t.earlierStart);
        QCOMPARE(t.zirah, QStringLiteral("0.9.11"));
        QCOMPARE(t.app, QStringLiteral("0.9.11"));
        // Before an update: Zirah's then, for Zirah's own app too; a package's isn't known
        c.bootId = QStringLiteral("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
        t = versionsAt(c, true, now, dpkg);
        QVERIFY(t.earlierStart);
        QCOMPARE(t.zirah, QStringLiteral("0.9.10"));
        QCOMPARE(t.app, QStringLiteral("0.9.10"));
        t = versionsAt(c, false, now, dpkg);
        QVERIFY(t.app.isEmpty());
        QCOMPARE(asked, 0);
        // An earlier start of the same Zirah: a package's version is today's
        Start same = now;
        same.zirah = same.recorded = QStringLiteral("0.9.10");
        t = versionsAt(c, false, same, dpkg);
        QCOMPARE(t.app, QStringLiteral("1:7.1-2"));
        QCOMPARE(asked, 1);
        // Doctor writes the image's version, which a development image has of its own (0.0.1)
        Start dev = now;
        dev.recorded = QStringLiteral("0.0.1");
        c.bootId = QStringLiteral("eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee");
        t = versionsAt(c, false, dev, dpkg);
        QCOMPARE(t.zirah, QStringLiteral("0.9.11"));
        QCOMPARE(t.app, QStringLiteral("1:7.1-2"));
        // A start Doctor didn't keep: not known, rather than today's
        c.bootId = QStringLiteral("dddddddddddddddddddddddddddddddd");
        t = versionsAt(c, true, now, dpkg);
        QVERIFY(t.earlierStart);
        QVERIFY(t.zirah.isEmpty() && t.app.isEmpty());
        // No start id: told by the time it stopped
        c.bootId.clear();
        c.when = now.began.addSecs(-3600);
        QVERIFY(versionsAt(c, true, now, dpkg).earlierStart);
        c.when = now.began.addSecs(60);
        QVERIFY(!versionsAt(c, true, now, dpkg).earlierStart);
    }

    void reportSaysWhenItStopped()
    {
        Draft d;
        d.appId = QStringLiteral("org.zirah.Ask");
        d.appName = QStringLiteral("Ask Professor");
        d.crash.found = true;
        d.crash.signal = 6;
        d.crash.when = QDateTime::fromString(QStringLiteral("2026-12-24T16:46:00"), Qt::ISODate);
        d.facts = Facts{QStringLiteral("0.9.10"), QStringLiteral("x86-64"), QStringLiteral("32 GB"), QStringLiteral("i915"), QStringLiteral("en_US")};
        // Before an update: the report and what goes say 0.9.7, and that it's 0.9.10 now
        d.then = Then{true, QStringLiteral("0.9.7"), QStringLiteral("0.9.7")};
        d.appVersion = d.then.app;
        QString t = text(d, amina());
        QVERIFY2(t.contains(QStringLiteral("Ask Professor 0.9.7 · org.zirah.Ask")), qPrintable(t));
        QVERIFY2(t.contains(QStringLiteral("· in an earlier start")), qPrintable(t));
        QVERIFY2(t.contains(QStringLiteral("0.9.7 then, 0.9.10 now · x86-64")), qPrintable(t));
        QJsonObject b = body(d, t, amina());
        QCOMPARE(b.value("zirah").toString(), QStringLiteral("0.9.7"));
        QCOMPARE(b.value("app").toObject().value("version").toString(), QStringLiteral("0.9.7"));
        // Not known: no version for the app, today's for Zirah (the receiver needs one), and the text says so
        d.then = Then{true, QString(), QString()};
        d.appVersion = d.then.app;
        t = text(d, amina());
        QVERIFY2(t.contains(QStringLiteral("0.9.10 now, not known then")), qPrintable(t));
        b = body(d, t, amina());
        QCOMPARE(b.value("zirah").toString(), QStringLiteral("0.9.10"));
        QCOMPARE(b.value("app").toObject().value("version").toString(), QString());
        // An earlier start of the same Zirah: just that it was an earlier start
        d.then = Then{true, QStringLiteral("0.9.10"), QStringLiteral("0.9.10")};
        t = text(d, amina());
        QVERIFY(t.contains(QStringLiteral("· in an earlier start")));
        QVERIFY(t.contains(QStringLiteral("\nZirah     0.9.10 · x86-64")));
        // In this start: nothing more than before
        d.then = Then{false, QStringLiteral("0.9.10"), QStringLiteral("0.9.10")};
        t = text(d, amina());
        QVERIFY(!t.contains(QStringLiteral("earlier start")) && !t.contains(QStringLiteral(" now")));
        // A problem (not a crash) is today's
        Draft p;
        p.kind = QStringLiteral("problem");
        p.problemKind = QStringLiteral("doesnt-work");
        p.facts = d.facts;
        p.then = Then{true, QStringLiteral("0.9.7"), QString()};
        QCOMPARE(body(p, text(p, amina()), amina()).value("zirah").toString(), QStringLiteral("0.9.10"));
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

    // ---- Zirah Doctor's check of a computer (zirah-problems --check PATH) -------------
    static QJsonObject aCheck()
    {
        QJsonArray parts;
        const QStringList keys = checkParts(), verdicts = checkVerdicts();
        for (int i = 0; i < keys.size(); ++i)
            parts.append(QJsonObject{{"key", keys.at(i)}, {"verdict", verdicts.at(i % verdicts.size())}, {"value", "found"},
                                     {"detail", "a line\nand another"}, {"step", keys.at(i) == QLatin1String("graphics") ? "addon:nvidia" : ""}});
        return QJsonObject{{"format", 1}, {"id", "c-3f9a0c21b7d4e8aa"}, {"made", "2026-12-28T10:41:00+05:00"}, {"zirah", "0.9.12"},
                           {"arch", "x86-64"}, {"fromStick", true}, {"took", 292},
                           {"computer", QJsonObject{{"maker", "Acer"}, {"model", "Predator PH16-71"}, {"cpu", "Intel Core i7-13700HX"}, {"memory", "16 GB"},
                                                    {"gpu", QJsonArray{"NVIDIA GeForce RTX 4060 Laptop", "Intel UHD"}}, {"wifi", "Intel AX200"}, {"chassis", "laptop"}}},
                           {"parts", parts},
                           {"text", "Zirah check · format 1\nComputer  Acer Predator PH16-71\nWi-Fi  works on Khan family 5G\nHome  /home/amina/Documents/plan.txt\n"}};
    }
    static QByteArray json(const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }

    void checkFileRead()
    {
        Check c;
        QCOMPARE(readCheck(json(aCheck()), &c), QString());
        QCOMPARE(c.id, QStringLiteral("c-3f9a0c21b7d4e8aa"));
        QCOMPARE(c.maker, QStringLiteral("Acer"));
        QCOMPARE(c.gpu.size(), qsizetype(2));
        QCOMPARE(c.parts.size(), qsizetype(14));
        QCOMPARE(c.parts.at(0).key, QStringLiteral("wifi"));
        QCOMPARE(c.steps(), QStringList{QStringLiteral("addon:nvidia")});
        QVERIFY(c.fromStick);
        QCOMPARE(c.took, 292);
        QVERIFY(!c.list);   // the second tick is the person's, never the file's
        // A few parts are enough; what else the file holds is never read
        QJsonObject few = aCheck();
        few["parts"] = QJsonArray{QJsonObject{{"key", "disk"}, {"verdict", "works"}}};
        few["serial"] = "NXA1234";
        QCOMPARE(readCheck(json(few), &c), QString());
        QCOMPARE(c.parts.size(), qsizetype(1));
    }

    void checkFileRefused_data()
    {
        QTest::addColumn<QByteArray>("file");
        QTest::addColumn<QString>("wrong");
        const auto with = [](const char *key, const QJsonValue &v) { QJsonObject o = aCheck(); o[QLatin1String(key)] = v; return json(o); };
        const auto computer = [](const char *key, const QJsonValue &v) {
            QJsonObject o = aCheck(), pc = o.value("computer").toObject(); pc[QLatin1String(key)] = v; o["computer"] = pc; return json(o); };
        const auto part = [](const char *key, const QJsonValue &v) {
            QJsonObject o = aCheck(); QJsonArray parts = o.value("parts").toArray(); QJsonObject p = parts.at(0).toObject();
            p[QLatin1String(key)] = v; parts[0] = p; o["parts"] = parts; return json(o); };
        QJsonObject twice = aCheck();
        QJsonArray parts = twice.value("parts").toArray();
        parts[1] = parts.at(0);
        twice["parts"] = parts;
        QTest::newRow("not JSON") << QByteArray("{\"format\":1,") << QStringLiteral("not a JSON object");
        QTest::newRow("format 2") << with("format", 2) << QStringLiteral("format must be 1");
        QTest::newRow("no id") << with("id", "../x") << QStringLiteral("id is missing or odd");
        QTest::newRow("made") << with("made", "yesterday") << QStringLiteral("made must be an ISO date and time");
        QTest::newRow("zirah") << with("zirah", "0.9 beta") << QStringLiteral("zirah must be a version like 0.9.12");
        QTest::newRow("arch") << with("arch", "riscv64") << QStringLiteral("arch must be x86-64 or arm64");
        QTest::newRow("no computer") << with("computer", "Acer") << QStringLiteral("computer must be an object");
        QTest::newRow("long maker") << computer("maker", QString(81, u'm')) << QStringLiteral("computer.maker must be one line of up to 80 characters");
        QTest::newRow("two lines") << computer("model", "Predator\nPH16") << QStringLiteral("computer.model must be one line of up to 80 characters");
        QTest::newRow("turned around") << computer("model", QStringLiteral("Swift \u202e3")) << QStringLiteral("computer.model must be one line of up to 80 characters");
        QTest::newRow("long memory") << computer("memory", QString(41, u'1')) << QStringLiteral("computer.memory must be one line of up to 40 characters");
        QTest::newRow("four gpus") << computer("gpu", QJsonArray{"a", "b", "c", "d"}) << QStringLiteral("computer.gpu must be at most 3 names");
        QTest::newRow("long gpu") << computer("gpu", QJsonArray{QString(81, u'g')}) << QStringLiteral("computer.gpu must be at most 3 names of up to 80 characters");
        QTest::newRow("no parts") << with("parts", QJsonArray{}) << QStringLiteral("parts must list 1 to 14 parts");
        QTest::newRow("odd part") << part("key", "gps") << QStringLiteral("there is no part \"gps\"");
        QTest::newRow("twice") << json(twice) << QStringLiteral("the part \"wifi\" is there twice");
        QTest::newRow("verdict") << part("verdict", "fine") << QStringLiteral("the verdict of wifi must be one of works, step, notyet, nothere, untried");
        QTest::newRow("long value") << part("value", QString(121, u'v')) << QStringLiteral("the value of wifi must be one line of up to 120 characters");
        QTest::newRow("long detail") << part("detail", QString(401, u'd')) << QStringLiteral("the detail of wifi must be up to 400 characters");
        QTest::newRow("step") << part("step", "Addon NVIDIA") << QStringLiteral("the step of wifi must be like addon:nvidia");
        QTest::newRow("no text") << with("text", "  ") << QStringLiteral("text must be 1 to 60000 characters");
        QTest::newRow("long text") << with("text", QString(60001, u't')) << QStringLiteral("text must be 1 to 60000 characters");
    }
    void checkFileRefused()
    {
        QFETCH(QByteArray, file);
        QFETCH(QString, wrong);
        Check c;
        QCOMPARE(readCheck(file, &c), wrong);
    }

    // Only a plain file in Doctor's folders, links followed to where they really point, 128 KB at most
    void checkFileOnlyFromDoctor()
    {
        QTemporaryDir root;
        const QString checks = root.path() + QStringLiteral("/checks"), mine = root.path() + QStringLiteral("/state/zirah/doctor");
        QVERIFY(QDir().mkpath(checks) && QDir().mkpath(mine) && QDir().mkpath(root.path() + QStringLiteral("/elsewhere")));
        const QStringList folders{checks, mine};
        const auto write = [](const QString &path, const QByteArray &data) { QFile f(path); return f.open(QIODevice::WriteOnly) && f.write(data) == data.size(); };
        QVERIFY(write(checks + QStringLiteral("/c-1.json"), json(aCheck())));
        QVERIFY(write(mine + QStringLiteral("/c-2.json"), json(aCheck())));
        QVERIFY(write(root.path() + QStringLiteral("/elsewhere/c-3.json"), json(aCheck())));
        QVERIFY(write(root.path() + QStringLiteral("/elsewhere/secret.txt"), "my diary"));
        QVERIFY(QFile::link(root.path() + QStringLiteral("/elsewhere/c-3.json"), checks + QStringLiteral("/link.json")));
        QVERIFY(QFile::link(checks + QStringLiteral("/c-1.json"), root.path() + QStringLiteral("/elsewhere/in.json")));
        QVERIFY(write(checks + QStringLiteral("/big.json"), QByteArray(kMaxCheckFile + 1, ' ')));

        Check c;
        QCOMPARE(loadCheck(checks + QStringLiteral("/c-1.json"), &c, folders), QString());
        QCOMPARE(c.model, QStringLiteral("Predator PH16-71"));
        QCOMPARE(loadCheck(mine + QStringLiteral("/c-2.json"), &c, folders), QString());
        QCOMPARE(checkPath(checks + QStringLiteral("/../checks/c-1.json"), folders), QFileInfo(checks + QStringLiteral("/c-1.json")).canonicalFilePath());
        const QString refused = QStringLiteral("not a check's file in Zirah Doctor's folders");
        for (const QString &bad : {root.path() + QStringLiteral("/elsewhere/c-3.json"), root.path() + QStringLiteral("/elsewhere/secret.txt"),
                                   checks + QStringLiteral("/link.json"), checks + QStringLiteral("/../elsewhere/c-3.json"), checks + QStringLiteral("/big.json"),
                                   checks, checks + QStringLiteral("/missing.json"), QStringLiteral("checks/c-1.json"), QString()})
            QVERIFY2(loadCheck(bad, &c, folders) == refused, qPrintable(bad));
        // A link from elsewhere into Doctor's folder is read where it points: that is Doctor's file
        QCOMPARE(loadCheck(root.path() + QStringLiteral("/elsewhere/in.json"), &c, folders), QString());
        // A file of the right place that isn't a check
        QVERIFY(write(mine + QStringLiteral("/starts.json"), "[]"));
        QCOMPARE(loadCheck(mine + QStringLiteral("/starts.json"), &c, folders), QStringLiteral("not a JSON object"));
        // The real folders: Doctor's for the stick, and the person's own
        QCOMPARE(checkFolders().first(), QStringLiteral("/var/lib/zirah/checks"));
        QVERIFY(checkFolders().size() < 2 || checkFolders().at(1).endsWith(QStringLiteral("/zirah/doctor")));
    }

    void checkReportGoes()
    {
        Draft d;
        d.kind = QStringLiteral("check");
        d.appId = QStringLiteral("org.zirah.Doctor");
        d.appName = QStringLiteral("Zirah Doctor");
        QJsonObject file = aCheck();
        QJsonObject pc = file.value("computer").toObject();
        pc["model"] = "Predator for Amina Khan";   // what a computer says about itself is cleaned too
        file["computer"] = pc;
        QCOMPARE(readCheck(json(file), &d.check), QString());
        d.facts.zirah = QStringLiteral("0.9.11");
        d.facts.arch = QStringLiteral("arm64");
        d.takenOut = {QStringLiteral("plan")};

        // The text is Doctor's, cleaned once more as every report
        QMap<QString, int> n;
        const QString t = text(d, amina(), &n);
        QVERIFY2(t.startsWith(QStringLiteral("Zirah check · format 1\n")), qPrintable(t));
        QVERIFY2(t.contains(QStringLiteral("works on ‹wifi›")) && t.contains(QStringLiteral("‹home›/Documents/‹file›")), qPrintable(t));
        QVERIFY(!t.contains(QStringLiteral("Khan family")) && !t.contains(QStringLiteral("amina")));
        QCOMPARE(n.value("wifi"), 1);

        // The body: Doctor's, Zirah's version from the check, the "check" object; no frames,
        // signal or problem kind; the list only with the second tick
        QJsonObject b = body(d, t, amina());
        QCOMPARE(b.value("kind").toString(), QStringLiteral("check"));
        QCOMPARE(b.value("sentBy").toString(), QStringLiteral("person"));
        QCOMPARE(b.value("app").toObject(), (QJsonObject{{"id", "org.zirah.Doctor"}, {"name", "Zirah Doctor"}, {"version", "0.9.12"}}));
        QCOMPARE(b.value("zirah").toString(), QStringLiteral("0.9.12"));
        QCOMPARE(b.value("arch").toString(), QStringLiteral("x86-64"));
        QCOMPARE(b.value("text").toString(), t);
        for (const char *none : {"signal", "frames", "problemKind", "consent"}) QVERIFY2(!b.contains(QLatin1String(none)), none);
        const QJsonObject c = b.value("check").toObject();
        QCOMPARE(c.keys(), (QStringList{"computer", "list", "parts", "steps"}));
        QCOMPARE(c.value("list").toBool(), false);
        const QJsonObject computer = c.value("computer").toObject();
        QCOMPARE(computer.value("maker").toString(), QStringLiteral("Acer"));
        QCOMPARE(computer.value("model").toString(), QStringLiteral("Predator for ‹you›"));
        QCOMPARE(computer.value("gpu").toArray().size(), qsizetype(2));
        QCOMPARE(computer.keys(), (QStringList{"chassis", "cpu", "gpu", "maker", "memory", "model", "wifi"}));
        const QJsonObject parts = c.value("parts").toObject();
        QCOMPARE(parts.size(), qsizetype(14));
        QCOMPARE(parts.value("wifi").toString(), QStringLiteral("works"));
        QCOMPARE(parts.value("bluetooth").toString(), QStringLiteral("step"));
        QCOMPARE(c.value("steps").toArray(), QJsonArray{"addon:nvidia"});
        d.check.list = true;
        QCOMPARE(body(d, t, amina()).value("check").toObject().value("list").toBool(), true);
        // Same maker and model, however written: the same check
        Draft e = d;
        e.check.maker = QStringLiteral("ACER");
        QCOMPARE(signature(e), signature(d));
        QVERIFY(signature(d).startsWith(QStringLiteral("org.zirah.Doctor|check|")));
        // Kept within what the receiver takes
        d.check.text = QString(kMaxText, u'x');
        QVERIFY(text(d, amina()).size() <= kMaxText);
    }

    // ---- Stopped for its memory, and a line of the log (Console; by hand only) ----
    void outOfMemoryReport()
    {
        Crash c;
        QVERIFY(!parseOutOfMemory(QStringLiteral("Out of memory: Something else"), &c));
        QVERIFY(parseOutOfMemory(QStringLiteral("Out of memory: Killed process 4242 (python3) total-vm:3890000kB, anon-rss:3712345kB, file-rss:1024kB, "
                                                "shmem-rss:0kB, UID:1000 pgtables:7400kB oom_score_adj:1000"), &c));
        QCOMPARE(c.pid, qint64(4242));
        QCOMPARE(c.exe, QStringLiteral("python3"));
        QCOMPARE(c.signal, 9);
        QCOMPARE(c.heldKb, qint64(3712345 + 1024));
        QVERIFY2(c.memory.contains(QStringLiteral("anon-rss 3712345 kB")) && c.memory.contains(QStringLiteral("oom_score_adj 1000")), qPrintable(c.memory));
        QVERIFY2(!c.memory.contains(QStringLiteral("UID")) && !c.memory.contains(QStringLiteral("1000 kB")), qPrintable(c.memory));
        Draft d;
        d.about = QStringLiteral("oom");
        d.appName = QStringLiteral("python3");
        d.crash = c;
        d.crash.found = true;
        d.crash.ramKb = 4 * 1024 * 1024;
        d.crash.when = QDateTime::fromString(QStringLiteral("2026-12-26T22:40:00"), Qt::ISODate);
        d.crash.log = {QStringLiteral("22:39:59  loading /home/amina/big.csv")};
        d.facts = Facts{QStringLiteral("0.9.10"), QStringLiteral("arm64"), QStringLiteral("4 GB"), QString(), QStringLiteral("en_GB")};
        d.words = QStringLiteral("opening a big table");
        const QString t = text(d, amina());
        QVERIFY2(t.contains(QStringLiteral("SIGKILL, stopped by Linux for using all the memory")), qPrintable(t));
        QVERIFY2(t.contains(QStringLiteral("How much memory it used\nit held 3.5 GB of this computer’s 4.0 GB\n")), qPrintable(t));
        QVERIFY(!t.contains(QStringLiteral("Where it failed")) && !t.contains(QStringLiteral("no stack")));
        QVERIFY(t.contains(QStringLiteral("opening a big table")) && t.contains(QStringLiteral("What python3 wrote just before")));
        QVERIFY2(!t.contains(QStringLiteral("amina")), qPrintable(t));
        const QJsonObject b = body(d, t, amina());
        QCOMPARE(b.value("kind").toString(), QStringLiteral("crash"));
        QCOMPARE(b.value("signal").toString(), QStringLiteral("SIGKILL"));
        QCOMPARE(b.value("app").toObject().value("id").toString(), QStringLiteral("python3"));
        QVERIFY(!b.contains("frames") && !b.contains("problemKind"));
        // The figures are a part that can be switched off
        d.withFrames = false;
        QVERIFY(!text(d, amina()).contains(QStringLiteral("anon-rss")));
    }

    void logLineReport()
    {
        QVERIFY(cursorLooksRight(QStringLiteral("s=0123abcd;i=1f;b=89ab;m=2a;t=6400;x=ffee")));
        QVERIFY(!cursorLooksRight(QStringLiteral("--since=yesterday")));
        QVERIFY(!cursorLooksRight(QStringLiteral("s=0123;i=1f -n 9999")));
        QCOMPARE(receiverAppId(QStringLiteral("user@1000.service")), QStringLiteral("user-1000.service"));
        QCOMPARE(receiverAppId(QStringLiteral("Web Content")), QStringLiteral("Web-Content"));
        QCOMPARE(receiverAppId(QStringLiteral("(sd-pam)")), QStringLiteral("sd-pam-"));
        QCOMPARE(receiverAppId(QString()), QStringLiteral("unknown"));
        Draft d;
        d.kind = QStringLiteral("problem");
        d.about = QStringLiteral("log");
        d.problemKind = QStringLiteral("doesnt-work");
        d.appId = QStringLiteral("NetworkManager");
        d.appName = QStringLiteral("NetworkManager");
        d.picked.found = true;
        d.picked.when = QDateTime::fromString(QStringLiteral("2026-12-26T22:41:03"), Qt::ISODate);
        d.picked.level = QStringLiteral("error");
        d.picked.unit = QStringLiteral("NetworkManager.service");
        d.picked.line = QStringLiteral("22:41:03  device wlan0: Khan family 5G refused the password");
        d.picked.before = {QStringLiteral("22:41:01  device wlan0: joining")};
        d.picked.after = {QStringLiteral("22:41:05  device wlan0: giving up")};
        d.words = QStringLiteral("Wi-Fi keeps dropping");
        d.facts = Facts{QStringLiteral("0.9.10"), QStringLiteral("arm64"), QStringLiteral("4 GB"), QString(), QStringLiteral("en_GB")};
        const QString t = text(d, amina());
        QVERIFY2(t.contains(QStringLiteral("Doesn’t work · a line of the log")) && t.contains(QStringLiteral("Unit      NetworkManager.service")), qPrintable(t));
        QVERIFY2(t.contains(QStringLiteral("The line · 26 Dec 22:41:03 · error\n22:41:03  device wlan0: ‹wifi› refused the password\n")), qPrintable(t));
        QVERIFY2(t.contains(QStringLiteral("What NetworkManager wrote around it · 1 before, 1 after\n22:41:01  device wlan0: joining\n·· the line ··\n22:41:05")), qPrintable(t));
        QVERIFY(t.contains(QStringLiteral("Wi-Fi keeps dropping")) && !t.contains(QStringLiteral("What happened")));
        // The lines around it can be left out; the line itself always goes
        d.withLog = false;
        const QString less = text(d, amina());
        QVERIFY(!less.contains(QStringLiteral("joining")) && less.contains(QStringLiteral("refused the password")));
        const QJsonObject b = body(d, less, amina());
        QCOMPARE(b.value("kind").toString(), QStringLiteral("problem"));
        QCOMPARE(b.value("problemKind").toString(), QStringLiteral("doesnt-work"));
        QCOMPARE(b.value("sentBy").toString(), QStringLiteral("person"));
        QVERIFY(!b.contains("signal"));
    }

    // The lines around a picked one, from a stand-in journalctl that refuses what the
    // real one refuses (--since with --after-cursor: found in QEMU, 26 Dec 2026)
    void logLineNeighbours()
    {
        QTemporaryDir bin;
        QVERIFY(bin.isValid());
        const qint64 t = 1798308012;   // the picked line, in seconds
        auto entry = [](const char *cursor, qint64 secs, const char *msg) {
            return QStringLiteral(R"({"__CURSOR":"%1","__REALTIME_TIMESTAMP":"%2","PRIORITY":"3","SYSLOG_IDENTIFIER":"report-test","_PID":"2029","_BOOT_ID":"b31b","_EXE":"/usr/bin/dash","MESSAGE":"%3"})")
                .arg(QLatin1String(cursor)).arg(secs * 1000000).arg(QLatin1String(msg));
        };
        QFile f(bin.filePath(QStringLiteral("journalctl")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QStringLiteral(
            "#!/bin/sh\n"
            "case \" $* \" in *\" --after-cursor=\"*) case \" $* \" in *\" --since \"*) echo 'Please specify only one of --since=, --cursor=, --cursor-file=, and --after-cursor=.' >&2; exit 1;; esac;; esac\n"
            "case \" $* \" in\n"
            "  *\" --cursor=s=ab;i=5 \"*) echo '%1';;\n"
            "  *\" --after-cursor=s=ab;i=5 \"*) case \" $* \" in *\" -r \"*) echo '%2'; echo '%3';; *) echo '%4';; esac;;\n"
            "esac\n")
                    .arg(entry("s=ab;i=5", t, "the plan could not be read"), entry("s=ab;i=4", t - 2, "reading the plan"),
                         entry("s=ab;i=1", t - 700, "long before"), entry("s=ab;i=6", t + 1, "done"))
                    .toUtf8());
        f.close();
        QVERIFY(f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        const QByteArray path = qgetenv("PATH");
        qputenv("PATH", QFile::encodeName(bin.path()) + ':' + path);
        const Picked p = readLogLine(QStringLiteral("s=ab;i=5"));
        qputenv("PATH", path);
        QVERIFY(p.found);
        QCOMPARE(p.program, QStringLiteral("report-test"));
        QVERIFY(p.line.endsWith(QStringLiteral("the plan could not be read")));
        // Only the one within ten minutes before it, oldest first; the one after it
        QCOMPARE(p.before.size(), qsizetype(1));
        QVERIFY2(p.before.first().endsWith(QStringLiteral("reading the plan")), qPrintable(p.before.join(u'|')));
        QCOMPARE(p.after.size(), qsizetype(1));
        QVERIFY2(p.after.first().endsWith(QStringLiteral("done")), qPrintable(p.after.join(u'|')));
        // The shell it ran in isn't the program: no version from it
        QVERIFY(p.exe.isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestProblems)
#include "tst_problems.moc"
