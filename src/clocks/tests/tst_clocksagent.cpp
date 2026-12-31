// The Clocks agent (agent.h) going away while the shell, the lock screen and
// the app are still connected to its socket: none of their handlers may run
// against what's gone. (31 Dec 2026: the connections are its listening
// socket's, which C++ takes apart after its lists of connections, and one
// still open said "disconnected" into those freed lists; the finger broker's
// fault. Run under the memory checker by make asan-check, which reports such
// a read even where it doesn't crash.)
#include "agent.h"
#include "clockswire.h"

#include <QJsonObject>
#include <QLocalSocket>
#include <QTemporaryDir>
#include <QTest>

class TestClocksAgent : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;

    Agent *started()
    {
        auto *a = new Agent;
        if (!a->listen()) {
            delete a;
            return nullptr;
        }
        return a;
    }

    // A client of the agent's socket, connected and taken in by the agent
    QLocalSocket *connected()
    {
        auto *s = new QLocalSocket;
        s->connectToServer(clocks::socketPath());
        if (!s->waitForConnected(3000)) return s;
        // (the agent takes it in its own event)
        QTest::qWait(100);
        return s;
    }

    // A watcher, as the shell is: the agent keeps it in its list
    void watch(QLocalSocket *s)
    {
        s->write(clocks::frame({{"op", "watch"}, {"id", 1}}));
        s->flush();
        QTRY_VERIFY_WITH_TIMEOUT(s->bytesAvailable() > 0, 3000);
        s->readAll();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qputenv("ZIRAH_CLOCKS_SOCKET", QFile::encodeName(m_dir.filePath("clocks.sock")));
        // (no wake helper here: the agent's question to it fails at once)
        qputenv("ZIRAH_WAKE_SOCKET", QFile::encodeName(m_dir.filePath("wake.sock")));
        qputenv("XDG_DATA_HOME", QFile::encodeName(m_dir.filePath("data")));
    }

    void goneWithConnectionsOpen()
    {
        Agent *a = started();
        QVERIFY(a);
        QList<QLocalSocket *> clients;
        for (int i = 0; i < 4; ++i) {
            clients << connected();
            QCOMPARE(clients.last()->state(), QLocalSocket::ConnectedState);
        }
        watch(clients[1]);
        watch(clients[2]);
        // Half a frame: its bytes wait in the agent's buffers
        clients[3]->write(QByteArray("\0\0\0\x40{\"op\"", 9));
        clients[3]->flush();
        QTest::qWait(50);
        // One that hung up just before: its socket waits for deleteLater
        clients.first()->disconnectFromServer();
        QTest::qWait(50);
        delete a;
        // The clients see the agent's end close
        for (QLocalSocket *c : std::as_const(clients)) {
            if (c->state() != QLocalSocket::UnconnectedState) QTRY_COMPARE_WITH_TIMEOUT(c->state(), QLocalSocket::UnconnectedState, 3000);
        }
        qDeleteAll(clients);
    }

    void goneWithANewConnectionWaiting()
    {
        // A connection the agent hasn't taken in yet (its newConnection not run)
        Agent *a = started();
        QVERIFY(a);
        QLocalSocket c;
        c.connectToServer(clocks::socketPath());
        QVERIFY(c.waitForConnected(3000));
        delete a;
        QTRY_COMPARE_WITH_TIMEOUT(c.state(), QLocalSocket::UnconnectedState, 3000);
    }

    void startsAgainAfter()
    {
        // As the session's agent stops and starts again: the socket is
        // taken over by the next one
        for (int i = 0; i < 5; ++i) {
            Agent *a = started();
            QVERIFY(a);
            QLocalSocket *c = connected();
            QCOMPARE(c->state(), QLocalSocket::ConnectedState);
            watch(c);
            delete a;
            delete c;
        }
    }
};

QTEST_GUILESS_MAIN(TestClocksAgent)
#include "tst_clocksagent.moc"
