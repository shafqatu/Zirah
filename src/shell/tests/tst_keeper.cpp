// When the desktop is started again after it stopped, and when no more: the
// rules (keeper/rules.h) and zirah-desktop-keeper itself, with small scripts
// in place of the desktop and of the strip (make tests APP=keeper)
#include "keeper/rules.h"

#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

#include <csignal>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

using zirahkeeper::Rules;

class KeeperTests : public QObject
{
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<QProcess> m_keeper;
    int m_compositor = -1;

    QString path(const char *name) const { return m_dir->filePath(QString::fromLatin1(name)); }
    void script(const char *name, const QByteArray &body)
    {
        QFile f(path(name));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("#!/bin/sh\ncd " + m_dir->path().toLocal8Bit() + "\n" + body + "\n");
        f.close();
        f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }
    QList<QByteArray> lines(const char *name) const
    {
        QFile f(path(name));
        if (!f.open(QIODevice::ReadOnly)) return {};
        QList<QByteArray> all = f.readAll().split('\n');
        if (!all.isEmpty()) all.removeLast();
        return all;
    }
    // A "Wayfire": something that answers at WAYLAND_DISPLAY
    void compositor(bool there)
    {
        if (m_compositor >= 0) ::close(m_compositor);
        m_compositor = -1;
        QFile::remove(path("wayland-9"));
        if (!there) return;
        sockaddr_un a{};
        a.sun_family = AF_UNIX;
        qstrncpy(a.sun_path, path("wayland-9").toLocal8Bit().constData(), sizeof a.sun_path);
        m_compositor = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        QCOMPARE(::bind(m_compositor, reinterpret_cast<sockaddr *>(&a), sizeof a), 0);
        QCOMPARE(::listen(m_compositor, 64), 0);
    }
    void keep()
    {
        m_keeper = std::make_unique<QProcess>();
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("XDG_RUNTIME_DIR", m_dir->path());
        env.insert("WAYLAND_DISPLAY", "wayland-9");
        env.remove("QT_QUICK_BACKEND");
        m_keeper->setProcessEnvironment(env);
        m_keeper->setProcessChannelMode(QProcess::ForwardedChannels);
        m_keeper->start(QStringLiteral(ZIRAH_KEEPER), {path("desktop"), path("strip")});
        QVERIFY(m_keeper->waitForStarted());
    }

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        compositor(true);
        script("strip", "echo \"$1\" >> strip.log\nexit 11");
    }
    void cleanup()
    {
        if (m_keeper && m_keeper->state() != QProcess::NotRunning) { m_keeper->kill(); m_keeper->waitForFinished(); }
        m_keeper.reset();
        compositor(false);
        m_dir.reset();
    }

    void theRules()
    {
        Rules r;
        QCOMPARE(r.stopped(1000), 500);
        QVERIFY(!r.plainly());
        QCOMPARE(r.stopped(3000), 2000);
        QVERIFY(!r.plainly());
        QCOMPARE(r.stopped(8000), 5000);
        QVERIFY(r.plainly());                    // the last try: without the graphics chip
        QCOMPARE(r.stopped(20000), -1);
        r.again();                               // "Try again"
        QCOMPARE(r.stopped(21000), 500);
    }
    void nowAndThenIsForgiven()
    {
        Rules r;
        for (Rules::ms at = 0; at < 20 * Rules::kWhile; at += Rules::kWhile / 2 + 1) QVERIFY(r.stopped(at) >= 0);
    }

    // It crashes once after it was drawn: started again, and told what ended the one before
    void comesBack()
    {
        script("desktop", "echo \"[$ZIRAH_SHELL_STOPPED] [$QT_QUICK_BACKEND]\" >> starts.log\n"
                          "[ $(wc -l < starts.log) -gt 1 ] && exec sleep 60\ntouch zirah-desktop-ready\nkill -SEGV $$");
        QElapsedTimer t;
        t.start();
        keep();
        QTRY_COMPARE_WITH_TIMEOUT(lines("starts.log").size(), 2, 5000);
        QVERIFY2(t.elapsed() < 2500, "back within a second or two");
        QCOMPARE(lines("starts.log"), (QList<QByteArray>{"[] []", "[11] []"}));
        // Signing out: it ends, and so does the desktop
        m_keeper->terminate();
        QVERIFY(m_keeper->waitForFinished(3000));
        QCOMPARE(m_keeper->exitCode(), 0);
        QCOMPARE(lines("starts.log").size(), 2);
        QVERIFY(lines("strip.log").isEmpty());
    }
    // Before anything was drawn (the wait screen is still there) there's nothing to tell
    void quietlyBehindTheWaitScreen()
    {
        script("desktop", "echo \"[$ZIRAH_SHELL_STOPPED]\" >> starts.log\n[ $(wc -l < starts.log) -gt 1 ] && exec sleep 60\nexit 3");
        keep();
        QTRY_COMPARE_WITH_TIMEOUT(lines("starts.log").size(), 2, 5000);
        QCOMPARE(lines("starts.log"), (QList<QByteArray>{"[]", "[]"}));
    }
    // Again and again: the last try without the graphics chip, then the strip; "Try again" starts from the beginning
    void doesNotGoOnForEver()
    {
        script("desktop", "echo \"[$QT_QUICK_BACKEND]\" >> starts.log\n[ -e strip.log ] && exec sleep 60\nexit 1");
        script("strip", "echo \"$1 $(test -e zirah-desktop-ready && echo uncovered)\" >> strip.log\nexit 10");
        keep();
        QTRY_COMPARE_WITH_TIMEOUT(lines("starts.log").size(), 5, 15000);
        QCOMPARE(lines("starts.log"), (QList<QByteArray>{"[]", "[]", "[]", "[software]", "[]"}));
        QCOMPARE(lines("strip.log"), QList<QByteArray>{"--stopped uncovered"});
    }
    // Wayfire is gone (signed out, turned off): nothing is started again
    void endsWithTheSession()
    {
        script("desktop", "echo start >> starts.log\nexec sleep 1");
        keep();
        QTRY_COMPARE_WITH_TIMEOUT(lines("starts.log").size(), 1, 3000);
        compositor(false);
        QVERIFY(m_keeper->waitForFinished(6000));
        QCOMPARE(lines("starts.log").size(), 1);
    }
    // A desktop that won't end when told is ended
    void doesNotHang()
    {
        script("desktop", "trap '' TERM\necho start >> starts.log\nwhile :; do sleep 0.2; done");
        keep();
        QTRY_COMPARE_WITH_TIMEOUT(lines("starts.log").size(), 1, 3000);
        m_keeper->terminate();
        QVERIFY(m_keeper->waitForFinished(8000));
    }
};

QTEST_GUILESS_MAIN(KeeperTests)
#include "tst_keeper.moc"
