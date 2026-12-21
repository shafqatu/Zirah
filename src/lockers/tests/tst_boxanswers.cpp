// Who answers a command typed in Terminal, and which folders a box may open
// for it (boxanswers.h).
//
//   make tests APP=boxanswers
#include "boxanswers.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

#include <sys/stat.h>
#include <unistd.h>

using namespace lockers::answers;

class BoxAnswersTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_home;

    static Box box(const QString &name, const QStringList &commands, qint64 used = 0)
    {
        Box b;
        b.name = name;
        b.id = name + "-id";
        b.system = name.section('-', 0, 0);
        b.letter = name.left(1).toUpper();
        b.hue = "#123456";
        b.pm = "apt-get";
        b.used = used;
        for (const QString &c : commands) b.commands.insert(c, {c, "1.0", "A " + c});
        return b;
    }
    static QList<Box> two()
    {
        return {box("ubuntu-26", {"gcc", "g++", "make", "gcc-15", "git", "yosys", "node", "npm"}, 20),
                box("fedora-45", {"gcc", "g++", "make", "cmake", "git", "node", "npm"}, 10)};
    }
    void folder(const QString &path) { QVERIFY(QDir().mkpath(m_home + '/' + path)); }
    void file(const QString &path, const QByteArray &text = "x", bool program = false)
    {
        QDir().mkpath(QFileInfo(m_home + '/' + path).path());
        QFile f(m_home + '/' + path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(text);
        f.close();
        if (program) chmod(QFile::encodeName(f.fileName()).constData(), 0755);
    }

  private slots:
    void init()
    {
        m_home = QFileInfo(m_dir.path()).canonicalFilePath() + "/home" + QString::number(QDateTime::currentMSecsSinceEpoch()) + QString::number(rand());
        QVERIFY(QDir().mkpath(m_home + "/run"));
        qputenv("HOME", m_home.toUtf8());
        qputenv("XDG_RUNTIME_DIR", (m_home + "/run").toUtf8());
        qunsetenv("XDG_CONFIG_HOME");
        qunsetenv("XDG_CACHE_HOME");
    }

    // ---- who answers

    void zirahFirst()
    {
        Settings s;
        Answer a = decide("git", "", s, two(), true);
        QCOMPARE(a.who, Answer::Zirah);
        // also in a folder with a box of its own
        QCOMPARE(decide("git", "fedora-45", s, two(), true).who, Answer::Zirah);
        // until it's changed in Lockers
        s.choose("git", "ubuntu-26");
        a = decide("git", "", s, two(), true);
        QCOMPARE(a.who, Answer::Box);
        QCOMPARE(a.box, "ubuntu-26");
        QCOMPARE(decide("git", "fedora-45", s, two(), true).box, "fedora-45");
        // the box is gone, or lost it: Zirah's again
        s.choose("git", "debian-14");
        QCOMPARE(decide("git", "", s, two(), true).who, Answer::Zirah);
    }
    void neverChanged()
    {
        Settings s;
        for (const char *c : {"sudo", "ssh", "passwd", "gpg", "gpg2", "pinentry-qt", "zirah-box", "box", "podman", "sh", "bash", "ls"}) {
            QVERIFY2(zirahOnly(c), c);
            s.choose(c, "ubuntu-26");
            QVERIFY(s.commands.isEmpty());
            s.commands.insert(c, {"ubuntu-26", 1});   // written into the file by hand
            QList<Box> boxes{box("ubuntu-26", {c})};
            QCOMPARE(decide(c, "ubuntu-26", s, boxes, true).who, Answer::Zirah);
            QCOMPARE(decide(c, "ubuntu-26", s, boxes, false).who, Answer::Nobody);
            s.commands.clear();
        }
        for (const char *c : {"git", "gcc", "python3", "node", "x86_64-linux-gnu-g++-15", "7z", "[x"}) QCOMPARE(zirahOnly(c), c[0] == '[');
    }
    void theOnlyOne()
    {
        const Answer a = decide("yosys", "", {}, two(), false);
        QCOMPARE(a.who, Answer::Box);
        QCOMPARE(a.why, Answer::Only);
        QCOMPARE(a.box, "ubuntu-26");
        QCOMPARE(decide("cargo", "", {}, two(), false).who, Answer::Nobody);
        QCOMPARE(decide("cargo", "", {}, {}, false).who, Answer::Nobody);
    }
    void asksOnceAndTogether()
    {
        Settings s;
        Answer a = decide("gcc", "", s, two(), false);
        QCOMPARE(a.who, Answer::Ask);
        QCOMPARE(a.boxes, QStringList({"ubuntu-26", "fedora-45"}));
        s.choose("gcc", "fedora-45");
        QCOMPARE(decide("gcc", "", s, two(), false).box, "fedora-45");
        // make and g++ belong with gcc; node doesn't
        a = decide("make", "", s, two(), false);
        QCOMPARE(a.who, Answer::Box);
        QCOMPARE(a.why, Answer::With);
        QCOMPARE(a.box, "fedora-45");
        QCOMPARE(decide("node", "", s, two(), false).who, Answer::Ask);
        // the newest choice in the family counts
        s.commands["make"] = {"ubuntu-26", s.commands.value("gcc").since + 5};
        QCOMPARE(decide("g++", "", s, two(), false).box, "ubuntu-26");
        // only where that box has it
        QCOMPARE(decide("cmake", "", s, two(), false).box, "fedora-45");
    }
    void theFoldersBox()
    {
        Settings s;
        s.choose("gcc", "ubuntu-26");
        Answer a = decide("gcc", "fedora-45", s, two(), false);
        QCOMPARE(a.box, "fedora-45");
        QCOMPARE(a.why, Answer::FolderBox);
        // it doesn't have it: as usual
        QCOMPARE(decide("yosys", "fedora-45", s, two(), false).box, "ubuntu-26");
    }
    void families()
    {
        for (const char *c : {"gcc", "gcc-15", "g++-14", "x86_64-linux-gnu-gcc-15", "aarch64-linux-gnu-ld", "make", "clang-21", "c++"}) QCOMPARE(familyOf(c), "c");
        for (const char *c : {"python3", "python3.14", "pip3"}) QCOMPARE(familyOf(c), "python");
        QCOMPARE(familyOf("npm"), "js");
        QCOMPARE(familyOf("nedit"), "");
        QCOMPARE(familyOf("7z"), "");
    }
    void packages()
    {
        QCOMPARE(packageFor("cargo", "apt-get"), "cargo");
        QCOMPARE(packageFor("g++", "dnf"), "gcc-c++");
        QCOMPARE(packageFor("gcccc", "apt-get"), "");
        QCOMPARE(packageFor("cargo", ""), "");
        QCOMPARE(packageFor("gradle", "dnf"), "");
    }
    void versions()
    {
        QCOMPARE(shortVersion("4:15.2.0-5ubuntu1"), "15.2");
        QCOMPARE(shortVersion("16.1.1"), "16.1");
        QCOMPARE(shortVersion("1:2.53.0-1"), "2.53");
        QCOMPARE(shortVersion("20251018+dfsg-1"), "20251018");
        QCOMPARE(shortVersion("5.2~beta"), "5.2");
        QCOMPARE(shortVersion(""), "");
    }
    void names()
    {
        const QStringList all{"ubuntu-26", "fedora-45", "ubuntu-24", "my-fedora"};
        QStringList several;
        QCOMPARE(boxNamed("fedora-45", all), "fedora-45");
        QCOMPARE(boxNamed("fedora", all), "fedora-45");
        QCOMPARE(boxNamed("my", all), "my-fedora");
        QCOMPARE(boxNamed("ubuntu", all, &several), "");
        QCOMPARE(several, QStringList({"ubuntu-26", "ubuntu-24"}));
        QCOMPARE(boxNamed("", all), "");
        QCOMPARE(boxNamed("arch", all), "");
    }

    // ---- folders

    void whatMayOpen()
    {
        folder("projects/robot");
        folder("projects/.secret/x");
        folder(".ssh");
        folder("Linux files/ubuntu-26");
        folder("Zirah Backup/a");
        QCOMPARE(allowed(m_home + "/projects/robot", m_home), Place::Open);
        QCOMPARE(allowed(m_home + "/projects", m_home), Place::Open);
        QCOMPARE(allowed(m_home, m_home), Place::Home);
        QCOMPARE(allowed(QFileInfo(m_home).path(), m_home), Place::Home);
        QCOMPARE(allowed("/", m_home), Place::System);
        QCOMPARE(allowed(m_home + "/.ssh", m_home), Place::Hidden);
        QCOMPARE(allowed(m_home + "/projects/.secret", m_home), Place::Hidden);
        QCOMPARE(allowed(m_home + "/projects/.secret/x", m_home), Place::Hidden);
        QCOMPARE(allowed(m_home + "/Linux files", m_home), Place::BoxHomes);
        QCOMPARE(allowed(m_home + "/Linux files/ubuntu-26", m_home), Place::BoxHomes);
        QCOMPARE(allowed(m_home + "/Zirah Backup/a", m_home), Place::Backup);
        QCOMPARE(allowed(m_home + "/nothing", m_home), Place::Missing);
        for (const char *p : {"/etc", "/usr/lib", "/opt", "/dev"}) QCOMPARE(allowed(p, m_home), Place::System);
        // a name that only begins like the home folder
        QVERIFY(QDir().mkpath(m_home + "2/x"));
        QCOMPARE(allowed(m_home + "2/x", m_home), Place::System);
    }
    void theProject()
    {
        folder("projects/robot/.git");
        folder("projects/robot/src/deep");
        folder("loose/a/b");
        Settings s;
        Place why;
        QCOMPARE(projectFolder(m_home + "/projects/robot/src/deep", s, &why, m_home), m_home + "/projects/robot");
        QCOMPARE(why, Place::Open);
        QCOMPARE(projectFolder(m_home + "/loose/a/b", s, &why, m_home), m_home + "/loose/a/b");
        // a .git in the home folder itself (kept settings) never makes it a project
        folder(".git");
        QCOMPARE(projectFolder(m_home + "/loose/a/b", s, &why, m_home), m_home + "/loose/a/b");
        QCOMPARE(projectFolder(m_home, s, &why, m_home), "");
        QCOMPARE(why, Place::Home);
        // a folder with a box of its own
        s.folders[m_home + "/loose"].box = "fedora-45";
        QCOMPARE(projectFolder(m_home + "/loose/a/b", s, &why, m_home), m_home + "/loose");
        QCOMPARE(s.boxOf(m_home + "/loose/a/b"), "fedora-45");
        QCOMPARE(s.boxOf(m_home + "/loose2"), "");
        s.folders[m_home + "/loose/a"].box = "ubuntu-26";
        QCOMPARE(s.boxOf(m_home + "/loose/a/b"), "ubuntu-26");
        QCOMPARE(projectFolder("/etc", s, &why, m_home), "");
        QCOMPARE(why, Place::System);
    }
    void argumentsOutside()
    {
        folder("projects/robot/src");
        file("projects/shared/pins.h");
        file("projects/shared/deep/x.h");
        file(".ssh/id_ed25519");
        file("top.txt");
        const QString robot = m_home + "/projects/robot";
        auto out = [&](const QStringList &a, const QStringList &sees = {}) { return outsideOf(a, robot, robot, sees, m_home); };
        QVERIFY(out({"-o", "robot", "main.c", "-lm", "src/x.c", "-O2", "--version"}).folders.isEmpty());
        QCOMPARE(out({"main.c", "../shared/pins.h"}).folders, QStringList{m_home + "/projects/shared"});
        QCOMPARE(out({"-I../shared"}).folders, QStringList{m_home + "/projects/shared"});
        QCOMPARE(out({"--include=../shared"}).folders, QStringList{m_home + "/projects/shared"});
        QCOMPARE(out({"@../shared/pins.h"}).folders, QStringList{m_home + "/projects/shared"});
        // one question for a folder and what's in it
        QCOMPARE(out({"../shared/deep/x.h", "../shared/pins.h"}).folders, QStringList{m_home + "/projects/shared"});
        QVERIFY(out({"../shared/deep/x.h"}, {m_home + "/projects/shared"}).folders.isEmpty());
        // never: keys, and the whole home folder for one file in it
        Outside o = out({"../../.ssh/id_ed25519", "../../top.txt"});
        QVERIFY(o.folders.isEmpty());
        QCOMPARE(o.never, QStringList({m_home + "/.ssh/id_ed25519", m_home + "/top.txt"}));
        // the system's own, and what isn't there: the box's matter
        o = out({"/etc/passwd", "/usr/include", "../nothing.c", "http://example.org/a", "a/b"});
        QVERIFY(o.folders.isEmpty() && o.never.isEmpty());
        // through a link
        QVERIFY(QFile::link(m_home + "/.ssh", robot + "/keys"));
        o = out({"keys/id_ed25519"});
        QVERIFY(o.folders.isEmpty());
        QCOMPARE(o.never.size(), 1);
    }
    void filesHere()
    {
        file("test.c");
        QCOMPARE(fileHere({"-o", "test", "test.c"}, m_home), "test.c");
        QCOMPARE(fileHere({"--version"}, m_home), "");
        QCOMPARE(fileHere({"-c", "nothing.c", "/etc/passwd"}, m_home), "");
        QCOMPARE(shown(m_home + "/projects", m_home), "~/projects");
        QCOMPARE(shown(m_home, m_home), "~");
        QCOMPARE(shown("/etc", m_home), "/etc");
    }

    // ---- what's kept

    void settingsComeBack()
    {
        QVERIFY(Settings::change([&](Settings &s) {
            s.choose("gcc", "ubuntu-26");
            s.choose("bad name", "ubuntu-26");
            Folder &f = s.folders[m_home + "/projects/firmware"];
            f.box = "fedora-45";
            f.sees << m_home + "/projects/shared";
            f.told << "fedora-45";
            f.commands << "make";
            f.lastBox = "fedora-45";
            f.lastUsed = 1000;
        }));
        const Settings s = Settings::read();
        QCOMPARE(s.commands.keys(), QStringList{"gcc"});
        QVERIFY(s.commands.value("gcc").since > 0);
        const Folder f = s.folders.value(m_home + "/projects/firmware");
        QCOMPARE(f.box, "fedora-45");
        QCOMPARE(f.sees, QStringList{m_home + "/projects/shared"});
        QCOMPARE(f.lastUsed, 1000);
        // the prompt's copy: letter, colour, box, folder
        QFile p(promptFile());
        QVERIFY(p.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(p.readAll()), "F\t#3C6EB4\tfedora-45\t" + m_home + "/projects/firmware\n");
        // A removed box is forgotten, its choices too
        QVERIFY(writeBox(box("fedora-45", {"gcc"})));
        QVERIFY(writeBox(box("ubuntu-26", {"gcc"})));
        QVERIFY(keepOnly({"ubuntu-26"}));
        QVERIFY(!keepOnly({"ubuntu-26"}));
        QVERIFY(Settings::read().folders.isEmpty());
        QVERIFY(!QFile::exists(promptFile()));
        QCOMPARE(readBoxes().size(), 1);
        QVERIFY(keepOnly({}));
        QVERIFY(Settings::read().commands.isEmpty());
    }
    void boxesComeBack()
    {
        Box b = box("ubuntu-26", {"gcc"});
        b.commands.insert("mine", {});
        b.libc = "2.43";
        b.details = true;
        QVERIFY(writeBox(b));
        QVERIFY(!writeBox(box("../x", {"gcc"})));
        file("run/zirah-lockers/ubuntu-26.lock", "");
        const QList<Box> all = readBoxes();
        QCOMPARE(all.size(), 1);
        QCOMPARE(all.first().commands.value("gcc").version, "1.0");
        QCOMPARE(all.first().libc, "2.43");
        QVERIFY(all.first().has("mine") && all.first().commands.value("mine").package.isEmpty());
        QVERIFY(all.first().used > 0);
    }
    void links()
    {
        Box b = box("ubuntu-26", {"surely-not-zirahs", "x-tool", "sudo", "ls", "true", "bad name", "-x"});
        QCOMPARE(writeLinks({b}), 2);
        const QDir dir(linksDir());
        QCOMPARE(dir.entryList(QDir::Files | QDir::System, QDir::Name), QStringList({"surely-not-zirahs", "x-tool"}));
        QCOMPARE(QFile::symLinkTarget(dir.filePath("x-tool")), kProgram);
        // One is gone; a file that isn't a link is left alone
        file(".local/share/zirah/box-commands/notes.txt");
        b.commands.remove("x-tool");
        QCOMPARE(writeLinks({b}), 1);
        QVERIFY(QFile::exists(dir.filePath("notes.txt")));
        QVERIFY(!QFileInfo(dir.filePath("x-tool")).isSymLink());
        QFile::remove(dir.filePath("notes.txt"));
        QCOMPARE(writeLinks({}), 0);
        QVERIFY(!dir.exists());
    }
    void zirahsOwn()
    {
        file("bin/tool", "#!/bin/sh\n", true);
        file("bin/notes", "text");
        file(".local/bin/tool2", "#!/bin/sh\n# zirah-box answers\n# x\nexec zirah-box cmd tool2 \"$@\"\n", true);
        file(".local/bin/mine", "#!/bin/sh\necho mine\n", true);
        const QString path = m_home + "/.local/bin:" + m_home + "/bin:" + linksDir();
        QCOMPARE(zirahProgram("tool", path), m_home + "/bin/tool");
        QCOMPARE(zirahProgram("notes", path), "");
        QCOMPARE(zirahProgram("tool2", path), "");      // would answer itself
        QCOMPARE(zirahProgram("mine", path), m_home + "/.local/bin/mine");
        QCOMPARE(zirahProgram("../bin/tool", path), "");
    }
    void changedCommands()
    {
        // "env" and the like are Zirah's alone; "bzip2" stands for any other that's there
        const QString own = zirahProgram("perl", "/usr/bin");
        if (own.isEmpty()) QSKIP("no perl here");
        Settings s;
        s.choose("perl", "ubuntu-26");
        s.choose("surely-not-zirahs", "ubuntu-26");
        writeChanged(s);
        const QString script = m_home + "/.local/bin/perl";
        QFile f(script);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(f.readAll().endsWith("exec zirah-box cmd perl \"$@\"\n"));
        QVERIFY(QFileInfo(script).isExecutable());
        QVERIFY(!QFile::exists(m_home + "/.local/bin/surely-not-zirahs"));
        // Zirah's again
        s.choose("perl", "");
        writeChanged(s);
        QVERIFY(!QFile::exists(script));
        // the person's own program of that name isn't touched
        file(".local/bin/perl", "#!/bin/sh\necho mine\n", true);
        s.choose("perl", "ubuntu-26");
        writeChanged(s);
        writeChanged({});
        QVERIFY(QFile::exists(script));
    }
    void oldScripts()
    {
        auto script = [](const QString &box, const QString &cmd, const QString &app = {}) {
            return ("#!/bin/sh\n# zirah-box " + box + "\n# " + cmd + " from the Linux box " + box + " (made by Zirah Lockers)\n"
                    + (app.isEmpty() ? "" : "# app " + app + "\n") + "exec zirah-box run " + box + " " + cmd + " \"$@\"\n").toUtf8();
        };
        file(".local/bin/yosys", script("ubuntu-26", "yosys"), true);            // by hand
        file(".local/bin/node", script("fedora-45", "node", "x.desktop"), true);  // with an app; both have it
        file(".local/bin/npm", script("gone", "npm"), true);                      // not a box looked through
        file(".local/bin/mine", "#!/bin/sh\necho zirah-box ubuntu-26\n", true);
        QList<Box> boxes = two();
        boxes[0].commands.insert("nedit", {});
        file(".local/bin/nedit", script("ubuntu-26", "nedit", "nedit.desktop"), true);
        adoptOldScripts(boxes);
        const Settings s = Settings::read();
        QVERIFY(s.adopted);
        QCOMPARE(s.commands.value("yosys").box, "ubuntu-26");
        QCOMPARE(s.commands.value("node").box, "fedora-45");
        QVERIFY(!s.commands.contains("nedit"));   // the only one that has it answers anyway
        QCOMPARE(QDir(m_home + "/.local/bin").entryList(QDir::Files, QDir::Name), QStringList({"mine", "npm"}));
    }
    void tiles()
    {
        QCOMPARE(tileFor("ubuntu-26").letter, "U");
        QCOMPARE(tileFor("ubuntu-26").hue, "#E95420");
        QCOMPARE(tileFor("docker.io/library/nginx:alpine").letter, "N");
    }
};

QTEST_GUILESS_MAIN(BoxAnswersTest)
#include "tst_boxanswers.moc"
