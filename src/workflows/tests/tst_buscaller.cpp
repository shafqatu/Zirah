// Who asked (src/common/buscaller.h), on a dbus-daemon of the test's own. A
// caller that sent its call and left the bus at once can't be looked up any
// more: it must be nobody (uid uint(-1), pid 0, known() false), never root
// and never pid 0 taken as a process. A caller that is still there is itself,
// and stillThere() says so until its process ends. Neither is the
// kernel-protected shell (src/common/protectedcaller.h).
#include "../../common/buscaller.h"
#include "../../common/protectedcaller.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QProcess>
#include <QStandardPaths>
#include <QTest>
#include <QThread>

#include <sys/syscall.h>
#include <unistd.h>

namespace
{
const QString kPath = QStringLiteral("/org/zirah/Test/BusCaller");
const QString kInterface = QStringLiteral("org.zirah.Test.BusCaller");
}

class Asked : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Test.BusCaller")

  public:
    explicit Asked(const QDBusConnection &bus) : m_bus(bus) {}
    int slowMs = 0;   // before it looks: the asker is surely gone by then
    int calls = 0;
    zirah::BusCaller who;
    bool stillAtCall = false;   // who.stillThere() while the call was being answered

  public slots:
    Q_SCRIPTABLE void Ask(const QDBusMessage &msg)
    {
        if (slowMs > 0) QThread::msleep(ulong(slowMs));
        who = zirah::busCaller(m_bus, msg);
        stillAtCall = who.stillThere();
        ++calls;
    }

  private:
    QDBusConnection m_bus;
};

class BusCallerTest : public QObject
{
    Q_OBJECT
    QProcess m_daemon;
    QString m_address, m_server;
    Asked *m_asked = nullptr;

    QDBusMessage ask() const { return QDBusMessage::createMethodCall(m_server, kPath, kInterface, QStringLiteral("Ask")); }

  private slots:
    void initTestCase()
    {
        const QString daemon = QStandardPaths::findExecutable(QStringLiteral("dbus-daemon"));
        if (daemon.isEmpty()) QSKIP("no dbus-daemon here");
        m_daemon.start(daemon, {QStringLiteral("--session"), QStringLiteral("--print-address"), QStringLiteral("--nofork")});
        QVERIFY(m_daemon.waitForStarted(5000));
        for (int i = 0; i < 50 && !m_daemon.canReadLine(); ++i) m_daemon.waitForReadyRead(100);
        m_address = QString::fromUtf8(m_daemon.readLine()).trimmed();
        QVERIFY2(!m_address.isEmpty(), "dbus-daemon said no address");
        QDBusConnection a = QDBusConnection::connectToBus(m_address, QStringLiteral("server"));
        QVERIFY2(a.isConnected(), qPrintable(a.lastError().message()));
        m_server = a.baseService();
        m_asked = new Asked(a);
        QVERIFY(a.registerObject(kPath, m_asked, QDBusConnection::ExportScriptableSlots));
    }

    void cleanupTestCase()
    {
        QDBusConnection::disconnectFromBus(QStringLiteral("server"));
        delete m_asked;
        if (m_daemon.state() != QProcess::NotRunning) {
            m_daemon.terminate();
            if (!m_daemon.waitForFinished(3000)) m_daemon.kill();
        }
    }

    // Asked by a connection of this program that is still on the bus
    void liveCaller()
    {
        const int before = m_asked->calls;
        m_asked->slowMs = 0;
        QDBusConnection c = QDBusConnection::connectToBus(m_address, QStringLiteral("live"));
        QVERIFY(c.isConnected());
        QDBusPendingCall p = c.asyncCall(ask());
        QTRY_COMPARE_WITH_TIMEOUT(m_asked->calls, before + 1, 10000);
        QVERIFY(m_asked->who.known());
        QCOMPARE(m_asked->who.uid, uint(::getuid()));
        QCOMPARE(m_asked->who.pid, uint(::getpid()));
        // dbus-daemon 1.15 and later hand out a pidfd too, of this very process
        // (Zirah's, 1.16: stillThere() and the widgets' keys count on it)
        QVERIFY2(m_asked->who.fd() >= 0, "the bus handed out no pidfd");
        QVERIFY(m_asked->stillAtCall);
        QVERIFY(m_asked->who.stillThere());
        // This program isn't the kernel-protected shell or lock screen
        QVERIFY(!zirah::callerIsProtected(m_asked->who, zirah_trust::protected_program::shell));
        QVERIFY(!zirah::callerIsProtected(m_asked->who, zirah_trust::protected_program::lock));
        // A copy holds the pidfd by itself (services hand the answer on: diary, versions)
        zirah::BusCaller copy = m_asked->who;
        m_asked->who = {};
        QVERIFY(copy.fd() >= 0);
        QVERIFY(copy.stillThere());
        p.waitForFinished();
        QDBusConnection::disconnectFromBus(QStringLiteral("live"));
    }

    // Asked by another program that waits for the answer: that program
    void liveProgram()
    {
        const QString send = QStandardPaths::findExecutable(QStringLiteral("dbus-send"));
        if (send.isEmpty()) QSKIP("no dbus-send here");
        const int before = m_asked->calls;
        m_asked->slowMs = 0;
        QProcess p;
        p.start(send, {QStringLiteral("--bus=") + m_address, QStringLiteral("--print-reply"), QStringLiteral("--dest=") + m_server, kPath,
                       kInterface + QStringLiteral(".Ask")});
        QVERIFY(p.waitForStarted(5000));
        const qint64 pid = p.processId();
        QTRY_COMPARE_WITH_TIMEOUT(m_asked->calls, before + 1, 10000);
        if (p.state() != QProcess::NotRunning) QVERIFY(p.waitForFinished(10000));   // (it may have ended while the test waited)
        QCOMPARE(p.exitCode(), 0);
        QVERIFY(m_asked->who.known());
        QCOMPARE(m_asked->who.uid, uint(::getuid()));
        QCOMPARE(m_asked->who.pid, uint(pid));
        // There while it waited for the answer; once it ended (and QProcess
        // took its exit), what /proc/<pid> says is no longer its
        QVERIFY(m_asked->stillAtCall);
        QVERIFY(!m_asked->who.stillThere());
        QVERIFY(m_asked->who.known());   // (who it was stays known)
    }

    // A connection of this program sends its call with no answer wanted and leaves at once
    void goneCaller()
    {
        const int before = m_asked->calls;
        m_asked->slowMs = 300;
        {
            QDBusConnection b = QDBusConnection::connectToBus(m_address, QStringLiteral("gone"));
            QVERIFY(b.isConnected());
            QDBusMessage m = ask();
            m.setAutoStartService(false);
            QVERIFY(b.send(m));   // (a call sent like this wants no answer)
            // The bus has it once it answered what was sent after it on the same connection
            const QDBusMessage ping = b.call(QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                                                            QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetId")),
                                             QDBus::Block, 5000);
            QCOMPARE(ping.type(), QDBusMessage::ReplyMessage);
        }
        QDBusConnection::disconnectFromBus(QStringLiteral("gone"));
        QTRY_COMPARE_WITH_TIMEOUT(m_asked->calls, before + 1, 10000);
        QVERIFY(!m_asked->who.known());
        QCOMPARE(m_asked->who.uid, uint(-1));
        QCOMPARE(m_asked->who.pid, 0u);
        QCOMPARE(m_asked->who.fd(), -1);
        QVERIFY(!m_asked->stillAtCall);
        QVERIFY(!m_asked->who.stillThere());
        QVERIFY(!zirah::callerIsProtected(m_asked->who, zirah_trust::protected_program::shell));
    }

    // Another program sends its call with no answer wanted and ends at once
    void goneProgram()
    {
        const QString send = QStandardPaths::findExecutable(QStringLiteral("dbus-send"));
        if (send.isEmpty()) QSKIP("no dbus-send here");
        const int before = m_asked->calls;
        m_asked->slowMs = 300;
        QProcess p;
        p.start(send, {QStringLiteral("--bus=") + m_address, QStringLiteral("--type=method_call"), QStringLiteral("--dest=") + m_server, kPath,
                       kInterface + QStringLiteral(".Ask")});
        QVERIFY(p.waitForStarted(5000));
        QVERIFY(p.waitForFinished(10000));
        QCOMPARE(p.exitCode(), 0);
        QTRY_COMPARE_WITH_TIMEOUT(m_asked->calls, before + 1, 10000);
        QVERIFY(!m_asked->who.known());
        QCOMPARE(m_asked->who.uid, uint(-1));
        QCOMPARE(m_asked->who.pid, 0u);
    }

    // Not a call from the bus at all: nobody
    void notACall()
    {
        const zirah::BusCaller c = zirah::busCaller(QDBusConnection(QStringLiteral("server")), QDBusMessage());
        QVERIFY(!c.known());
        QCOMPARE(c.uid, uint(-1));
        QCOMPARE(c.pid, 0u);
        // A name nobody owns: nobody
        const zirah::BusCaller none = zirah::busCallerOf(QDBusConnection(QStringLiteral("server")), QStringLiteral(":1.99999"));
        QVERIFY(!none.known());
        QCOMPARE(none.uid, uint(-1));
        QCOMPARE(none.pid, 0u);
        QVERIFY(!none.stillThere());
        // Nobody is never the protected shell, whatever the call
        QVERIFY(!zirah::callerIsProtected(none, zirah_trust::protected_program::shell));
        QVERIFY(!zirah::callerIsProtected(QDBusConnection(QStringLiteral("server")), QDBusMessage(), zirah_trust::protected_program::shell));
    }

    // stillThere() is the pidfd's word, never the pid's alone
    void stillThere()
    {
        // Known, but no pidfd: can't be told, so no
        zirah::BusCaller c;
        c.uid = uint(::getuid());
        c.pid = uint(::getpid());
        QVERIFY(c.known());
        QVERIFY(!c.stillThere());
        // This process's own pidfd: yes for its pid, no for any other
        const int fd = int(::syscall(SYS_pidfd_open, ::getpid(), 0));
        if (fd < 0) QSKIP("no pidfd_open here");
        c.pidfd = QDBusUnixFileDescriptor(fd);   // (a copy of it)
        ::close(fd);
        QVERIFY(c.stillThere());
        c.pid = uint(::getppid());
        QVERIFY(!c.stillThere());
        // A pidfd but nobody: no
        c.pid = 0;
        QVERIFY(!c.stillThere());
    }
};

QTEST_GUILESS_MAIN(BusCallerTest)
#include "tst_buscaller.moc"
