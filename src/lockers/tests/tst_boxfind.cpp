// What "Find" in a Linux box shows (boxfind.h): everything its package manager
// answers, the likeliest first. The answers are as each one writes them.
//
//   make tests APP=boxfind
#include "boxfind.h"
#include "boxpm.h"

#include <QElapsedTimer>
#include <QTest>

using namespace lockers;

class BoxFindTest : public QObject
{
    Q_OBJECT

    static QStringList names(const QList<FoundPackage> &l, bool onlyNamed = false)
    {
        QStringList n;
        for (const FoundPackage &p : l) if (p.named || !onlyNamed) n << p.name;
        return n;
    }

  private slots:
    void words()
    {
        QCOMPARE(findWords(QStringLiteral("  FreeCAD ")), QStringList{QStringLiteral("freecad")});
        QCOMPARE(findWords(QStringLiteral("text editor, text")), (QStringList{QStringLiteral("text"), QStringLiteral("editor")}));
        QCOMPARE(findWords(QStringLiteral("g++ python3.14")), (QStringList{QStringLiteral("g++"), QStringLiteral("python3.14")}));
        // Nothing that a command would take for a switch, and nothing for the shell
        QCOMPARE(findWords(QStringLiteral("--help -y $(id) `ls` ; 'x")), (QStringList{QStringLiteral("help"), QStringLiteral("y"), QStringLiteral("id"), QStringLiteral("ls"), QStringLiteral("x")}));
        QVERIFY(findWords(QStringLiteral("؟ …")).isEmpty());
    }

    void allOfThem()
    {
        // 40,000 lines, and the one meant is last
        QString out;
        for (int i = 0; i < 40000; ++i) out += QStringLiteral("a%1-digital - Something %1\n").arg(i, 5, 10, QLatin1Char('0'));
        out += QStringLiteral("gitk - A window for git\ngit - fast, scalable, distributed revision control system\nvim-git-hub - Vim and git\nmeld - Compares files, also from Git\n");
        QElapsedTimer t;
        t.start();
        const auto l = foundPackages(QStringLiteral("apt-get"), out, {QStringLiteral("git")});
        QVERIFY2(t.elapsed() < 3000, qPrintable(QString::number(t.elapsed())));
        QCOMPARE(l.size(), 40004);
        QCOMPARE(names(l).first(2), (QStringList{QStringLiteral("git"), QStringLiteral("gitk")}));
        QCOMPARE(l.first().summary, QStringLiteral("fast, scalable, distributed revision control system"));
        QCOMPARE(l.last().name, QStringLiteral("meld"));
        QVERIFY(!l.last().named);
    }

    void bestFirst()
    {
        const QString out = QStringLiteral("kicad - Electronic schematic and PCB design software\nlibrecad - CAD\ncadabra2 - Algebra\ncad - Just that\nopen-cad-viewer - Shows\n"
                                           "magic - VLSI layout\nfritzing - Easy electronic CAD\n");
        const auto l = foundPackages(QStringLiteral("apt-get"), out, {QStringLiteral("cad")});
        QCOMPARE(names(l), (QStringList{QStringLiteral("cad"), QStringLiteral("cadabra2"), QStringLiteral("kicad"), QStringLiteral("librecad"), QStringLiteral("open-cad-viewer"),
                                        QStringLiteral("fritzing"), QStringLiteral("magic")}));   // magic: apt found it in its long description
        QCOMPARE(names(l, true).size(), 5);
        // Two words: the name that is both
        const auto two = foundPackages(QStringLiteral("apt-get"), QStringLiteral("a-visual-code - X\nvisual-studio-code - Y\nvisual-code - Z\n"), {QStringLiteral("visual"), QStringLiteral("code")});
        QCOMPARE(names(two), (QStringList{QStringLiteral("visual-code"), QStringLiteral("visual-studio-code"), QStringLiteral("a-visual-code")}));
        // One word its name, the other in its description: it's still found by its name
        const auto mixed = foundPackages(QStringLiteral("apt-get"), QStringLiteral("abiword - A text tool, not gedit\nlibgedit-dev - Development files\ngedit - popular text editor\n"), {QStringLiteral("gedit"), QStringLiteral("text")});
        QCOMPARE(names(mixed), (QStringList{QStringLiteral("gedit"), QStringLiteral("libgedit-dev"), QStringLiteral("abiword")}));
        QCOMPARE(names(mixed, true).size(), 2);
    }

    void dnf()
    {
        const QString five = QStringLiteral("Updating and loading repositories:\nRepositories loaded.\nMatched fields: name (exact)\n git.aarch64\tFast Version Control System\n"
                                            "Matched fields: name, summary\n git-lfs.aarch64\tGit extension for large files\n git.i686\tFast Version Control System\n python3.14-git.noarch\tPython: git\n");
        QCOMPARE(names(foundPackages(QStringLiteral("dnf"), five, {QStringLiteral("git")})), (QStringList{QStringLiteral("git"), QStringLiteral("git-lfs"), QStringLiteral("python3.14-git")}));
        const QString four = QStringLiteral("======= Name Exactly Matched: git =======\ngit.x86_64 : Fast Version Control System\n===== Name & Summary Matched: git =====\ngit-core.x86_64 : Core package of git : small\n");
        const auto l = foundPackages(QStringLiteral("dnf"), four, {QStringLiteral("git")});
        QCOMPARE(names(l), (QStringList{QStringLiteral("git"), QStringLiteral("git-core")}));
        QCOMPARE(l.last().summary, QStringLiteral("Core package of git : small"));
    }

    void theOthers()
    {
        const auto arch = foundPackages(QStringLiteral("pacman"), QStringLiteral("extra/tig 2.6.0-1\n    Text-mode interface for Git.\nextra/git 2.52.0-1 (vcs) [installed]\n    the fast distributed version control system\n"), {QStringLiteral("git")});
        QCOMPARE(names(arch), (QStringList{QStringLiteral("git"), QStringLiteral("tig")}));
        QCOMPARE(arch.last().summary, QStringLiteral("Text-mode interface for Git."));
        const auto suse = foundPackages(QStringLiteral("zypper"), QStringLiteral("\nS | Name | Summary | Type\n--+------+---------+--------\n  | git | Fast, scalable | package\n  | git | Fast, scalable | srcpackage\ni | git-core | Core git tools | package\n  | devel_git | All for git | pattern\n"), {QStringLiteral("git")});
        QCOMPARE(names(suse), (QStringList{QStringLiteral("git"), QStringLiteral("git-core")}));
        const auto alpine = foundPackages(QStringLiteral("apk"), QStringLiteral("git-2.52.0-r1 - Distributed version control system\npy3-git-url-1.2-r0 - Git addresses\nlazy-0.1-r0 - Something else\n"), {QStringLiteral("git")});
        QCOMPARE(names(alpine), (QStringList{QStringLiteral("git"), QStringLiteral("py3-git-url")}));
    }

    void nothingFoundIsNoFault()
    {
        QVERIFY(findFailed(QStringLiteral("apt-get"), 1));
        QVERIFY(findFailed(QStringLiteral("dnf"), 1));
        QVERIFY(!findFailed(QStringLiteral("dnf"), 0));
        QVERIFY(!findFailed(QStringLiteral("pacman"), 1));
        QVERIFY(findFailed(QStringLiteral("pacman"), 2));
        QVERIFY(!findFailed(QStringLiteral("zypper"), 104));
    }

    void theScripts()
    {
        for (const QString &pm : {QStringLiteral("apt-get"), QStringLiteral("dnf"), QStringLiteral("pacman"), QStringLiteral("zypper"), QStringLiteral("apk")}) {
            const QString s = pmScript(pm, QStringLiteral("find"), QStringLiteral("g++ python3.14"));
            QVERIFY2(!s.contains(QStringLiteral("head -n")), qPrintable(pm));   // never only a first part
            QVERIFY2(s.contains(QStringLiteral("g++")) || s.contains(QStringLiteral("'g[+][+]' 'python3[.]14'")), qPrintable(s));
        }
    }
};

QTEST_GUILESS_MAIN(BoxFindTest)
#include "tst_boxfind.moc"
