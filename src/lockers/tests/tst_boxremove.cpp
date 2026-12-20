// Uninstalling an app in a person's own Linux box (boxremove.h): reading the
// box's answer, and the script itself, run here with made-up package managers
// that answer as the real ones did (Ubuntu 26.04, Fedora 45, Alpine edge,
// 20 December 2026).
//
//   make tests APP=boxremove
#include "boxremove.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

using namespace lockers;

class BoxRemoveTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;

    void program(const QString &name, const QByteArray &body)
    {
        QDir().mkpath(m_dir.filePath("bin"));
        QFile f(m_dir.filePath("bin/" + name));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("#!/bin/sh\n" + body);
        f.close();
        QVERIFY(f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    }
    void entry(const QString &name, const QByteArray &text)
    {
        QDir().mkpath(m_dir.filePath("apps"));
        QFile f(m_dir.filePath("apps/" + name + ".desktop"));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("[Desktop Entry]\nType=Application\n" + text);
    }
    QStringList done() const
    {
        QFile f(m_dir.filePath("done"));
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).split('\n', Qt::SkipEmptyParts) : QStringList();
    }
    // The script looks in this folder instead of the system's, and finds only these programs
    BoxAppLook ask(const QStringList &args)
    {
        QString script = uninstallScript();
        script.replace("/usr/share/applications /usr/local/share/applications /var/lib/flatpak/exports/share/applications", m_dir.filePath("apps"));
        script.replace("'^/usr/\\(local/\\)\\{0,1\\}share/applications/", '\'' + m_dir.filePath("apps") + "/\\(x\\)\\{0,1\\}");
        script.replace("/run/ferrix-install.lock", m_dir.filePath("lock"));
        QProcess p;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("PATH", m_dir.filePath("bin") + ":/usr/bin:/bin");
        env.insert("T", m_dir.path());
        p.setProcessEnvironment(env);
        p.start("sh", QStringList{"-c", script, "uninstall"} + args);
        p.waitForFinished(30000);
        return readLook(QString::fromUtf8(p.readAllStandardOutput()));
    }
    // apt-get and dpkg-query in a box where "nedit" needs two parts, one other
    // was left over before, and "everything" needs Clocks and Calculator
    void aptBox()
    {
        QDir(m_dir.filePath("apps")).removeRecursively();
        QFile::remove(m_dir.filePath("done"));
        QFile::remove(m_dir.filePath("marked"));
        entry("nedit", "Name=NEdit\n");
        entry("calc", "Name=Calculator\n");
        entry("clocks", "Name=Clocks\nName[de]=Uhren\n");
        entry("helper", "Name=Helper\nNoDisplay=true\n");
        entry("byhand", "Name=By hand\n");
        entry("shell", "Name=The shell\n");
        program("dpkg", "echo arm64\n");
        program("dpkg-query", R"(
case $1 in
  -S) case $2 in */nedit.desktop) echo "nedit: $2" ;; */calc.desktop) echo "calc:arm64: $2" ;; */clocks.desktop) echo "clocks, other: $2" ;;
        */shell.desktop) echo "bash: $2" ;; *) exit 1 ;; esac ;;
  -L) shift; for p; do case $p in nedit) echo $T/apps/nedit.desktop ;; calc) echo $T/apps/calc.desktop ;; clocks) echo $T/apps/clocks.desktop; echo $T/apps/helper.desktop ;; esac; done ;;
  -W) f=$3; shift 3; for p; do case $f in *Installed-Size*) echo 100 ;; *Version*) echo 1:5.7-4 ;; *) echo "no " ;; esac; done ;;
esac
)");
        program("apt-mark", "shift; echo \"$@\" >> $T/marked\n");
        program("apt-get", R"(
purg() { for p; do echo "Purg $p [1.0]"; done; }
# (never with the lists of what could be installed: nothing may be put in)
lists=${2#Dir::State::Lists=}
[ "$1" = -o ] && [ -d "$lists" ] && [ ! -e "$lists/partial" ] && shift 2 || exit 1
if [ "$1" = -s ]; then
  shift
  case "$*" in
    autoremove) purg old-one ;;
    "purge nedit") purg nedit ;;
    "purge --auto-remove nedit") purg nedit motif old-one libxp:armhf ;;
    "purge calc") purg everything calc ;;
    "purge --auto-remove calc") if [ -f $T/marked ]; then purg everything calc libcalc old-one; else purg everything calc libcalc clocks old-one; fi ;;
    "purge bash") purg bash ;;
    "purge --auto-remove bash") purg bash ;;
  esac
  exit 0
fi
echo "$@" >> $T/done
case "$*" in *nedit*) rm -f $T/apps/nedit.desktop ;; *calc*) rm -f $T/apps/calc.desktop ;; esac
)");
    }

  private slots:
    void reads()
    {
        const BoxAppLook l = readLook("Something else is being installed in this box. Waiting for it to finish...\n@@package nedit\n@@version 1:5.7-4\n"
                                      "@@part libxp6\n@@part motif\n@@app X Term\n@@bytes 6947210\n@@state package\n@@still \n@@still xterm\n");
        QCOMPARE(l.state, "package");
        QCOMPARE(l.package, "nedit");
        QCOMPARE(l.parts, QStringList({"libxp6", "motif"}));
        QCOMPARE(l.apps, QStringList("X Term"));
        QCOMPARE(l.bytes, 6947210);
        QCOMPARE(l.still, QStringList("xterm"));
        QCOMPARE(l.json().value("parts").toInt(), 2);
    }
    // No answer at all (the box went away) is never "gone"
    void silence() { QCOMPARE(readLook("sh: not found\n").state, "stuck"); }

    void names()
    {
        for (const char *good : {"ubuntu-26", "org.gnome.gedit", "Xilinx Vivado 2025.1"}) QVERIFY(plainName(good));
        for (const char *bad : {"", "../ubuntu", "a/b", "-rf", ".hidden", "a\nb"}) QVERIFY(!plainName(bad));
    }

    void looks()
    {
        aptBox();
        const BoxAppLook l = ask({"look", "nedit"});
        QCOMPARE(l.state, "package");
        QCOMPARE(l.package, "nedit");
        QCOMPARE(l.version, "1:5.7-4");
        QVERIFY(l.needs.isEmpty());
        QCOMPARE(l.parts, QStringList({"motif", "libxp:armhf"}));   // not old-one: that was loose before
        QCOMPARE(l.bytes, 300 * 1024);
        QVERIFY(done().isEmpty());
    }
    void removes()
    {
        aptBox();
        const BoxAppLook l = ask({"remove", "nedit", ""});
        QCOMPARE(l.state, "package");
        QCOMPARE(done().value(0), "purge -y -q nedit motif libxp:armhf");
        QVERIFY(!l.still.contains("nedit"));
        QVERIFY(l.still.contains("calc"));
        QCOMPARE(ask({"remove", "nedit", ""}).state, "gone");   // a second time
    }
    // Calculator takes "everything" along. Clocks was a part of that, and stays
    void otherAppsStay()
    {
        aptBox();
        const BoxAppLook l = ask({"look", "calc"});
        QCOMPARE(l.needs, QStringList("everything"));
        QVERIFY(l.someParts);
        QVERIFY(l.apps.isEmpty());
        QVERIFY(!QFile::exists(m_dir.filePath("marked")));
        QCOMPARE(ask({"remove", "calc", "everything"}).state, "package");
        QCOMPARE(done().value(0), "purge -y -q calc libcalc");
        QVERIFY(QFile::exists(m_dir.filePath("marked")));
    }
    void onlyWhatWasShown()
    {
        aptBox();
        const BoxAppLook l = ask({"remove", "calc", ""});
        QCOMPARE(l.state, "changed");
        QCOMPARE(l.why, "everything");
        QVERIFY(done().isEmpty());
    }
    void notInTheBox()
    {
        aptBox();
        const BoxAppLook l = ask({"look", "geany"});
        QCOMPARE(l.state, "gone");
        QVERIFY(l.still.contains("nedit"));
    }
    void byHand()
    {
        aptBox();
        QCOMPARE(ask({"look", "byhand"}).state, "hand");
        QCOMPARE(ask({"remove", "byhand", ""}).state, "hand");
        QVERIFY(done().isEmpty());
    }
    void theBoxNeedsIt()
    {
        aptBox();
        QCOMPARE(ask({"remove", "shell", ""}).state, "vital");
        QVERIFY(done().isEmpty());
    }
    // apt in the box's terminal, waiting for an answer: no waiting behind the card
    void somethingElseGoesOn()
    {
        aptBox();
        QProcess other;
        other.start("sh", {"-c", "exec 9>" + m_dir.filePath("lock") + "; flock 9; echo mine; read x"});
        QVERIFY(other.waitForReadyRead(5000));
        QElapsedTimer t;
        t.start();
        QCOMPARE(ask({"look", "nedit"}).state, "package");
        QCOMPARE(ask({"remove", "nedit", ""}).state, "busy");
        QVERIFY(t.elapsed() < 12000);
        QVERIFY(done().isEmpty());
        other.write("\n");
        QVERIFY(other.waitForFinished(5000));
        QCOMPARE(ask({"remove", "nedit", ""}).state, "package");
        QVERIFY(!done().isEmpty());
    }
    void itsOwnWords()
    {
        aptBox();
        program("apt-get", "echo 'E: dpkg was interrupted' >&2; exit 100\n");
        const BoxAppLook l = ask({"look", "nedit"});
        QCOMPARE(l.state, "stuck");
        QCOMPARE(l.why, "E: dpkg was interrupted");
    }
};

QTEST_GUILESS_MAIN(BoxRemoveTest)
#include "tst_boxremove.moc"
