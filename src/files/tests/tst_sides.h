#pragma once
// Side by side: what each file is next to the other side's, where each side is
// (a server's folders, a drive, home), and files that weren't sent being
// there to choose again.
#include "fileops.h"
#include "folder.h"
#include "foldercompare.h"
#include "jobs.h"
#include "netmounts.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

class TestSides : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_home;
    QString a, b;
    const QDateTime day = QDateTime(QDate(2026, 12, 1), QTime(10, 0));

    static void put(const QString &path, const QByteArray &text, const QDateTime &when)
    {
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(text);
        f.flush();
        QVERIFY(f.setFileTime(when, QFileDevice::FileModificationTime));
    }
    static QVariantMap marks(std::initializer_list<std::pair<QString, QVariant>> list) { return QVariantMap(list); }
    static bool never() { return false; }

  private slots:
    void init()
    {
        m_home = std::make_unique<QTemporaryDir>(QDir::homePath() + "/s-XXXXXX");
        a = m_home->filePath("here");
        b = m_home->filePath("there");
        QVERIFY(QDir().mkpath(a) && QDir().mkpath(b));
    }
    void cleanup() { m_home.reset(); }

    void twoFiles()
    {
        using namespace compare;
        QCOMPARE(files({false, 10, 100000}, {false, 10, 100000}), Mark::Same);
        QCOMPARE(files({false, 10, 101900}, {false, 10, 100000}), Mark::Same);       // (a stick keeps 2 s)
        QCOMPARE(files({false, 10, 102100}, {false, 10, 100000}), Mark::Newer);
        QCOMPARE(files({false, 10, 100000}, {false, 10, 102100}), Mark::Older);
        QCOMPARE(files({false, 11, 100000}, {false, 10, 100000}), Mark::Different);  // the same time, and not the same
        QCOMPARE(files({true, 0, 100000}, {false, 10, 100000}), Mark::Different);
        QCOMPARE(turned(Mark::Newer), Mark::Older);
        QCOMPARE(turned(Mark::Different), Mark::Different);
    }

    void twoFolders()
    {
        using namespace compare;
        QCOMPARE(trees(a, b, never), Mark::Same);
        put(a + "/x/one", "1", day);
        QCOMPARE(trees(a, b, never), Mark::Newer);        // only here has it
        QCOMPARE(trees(b, a, never), Mark::Older);
        put(b + "/x/one", "1", day);
        QCOMPARE(trees(a, b, never), Mark::Same);
        put(b + "/x/y/.two", "2", day);                   // a hidden one counts: it's copied too
        QCOMPARE(trees(a, b, never), Mark::Older);
        put(a + "/x/one", "1!", day.addDays(1));
        QCOMPARE(trees(a, b, never), Mark::Different);    // both have something
    }

    void aFolderThatIsTooMuchIsNotMarked()
    {
        using namespace compare;
        for (int i = 0; i < 30; ++i)
            for (const QString &d : {a, b}) put(d + QString("/%1/f").arg(i), "same", day);
        QCOMPARE(trees(a, b, never), Mark::Same);
        QCOMPARE(trees(a, b, never, 4000, 10), Mark::None);
        QCOMPARE(trees(a, b, [] { return true; }), Mark::None);
        // A link to the folder above isn't followed round and round
        QVERIFY(QFile::link("..", a + "/1/up") && QFile::link("..", b + "/1/up"));
        QCOMPARE(trees(a, b, never), Mark::Same);
    }

    void marksForBothSides()
    {
        put(a + "/new", "n", day);
        put(a + "/newer", "now", day.addDays(1)); put(b + "/newer", "then", day);
        put(a + "/older", "then", day);           put(b + "/older", "now", day.addDays(1));
        put(a + "/same", "s", day);               put(b + "/same", "s", day);
        put(b + "/only", "o", day);
        put(a + "/folder/f", "1", day.addDays(1)); put(b + "/folder/f", "2", day);
        FolderModel left, right;
        FolderCompare c;
        c.setLeft(&left);
        c.setRight(&right);
        left.setPath(a);
        right.setPath(b);
        QTRY_COMPARE(c.leftMarks(), marks({{"new", "only"}, {"newer", "newer"}, {"older", "older"}, {"same", "same"}, {"folder", "newer"}}));
        QCOMPARE(c.rightMarks(), marks({{"only", "only"}, {"newer", "older"}, {"older", "newer"}, {"same", "same"}, {"folder", "older"}}));
        // It's copied: the same now, there too
        put(b + "/newer", "now", day.addDays(1));
        put(b + "/folder/f", "1", day.addDays(1));
        right.refresh();
        QTRY_COMPARE(c.leftMarks().value("newer").toString(), QString("same"));
        QTRY_COMPARE(c.leftMarks().value("folder").toString(), QString("same"));
        // A folder that's next to itself says nothing
        right.setPath(a);
        QTRY_VERIFY(c.leftMarks().isEmpty() && c.rightMarks().isEmpty());
    }

    void searchingOneSideDoesNotEmptyIt()
    {
        put(a + "/apple", "1", day); put(b + "/apple", "1", day);
        put(a + "/pear", "1", day);  put(b + "/pear", "1", day);
        put(a + "/.hid", "1", day);  put(b + "/.hid", "1", day);
        FolderModel left, right;
        FolderCompare c;
        c.setLeft(&left);
        c.setRight(&right);
        left.setPath(a);
        right.setPath(b);
        const QVariantMap both = marks({{"apple", "same"}, {"pear", "same"}});
        QTRY_COMPARE(c.leftMarks(), both);
        right.setFilter("app");
        QTRY_COMPARE(right.count(), 1);
        QTest::qWait(150);
        QCOMPARE(c.leftMarks(), both);      // (pear is still there, just not shown)
        right.setFilter("");
        // Hidden ones shown on one side: the other doesn't say it has none
        left.setShowHidden(true);
        QTest::qWait(150);
        QCOMPARE(c.leftMarks(), both);
        right.setShowHidden(true);
        QTRY_COMPARE(c.leftMarks().size(), 3);
    }

    void foldersWaitForACopyToEnd()
    {
        put(a + "/folder/f", "1", day); put(b + "/folder/f", "1", day);
        FolderModel left, right;
        FolderCompare c;
        c.setPaused(true);
        c.setLeft(&left);
        c.setRight(&right);
        left.setPath(a);
        right.setPath(b);
        QTest::qWait(250);
        QVERIFY(c.leftMarks().isEmpty());
        c.setPaused(false);
        QTRY_COMPARE(c.leftMarks().value("folder").toString(), QString("same"));
    }

    void halfCopiedFilesKeepTheirWord()
    {
        put(a + "/film", "all of it", day);
        put(a + "/page", "new", day.addDays(1)); put(b + "/page", "old", day);
        put(b + "/back", "all of it", day);
        FolderModel left, right;
        FolderCompare c;
        c.setLeft(&left);
        c.setRight(&right);
        left.setPath(a);
        right.setPath(b);
        QTRY_COMPARE(c.leftMarks(), marks({{"film", "only"}, {"page", "newer"}}));
        c.setPaused(true);                                  // (a copy begins)
        put(b + "/film", "all", QDateTime::currentDateTime());
        put(a + "/back", "all", QDateTime::currentDateTime());
        left.refresh();
        right.refresh();
        QTRY_COMPARE(right.count(), 3);
        QTest::qWait(150);
        QCOMPARE(c.leftMarks(), marks({{"film", "only"}, {"page", "newer"}}));       // not "newer there"
        QCOMPARE(c.rightMarks(), marks({{"back", "only"}, {"page", "older"}}));
        put(b + "/film", "all of it", day);                  // done, while others are still on their way
        put(b + "/page", "new", day.addDays(1));
        right.refresh();
        QTRY_COMPARE(c.leftMarks(), marks({{"film", "same"}, {"page", "same"}}));
        // The copy ends (or was stopped): what's there now counts
        c.setPaused(false);
        QTRY_COMPARE(c.rightMarks().value("back").toString(), QString("older"));
    }

    void serversInTheMountTable()
    {
        const QByteArray table =
            "36 1 8:2 / / rw shared:1 - ext4 /dev/sda2 rw\n"
            "90 36 0:50 / /run/user/1000/ferrix-net/studio-server-www rw,nosuid - fuse.sshfs web@studio-server:/srv/www rw\n"
            "91 36 0:51 / /run/user/1000/ferrix-net/home\\040nas rw shared:9 - fuse.sshfs mia@home-nas: rw\n"
            "92 36 0:52 / /run/ferrix-net/1000/nas-photos rw - cifs //nas/photos rw\n"
            "93 36 0:53 / /run/user/1000/doc rw - fuse.portal portal rw\n"
            "94 36 0:54 / /run/user/1000/ferrix-net/six rw - fuse.sshfs mia@work@[fd00::7]:/a@b:c rw\n";
        QCOMPARE(ferrix::mountsBelow(table, {"/run/user/1000/ferrix-net"}).size(), 3);
        QCOMPARE(ferrix::mountsBelow(table, {"/run/user/1000/ferrix"}).size(), 0);
        QCOMPARE(ferrix::mountsBelow(table, {"/media/mia", "/run/ferrix-net/1000"}), QStringList({"/run/ferrix-net/1000/nas-photos"}));
        const QList<NetMount> m = netmounts::read(table, "/run/user/1000/ferrix-net", "/run/ferrix-net/1000");
        QCOMPARE(m.size(), 4);
        QCOMPARE(m[0].kind, QString("sftp"));
        QCOMPARE(m[0].host, QString("studio-server"));
        QCOMPARE(m[0].remote, QString("/srv/www"));
        QCOMPARE(netmounts::folderName(m[0]), QString("www"));
        QCOMPARE(m[1].point, QString("/run/user/1000/ferrix-net/home nas"));
        QCOMPARE(m[1].host, QString("home-nas"));
        QCOMPARE(m[1].remote, QString());
        QCOMPARE(netmounts::folderName(m[1]), QString("home-nas"));
        QCOMPARE(m[2].kind, QString("smb"));
        QCOMPARE(m[2].host, QString("nas"));
        QCOMPARE(m[2].remote, QString("/photos"));
        QCOMPARE(m[3].host, QString("fd00::7"));
        QCOMPARE(m[3].remote, QString("/a@b:c"));
    }

    void whereASideIs()
    {
        FileOps ops;
        const auto labels = [](const QVariantMap &side) {
            QStringList out;
            for (const QVariant &c : side.value("crumbs").toList()) out << c.toMap().value("label").toString();
            return out;
        };
        const QString dir = QFileInfo(a).canonicalFilePath();
        const QVariantMap mine = ops.sideOf(dir);
        QCOMPARE(mine.value("kind").toString(), QString("home"));
        QCOMPARE(mine.value("name").toString(), QString("here"));
        QCOMPARE(labels(mine).first(), QString("Home"));
        QCOMPARE(mine.value("crumbs").toList().last().toMap().value("path").toString(), dir);
        const QVariantMap top = ops.sideOf("/");
        QCOMPARE(top.value("kind").toString(), QString("computer"));
        QCOMPARE(labels(top), QStringList({"Computer"}));
        QCOMPARE(labels(ops.sideOf("/usr/share")), QStringList({"Computer", "usr", "share"}));
    }

    void copiesTakenAwayWhereThereIsNoTrash()
    {
        // As Undo does on a server: only what's still like the one here goes
        put(a + "/one", "1", day);            put(b + "/one", "1", day);
        put(a + "/edited", "1", day);         put(b + "/edited", "2", day.addDays(1));
        put(b + "/orphan", "only copy", day);                                        // (its original is gone)
        put(a + "/dir/in/x", "x", day);       put(b + "/dir/in/x", "x", day);
        put(a + "/mixed/x", "x", day);        put(b + "/mixed/x", "x", day);
        put(b + "/mixed/theirs", "t", day);                                          // (put there by somebody)
        QVERIFY(QFile::link("one", a + "/link") && QFile::link("one", b + "/link"));
        QList<QPair<QString, QString>> copies;
        for (const char *n : {"one", "edited", "orphan", "dir", "mixed", "link"}) copies << qMakePair(b + "/" + n, a + "/" + n);
        JobState state;
        const JobResult r = jobs::removeCopies(copies, &state);
        QVERIFY(!r.stopped);
        QCOMPARE(QDir(b).entryList(QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot, QDir::Name), QStringList({"edited", "mixed", "orphan"}));
        QCOMPARE(QDir(b + "/mixed").entryList(QDir::Files), QStringList{"theirs"});
        QCOMPARE(QDir(a).entryList(QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot, QDir::Name), QStringList({"dir", "edited", "link", "mixed", "one"}));
        QCOMPARE(r.message, QString("Removed 3 items. Changed since, so kept: edited, orphan, mixed."));
    }

    void deletedForGood()
    {
        put(b + "/dir/in/x", "x", day);
        put(b + "/dir/.hidden", "x", day);
        put(a + "/safe", "s", day);
        QVERIFY(QFile::link(a, b + "/dir/way out"));        // a link goes, not what it leads to
        JobState state;
        const JobResult r = jobs::removeForGood({b + "/dir"}, &state);
        QCOMPARE(r.message, QString("Deleted."));
        QVERIFY(!QFileInfo::exists(b + "/dir"));
        QVERIFY(QFile::exists(a + "/safe"));
        // Stopped before it begins: nothing goes
        put(b + "/x", "x", day);
        JobState stopped;
        stopped.cancel = true;
        QVERIFY(jobs::removeForGood({b + "/x"}, &stopped).stopped);
        QVERIFY(QFile::exists(b + "/x"));
        // The window's own way never takes what isn't on a server
        FileOps ops;
        QCOMPARE(ops.deleteOnServer({b + "/x"}), QString());
        QVERIFY(!ops.hasNoTrash(b) && !ops.property("busy").toBool());
        QVERIFY(QFile::exists(b + "/x"));
    }

    void notSentAfterAll()
    {
        put(a + "/one", "1", day); put(b + "/one", "old", day);
        put(a + "/two", "2", day);
        FileOps ops;
        QSignalSpy asked(&ops, &FileOps::asked), back(&ops, &FileOps::notSent), done(&ops, &FileOps::done);
        // The question is closed without an answer
        ops.copyTo({a + "/one"}, b);
        QTRY_COMPARE(asked.size(), 1);
        QCOMPARE(back.size(), 0);
        // ...with another one in the line, which is taken out of it
        ops.copyTo({a + "/two"}, b);
        QCOMPARE(ops.nextJobs().size(), 1);
        ops.dropNext(0);
        QCOMPARE(back.size(), 1);
        QCOMPARE(back.takeFirst().first().toStringList(), QStringList{a + "/two"});
        ops.cancelAnswer();
        QCOMPARE(back.size(), 1);
        QCOMPARE(back.takeFirst().first().toStringList(), QStringList{a + "/one"});
        // Sent: nothing comes back, and the panel had its picture
        QVariantMap job;
        connect(&ops, &FileOps::jobChanged, this, [&] { if (ops.job().value("active").toBool()) job = ops.job(); });
        ops.copyTo({a + "/two"}, b);
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(back.size(), 0);
        QCOMPARE(job.value("flying").toList().size(), 1);
        QVERIFY(QFile::exists(b + "/two"));
    }
};
