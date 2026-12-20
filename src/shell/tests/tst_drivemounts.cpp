// SPDX-License-Identifier: GPL-3.0-or-later
// The drives that are open, from the mount table (src/common/drivemounts.h): the
// table's odd spots, and a server that never answers, which nobody may ask.
#include "drivemounts.h"

#include <QDir>
#include <QElapsedTimer>
#include <QTest>

#include <fcntl.h>
#include <sched.h>
#include <signal.h>
#include <sys/mount.h>
#include <sys/vfs.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace ferrix;

class TestDriveMounts : public QObject
{
    Q_OBJECT

    static void put(const char *file, const QByteArray &text)
    {
        const int fd = ::open(file, O_WRONLY | O_CLOEXEC);
        if (fd >= 0) { (void)!::write(fd, text.constData(), size_t(text.size())); ::close(fd); }
    }

    // In a corner of its own (nobody else sees its mounts): a stick of Mia's, one
    // of Leo's, and a server's folder that never answers. False if there's no corner.
    static bool corner()
    {
        const QByteArray uid = QByteArray::number(::getuid()), gid = QByteArray::number(::getgid());
        if (::unshare(CLONE_NEWUSER | CLONE_NEWNS)) return false;
        put("/proc/self/setgroups", "deny");
        put("/proc/self/uid_map", "0 " + uid + " 1");
        put("/proc/self/gid_map", "0 " + gid + " 1");
        if (::mount(nullptr, "/", nullptr, MS_REC | MS_PRIVATE, nullptr)) return false;
        for (const char *top : {"/media", "/mnt"})
            if (::mount("tmpfs", top, "tmpfs", 0, "size=1m")) return false;
        QDir().mkpath("/media/mia/MY STICK");
        QDir().mkpath("/media/leo/OTHER");
        QDir().mkpath("/mnt/server");
        if (::mount("/dev/sdb1", "/media/mia/MY STICK", "tmpfs", 0, "size=2m")) return false;
        if (::mount("/dev/sdc1", "/media/leo/OTHER", "tmpfs", 0, "size=2m")) return false;
        const int fuse = ::open("/dev/fuse", O_RDWR | O_CLOEXEC);   // (kept open, and never read)
        if (fuse < 0) return false;
        const QByteArray how = "fd=" + QByteArray::number(fuse) + ",rootmode=40000,user_id=0,group_id=0";
        return ::mount("web@studio-server:/srv/www", "/mnt/server", "fuse.sshfs", MS_NOSUID | MS_NODEV, how.constData()) == 0;
    }

    // Runs @what in that corner: its answer, "no corner" or "waited"
    template <class F> static QByteArray inCorner(F what)
    {
        int ends[2];
        if (::pipe(ends)) return "no corner";
        const pid_t child = ::fork();
        if (!child) {
            QByteArray said = "no corner";
            if (corner()) said = what();
            (void)!::write(ends[1], said.constData(), size_t(said.size()));
            ::_exit(0);
        }
        ::close(ends[1]);
        QElapsedTimer t;
        t.start();
        int status = 0;
        while (::waitpid(child, &status, WNOHANG) == 0) {
            if (t.elapsed() > 4000) {
                ::kill(child, SIGKILL);
                ::waitpid(child, &status, 0);
                ::close(ends[0]);
                return "waited";
            }
            QTest::qSleep(10);
        }
        char buf[512];
        const ssize_t n = ::read(ends[0], buf, sizeof buf);
        ::close(ends[0]);
        return QByteArray(buf, n > 0 ? int(n) : 0);
    }

private slots:
    void theTable()
    {
        const QByteArray table =
            "36 1 8:2 / / rw shared:1 - ext4 /dev/sda2 rw\n"
            "80 36 8:17 / /media/mia/MY\\040STICK rw,nosuid shared:4 master:2 - exfat /dev/sdb1 rw\n"
            "81 36 254:3 / /run/media/mia/Safe rw - ext4 /dev/mapper/luks-12ab rw\n"
            "82 36 8:33 / /media/leo/OTHER rw - vfat /dev/sdc1 rw\n"
            "83 36 0:50 / /run/user/1000/ferrix-net/www rw - fuse.sshfs web@studio-server:/srv/www rw\n"
            "84 80 8:17 / /media/mia/MY\\040STICK rw - exfat /dev/sdb1 rw\n"
            "85 36 0:51 / /media/mia-old/x rw - tmpfs  rw\n"
            "not a mount\n\n";
        const QList<MountLine> all = mountLines(table);
        QCOMPARE(all.size(), 7);
        QCOMPARE(all[1].point, QString("/media/mia/MY STICK"));   // two optional fields
        QCOMPARE(all[1].source, QString("/dev/sdb1"));
        QCOMPARE(all[2].source, QString("/dev/mapper/luks-12ab"));   // none
        QCOMPARE(all[4].source, QString("web@studio-server:/srv/www"));
        QCOMPARE(all[6].source, QString());   // nobody said what it is
        QCOMPARE(mountsBelow(table, driveFolders("mia")), QStringList({"/media/mia/MY STICK", "/run/media/mia/Safe"}));
        QCOMPARE(mountsBelow(table, {"/media"}), QStringList({"/media/mia/MY STICK", "/media/leo/OTHER", "/media/mia-old/x"}));
    }

    void theWaysASpaceIsWritten()
    {
        QCOMPARE(mountField("a\\040b\\011c\\134d"), QString("a b\tc\\d"));
        QCOMPARE(mountField("caf\xc3\xa9"), QString("café"));
        QCOMPARE(mountField("end\\04"), QString("end\\04"));
        QCOMPARE(mountField("\\"), QString("\\"));
    }

    void nobodyIsNotEverybody()
    {
        QCOMPARE(driveFolders(QString()), QStringList());
        QCOMPARE(drivesBelow(driveFolders(QString())).size(), 0);
    }

    void aServerThatsGoneIsntAsked()
    {
        const QByteArray mine = inCorner([] {
            QStringList out;
            for (const QStorageInfo &v : drivesBelow(driveFolders("mia"))) out << v.rootPath() + " " + QString::fromUtf8(v.device()) + " " + QString::number(v.bytesTotal());
            return out.join('|').toUtf8();
        });
        if (mine == "no corner") QSKIP("No mounts of one's own here (user namespaces or /dev/fuse are missing)");
        QCOMPARE(mine, QByteArray("/media/mia/MY STICK /dev/sdb1 2097152"));
        // And the server in that corner really is one that never answers
        QCOMPARE(inCorner([] { struct statfs full; return QByteArray::number(::statfs("/mnt/server", &full)); }), QByteArray("waited"));
    }
};

QTEST_GUILESS_MAIN(TestDriveMounts)
#include "tst_drivemounts.moc"
