// SPDX-License-Identifier: GPL-3.0-or-later
// Tests of "Check for viruses" without ClamAV: the locked-away store, what a
// virus's name says, the settings, and the checker against a pretend engine
// that speaks CONTRACT.md's protocol (and dies in the middle when told to).
// The real engine and its walls: engine-trial.py and trial.sh, on a machine.
#include "store.h"
#include "viruscheck.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <atomic>
#include <cstring>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>

using namespace zirah::viruses;

namespace
{
QByteArray readAll(int fd)
{
    QByteArray all, part(65536, Qt::Uninitialized);
    for (ssize_t n; (n = ::read(fd, part.data(), size_t(part.size()))) > 0;) all.append(part.constData(), n);
    return all;
}

// What it says about a file is in the file: "VIRUS name", "LOCKED password", "CRASH", "DAMAGED", "BIG", "SLOW",
// "WIPE file": that other file is deleted meanwhile
struct Pretend
{
    QString path;
    int listener = -1;
    std::atomic<int> connections{0}, most{0}, writable{0};
    std::thread thread;
    bool noList = false, shut = false;

    explicit Pretend(const QString &p, bool none = false, bool turnAway = false) : path(p), noList(none), shut(turnAway)
    {
        listener = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
        sockaddr_un a{};
        a.sun_family = AF_UNIX;
        std::strcpy(a.sun_path, QFile::encodeName(path).constData());
        ::bind(listener, reinterpret_cast<sockaddr *>(&a), sizeof a);
        ::listen(listener, 8);
        qputenv("ZIRAH_VIRUS_SOCKET", QFile::encodeName(path));
        thread = std::thread([this] {
            for (int s; (s = ::accept(listener, nullptr, nullptr)) >= 0;) {
                ++connections;
                if (!shut) serve(s);
                ::close(s);
            }
        });
    }
    ~Pretend()
    {
        ::shutdown(listener, SHUT_RDWR);
        ::close(listener);
        thread.join();
    }
    static void say(int s, const QByteArray &m) { (void)!::send(s, m.constData(), size_t(m.size()), MSG_NOSIGNAL); }
    void serve(int s)
    {
        say(s, "hello 1 Pretend/1");
        say(s, "loading 500");
        if (noList) {
            say(s, "failed list");
            return;
        }
        say(s, "ready 3628218 1797575298 3");
        for (;;) {
            char text[4096], control[CMSG_SPACE(sizeof(int))];
            iovec part{text, sizeof text};
            msghdr m{};
            m.msg_iov = &part;
            m.msg_iovlen = 1;
            m.msg_control = control;
            m.msg_controllen = sizeof control;
            const ssize_t n = ::recvmsg(s, &m, 0);
            if (n <= 0) return;
            int fd = -1;
            if (cmsghdr *c = CMSG_FIRSTHDR(&m)) std::memcpy(&fd, CMSG_DATA(c), sizeof fd);
            if ((::fcntl(fd, F_GETFL) & O_ACCMODE) != O_RDONLY) ++writable;
            const QByteArray line(text, n), head = line.split('\n').first(), id = head.split(' ').value(1);
            const QByteArray data = readAll(fd);
            ::close(fd);
            const QByteArray size = QByteArray::number(data.size());
            if (data.startsWith("CRASH")) return;
            if (data.startsWith("SLOW")) ::usleep(3000);
            if (data.startsWith("WIPE ")) ::unlink(data.mid(5).constData());
            if (data.startsWith("VIRUS ")) say(s, "done " + id + " known " + size + '\n' + data.mid(6).trimmed());
            else if (data.startsWith("LOCKED ")) {
                const QByteArray want = data.mid(7).trimmed();
                if (!head.startsWith("unlock")) say(s, "done " + id + " locked " + size + '\n');
                else if (line.mid(line.indexOf('\n') + 1) != want) say(s, "done " + id + " password " + size + '\n');
                else say(s, "done " + id + (want == "bad" ? " known " : " clean ") + size + "\nWin.Worm.MadeUp-2");
            } else if (data.startsWith("DAMAGED")) say(s, "done " + id + " damaged " + size + '\n');
            else if (data.startsWith("BIG")) say(s, "done " + id + " big 0\n");
            else {
                say(s, "inside " + id + " 3");
                say(s, "done " + id + " clean " + size + '\n');
            }
        }
    }
};

void put(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

QStringList paths(const QList<Item> &items)
{
    QStringList out;
    for (const Item &i : items) out << i.name() + u':' + (i.virus.isEmpty() ? i.why : i.virus);
    out.sort();
    return out;
}
}   // namespace

class VirusCheckTests : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;

    Progress run(const QStringList &what)
    {
        Checker c;
        QSignalSpy over(&c, &Checker::finished);
        c.start(what, false);
        if (!over.wait(20000)) qFatal("the check didn't end");
        return c.progress();
    }

private slots:
    void names()
    {
        QCOMPARE(threat("Win.Trojan.Agent-123").system, QStringLiteral("For Windows"));
        QCOMPARE(threat("Win.Trojan.Agent-123").does, QStringLiteral("Pretends to be something else"));
        QCOMPARE(threat("Unix.Malware.Mirai-1").system, QStringLiteral("For Linux too"));
        QCOMPARE(threat("Doc.Downloader.Emotet-1").system, QStringLiteral("Inside a document"));
        QCOMPARE(threat("Something-Else").does, QString());
        QVERIFY(threat("Eicar-Test-Signature").test);
        QVERIFY(threat("Win.Test.EICAR_HDB-1").test);
        QVERIFY(!threat("Win.Trojan.Testing-1").test);
    }

    void settings()
    {
        QVERIFY(Settings::load().programs);
        QVERIFY(!Settings::load().sticks);
        Settings s;
        s.programs = false;
        s.sticks = true;
        QVERIFY(s.save());
        QVERIFY(!Settings::load().programs);
        QVERIFY(Settings::load().sticks);
    }

    void lastOnes()
    {
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        for (int i = 0; i < 45; ++i) {
            Check c;
            c.what = "folder";
            c.name = QStringLiteral("Folder %1").arg(i);
            c.path = "/x/" + c.name;
            c.when = now - 1000 + i;
            remember(c);
        }
        QCOMPARE(lastChecks().size(), 40);
        QCOMPARE(lastChecks().first().name, QStringLiteral("Folder 44"));
        Check old = lastChecks().first();
        old.away = 2;                                          // locked away since: the same one, changed
        remember(old);
        QCOMPARE(lastChecks().size(), 40);
        QCOMPARE(lastChecks().first().away, 2);
        old.when = now - 91 * 86400;
        old.name = "Long ago";
        remember(old);
        for (const Check &c : lastChecks()) QVERIFY(c.name != "Long ago");
        forgetChecks();
        QVERIFY(lastChecks().isEmpty());
    }

    void store()
    {
        const QString root = m_dir.filePath("store");
        const viruses::Store s(root);
        const uid_t me = 1000;
        QByteArray body(700'001, 'x');
        for (qsizetype i = 0; i < body.size(); i += 7) body[i] = char(i);
        const QString path = m_dir.filePath("bad.exe");
        put(path, body);
        const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY);
        QString why;
        const QString id = s.lockAway(me, fd, {{"name", "bad\n.exe"}, {"place", "/home/x/Downloads"}, {"virus", "Win.Trojan.X"}, {"marks", QJsonObject{{"user.zirah.saved-by", "Mail"}, {"security.x", "no"}}}}, &why);
        ::close(fd);
        QVERIFY2(!id.isEmpty(), qPrintable(why));
        const QJsonObject o = s.list(me).first().toObject();
        QCOMPARE(o.value("name").toString(), QStringLiteral("bad .exe"));   // one plain line
        QCOMPARE(o.value("days").toInt(), 30);
        QCOMPARE(o.value("marks").toObject().keys(), QStringList{"user.zirah.saved-by"});
        QVERIFY(!o.contains("key"));
        // Scrambled, and nobody else's to see
        QFile f(root + "/1000/" + id + ".locked");
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray kept = f.readAll();
        QCOMPARE(kept.size(), body.size());
        QVERIFY(!kept.contains("xxxxxx"));
        struct stat st{};
        ::stat(QFile::encodeName(f.fileName()).constData(), &st);
        QCOMPARE(int(st.st_mode & 0777), 0600);
        ::stat(QFile::encodeName(root + "/1000").constData(), &st);
        QCOMPARE(int(st.st_mode & 0777), 0700);
        // Another person has nothing of it
        QCOMPARE(s.list(1001).size(), 0);
        QCOMPARE(s.putBack(1001, id, &why), -1);
        QVERIFY(!s.remove(1001, id));
        QCOMPARE(s.putBack(me, "../../1000/" + id, &why), -1);
        // Put back: the same bytes, to read only, and let through from now on
        const QString sha = QString::fromLatin1(QCryptographicHash::hash(body, QCryptographicHash::Sha256).toHex());
        QVERIFY(!s.letThrough(me, sha));
        const int back = s.putBack(me, id, &why);
        QVERIFY2(back >= 0, qPrintable(why));
        QCOMPARE(readAll(back), body);
        QCOMPARE(::fcntl(back, F_GETFL) & O_ACCMODE, O_RDONLY);
        ::close(back);
        QVERIFY(s.letThrough(me, sha));
        QVERIFY(!s.letThrough(1001, sha));
        // 30 days
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        QCOMPARE(s.tidy(now + 29 * 86400), 1);
        QCOMPARE(s.tidy(now + 30 * 86400 + 5), 0);
        QCOMPARE(s.count(me), 0);
        QVERIFY(!QFile::exists(f.fileName()));
        // Changed behind its back: not given out
        const int again = ::open(QFile::encodeName(path).constData(), O_RDONLY);
        const QString id2 = s.lockAway(me, again, {{"name", "b"}}, &why);
        ::close(again);
        QFile g(root + "/1000/" + id2 + ".locked");
        QVERIFY(g.open(QIODevice::ReadWrite));
        g.write("zzzz");
        g.close();
        QCOMPARE(s.putBack(me, id2, &why), -1);
    }

    void folder()
    {
        Pretend engine(m_dir.filePath("s1"));
        const QString at = m_dir.filePath("stick");
        put(at + "/a.txt", "fine");
        put(at + "/deep/er/b.exe", "VIRUS Win.Trojan.MadeUp-1");
        put(at + "/deep/c.zip", "LOCKED secret");
        put(at + "/deep/d.pdf", "DAMAGED");
        put(at + "/film.mkv", "BIG");
        put(at + "/empty", "");
        QFile::link(at + "/a.txt", at + "/link");
        QFile::link("/", at + "/out");
        ::mkfifo(QFile::encodeName(at + "/pipe").constData(), 0600);
        put(at + "/mine only", "x");
        const Progress p = run({at});
        QCOMPARE(p.phase, QStringLiteral("done"));
        QCOMPARE(p.files, 6);
        QCOMPARE(p.filesDone, 6);
        QCOMPARE(p.bytesDone, p.bytes);
        QCOMPARE(p.signatures, 3628218);
        QCOMPARE(paths(p.known), QStringList{"b.exe:Win.Trojan.MadeUp-1"});
        QCOMPARE(paths(p.skipped), (QStringList{"c.zip:locked", "d.pdf:damaged", "film.mkv:big"}));
        QCOMPARE(p.known.first().sha256.size(), 64);
        QCOMPARE(engine.writable.load(), 0);                   // it never gets a file it could change
        QCOMPARE(engine.connections.load(), 1);
    }

    // A file that's gone when its turn comes was never looked into, so it may not count as "no known virus"
    void vanished()
    {
        Pretend engine(m_dir.filePath("s-vanished"));
        const QString at = m_dir.filePath("going");
        const QString gone = at + "/4/gone";
        const auto fill = [&] {
            put(at + "/1/a", "WIPE " + QFile::encodeName(gone));
            put(at + "/2/b", "x");
            put(at + "/3/c", "x");
            put(gone, "VIRUS Win.Worm.MadeUp-3");
        };
        fill();
        Progress p = run({at});
        QVERIFY(!QFile::exists(gone));
        QCOMPARE(p.files, 3);
        QCOMPARE(p.filesDone, 3);
        QCOMPARE(p.bytes, p.bytesDone);
        QCOMPARE(p.skippedCount, 0);
        fill();
        p = run({at + "/1/a", at + "/2/b", at + "/3/c", gone});     // asked for by itself: said to be missing
        QCOMPARE(paths(p.skipped), QStringList{"gone:unread"});
        QVERIFY(p.known.isEmpty());
    }

    void unread()
    {
        if (::geteuid() == 0) QSKIP("root reads everything");
        Pretend engine(m_dir.filePath("s2"));
        const QString at = m_dir.filePath("closed");
        put(at + "/a", "x");
        put(at + "/b", "x");
        QFile::setPermissions(at + "/b", QFile::Permissions());
        QDir().mkpath(at + "/c");
        QFile::setPermissions(at + "/c", QFile::Permissions());
        const Progress p = run({at, m_dir.filePath("nothing here")});
        QCOMPARE(paths(p.skipped), (QStringList{"b:unread", "c:unread", "nothing here:unread"}));
        QFile::setPermissions(at + "/c", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }

    void itDies()
    {
        // It ends at two files; every other one is still looked at, and only those two are named
        Pretend engine(m_dir.filePath("s3"));
        const QString at = m_dir.filePath("nasty");
        for (int i = 0; i < 20; ++i) put(at + QStringLiteral("/%1.txt").arg(i), "fine");
        put(at + "/07a", "CRASH");
        put(at + "/15a", "CRASH");
        put(at + "/19b", "VIRUS Win.Virus.MadeUp-3");
        const Progress p = run({at});
        QCOMPARE(p.phase, QStringLiteral("done"));
        QCOMPARE(p.filesDone, 23);
        QCOMPARE(paths(p.skipped), (QStringList{"07a:broke", "15a:broke"}));
        QCOMPARE(p.known.size(), 1);
    }

    void unlocking()
    {
        Pretend engine(m_dir.filePath("s4"));
        const QString at = m_dir.filePath("locked");
        put(at + "/good.zip", "LOCKED secret");
        put(at + "/bad.zip", "LOCKED bad");
        Checker c;
        QSignalSpy over(&c, &Checker::finished), one(&c, &Checker::unlocked);
        c.start({at}, false);
        QVERIFY(over.wait(10000));
        QCOMPARE(c.progress().skippedCount, 2);
        c.unlock(at + "/good.zip", "wrong");
        QVERIFY(one.wait(10000));
        QCOMPARE(one.takeFirst().at(1).toString(), QStringLiteral("password"));
        QCOMPARE(c.progress().skippedCount, 2);
        c.unlock(at + "/good.zip", "secret");
        QVERIFY(one.wait(10000));
        QCOMPARE(one.takeFirst().at(1).toString(), QStringLiteral("clean"));
        c.unlock(at + "/bad.zip", "bad");
        QVERIFY(one.wait(10000));
        QCOMPARE(one.takeFirst().at(1).toString(), QStringLiteral("known"));
        QCOMPARE(c.progress().skippedCount, 0);
        QCOMPARE(paths(c.progress().known), QStringList{"bad.zip:Win.Worm.MadeUp-2"});
    }

    void failing()
    {
        put(m_dir.filePath("one"), "x");
        {
            Pretend engine(m_dir.filePath("s5"), true);
            const Progress p = run({m_dir.filePath("one")});
            QCOMPARE(p.phase + p.error, QStringLiteral("failedlist"));
        }
        {
            Pretend engine(m_dir.filePath("s6"), false, true);
            QCOMPARE(run({m_dir.filePath("one")}).error, QStringLiteral("busy"));
        }
        qputenv("ZIRAH_VIRUS_SOCKET", "/nowhere/at/all");
        QCOMPARE(run({m_dir.filePath("one")}).error, QStringLiteral("engine"));
    }

    void stopping()
    {
        Pretend engine(m_dir.filePath("s7"));
        const QString at = m_dir.filePath("many");
        for (int i = 0; i < 3000; ++i) put(at + QStringLiteral("/%1").arg(i), "SLOW");
        Checker c;
        QSignalSpy over(&c, &Checker::finished);
        c.start({at}, false);
        QTRY_VERIFY_WITH_TIMEOUT(c.progress().filesDone > 5, 10000);
        c.stop();
        QVERIFY(over.wait(5000));
        QCOMPARE(c.progress().phase, QStringLiteral("stopped"));
        QVERIFY(c.progress().filesDone < 3000);
    }

    void deleting()
    {
        Pretend engine(m_dir.filePath("s8"));
        const QString at = m_dir.filePath("todelete");
        put(at + "/v1", "VIRUS Win.Trojan.A-1");
        put(at + "/v2", "VIRUS Win.Trojan.A-2");
        const Progress p = run({at});
        QCOMPARE(p.known.size(), 2);
        put(at + "/v2", "something else now");                 // changed since: not touched
        Service s;
        int done = -1;
        QString why;
        s.deleteFiles(p.known, [&](int d, const QString &w) { done = d; why = w; });
        QTRY_COMPARE_WITH_TIMEOUT(done, 1, 10000);
        QVERIFY(why.contains("v2"));
        QVERIFY(!QFile::exists(at + "/v1"));
        QVERIFY(QFile::exists(at + "/v2"));
    }
};

QTEST_GUILESS_MAIN(VirusCheckTests)
#include "tst_viruscheck.moc"
