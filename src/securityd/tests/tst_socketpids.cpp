// Which processes hold sockets (socketpids.h): all new ones in one look
// through /proc, only a process of each one's owner, the oldest first.
//
//   make tests APP=socketpids
#include "../socketpids.h"

#include <QElapsedTimer>
#include <QTest>

#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace zirah::socketpids;

namespace {
// A UDP socket on 127.0.0.1 of this process's, and its inode
QPair<int, quint64> udpSocket()
{
    const int fd = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ::bind(fd, reinterpret_cast<sockaddr *>(&a), sizeof a);
    struct stat st {};
    ::fstat(fd, &st);
    return {fd, quint64(st.st_ino)};
}
}   // namespace

class SocketPidsTest : public QObject
{
    Q_OBJECT

private slots:
    void links()
    {
        QCOMPARE(socketOf(QStringLiteral("/proc/12/fd/socket:[4242]")), quint64(4242));
        QCOMPARE(socketOf(QStringLiteral("socket:[7]")), quint64(7));
        QCOMPARE(socketOf(QStringLiteral("/proc/12/fd/pipe:[4242]")), quint64(0));
        QCOMPARE(socketOf(QStringLiteral("/home/a/socket:[4242]x")), quint64(0));
        QCOMPARE(socketOf(QStringLiteral("/home/a/my-socket:[4242]")), quint64(0));
        QCOMPARE(socketOf(QStringLiteral("/proc/12/fd/socket:[]")), quint64(0));
        QCOMPARE(socketOf(QString()), quint64(0));
    }

    void oldestFirst()
    {
        QList<quint64> many;
        for (quint64 i = 1000; i > 0; --i) many << i;
        many << 5 << 5;
        const QList<quint64> first = firstOnes(many);
        QCOMPARE(first.size(), kAtOnce);
        QCOMPARE(first.first(), quint64(1));
        QCOMPARE(first.last(), quint64(kAtOnce));
        QCOMPARE(firstOnes({9, 3, 3}), (QList<quint64>{3, 9}));
        QVERIFY(firstOnes({}).isEmpty());
    }

    void inOneLook()
    {
        // This process's sockets, many at once: all found, as this process's
        QList<int> fds;
        QHash<quint64, uint> want;
        for (int i = 0; i < 300; ++i) {
            const auto [fd, inode] = udpSocket();
            QVERIFY(fd >= 0 && inode);
            fds << fd;
            if (want.size() < kAtOnce) want.insert(inode, ::getuid());
        }
        QElapsedTimer t;
        t.start();
        const QHash<quint64, uint> found = find(want);
        qInfo("%lld sockets found in %lld ms", qlonglong(found.size()), qlonglong(t.elapsed()));
        QCOMPARE(found.size(), want.size());
        for (const uint pid : found) QCOMPARE(pid, uint(::getpid()));
        // Said to be another owner's: not this process's, so not found
        const quint64 one = want.cbegin().key();
        QVERIFY(find({{one, ::getuid() + 1}}).isEmpty());
        // A socket nobody holds any more: not found
        const auto [fd, gone] = udpSocket();
        ::close(fd);
        QVERIFY(find({{gone, ::getuid()}}).isEmpty());
        QVERIFY(find({}).isEmpty());
        for (const int f : fds) ::close(f);
    }
};

QTEST_GUILESS_MAIN(SocketPidsTest)
#include "tst_socketpids.moc"
