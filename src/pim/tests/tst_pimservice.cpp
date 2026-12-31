// The calendars and contacts service (service.h) going away while Calendar,
// Contacts and Mail are still connected to its two sockets: none of their
// handlers may run against what's gone. (31 Dec 2026: the connections are
// its listening sockets', which C++ takes apart after the service freed its
// clients, and one still open said "disconnected", read its freed client and
// freed it again; the finger broker's fault. Run under the memory checker by
// make asan-check, which reports such a read even where it doesn't crash.)
#include "service.h"
#include "wire.h"

#include <QJsonObject>
#include <QLocalSocket>
#include <QTemporaryDir>
#include <QTest>

class TestPimService : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;

    PimService *started()
    {
        auto *p = new PimService;
        QString error;
        if (!p->start(&error)) {
            qWarning("not started: %s", qPrintable(error));
            delete p;
            return nullptr;
        }
        return p;
    }

    // A client of one of its sockets, connected and taken in by the service
    QLocalSocket *connected(const QString &path)
    {
        auto *s = new QLocalSocket;
        s->connectToServer(path);
        if (!s->waitForConnected(3000)) return s;
        // (the service takes it in its own event)
        QTest::qWait(100);
        return s;
    }

    // An app that asked something and got its answer: the service knows it
    void ask(QLocalSocket *s, const QJsonObject &question)
    {
        s->write(pim::frame(question));
        s->flush();
        QTRY_VERIFY_WITH_TIMEOUT(s->bytesAvailable() > 0, 3000);
        s->readAll();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qputenv("ZIRAH_PIM_DB", QFile::encodeName(m_dir.filePath("pim.sqlite")));
        qputenv("ZIRAH_PIM_SOCKET", QFile::encodeName(m_dir.filePath("run/socket")));
        qputenv("ZIRAH_PIM_MAIL_SOCKET", QFile::encodeName(m_dir.filePath("run-mail/socket")));
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(m_dir.filePath("config")));
        qputenv("XDG_DATA_HOME", QFile::encodeName(m_dir.filePath("data")));
        // (not systemd's sockets)
        qunsetenv("LISTEN_PID");
        qunsetenv("LISTEN_FDS");
    }

    void goneWithConnectionsOpen()
    {
        PimService *p = started();
        QVERIFY(p);
        QList<QLocalSocket *> clients;
        for (int i = 0; i < 3; ++i) {
            clients << connected(pim::socketPath());
            QCOMPARE(clients.last()->state(), QLocalSocket::ConnectedState);
        }
        clients << connected(pim::mailSocketPath());
        QCOMPARE(clients.last()->state(), QLocalSocket::ConnectedState);
        ask(clients[1], {{"op", "watch"}, {"id", 1}});
        ask(clients[2], {{"op", "hello"}, {"id", 2}});
        ask(clients[3], {{"op", "complete"}, {"text", "a"}, {"id", 3}});
        // One that hung up just before: its socket waits for deleteLater
        clients.first()->disconnectFromServer();
        QTest::qWait(50);
        delete p;
        // The apps see the service's end close
        for (QLocalSocket *c : std::as_const(clients)) {
            if (c->state() != QLocalSocket::UnconnectedState) QTRY_COMPARE_WITH_TIMEOUT(c->state(), QLocalSocket::UnconnectedState, 3000);
        }
        qDeleteAll(clients);
    }

    void goneWithANewConnectionWaiting()
    {
        // Connections the service hasn't taken in yet (its newConnection not run)
        PimService *p = started();
        QVERIFY(p);
        QLocalSocket c, m;
        c.connectToServer(pim::socketPath());
        m.connectToServer(pim::mailSocketPath());
        QVERIFY(c.waitForConnected(3000));
        QVERIFY(m.waitForConnected(3000));
        delete p;
        QTRY_COMPARE_WITH_TIMEOUT(c.state(), QLocalSocket::UnconnectedState, 3000);
        QTRY_COMPARE_WITH_TIMEOUT(m.state(), QLocalSocket::UnconnectedState, 3000);
    }

    void startsAgainAfter()
    {
        // As the service stops and its socket starts it again: the sockets
        // are taken over by the next one
        for (int i = 0; i < 5; ++i) {
            PimService *p = started();
            QVERIFY(p);
            QLocalSocket *c = connected(pim::socketPath());
            QCOMPARE(c->state(), QLocalSocket::ConnectedState);
            ask(c, {{"op", "watch"}, {"id", 1}});
            delete p;
            delete c;
        }
    }
};

QTEST_GUILESS_MAIN(TestPimService)
#include "tst_pimservice.moc"
