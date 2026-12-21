// Zirah Clocks' tests: the arithmetic (repeat days, one-offs, a skipped day,
// summer time's gap and repeated hour), and the agent and the wake helper
// end to end over their sockets, in a folder of their own.
//
//   ninja zirah-clocks-tests zirah-clocks-agent zirah-wake-helper && ./clocks/zirah-clocks-tests
#include "clockscore.h"
#include "clocksclient.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

#include <cstdlib>
#include <ctime>
#include <unistd.h>

using namespace clocks;

class ClocksTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    QProcess m_agent;
    QString m_bin;

    QDateTime oslo(int y, int mo, int d, int h, int mi) { return QDateTime(QDate(y, mo, d), QTime(h, mi), QTimeZone::LocalTime); }

    QJsonObject askWake(const QJsonObject &req)
    {
        QLocalSocket s;
        s.connectToServer(m_dir.filePath("wake.sock"));
        if (!s.waitForConnected(2000)) return {{"error", "no helper"}};
        s.write(QJsonDocument(req).toJson(QJsonDocument::Compact) + '\n');
        QByteArray buf;
        while (!buf.contains('\n') && s.waitForReadyRead(3000)) buf += s.readAll();
        return QJsonDocument::fromJson(buf.left(buf.indexOf('\n'))).object();
    }

  private slots:
    void initTestCase()
    {
        qputenv("TZ", "Europe/Oslo");
        tzset();
        QVERIFY(m_dir.isValid());
        m_bin = QCoreApplication::applicationDirPath();
    }

    void repeatDays()
    {
        Alarm a;
        a.hour = 7; a.minute = 0; a.days = {1, 2, 3, 4, 5};
        // Sunday 6 Dec 2026, 21:35 → Monday 07:00
        QCOMPARE(nextRing(a, oslo(2026, 12, 6, 21, 35)), oslo(2026, 12, 7, 7, 0));
        // Friday after 07:00 → Monday
        QCOMPARE(nextRing(a, oslo(2026, 12, 11, 7, 0)), oslo(2026, 12, 14, 7, 0));
        a.skip = "2026-12-07";
        QCOMPARE(nextRing(a, oslo(2026, 12, 6, 21, 35)), oslo(2026, 12, 8, 7, 0));
        a.on = false;
        QVERIFY(!nextRing(a, oslo(2026, 12, 6, 21, 35)).isValid());
        QCOMPARE(daysWords({1, 2, 3, 4, 5}), QStringLiteral("Weekdays"));
        QCOMPARE(daysWords({2, 4}), QStringLiteral("Tue and Thu"));
        QCOMPARE(daysWords({}), QStringLiteral("Once"));
    }

    void once()
    {
        Alarm a;
        a.hour = 6; a.minute = 45;
        a.date = onceDate(6, 45, oslo(2026, 12, 6, 21, 35));
        QCOMPARE(a.date, QStringLiteral("2026-12-07"));
        QCOMPARE(nextRing(a, oslo(2026, 12, 6, 21, 35)), oslo(2026, 12, 7, 6, 45));
        QVERIFY(!nextRing(a, oslo(2026, 12, 7, 6, 45)).isValid());   // rung: no more
        QCOMPARE(onceDate(23, 0, oslo(2026, 12, 6, 21, 35)), QStringLiteral("2026-12-06"));
    }

    void summerTime()
    {
        // 29 March 2026: Oslo's clocks go 02:00 → 03:00. An alarm at 02:30 rings at 03:00.
        const QDateTime gap = atLocal(QDate(2026, 3, 29), 2, 30);
        QCOMPARE(gap.time(), QTime(3, 0));
        QCOMPARE(gap.date(), QDate(2026, 3, 29));
        // 25 October 2026: 03:00 → 02:00, so 02:30 happens twice; it rings at the first
        const QDateTime fold = atLocal(QDate(2026, 10, 25), 2, 30);
        QCOMPARE(fold.time(), QTime(2, 30));
        QCOMPARE(fold.offsetFromUtc(), 7200);   // still summer time
        Alarm a;
        a.hour = 2; a.minute = 30; a.days = {7};
        QCOMPARE(nextRing(a, fold), atLocal(QDate(2026, 11, 1), 2, 30));   // not again an hour later
    }

    void sounds()
    {
        QCOMPARE(zirahSounds().size(), 5);
        QCOMPARE(soundName("steel-chime"), QStringLiteral("Steel chime"));
        qputenv("ZIRAH_CLOCKS_SOUNDS", QFile::encodeName(QFINDTESTDATA("../sounds")));
        QVERIFY(soundFile("beacon").endsWith("beacon.oga"));
        QVERIFY(soundFile("file:/nowhere/song.ogg").endsWith("harbour-bell.oga"));   // a song that's gone: the default
    }

    void agent()
    {
        qputenv("ZIRAH_CLOCKS_SOCKET", QFile::encodeName(m_dir.filePath("clocks.sock")));
        qputenv("ZIRAH_WAKE_SOCKET", QFile::encodeName(m_dir.filePath("wake.sock")));
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("HOME", m_dir.filePath("home"));
        env.insert("XDG_DATA_HOME", m_dir.filePath("home/.local/share"));
        env.insert("PATH", "/nonexistent");   // no pw-play, no wpctl: rings silently
        m_agent.setProcessEnvironment(env);
        m_agent.setProcessChannelMode(QProcess::ForwardedChannels);
        m_agent.start(m_bin + "/zirah-clocks-agent");
        QVERIFY(m_agent.waitForStarted());

        ClocksClient c;
        QSignalSpy connected(&c, &ClocksClient::connectedChanged);
        QTRY_VERIFY_WITH_TIMEOUT(c.connected(), 5000);
        QTRY_VERIFY(c.state().contains("timers"));
        QCOMPARE(c.state().value("timers").toList().size(), 3);   // the three to start with

        // A timer of 2 seconds rings, "+1 min" sends it on, Stop ends it
        QString timerId;
        c.ask("saveTimer", QJsonObject{{"timer", QJsonObject{{"name", "Pasta"}, {"seconds", 2}}}, {"start", true}},
              [&timerId](const QJsonObject &r) { timerId = r.value("timerId").toString(); });
        QTRY_VERIFY(!timerId.isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(c.state().value("ringing").toList().size(), 1, 6000);
        const QVariantMap ring = c.state().value("ringing").toList().first().toMap();
        QCOMPARE(ring.value("kind").toString(), QStringLiteral("timer"));
        QCOMPARE(ring.value("name").toString(), QStringLiteral("Pasta"));
        c.send("timer", {{"timerId", timerId}, {"action", "add"}, {"seconds", 60}});
        QTRY_COMPARE(c.state().value("ringing").toList().size(), 0);
        c.send("timer", {{"timerId", timerId}, {"action", "stop"}});
        QTRY_VERIFY([&] { for (const QVariant &t : c.state().value("timers").toList()) if (t.toMap().value("id") == timerId) return t.toMap().value("state") == "idle"; return false; }());

        // An alarm due in a moment rings; Snooze puts it off; Stop ends it
        const QDateTime soon = QDateTime::currentDateTime().addSecs(61);
        const QJsonObject alarm{{"hour", soon.time().hour()}, {"minute", soon.time().minute()}, {"name", "Work"}, {"days", QJsonArray{1, 2, 3, 4, 5, 6, 7}}};
        QString alarmId;
        c.ask("saveAlarm", QJsonObject{{"alarm", alarm}}, [&alarmId](const QJsonObject &r) { alarmId = r.value("alarmId").toString(); });
        QTRY_VERIFY(!alarmId.isEmpty());
        QTRY_VERIFY(c.state().value("next").toMap().value("id").toString() == alarmId);
        const qint64 at = qint64(c.state().value("next").toMap().value("at").toDouble());
        QVERIFY(at > QDateTime::currentMSecsSinceEpoch());
        QTRY_COMPARE_WITH_TIMEOUT(c.state().value("ringing").toList().size(), 1, 125000);
        const QString key = c.state().value("ringing").toList().first().toMap().value("key").toString();
        QVERIFY(key.startsWith("alarm:" + alarmId));
        c.send("snooze", {{"key", key}});
        QTRY_COMPARE(c.state().value("snoozed").toList().size(), 1);
        QCOMPARE(c.state().value("next").toMap().value("snoozed").toBool(), true);
        c.send("stop", {{"key", key}});
        QTRY_COMPARE(c.state().value("snoozed").toList().size(), 0);

        // The stopwatch with laps
        c.send("stopwatch", {{"action", "start"}});
        QTest::qWait(250);
        c.send("stopwatch", {{"action", "lap"}});
        QTest::qWait(250);
        c.send("stopwatch", {{"action", "lap"}});
        c.send("stopwatch", {{"action", "pause"}});
        QTRY_COMPARE(c.state().value("stopwatch").toMap().value("state").toString(), QStringLiteral("paused"));
        QCOMPARE(c.state().value("stopwatch").toMap().value("laps").toList().size(), 2);
        QVERIFY(c.state().value("stopwatch").toMap().value("base").toDouble() >= 450);

        // World clocks keep only what makes a clock
        c.send("setWorld", {{"places", QVariantList{QVariantMap{{"id", 3117735}, {"name", "Madrid"}, {"tz", "Europe/Madrid"}, {"evil", "x"}},
                                                    QVariantMap{{"name", "No zone"}}}}});
        QTRY_COMPARE(c.state().value("world").toList().size(), 1);
        QVERIFY(!c.state().value("world").toList().first().toMap().contains("evil"));

        // Kept on disk: a new agent finds it all
        m_agent.terminate();
        m_agent.waitForFinished(3000);
        QVERIFY(QFile::exists(m_dir.filePath("home/.local/share/zirah/clocks/alarms.json")));
        m_agent.start(m_bin + "/zirah-clocks-agent");
        QVERIFY(m_agent.waitForStarted());
        ClocksClient c2;
        QTRY_VERIFY_WITH_TIMEOUT(c2.state().contains("alarms"), 6000);
        QCOMPARE(c2.state().value("alarms").toList().size(), 1);
        QCOMPARE(c2.state().value("world").toList().size(), 1);
        m_agent.terminate();
        m_agent.waitForFinished(3000);
    }

    void wakeHelper()
    {
        QProcess h;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("ZIRAH_WAKE_DRY", "1");
        env.insert("ZIRAH_WAKE_MIN_UID", "1");
        env.insert("ZIRAH_WAKE_DIR", m_dir.filePath("wake"));
        env.insert("ZIRAH_WAKE_DROPIN", m_dir.filePath("dropin/50-when.conf"));
        env.insert("ZIRAH_WAKE_SOCKET", m_dir.filePath("wake.sock"));
        h.setProcessEnvironment(env);
        h.setProcessChannelMode(QProcess::ForwardedChannels);
        h.start(m_bin + "/zirah-wake-helper", {"--listen"});
        QVERIFY(h.waitForStarted());
        QTRY_VERIFY(QFile::exists(m_dir.filePath("wake.sock")));
        const qint64 t = QDateTime::currentSecsSinceEpoch();
        // Times only: names, paths and far-off times are dropped; the earliest that wakes counts
        const QJsonObject r = askWake({{"op", "set"}, {"alarms", QJsonArray{QJsonObject{{"at", double(t + 3600)}, {"wake", false}},
                                                                             QJsonObject{{"at", double(t + 7200)}, {"wake", true}, {"sound", "../../etc/x"}, {"name", "Work"}},
                                                                             QJsonObject{{"at", double(t + 30 * 86400)}, {"wake", true}}}}});
        if (r.contains("error")) QSKIP(qPrintable("the helper says: " + r.value("error").toString() + " (no logind session here)"));
        QCOMPARE(qint64(r.value("wakeAt").toDouble()), t + 7200 - 60);
        QFile drop(m_dir.filePath("dropin/50-when.conf"));
        QVERIFY(drop.open(QIODevice::ReadOnly));
        QVERIFY(drop.readAll().contains(QDateTime::fromSecsSinceEpoch(t + 7140, QTimeZone::UTC).toString("yyyy-MM-dd HH:mm:ss").toUtf8() + " UTC"));
        QFile kept(m_dir.filePath(QStringLiteral("wake/%1.json").arg(::getuid())));
        QVERIFY(kept.open(QIODevice::ReadOnly));
        const QByteArray k = kept.readAll();
        QVERIFY(!k.contains("Work"));
        QVERIFY(!k.contains("etc"));
        QCOMPARE(QJsonDocument::fromJson(k).object().value("alarms").toArray().size(), 2);
        // Only the login screen may ask what rings for people who aren't here
        QVERIFY(askWake({{"op", "due"}}).contains("error"));
        // Nothing wakes: the drop-in goes
        askWake({{"op", "set"}, {"alarms", QJsonArray{}}});
        QVERIFY(!QFile::exists(m_dir.filePath("dropin/50-when.conf")));
        h.terminate();
        h.waitForFinished(2000);
    }
};

QTEST_GUILESS_MAIN(ClocksTest)
#include "tst_clocks.moc"
