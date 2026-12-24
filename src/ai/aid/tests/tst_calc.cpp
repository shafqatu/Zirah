// Ask Professor's Calculator (aid/calculator.*): the sums read from a model's
// tool call, what goes back to it, and the client against a real
// zirah-calculator --mcp behind a socket (as zirah-ai-calculator.socket
// does it), when ZIRAH_CALCULATOR names one.
#include "calculator.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class TestCalc : public QObject
{
    Q_OBJECT
private slots:
    void sums_data()
    {
        QTest::addColumn<QString>("arguments");
        QTest::addColumn<QStringList>("sums");
        QTest::newRow("as asked") << QString::fromUtf8("{\"expressions\": [\"1284.40 * 17.5%\", \"1284.40 + 224.77\"]}") << QStringList{"1284.40 * 17.5%", "1284.40 + 224.77"};
        QTest::newRow("one string") << QString::fromUtf8("{\"expressions\": \"2 + 2\"}") << QStringList{"2 + 2"};
        QTest::newRow("lines in one") << QString::fromUtf8("{\"expressions\": \"a = 3\\na * 4\"}") << QStringList{"a = 3", "a * 4"};
        QTest::newRow("other key") << QString::fromUtf8("{\"expression\": \"sqrt(2)\"}") << QStringList{"sqrt(2)"};
        QTest::newRow("a number") << QString::fromUtf8("{\"expressions\": [12]}") << QStringList{"12"};
        QTest::newRow("bare list") << QString::fromUtf8("[\"1+1\", \"2+2\"]") << QStringList{"1+1", "2+2"};
        QTest::newRow("plain text") << "3 ft to cm" << QStringList{"3 ft to cm"};
        QTest::newRow("broken json") << QString::fromUtf8("{\"expressions\": [\"1+") << QStringList{};
        QTest::newRow("nothing") << "" << QStringList{};
        QTest::newRow("controls") << "{\"expressions\": [\"1\\u0007+\\u001b2\"]}" << QStringList{"1 + 2"};
    }
    void sums()
    {
        QFETCH(QString, arguments);
        QFETCH(QStringList, sums);
        QCOMPARE(aicalc::sumsOf(arguments), sums);
    }

    void sumsAreCapped()
    {
        QJsonArray many;
        for (int i = 0; i < 40; ++i) many.append(QString(500, u'1'));
        const QStringList s = aicalc::sumsOf(QString::fromUtf8(QJsonDocument(QJsonObject{{"expressions", many}}).toJson()));
        QCOMPARE(s.size(), aicalc::kSumsMost);
        QCOMPARE(s.first().size(), aicalc::kSumChars);
    }

    void message()
    {
        const QJsonArray lines{QJsonObject{{"sum", "2 + 2"}, {"answer", "4"}}, QJsonObject{{"sum", "1/0"}, {"error", "Can't divide by zero"}}};
        QCOMPARE(aicalc::toolMessage(lines), QStringLiteral("2 + 2 = 4\n1/0: the Calculator couldn't work this out (Can't divide by zero)"));
    }

    void toolOffered()
    {
        const QJsonObject t = aicalc::tool();
        QCOMPARE(t.value("type").toString(), QStringLiteral("function"));
        QCOMPARE(t.value("function").toObject().value("name").toString(), QStringLiteral("calculate"));
    }

    void noCalculator()
    {
        aicalc::Client c(QStringLiteral("/nonexistent/zirah-ai-calculator.sock"));
        bool called = false;
        QString why;
        c.calculate({"1+1"}, [&](const QJsonArray &lines, const QString &w) {
            called = true;
            QVERIFY(lines.isEmpty());
            why = w;
        });
        QTRY_VERIFY(called);
        QVERIFY(!why.isEmpty());
    }

    // The real one: each connection runs zirah-calculator --mcp on it
    void realCalculator()
    {
        const QString exe = qEnvironmentVariable("ZIRAH_CALCULATOR");
        if (exe.isEmpty()) QSKIP("ZIRAH_CALCULATOR isn't set");
        QTemporaryDir dir;
        QLocalServer server;
        QVERIFY(server.listen(dir.filePath("calc.sock")));
        QProcess proc;
        connect(&server, &QLocalServer::newConnection, this, [&] {
            QLocalSocket *s = server.nextPendingConnection();
            proc.setProgram(exe);
            proc.setArguments({"--mcp"});
            proc.setProcessChannelMode(QProcess::ForwardedErrorChannel);
            connect(s, &QLocalSocket::readyRead, &proc, [s, &proc] { proc.write(s->readAll()); });
            connect(&proc, &QProcess::readyReadStandardOutput, s, [s, &proc] { s->write(proc.readAllStandardOutput()); });
            connect(s, &QLocalSocket::disconnected, &proc, [&proc] { proc.closeWriteChannel(); });
            proc.start();
        });
        aicalc::Client c(dir.filePath("calc.sock"));
        QJsonArray got;
        QString why;
        bool called = false;
        c.calculate({"price = 1284.40", "price * 17.5%", "5 ft 11 in to cm", "1/0"}, [&](const QJsonArray &lines, const QString &w) {
            called = true;
            got = lines;
            why = w;
        });
        QTRY_VERIFY_WITH_TIMEOUT(called, 20000);
        QVERIFY2(why.isEmpty(), qPrintable(why));
        qInfo().noquote() << aicalc::toolMessage(got);
        QCOMPARE(got.size(), 4);
        QCOMPARE(got.at(1).toObject().value("sum").toString(), QStringLiteral("price * 17.5%"));
        QVERIFY(got.at(1).toObject().value("answer").toString().contains(QStringLiteral("224.77")));
        QVERIFY(got.at(3).toObject().contains("error"));
        proc.waitForFinished(5000);
    }
};

QTEST_GUILESS_MAIN(TestCalc)
#include "tst_calc.moc"
