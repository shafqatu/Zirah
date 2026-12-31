// The finger broker (fingerbroker.h) going away while programs are still
// connected to its socket, as when the security service stops: none of their
// handlers may run against what's gone. (31 Dec 2026: a connection still open
// said "disconnected" into the broker's freed table of connections; the
// service's SIGSEGV when stopped. Run under the memory checker by
// make asan-check, which reports such a read even where it doesn't crash.)
#include "../fingerbroker.h"

#include <QLocalSocket>
#include <QTemporaryDir>
#include <QTest>

namespace fingertests {
QString socketPath();
void setFolder(const QString &dir);
}

class TestFingerBroker : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;

    FingerBroker *started()
    {
        auto *b = new FingerBroker([] { return QStringLiteral("standard"); }, [] { return false; });
        if (!b->start()) {
            delete b;
            return nullptr;
        }
        return b;
    }

    // A client of the broker's socket, connected and taken by the broker
    QLocalSocket *connected()
    {
        auto *s = new QLocalSocket;
        s->connectToServer(fingertests::socketPath());
        if (!s->waitForConnected(3000)) return s;
        // (the broker takes it in its own event)
        QTest::qWait(100);
        return s;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        fingertests::setFolder(m_dir.path());
    }

    void goneWithConnectionsOpen()
    {
        FingerBroker *b = started();
        QVERIFY(b);
        QList<QLocalSocket *> clients;
        for (int i = 0; i < 3; ++i) {
            clients << connected();
            QCOMPARE(clients.last()->state(), QLocalSocket::ConnectedState);
        }
        // One that hung up just before: its socket waits for deleteLater
        clients.first()->disconnectFromServer();
        QTest::qWait(50);
        delete b;
        // The clients see the broker's end close
        for (QLocalSocket *c : std::as_const(clients)) {
            if (c->state() != QLocalSocket::UnconnectedState) QTRY_COMPARE_WITH_TIMEOUT(c->state(), QLocalSocket::UnconnectedState, 3000);
        }
        qDeleteAll(clients);
    }

    void goneWithANewConnectionWaiting()
    {
        // A connection the broker hasn't taken in yet (its newConnection not run)
        FingerBroker *b = started();
        QVERIFY(b);
        QLocalSocket c;
        c.connectToServer(fingertests::socketPath());
        QVERIFY(c.waitForConnected(3000));
        delete b;
        QTRY_COMPARE_WITH_TIMEOUT(c.state(), QLocalSocket::UnconnectedState, 3000);
    }

    void startsAgainAfter()
    {
        // As the service stopped and started again: the socket's folder is
        // taken over by the next one
        for (int i = 0; i < 5; ++i) {
            FingerBroker *b = started();
            QVERIFY(b);
            QLocalSocket *c = connected();
            QCOMPARE(c->state(), QLocalSocket::ConnectedState);
            delete b;
            delete c;
        }
    }
};

QTEST_GUILESS_MAIN(TestFingerBroker)
#include "tst_fingerbroker.moc"
