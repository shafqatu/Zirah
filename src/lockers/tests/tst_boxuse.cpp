// What counts as the person's in a Linux box (boxuse.h): the process lists
// are from a real Fedora box, 12 December 2026.
//
//   make tests APP=boxuse
#include "boxuse.h"

#include <QTest>

using namespace lockers;

class BoxUseTest : public QObject
{
    Q_OBJECT

    static BoxProgram p(int pid, int parent, int session, quint64 started, const QString &comm, const QStringList &args, bool terminal = false)
    {
        BoxProgram b;
        b.pid = pid; b.parent = parent; b.session = session; b.started = started; b.comm = comm; b.args = args; b.terminal = terminal;
        return b;
    }
    // podman-init, its sleep, and the box's X server
    static QList<BoxProgram> idle()
    {
        return {p(2082, 2079, 2082, 1000, "podman-init", {"/run/podman-init", "--", "sleep", "infinity"}),
                p(2092, 2082, 2082, 1002, "sleep", {"sleep", "infinity"}),
                p(2214, 2211, 2214, 1200, "xwayland-satell", {"/usr/local/libexec/zirah/xwayland-satellite", ":0"}),
                p(2215, 2214, 2214, 1210, "Xwayland", {"Xwayland", ":0", "-rootless"})};
    }

  private slots:
    void nothing()
    {
        QVERIFY(!judge({}).running);
        const BoxUse u = judge(idle());
        QVERIFY(u.running);
        QVERIFY(!u.any());
    }
    void app()
    {
        auto l = idle();
        l << p(3000, 2990, 3000, 9000, "emacs", {"/usr/bin/emacs"});
        l << p(3001, 3000, 3000, 9001, "emacs", {"/usr/bin/emacs"});
        QCOMPARE(judge(l).programs, QStringList{"emacs"});
    }
    void helpersAnAppLeaves()
    {
        auto l = idle();
        l << p(3000, 2082, 3000, 9000, "dbus-daemon", {"dbus-daemon", "--syslog", "--fork"})
          << p(3001, 2082, 3001, 9001, "gvfsd-fuse", {"/usr/libexec/gvfsd-fuse", "/run/user/1000/gvfs"})
          << p(3002, 2082, 3002, 9001, "gpg-agent", {"gpg-agent", "--daemon"})
          << p(3003, 2082, 3003, 9001, "at-spi2-registr", {"/usr/libexec/at-spi2-registryd"});
        QVERIFY(!judge(l).any());
    }
    void server()
    {
        auto l = idle();
        l << p(3000, 2082, 2990, 9000, "nginx", {"nginx: master process /usr/sbin/nginx"})
          << p(3001, 3000, 2990, 9000, "nginx", {"nginx: worker process"});
        QCOMPARE(judge(l).programs, QStringList{"nginx"});
    }
    void terminal()
    {
        auto l = idle();
        l << p(2269, 2266, 2269, 9000, "bash", {"bash", "-l"}, true);
        QCOMPARE(judge(l).terminals, 1);
        QVERIFY(judge(l).programs.isEmpty());
        // Its window closed: the shell doesn't count, nor one typed in it…
        l.last().windowGone = true;
        l << p(2270, 2269, 2269, 9100, "zsh", {"zsh"}, true);
        QVERIFY(!judge(l).any());
        // …but what runs in it does, behind it or in front
        l << p(2305, 2082, 2269, 9200, "python3", {"python3", "-m", "http.server", "8123"}, true);
        QCOMPARE(judge(l).programs, QStringList{"python3"});
        QCOMPARE(judge(l).terminals, 0);
    }
    void script()
    {
        // A shell running a script or a command is a program, also where the window closed
        auto l = idle();
        l << p(2269, 2266, 2269, 9000, "bash", {"bash", "./serve.sh"}, true);
        l.last().windowGone = true;
        QCOMPARE(judge(l).programs, QStringList{"bash"});
        auto m = idle();
        m << p(2269, 2266, 2269, 9000, "sh", {"/bin/sh", "-c", "make"});
        QCOMPARE(judge(m).programs, QStringList{"sh"});
    }
    void ownSleep()
    {
        // A "sleep infinity" of the person's own isn't the box's
        auto l = idle();
        l << p(4000, 2082, 4000, 90000, "sleep", {"sleep", "infinity"});
        QCOMPARE(judge(l).programs, QStringList{"sleep"});
    }
    void ended()
    {
        auto l = idle();
        l << p(3000, 2082, 3000, 9000, "emacs", {});
        l.last().state = 'Z';
        QVERIFY(!judge(l).any());
    }
    void names()
    {
        // No podman-init: some other kind of container; everything counts
        QCOMPARE(judge({p(1, 0, 1, 5, "postgres", {"postgres"})}).programs, QStringList{"postgres"});
        // No arguments to go by: the kernel's name
        QCOMPARE(judge({p(1, 0, 1, 5, "kicad", {QString()})}).programs, QStringList{"kicad"});
    }
};

QTEST_GUILESS_MAIN(BoxUseTest)
#include "tst_boxuse.moc"
