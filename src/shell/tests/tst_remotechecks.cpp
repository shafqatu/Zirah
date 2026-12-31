// Zirah Remote's plain checks of files on the shell's side (remotechecks.h):
// Send to never through /proc's own links, nor a file on /proc; the file
// keeper's hidden parts, and only those, taken away once left a day
// (make tests APP=remotechecks)
#include "remotechecks.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

class TestRemoteChecks : public QObject
{
    Q_OBJECT
private:
    QTemporaryDir m_dir;
    QByteArray at(const char *name) const { return QFile::encodeName(m_dir.path()) + '/' + name; }

    // What Send to says of a path, as the shell's thread looks at it
    QString why(const QByteArray &path, long long most = 1 << 20) const
    {
        const int fd = zirah::remote::openPlainly(path.constData());
        struct stat st{};
        const char *w = zirah::remote::sendWhy(fd, ::getuid(), most, &st);
        if (fd >= 0) ::close(fd);
        return w ? QString::fromLatin1(w) : QStringLiteral("goes");
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        QFile f(QString::fromUtf8(at("report.pdf")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("%PDF-1.7 a few pages");
        f.close();
        QVERIFY(::symlink(at("report.pdf").constData(), at("link-to-report").constData()) == 0);
        QVERIFY(::mkdir(at("folder").constData(), 0700) == 0);
        QVERIFY(::mkfifo(at("pipe").constData(), 0600) == 0);
    }

    void sendsPlainFiles()
    {
        QCOMPARE(why(at("report.pdf")), QStringLiteral("goes"));
        // A link chosen is the file it points to
        QCOMPARE(why(at("link-to-report")), QStringLiteral("goes"));
        QCOMPARE(why(at("folder")), QStringLiteral("folder"));
        QCOMPARE(why(at("pipe")), QStringLiteral("special"));
        QCOMPARE(why(at("report.pdf"), 4), QStringLiteral("big"));
        QCOMPARE(why(at("not-there")), QStringLiteral("unreadable"));
        QCOMPARE(why(QByteArray("/dev/null")), QStringLiteral("special"));
    }

    // A link to /proc/self/fd/N would be the shell's own file N
    void neverThroughProcsLinks()
    {
        const int mine = ::open(at("report.pdf").constData(), O_RDONLY | O_CLOEXEC);
        QVERIFY(mine >= 0);
        const QByteArray fdPath = "/proc/self/fd/" + QByteArray::number(mine);
        QVERIFY(::symlink(fdPath.constData(), at("sneaky").constData()) == 0);
        QVERIFY(::symlink(("/proc/thread-self/fd/" + QByteArray::number(mine)).constData(), at("sneaky2").constData()) == 0);
        QVERIFY(::symlink("/proc/self/exe", at("sneaky-exe").constData()) == 0);
        // (an ordinary open follows them: what the shell did before)
        const int followed = ::open(at("sneaky").constData(), O_PATH | O_CLOEXEC);
        QVERIFY(followed >= 0);
        ::close(followed);
        const int refused = zirah::remote::openPlainly(at("sneaky").constData());
        const int err = errno;
        QCOMPARE(refused, -1);
        QCOMPARE(err, ELOOP);
        QCOMPARE(why(at("sneaky")), QStringLiteral("unreadable"));
        QCOMPARE(why(at("sneaky2")), QStringLiteral("unreadable"));
        QCOMPARE(why(at("sneaky-exe")), QStringLiteral("unreadable"));
        QCOMPARE(why(fdPath), QStringLiteral("unreadable"));
        ::close(mine);
    }

    // Files on /proc (regular and the person's own: a process's environment)
    void neverOnProc()
    {
        QCOMPARE(why(QByteArray("/proc/self/environ")), QStringLiteral("unreadable"));
        QCOMPARE(why(QByteArray("/proc/self/status")), QStringLiteral("unreadable"));
        QVERIFY(::symlink("/proc/self/environ", at("env-link").constData()) == 0);
        QCOMPARE(why(at("env-link")), QStringLiteral("unreadable"));
        QVERIFY(::symlink("/proc/self/fdinfo/0", at("info-link").constData()) == 0);
        QCOMPARE(why(at("info-link")), QStringLiteral("unreadable"));
    }

    // A file that's in no folder any more (a memfd, one taken away) never goes
    void neverOneThatsGone()
    {
        const int mem = ::memfd_create("zirah-test", MFD_CLOEXEC);
        QVERIFY(mem >= 0);
        QVERIFY(::write(mem, "secret", 6) == 6);
        struct stat st{};
        QVERIFY(::fstat(mem, &st) == 0);
        QCOMPARE(QString::fromLatin1(zirah::remote::sendWhy(st, 0x01021994 /* tmpfs */, ::getuid(), 1 << 20)), QStringLiteral("unreadable"));
        ::close(mem);
        st.st_nlink = 1;
        QVERIFY(zirah::remote::sendWhy(st, 0x01021994, ::getuid(), 1 << 20) == nullptr);
        QCOMPARE(QString::fromLatin1(zirah::remote::sendWhy(st, 0x01021994, ::getuid() + 1, 1 << 20)), QStringLiteral("theirs"));
    }

    void partNames()
    {
        for (const char *ours : {".zirah-remote-0123456789abcdef-1.part", ".zirah-remote-a1-42.part", ".zirah-remote-x-7.part",
                                 ".zirah-remote-ff-3-12.part", ".zirah-remote-9-4294967295.part"})
            QVERIFY2(zirah::remote::isPartName(ours), ours);
        for (const char *theirs : {"report.pdf", ".zirah-remote-a1-42", ".zirah-remote-a1.part", ".zirah-remote--1.part",
                                   ".zirah-remote-A1-1.part", ".zirah-remote-0123456789abcdef0-1.part", ".zirah-remote-a1-1-2-3.part",
                                   ".zirah-remote-a1-x.part", ".zirah-remote-check-123-456-a.part", ".zirah-remote-xa-1.part",
                                   "zirah-remote-a1-1.part", ".zirah-remote-a1-1.part.pdf", ".zirah-remote-a1-12345678901-1.part",
                                   ".zirah-remote-a1-1-.part", ".zirah-remote-a1--1.part", ""})
            QVERIFY2(!zirah::remote::isPartName(theirs), theirs);
    }

    void leftBehind()
    {
        struct stat st{};
        st.st_mode = S_IFREG | 0644;
        st.st_uid = ::getuid();
        const time_t now = 1767225600;
        st.st_mtime = now - 25 * 3600;
        QVERIFY(zirah::remote::isLeftBehind(st, ::getuid(), now));
        // A day isn't over yet: maybe a connection still has it
        st.st_mtime = now - 23 * 3600;
        QVERIFY(!zirah::remote::isLeftBehind(st, ::getuid(), now));
        st.st_mtime = now - 25 * 3600;
        // Someone else's, or not a plain file (a folder, a link)
        QVERIFY(!zirah::remote::isLeftBehind(st, ::getuid() + 1, now));
        st.st_mode = S_IFDIR | 0755;
        QVERIFY(!zirah::remote::isLeftBehind(st, ::getuid(), now));
        st.st_mode = S_IFLNK | 0777;
        QVERIFY(!zirah::remote::isLeftBehind(st, ::getuid(), now));
    }
};

QTEST_GUILESS_MAIN(TestRemoteChecks)
#include "tst_remotechecks.moc"
