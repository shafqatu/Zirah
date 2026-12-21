// Zirah Jobs' schedules: plain words, cron and systemd text, both ways; and
// which of systemd's signals bring the window a new look, and when.
//   ninja zirah-jobs-tests && ./jobs/zirah-jobs-tests
#include "job.h"
#include "schedule.h"
#include "watch.h"

#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace jobs;

class TestSchedule : public QObject
{
    Q_OBJECT
  private slots:
    void words_data()
    {
        QTest::addColumn<QString>("typed");
        QTest::addColumn<QString>("cron");
        QTest::addColumn<QString>("calendar");
        QTest::addColumn<QString>("words");
        QTest::newRow("weekdays") << "every weekday at 9:00" << "0 9 * * 1-5" << "Mon..Fri *-*-* 09:00:00" << "Every weekday at 9:00";
        QTest::newRow("daily 3") << "every day at 3:00" << "0 3 * * *" << "*-*-* 03:00:00" << "Every day at 3:00";
        QTest::newRow("3am") << "Every day at 3am" << "0 3 * * *" << "*-*-* 03:00:00" << "Every day at 3:00";
        QTest::newRow("15 min span") << "every 15 minutes from 9:00 to 17:45 on weekdays" << "*/15 9-17 * * 1-5" << "Mon..Fri *-*-* 09..17:00/15:00"
                                     << "Every 15 minutes, 9:00 to 17:45, Monday to Friday";
        QTest::newRow("friday") << "every Friday at 16:00" << "0 16 * * 5" << "Fri *-*-* 16:00:00" << "Every Friday at 16:00";
        QTest::newRow("6 hours") << "every 6 hours" << "0 */6 * * *" << "*-*-* 00/6:00:00" << "Every 6 hours";
        QTest::newRow("hourly") << "hourly" << "0 * * * *" << "*-*-* *:00:00" << "Every hour";
        QTest::newRow("minute") << "every minute" << "* * * * *" << "*-*-* *:*:00" << "Every minute";
        QTest::newRow("first") << "the 1st of the month at 8:30" << "30 8 1 * *" << "*-*-01 08:30:00" << "At 8:30 on the 1st of every month";
        QTest::newRow("monday") << "every monday at 10am" << "0 10 * * 1" << "Mon *-*-* 10:00:00" << "Every Monday at 10:00";
        QTest::newRow("two times") << "every day at 9:00 and 17:00" << "0 9,17 * * *" << "*-*-* 09,17:00:00" << "Every day at 9:00 and 17:00";
        QTest::newRow("mwf") << "mon, wed and fri at 8:30" << "30 8 * * 1,3,5" << "Mon,Wed,Fri *-*-* 08:30:00" << "Every Monday, Wednesday and Friday at 8:30";
        QTest::newRow("weekend") << "weekends at 10:00" << "0 10 * * 6,7" << "Sat,Sun *-*-* 10:00:00" << "Every Saturday and Sunday at 10:00";
        QTest::newRow("noon") << "every weekday at noon" << "0 12 * * 1-5" << "Mon..Fri *-*-* 12:00:00" << "Every weekday at 12:00";
        QTest::newRow("9 to 5") << "every hour from 9 to 5" << "0 9-17 * * *" << "*-*-* 09..17:00:00" << "Every hour, 9:00 to 17:00";
        QTest::newRow("yearly") << "every year" << "0 0 1 1 *" << "*-01-01 00:00:00" << "At 0:00 on the 1st of January";
        QTest::newRow("half hour") << "every half hour" << "*/30 * * * *" << "*-*-* *:00/30:00" << "Every 30 minutes";
        QTest::newRow("pm span") << "every 30 minutes between 9 and 5pm" << "*/30 9-17 * * *" << "*-*-* 09..17:00/30:00" << "Every 30 minutes, 9:00 to 17:30";
    }
    void words()
    {
        QFETCH(QString, typed);
        QFETCH(QString, cron);
        QFETCH(QString, calendar);
        QFETCH(QString, words);
        const Parsed p = parseWords(typed);
        QVERIFY2(p.ok, qPrintable(p.error));
        QCOMPARE(toCron(p.schedule), cron);
        QCOMPARE(toCalendar(p.schedule).join(QStringLiteral(" | ")), calendar);
        QCOMPARE(toWords(p.schedule), words);
        // and back from cron and from systemd
        const Parsed c = parseCron(cron);
        QVERIFY2(c.ok, qPrintable(c.error));
        QCOMPARE(toWords(c.schedule), words);
        const Parsed s = parseCalendar(calendar);
        QVERIFY(s.ok && !s.schedule.isRaw());
        QCOMPARE(toWords(s.schedule), words);
    }

    void startupAndLogin()
    {
        QCOMPARE(parseWords(QStringLiteral("after start-up")).schedule.kind, Schedule::Startup);
        QCOMPARE(parseWords(QStringLiteral("at boot")).schedule.kind, Schedule::Startup);
        QCOMPARE(parseWords(QStringLiteral("when I log in")).schedule.kind, Schedule::Login);
        QCOMPARE(parseCron(QStringLiteral("@reboot")).schedule.kind, Schedule::Startup);
        QCOMPARE(toCron(parseWords(QStringLiteral("when I log in")).schedule), QString());
        QCOMPARE(toWords(parseWords(QStringLiteral("after startup")).schedule), QStringLiteral("After start-up"));
    }

    void eitherDay()
    {
        // cron's trap: the 1st OR a Monday
        const Parsed p = parseCron(QStringLiteral("0 9 1 * 1"));
        QVERIFY(p.ok);
        QVERIFY(p.schedule.eitherDay());
        QVERIFY(!p.note.isEmpty());
        QCOMPARE(toCalendar(p.schedule), (QStringList{"*-*-01 09:00:00", "Mon *-*-* 09:00:00"}));
        QCOMPARE(toWords(p.schedule), QStringLiteral("At 9:00 on the 1st of each month, and every Monday"));
        // and the two lines read back as one schedule
        const Parsed back = parseCalendar(QStringLiteral("*-*-01 09:00:00\nMon *-*-* 09:00:00"));
        QVERIFY(back.ok && !back.schedule.isRaw());
        QCOMPARE(toCron(back.schedule), QStringLiteral("0 9 1 * 1"));
        // A field starting with * makes both needed (vixie cron)
        const Parsed both = parseCron(QStringLiteral("0 9 */2 * 1"));
        QVERIFY(both.ok && both.schedule.bothDays);
        QCOMPARE(toCalendar(both.schedule).size(), 1);
    }

    void cronForms()
    {
        QCOMPARE(toCron(parseCron(QStringLiteral("@daily")).schedule), QStringLiteral("0 0 * * *"));
        QCOMPARE(toCron(parseCron(QStringLiteral("@weekly")).schedule), QStringLiteral("0 0 * * 0"));
        QCOMPARE(toCron(parseCron(QStringLiteral("0 22 * * mon-fri")).schedule), QStringLiteral("0 22 * * 1-5"));
        QCOMPARE(toCron(parseCron(QStringLiteral("0 0 * jan,jul sun")).schedule), QStringLiteral("0 0 * 1,7 0"));
        QCOMPARE(toCron(parseCron(QStringLiteral("5/15 * * * *")).schedule), QStringLiteral("5-59/15 * * * *"));
        QCOMPARE(toCron(parseCron(QStringLiteral("0 0 * * 7")).schedule), QStringLiteral("0 0 * * 0"));
        QVERIFY(!parseCron(QStringLiteral("0 25 * * *")).ok);
        QVERIFY(!parseCron(QStringLiteral("0 9 * *")).ok);
        QVERIFY(!parseCron(QStringLiteral("@sometimes")).ok);
        QString cmd;
        const Parsed l = parseCronLine(QStringLiteral("*/10 * * * * ~/bin/check-site.sh --quiet"), &cmd);
        QVERIFY(l.ok);
        QCOMPARE(cmd, QStringLiteral("~/bin/check-site.sh --quiet"));
        const Parsed r = parseCronLine(QStringLiteral("@reboot ~/bin/start-sync.sh"), &cmd);
        QVERIFY(r.ok && r.schedule.kind == Schedule::Startup);
        QCOMPARE(cmd, QStringLiteral("~/bin/start-sync.sh"));
    }

    void wordsErrors()
    {
        QVERIFY(!parseWords(QStringLiteral("every monday")).ok);              // needs a time
        QVERIFY(!parseWords(QStringLiteral("whenever it rains")).ok);
        QVERIFY(!parseWords(QStringLiteral("every 15 minutes at 9:00")).ok);
        QVERIFY(!parseWords(QStringLiteral("at 9:15 and 17:45")).ok);         // two jobs
        QVERIFY(!parseWords(QStringLiteral("the last day of the month at 9")).ok);
        QVERIFY(!parseWords(QString()).ok);
    }

    void rawCalendar()
    {
        const Parsed p = parseCalendar(QStringLiteral("*-*~01 09:00:00"));
        QVERIFY(p.ok && p.schedule.isRaw());
        QCOMPARE(toCalendar(p.schedule), QStringList{"*-*~01 09:00:00"});
        QCOMPARE(toCron(p.schedule), QString());
    }

    void nextRuns_()
    {
        const QDateTime fri(QDate(2026, 12, 4), QTime(16, 40));   // Friday
        const Schedule weekdays = parseWords(QStringLiteral("every weekday at 9:00")).schedule;
        const QList<QDateTime> n = nextRuns(weekdays, fri, 3);
        QCOMPARE(n.size(), 3);
        QCOMPARE(n[0], QDateTime(QDate(2026, 12, 7), QTime(9, 0)));
        QCOMPARE(n[2], QDateTime(QDate(2026, 12, 9), QTime(9, 0)));
        const Schedule site = parseCron(QStringLiteral("*/15 9-17 * * 1-5")).schedule;
        const QList<QDateTime> s = nextRuns(site, fri, 6);
        QCOMPARE(s[0].time(), QTime(16, 45));
        QCOMPARE(s[4].time(), QTime(17, 45));
        QCOMPARE(s[5], QDateTime(QDate(2026, 12, 7), QTime(9, 0)));
        const Schedule either = parseCron(QStringLiteral("0 9 1 * 1")).schedule;
        const QList<QDateTime> e = nextRuns(either, fri, 5);
        QCOMPARE(e[0].date(), QDate(2026, 12, 7));
        QCOMPARE(e[4].date(), QDate(2027, 1, 1));
        const Schedule leap = parseCron(QStringLiteral("0 0 29 2 *")).schedule;
        QCOMPARE(nextRuns(leap, fri, 1).value(0).date(), QDate(2028, 2, 29));
        QCOMPARE(runsBetween(site, fri, fri.addDays(1)).size(), 5);
    }

    // systemd itself reads every calendar line the words make
    void systemdAgrees()
    {
        if (QStandardPaths::findExecutable(QStringLiteral("systemd-analyze")).isEmpty()) QSKIP("no systemd-analyze");
        const QStringList typed{"every weekday at 9:00", "every 15 minutes from 9:00 to 17:45 on weekdays", "every 6 hours", "every minute", "hourly",
                                "the 1st and 15th at 8:30", "every year", "mon, wed and fri at 8:30", "weekends at 10:00", "every 7 minutes", "every 5 hours from 8:00 to 20:00"};
        for (const QString &t : typed) {
            const Parsed p = parseWords(t);
            QVERIFY2(p.ok, qPrintable(t + QStringLiteral(": ") + p.error));
            for (const QString &line : toCalendar(p.schedule)) {
                QProcess sa;
                sa.start(QStringLiteral("systemd-analyze"), {QStringLiteral("calendar"), line});
                QVERIFY(sa.waitForFinished(10000));
                QVERIFY2(sa.exitCode() == 0, qPrintable(line + QStringLiteral(": ") + QString::fromUtf8(sa.readAllStandardError())));
            }
        }
    }

    void jobFiles()
    {
        QTemporaryDir home;
        qputenv("XDG_CONFIG_HOME", home.filePath(QStringLiteral("config")).toUtf8());
        qputenv("XDG_STATE_HOME", home.filePath(QStringLiteral("state")).toUtf8());
        Job j;
        j.name = QStringLiteral("Back up 100% of Projects");
        j.id = makeId(j.name, {});
        QCOMPARE(j.id, QStringLiteral("back-up-100-of-projects"));
        QCOMPARE(makeId(j.name, {j.id}), QStringLiteral("back-up-100-of-projects-2"));
        j.command = QStringLiteral("rsync -a ~/Projects/ nas.example.com:alex/");
        j.schedule = parseCron(QStringLiteral("0 9 1 * 1")).schedule;
        QString err;
        QVERIFY2(writeJob(j, &err), qPrintable(err));
        const QString timer = timerText(j);
        QVERIFY(timer.contains(QStringLiteral("OnCalendar=*-*-01 09:00:00\nOnCalendar=Mon *-*-* 09:00:00\n")));
        QVERIFY(timer.contains(QStringLiteral("Persistent=true")));
        QVERIFY(serviceText(j).contains(QStringLiteral("Description=Zirah job: Back up 100%% of Projects")));
        QVERIFY(serviceText(j).contains(QStringLiteral("ExecStart=/usr/libexec/zirah-job-run back-up-100-of-projects")));
        Job back;
        QVERIFY(loadJob(j.id, false, &back));
        QCOMPARE(back.schedule, j.schedule);
        QCOMPARE(back.command, j.command);
        Run r;
        r.start = 1000; r.end = 5000; r.result = QStringLiteral("failed"); r.code = 12;
        r.tail = {QStringLiteral("ssh: connect to host nas.example.com port 22: Connection refused")};
        QVERIFY(appendRun(j.id, false, r));
        const QList<Run> h = readHistory(j.id, false);
        QCOMPARE(h.size(), 1);
        QCOMPARE(h.first().code, 12);
        const QVariantMap e = explain(h.first(), j);
        QCOMPARE(e.value("title").toString(), QStringLiteral("The connection was refused"));
        QVERIFY(e.value("text").toString().startsWith(QStringLiteral("nas.example.com")));
        removeJobFiles(j.id, false);
        QVERIFY(!loadJob(j.id, false, &back));
    }

    // curl's own wordings (curl 8 on Debian 13, and the older "Couldn't")
    void explainCurl_data()
    {
        QTest::addColumn<int>("code");
        QTest::addColumn<QString>("line");
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("textStart");
        QTest::newRow("connect") << 7 << QStringLiteral("curl: (7) Failed to connect to 127.0.0.1 port 9 after 0 ms: Could not connect to server")
                                 << QStringLiteral("It couldn’t connect") << QStringLiteral("127.0.0.1 didn’t take");
        QTest::newRow("connect, older") << 7 << QStringLiteral("curl: (7) Failed to connect to backup.example.com port 443 after 2 ms: Couldn't connect to server")
                                        << QStringLiteral("It couldn’t connect") << QStringLiteral("backup.example.com didn’t take");
        QTest::newRow("resolve") << 6 << QStringLiteral("curl: (6) Could not resolve host: example.com")
                                 << QStringLiteral("An address couldn’t be found") << QStringLiteral("example.com couldn’t be looked up");
        QTest::newRow("timeout") << 28 << QStringLiteral("curl: (28) Failed to connect to example.com port 443 after 10002 ms: Timeout was reached")
                                 << QStringLiteral("The other computer didn’t answer") << QStringLiteral("example.com didn’t answer");
        QTest::newRow("http 404") << 22 << QStringLiteral("curl: (22) The requested URL returned error: 404")
                                  << QStringLiteral("The web server answered with error 404") << QStringLiteral("The page or file");
        QTest::newRow("http 503") << 22 << QStringLiteral("curl: (22) The requested URL returned error: 503")
                                  << QStringLiteral("The web server answered with error 503") << QStringLiteral("The server had trouble");
    }
    void explainCurl()
    {
        QFETCH(int, code);
        QFETCH(QString, line);
        QFETCH(QString, title);
        QFETCH(QString, textStart);
        Job j;
        j.name = QStringLiteral("Check the site");
        j.command = QStringLiteral("curl -fsS https://example.com/");
        Run r;
        r.start = 1000; r.end = 2000; r.result = QStringLiteral("failed"); r.code = code;
        r.tail = {line};
        const QVariantMap e = explain(r, j);
        QCOMPARE(e.value("title").toString(), title);
        QVERIFY2(e.value("text").toString().startsWith(textStart), qPrintable(e.value("text").toString()));
    }

    // ------------------------------------------------ systemd's signals
    void unitPaths_data()
    {
        QTest::addColumn<QString>("unit");
        QTest::addColumn<QString>("path");
        QTest::newRow("job") << "zirah-job-back-up-2.timer" << "zirah_2djob_2dback_2dup_2d2_2etimer";
        // the same one Zirah Store asks about
        QTest::newRow("store") << "zirah-store-update.timer" << "zirah_2dstore_2dupdate_2etimer";
        QTest::newRow("underscore") << "e2scrub_all.timer" << "e2scrub_5fall_2etimer";
        QTest::newRow("digit first") << "0job.service" << "_30job_2eservice";
        QTest::newRow("at") << "user@1000.service" << "user_401000_2eservice";
        QTest::newRow("empty") << "" << "_";
    }
    void unitPaths()
    {
        QFETCH(QString, unit);
        QFETCH(QString, path);
        QCOMPARE(unitPath(unit), QStringLiteral("/org/freedesktop/systemd1/unit/") + path);
    }

    void managerSignals()
    {
        Watched w;
        w.timers = {QStringLiteral("zirah-job-report.timer"), QStringLiteral("fstrim.timer"), QStringLiteral("hand-made.timer")};
        w.units = {QStringLiteral("zirah-job-report.timer"), QStringLiteral("zirah-job-report.service"), QStringLiteral("fstrim.timer"),
                   QStringLiteral("fstrim.service"), QStringLiteral("zirah-job-at-login.service")};
        // A timer coming or going changes the list; one already known coming into memory doesn't
        QVERIFY(unitSignalMatters(QStringLiteral("backup.timer"), true, w));
        QVERIFY(!unitSignalMatters(QStringLiteral("fstrim.timer"), true, w));
        QVERIFY(unitSignalMatters(QStringLiteral("fstrim.timer"), false, w));
        QVERIFY(!unitSignalMatters(QStringLiteral("backup.timer"), false, w));
        // Services load and unload whenever someone asks about one, even the list's own
        // (a "when I log in" job's service): those would answer each look with another
        QVERIFY(!unitSignalMatters(QStringLiteral("zirah-job-at-login.service"), true, w));
        QVERIFY(!unitSignalMatters(QStringLiteral("zirah-job-at-login.service"), false, w));
        QVERIFY(!unitSignalMatters(QStringLiteral("session-3.scope"), true, w));
        // Starting and stopping: the list's units, any timer, any job (one made a moment ago)
        QVERIFY(jobSignalMatters(QStringLiteral("fstrim.service"), w));
        QVERIFY(jobSignalMatters(QStringLiteral("zirah-job-at-login.service"), w));
        QVERIFY(jobSignalMatters(QStringLiteral("zirah-job-made-just-now.service"), w));
        QVERIFY(jobSignalMatters(QStringLiteral("new-one.timer"), w));
        QVERIFY(!jobSignalMatters(QStringLiteral("user@1000.service"), w));
        QVERIFY(!jobSignalMatters(QStringLiteral("libpod-0123abcd.scope"), w));
        QVERIFY(!jobSignalMatters(QStringLiteral("systemd-hostnamed.service"), w));
    }

    void unitProperties()
    {
        UnitStates st;
        const QString svc = unitPath(QStringLiteral("apt-daily.service")), tmr = unitPath(QStringLiteral("apt-daily.timer"));
        const QString unitIf = QStringLiteral("org.freedesktop.systemd1.Unit"), svcIf = QStringLiteral("org.freedesktop.systemd1.Service"),
                      tmrIf = QStringLiteral("org.freedesktop.systemd1.Timer");
        // systemd sends every property of the interface each time
        QVariantMap u{{"ActiveState", "active"}, {"SubState", "running"}, {"LoadState", "loaded"}, {"ActiveEnterTimestamp", qulonglong(1)}};
        QVERIFY(st.changed(svc, unitIf, u, {}));         // first heard: look
        QVERIFY(!st.changed(svc, unitIf, u, {}));        // the same again: don't
        u.insert("ActiveEnterTimestamp", qulonglong(2));  // not shown
        QVERIFY(!st.changed(svc, unitIf, u, {}));
        QVariantMap s{{"Result", "success"}, {"ExecMainStatus", 0}, {"ExecMainCode", 0}, {"StatusText", "Downloading 1 of 9"}};
        QVERIFY(st.changed(svc, svcIf, s, {}));
        s.insert("StatusText", "Downloading 2 of 9");     // a status line only
        QVERIFY(!st.changed(svc, svcIf, s, {}));
        u.insert("ActiveState", "deactivating");
        QVERIFY(st.changed(svc, unitIf, u, {}));
        s.insert("Result", "exit-code");
        s.insert("ExecMainStatus", 1);
        QVERIFY(st.changed(svc, svcIf, s, {}));
        // An invalidated one: its value isn't sent, so look
        QVERIFY(st.changed(svc, svcIf, {}, {QStringLiteral("Result")}));
        QVERIFY(!st.changed(svc, svcIf, {}, {QStringLiteral("StatusText")}));
        // A timer moving on
        QVariantMap t{{"NextElapseUSecRealtime", qulonglong(1796821200000000)}, {"LastTriggerUSec", qulonglong(1796778000000000)}, {"Result", "success"}};
        QVERIFY(st.changed(tmr, tmrIf, t, {}));
        QVERIFY(!st.changed(tmr, tmrIf, t, {}));
        t.insert("NextElapseUSecRealtime", qulonglong(1796864400000000));
        QVERIFY(st.changed(tmr, tmrIf, t, {}));
        // Each unit on its own; other interfaces aren't shown
        QVERIFY(st.changed(unitPath(QStringLiteral("man-db.service")), unitIf, u, {}));
        QVERIFY(!st.changed(svc, QStringLiteral("org.freedesktop.systemd1.Socket"), {{"NConnections", 3u}}, {}));
        // Forgotten (no longer in the list), then heard again: look
        st.forget(svc);
        QVERIFY(st.changed(svc, unitIf, u, {}));
    }

    // The looks a run of signals brings, as the app's timer makes them
    static QList<qint64> looks(const QList<qint64> &signalTimes)
    {
        QList<qint64> out;
        qint64 first = -1, at = -1;
        for (const qint64 t : signalTimes) {
            if (at >= 0 && t >= at) { out << at; first = -1; at = -1; }
            if (first < 0) first = t;
            at = lookAt(first, t);
        }
        if (at >= 0) out << at;
        return out;
    }
    void oneLookPerBurst()
    {
        QCOMPARE(lookAt(1000, 1000), qint64(1150));
        QCOMPARE(lookAt(1000, 1100), qint64(1250));
        QCOMPARE(lookAt(1000, 1950), qint64(2000));   // never later than a second after the first
        // A save: reload, enable, restart, the timer's and the service's changes
        QCOMPARE(looks({0, 20, 35, 60, 90, 140}), (QList<qint64>{290}));
        // Two runs a while apart
        QCOMPARE(looks({0, 30, 5000, 5010}), (QList<qint64>{180, 5160}));
        // Signals all the time (a job that runs every second): a look each second, not each signal
        QList<qint64> busy;
        for (qint64 t = 0; t <= 2500; t += 100) busy << t;
        QCOMPARE(looks(busy), (QList<qint64>{1000, 2000, 2650}));
    }
};

QTEST_GUILESS_MAIN(TestSchedule)
#include "tst_schedule.moc"
