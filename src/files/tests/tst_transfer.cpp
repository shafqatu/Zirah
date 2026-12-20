// Files' copies and moves (jobs.cpp): what's there already is only ever
// replaced when the person said so, two folders are put together without
// losing anything, and what was replaced can be brought back or is at least
// never half gone. The "other disk" is /dev/shm, or the folder in
// FERRIX_TEST_OTHER_DISK (a server's, mounted with sshfs).
#include "folder.h"
#include "jobs.h"

#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <sys/stat.h>
#include <unistd.h>

// (jobs.cpp only needs this of the folder model)
QString FolderModel::sizeText(qint64 bytes) { return QString::number(bytes); }

class TestTransfer : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_home, m_other;
    QString src, dst, far, trash;

    static void put(const QString &path, const QByteArray &text, int hour = 12)
    {
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(text);
        f.flush();
        f.setFileTime(QDateTime(QDate(2026, 12, 1), QTime(hour, 0)), QFileDevice::FileModificationTime);
    }
    static QByteArray get(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("(not there)");
    }
    static QStringList names(const QString &dir)
    {
        return QDir(dir).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::Name);
    }
    static int mode(const QString &path)
    {
        struct stat st{};
        return ::stat(QFile::encodeName(path).constData(), &st) == 0 ? int(st.st_mode & 0777) : -1;
    }
    JobResult go(const QStringList &from, const QString &to, TransferMode how, const QHash<QString, Answer> &answers = {})
    {
        JobState s;
        return jobs::transfer(from, to, how, trash, &s, answers);
    }

  private slots:
    void init()
    {
        m_home = std::make_unique<QTemporaryDir>(QDir::homePath() + "/t-XXXXXX");
        m_other = std::make_unique<QTemporaryDir>(qEnvironmentVariable("FERRIX_TEST_OTHER_DISK", "/dev/shm") + "/ferrix-files-XXXXXX");
        QVERIFY(m_home->isValid() && m_other->isValid());
        src = m_home->path() + "/src";
        dst = m_home->path() + "/dst";
        far = m_other->path();
        trash = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/Trash/files";
        for (const QString &d : {src, dst, trash, QFileInfo(trash).path() + "/info"}) QVERIFY(QDir().mkpath(d));
    }

    // Without an answer nothing is replaced, whatever is there
    void keepsBoth()
    {
        put(src + "/a.txt", "new");
        put(dst + "/a.txt", "old");
        const JobResult r = go({src + "/a.txt"}, dst, TransferMode::Copy);
        QCOMPARE(names(dst), QStringList({"a 2.txt", "a.txt"}));
        QCOMPARE(get(dst + "/a.txt"), "old");
        QCOMPARE(get(dst + "/a 2.txt"), "new");
        QCOMPARE(r.made, QStringList{dst + "/a 2.txt"});
        QCOMPARE(r.replacedCount, 0);
    }

    void findsWhatsThere()
    {
        put(src + "/a.txt", "newer", 14);
        put(src + "/only.txt", "x");
        put(src + "/web/index.html", "1", 9);
        put(src + "/web/img/logo.png", "2", 15);
        put(src + "/web/img/new.png", "3");
        put(dst + "/a.txt", "old", 10);
        put(dst + "/web/index.html", "there", 12);
        put(dst + "/web/img/logo.png", "there", 12);
        put(dst + "/web/kept.css", "there");
        put(src + "/thing", "a file");
        QDir().mkpath(dst + "/thing");
        JobState s;
        const QList<Clash> c = jobs::findClashes({src + "/a.txt", src + "/only.txt", src + "/web", src + "/thing"}, dst, &s);
        QCOMPARE(c.size(), 3);
        QCOMPARE(c[0].name, "a.txt");
        QCOMPARE(c[0].both, "a 2.txt");
        QVERIFY(c[0].canReplace && c[0].fromTime > c[0].toTime);
        QCOMPARE(c[1].name, "web");
        QVERIFY(c[1].fromDir && c[1].toDir && c[1].canReplace);
        QCOMPARE(c[1].files, 3);
        QCOMPARE(c[1].there, 2);
        QCOMPARE(c[1].newerThere, 1);
        QVERIFY(!c[2].canReplace);   // a file never takes a folder's place
        // In the folder it's in already, it isn't a clash: that makes a copy
        QVERIFY(jobs::findClashes({src + "/a.txt"}, src, &s).isEmpty());
    }

    // One text file: the lines from where the two begin to differ
    void showsWhereTextDiffers()
    {
        put(src + "/a.html", "1\n2\n3\n4\nnew\n6\n");
        put(dst + "/a.html", "1\n2\n3\n4\nold\n6\n");
        JobState s;
        const Clash c = jobs::findClashes({src + "/a.html"}, dst, &s).value(0);
        QCOMPARE(c.firstLine, 3);
        QCOMPARE(c.fromLines, QStringList({"3", "4", "new", "6"}));
        QCOMPARE(c.toLines, QStringList({"3", "4", "old", "6"}));
        // Not for what isn't text, nor for several
        put(src + "/b", QByteArray("a\0b", 3));
        put(dst + "/b", "text");
        QVERIFY(jobs::findClashes({src + "/b"}, dst, &s).value(0).fromLines.isEmpty());
        QVERIFY(jobs::findClashes({src + "/a.html", src + "/b"}, dst, &s).value(0).fromLines.isEmpty());
    }

    void replacesAndKeepsTheOldOneInTheTrash()
    {
        put(src + "/a.txt", "new");
        put(dst + "/a.txt", "old");
        ::chmod(QFile::encodeName(dst + "/a.txt").constData(), 0640);
        const JobResult r = go({src + "/a.txt"}, dst, TransferMode::Copy, {{src + "/a.txt", Answer::Replace}});
        QCOMPARE(names(dst), QStringList{"a.txt"});
        QCOMPARE(get(dst + "/a.txt"), "new");
        QCOMPARE(get(src + "/a.txt"), "new");
        QCOMPARE(mode(dst + "/a.txt"), 0640);   // who may read it stays as it was
        QCOMPARE(r.replaced.size(), 1);
        QCOMPARE(get(r.replaced[0].first), "old");
        QVERIFY(r.replaced[0].first.startsWith(trash + "/"));
        QCOMPARE(r.replaced[0].second, dst + "/a.txt");
        QCOMPARE(r.made, QStringList{dst + "/a.txt"});
        QCOMPARE(r.lostCount, 0);
    }

    void replacesByMoving()
    {
        put(src + "/a.txt", "new");
        put(dst + "/a.txt", "old");
        const JobResult r = go({src + "/a.txt"}, dst, TransferMode::Move, {{src + "/a.txt", Answer::Replace}});
        QCOMPARE(get(dst + "/a.txt"), "new");
        QVERIFY(names(src).isEmpty());
        QCOMPARE(r.moved.size(), 1);
        QCOMPARE(get(r.replaced.value(0).first), "old");
    }

    // Where there's no Trash (a stick, a server) the old one is gone for good,
    // Undo doesn't offer to take the new one away, and nothing is left lying about
    void replacesOnAnotherDisk()
    {
        put(src + "/index.html", "new");
        put(far + "/index.html", "old");
        ::chmod(QFile::encodeName(src + "/index.html").constData(), 0600);
        ::chmod(QFile::encodeName(far + "/index.html").constData(), 0644);
        QVERIFY(!jobs::placeOf(far, trash).trash);
        QVERIFY(jobs::placeOf(dst, trash).trash);
        const JobResult r = go({src + "/index.html"}, far, TransferMode::Copy, {{src + "/index.html", Answer::Replace}});
        QCOMPARE(names(far), QStringList{"index.html"});
        QCOMPARE(get(far + "/index.html"), "new");
        QCOMPARE(mode(far + "/index.html"), 0644);   // a web server can still read it
        QCOMPARE(r.lostCount, 1);
        QCOMPARE(r.replacedCount, 1);
        QVERIFY(r.made.isEmpty() && r.replaced.isEmpty());
    }

    void skips()
    {
        put(src + "/a.txt", "new");
        put(src + "/b.txt", "b");
        put(dst + "/a.txt", "old");
        const JobResult r = go({src + "/a.txt", src + "/b.txt"}, dst, TransferMode::Move, {{src + "/a.txt", Answer::Skip}});
        QCOMPARE(get(dst + "/a.txt"), "old");
        QCOMPARE(names(src), QStringList{"a.txt"});   // not moved, so still where it was
        QCOMPARE(names(dst), QStringList({"a.txt", "b.txt"}));
        QCOMPARE(r.moved.size(), 1);
    }

    void putsFoldersTogether()
    {
        put(src + "/web/index.html", "new");
        put(src + "/web/img/new.png", "new");
        put(src + "/web/sub/deep/x", "new");
        put(src + "/web/clash/inside", "a folder here");
        put(dst + "/web/index.html", "old");
        put(dst + "/web/img/kept.png", "kept");
        put(dst + "/web/clash", "a file there");
        const JobResult r = go({src + "/web"}, dst, TransferMode::Copy, {{src + "/web", Answer::Replace}});
        QCOMPARE(names(dst), QStringList{"web"});
        QCOMPARE(get(dst + "/web/index.html"), "new");
        QCOMPARE(get(dst + "/web/img/new.png"), "new");
        QCOMPARE(get(dst + "/web/img/kept.png"), "kept");
        QCOMPARE(get(dst + "/web/sub/deep/x"), "new");
        QCOMPARE(get(dst + "/web/clash"), "a file there");
        QCOMPARE(get(dst + "/web/clash 2/inside"), "a folder here");
        QCOMPARE(get(src + "/web/index.html"), "new");
        QCOMPARE(r.replacedCount, 1);
        QCOMPARE(get(r.replaced.value(0).first), "old");
        // Undo takes away what was made, not the folder it was put into
        QVERIFY(!r.made.contains(dst + "/web"));
        QVERIFY(r.made.contains(dst + "/web/img/new.png") && r.made.contains(dst + "/web/sub"));
    }

    void putsFoldersTogetherByMoving_data()
    {
        QTest::addColumn<bool>("another");
        QTest::newRow("same disk") << false;
        QTest::newRow("another disk") << true;
    }
    void putsFoldersTogetherByMoving()
    {
        QFETCH(bool, another);
        const QString to = another ? far : dst;
        put(src + "/web/index.html", "new");
        put(src + "/web/img/new.png", "new");
        put(to + "/web/index.html", "old");
        put(to + "/web/img/kept.png", "kept");
        const JobResult r = go({src + "/web"}, to, TransferMode::Move, {{src + "/web", Answer::Replace}});
        QCOMPARE(r.message, QString());
        QVERIFY(names(src).isEmpty());   // the emptied folders go too
        QCOMPARE(get(to + "/web/index.html"), "new");
        QCOMPARE(names(to + "/web/img"), QStringList({"kept.png", "new.png"}));
        QCOMPARE(r.moved.size(), 2);
    }

    // Dropped on another disk: copied, and the original stays where it was
    void dropOnAnotherDiskLeavesTheOriginal()
    {
        put(src + "/a.txt", "mine");
        const JobResult r = go({src + "/a.txt"}, far, TransferMode::DropMove);
        QCOMPARE(get(far + "/a.txt"), "mine");
        QCOMPARE(get(src + "/a.txt"), "mine");
        QCOMPARE(r.made, QStringList{far + "/a.txt"});
        QVERIFY(r.moved.isEmpty());
    }
    void dropOnTheSameDiskMoves()
    {
        put(src + "/a.txt", "mine");
        go({src + "/a.txt"}, dst, TransferMode::DropMove);
        QCOMPARE(get(dst + "/a.txt"), "mine");
        QVERIFY(names(src).isEmpty());
    }

    // A link there is replaced itself; what it leads to isn't touched
    void replacesALinkNotItsTarget()
    {
        put(src + "/config", "new");
        put(dst + "/shared/config", "shared");
        QVERIFY(QFile::link(dst + "/shared/config", dst + "/config"));
        go({src + "/config"}, dst, TransferMode::Copy, {{src + "/config", Answer::Replace}});
        QCOMPARE(get(dst + "/config"), "new");
        QVERIFY(!QFileInfo(dst + "/config").isSymLink());
        QCOMPARE(get(dst + "/shared/config"), "shared");
    }

    // One and the same file by two ways: never replaced by itself
    void neverByItself()
    {
        put(src + "/a.txt", "mine");
        put(src + "/d/x", "mine");
        QVERIFY(QFile::link(src, dst + "/same"));
        QVERIFY(QFile::link(src + "/d", dst + "/d"));
        const QHash<QString, Answer> yes{{src + "/a.txt", Answer::Replace}, {src + "/d", Answer::Replace}};
        go({src + "/a.txt"}, dst + "/same", TransferMode::Move, yes);
        QCOMPARE(get(src + "/a.txt"), "mine");
        JobState s;
        QVERIFY(!jobs::findClashes({src + "/d"}, dst, &s).value(0).canReplace);
        go({src + "/d"}, dst, TransferMode::Move, yes);
        QCOMPARE(get(dst + "/d 2/x"), "mine");
    }

    // a/a put where a is: one is inside the other, so they can't be put together
    void neverIntoItsOwnParent()
    {
        put(dst + "/a/a/x", "deep");
        put(dst + "/a/y", "y");
        const QString inner = dst + "/a/a";
        JobState s;
        QVERIFY(!jobs::findClashes({inner}, dst, &s).value(0).canReplace);
        go({inner}, dst, TransferMode::Move, {{inner, Answer::Replace}});
        QCOMPARE(get(dst + "/a 2/x"), "deep");
        QCOMPARE(get(dst + "/a/y"), "y");
    }

    // Two with one name, from two folders: the second never replaces the first
    void twoOfOneName()
    {
        put(src + "/1/a.txt", "one");
        put(src + "/2/a.txt", "two");
        put(dst + "/a.txt", "old");
        const QString a = src + "/1/a.txt", b = src + "/2/a.txt";
        JobState s;
        QCOMPARE(jobs::findClashes({a, b}, dst, &s).size(), 1);
        go({a, b}, dst, TransferMode::Copy, {{a, Answer::Replace}, {b, Answer::Replace}});
        QCOMPARE(get(dst + "/a.txt"), "one");
        QCOMPARE(get(dst + "/a 2.txt"), "two");
    }

    // It can't be copied (it can't be read): the old one is as it was
    void aFailureLeavesTheOldOne()
    {
        if (::geteuid() == 0) QSKIP("root can read everything");
        for (const QString &to : {dst, far}) {
            put(src + "/a.txt", "new");
            put(to + "/a.txt", "old");
            ::chmod(QFile::encodeName(src + "/a.txt").constData(), 0);
            const JobResult r = go({src + "/a.txt"}, to, TransferMode::Copy, {{src + "/a.txt", Answer::Replace}});
            ::chmod(QFile::encodeName(src + "/a.txt").constData(), 0600);
            QVERIFY(!r.message.isEmpty());
            QCOMPARE(get(to + "/a.txt"), "old");
            QCOMPARE(names(to).filter(".ferrix"), QStringList());
        }
    }

    // In a merge, one that can't be copied doesn't keep the others back, and it's named
    void aFailureInAFolder()
    {
        if (::geteuid() == 0) QSKIP("root can read everything");
        put(src + "/web/a", "new");
        put(src + "/web/b", "new");
        put(src + "/web/c", "new");
        put(dst + "/web/b", "old");
        ::chmod(QFile::encodeName(src + "/web/b").constData(), 0);
        const JobResult r = go({src + "/web"}, dst, TransferMode::Copy, {{src + "/web", Answer::Replace}});
        QVERIFY(r.message.contains("b"));
        QCOMPARE(get(dst + "/web/a"), "new");
        QCOMPARE(get(dst + "/web/b"), "old");
        QCOMPARE(get(dst + "/web/c"), "new");
    }

    void stoppedBeforeItBegan()
    {
        put(src + "/a.txt", "new");
        put(dst + "/a.txt", "old");
        JobState s;
        s.cancel = true;
        const JobResult r = jobs::transfer({src + "/a.txt"}, dst, TransferMode::Move, trash, &s, {{src + "/a.txt", Answer::Replace}});
        QVERIFY(r.stopped);
        QCOMPARE(get(dst + "/a.txt"), "old");
        QCOMPARE(get(src + "/a.txt"), "new");
    }
};

QTEST_GUILESS_MAIN(TestTransfer)
#include "tst_transfer.moc"
