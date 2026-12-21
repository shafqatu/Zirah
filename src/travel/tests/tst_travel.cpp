// SPDX-License-Identifier: GPL-3.0-or-later
// Travel mode's tests: make tests APP=travel. The trips run restic for real
// (they're skipped where it isn't installed) in zirah-travel-trial, which is
// killed at every step, as by a power cut; afterwards everything must be as it
// was, byte for byte.
#include "erase.h"
#include "fakehelpers.h"
#include "../locks/locks.h"
#include "tarstream.h"
#include "tracestext.h"
#include "travelsweep.h"

#include <QCryptographicHash>
#include <QMetaMethod>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

using namespace travel;

namespace
{
void put(const QByteArray &path, const QByteArray &data, mode_t mode = 0644)
{
    QVERIFY(makeFolders(folderOf(path), 0755));
    const int fd = ::open(path.constData(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    QVERIFY(fd >= 0);
    QCOMPARE(qint64(::write(fd, data.constData(), size_t(data.size()))), qint64(data.size()));
    ::fchmod(fd, mode);
    ::close(fd);
}
void old(const QByteArray &path, qint64 seconds)
{
    const struct timespec t[2] = {{time_t(seconds), 123456789}, {time_t(seconds), 123456789}};
    ::utimensat(AT_FDCWD, path.constData(), t, AT_SYMLINK_NOFOLLOW);
}
QByteArray random(int size, quint32 seed)
{
    QRandomGenerator g(seed);
    QByteArray b(size, Qt::Uninitialized);
    for (int i = 0; i < size; ++i) b[i] = char(g.generate());
    return b;
}
/** Everything in a folder as text: type, mode, time, size, hash, link, tags. Folders' times aren't compared. */
QMap<QByteArray, QByteArray> picture(const QByteArray &root)
{
    QMap<QByteArray, QByteArray> out;
    Manifest m;
    QList<WalkProblem> p;
    walk(folderOf(root), nameOf(root), &m, &p);
    for (const Entry &e : m.entries) {
        QByteArray s;
        s += e.type;
        if (e.type != 'l') s += ' ' + QByteArray::number(e.mode, 8);
        if (e.type == 'f') s += ' ' + QByteArray::number(e.mtime) + ' ' + QByteArray::number(e.size) + ' ' + hashFile(folderOf(root) + '/' + e.path);
        if (e.type == 'l') s += ' ' + e.hash;
        for (auto it = e.xattrs.cbegin(); it != e.xattrs.cend(); ++it) s += ' ' + it.key() + '=' + it.value().toHex();
        out.insert(e.path.mid(nameOf(root).size()), s);
    }
    return out;
}
QByteArray difference(const QMap<QByteArray, QByteArray> &a, const QMap<QByteArray, QByteArray> &b)
{
    for (auto it = a.cbegin(); it != a.cend(); ++it)
        if (b.value(it.key()) != it.value()) return it.key() + ": was [" + it.value() + "] is [" + b.value(it.key()) + "]";
    for (auto it = b.cbegin(); it != b.cend(); ++it)
        if (!a.contains(it.key())) return it.key() + ": is new [" + it.value() + "]";
    return {};
}
}

// Where a trip is killed
const char *const packingSteps[] = {"copying", "parcel", "init", "copied", "comparing", "comparing:7", "compared-round", "list", "compared", "moving", "moved", "moved:2", "checking", "gone",
                                    "forgot", "passwords", "cleared", "traces", "removing", "erasing", "erasing:3", "tidying", "sweeping", "swept", "away"};
const char *const unpackingSteps[] = {"restoring", "restored-some", "restored", "placing", "placed", "placed:2", "placed:3", "passwords", "remembered", "accounts", "put-back", "tidying", "home"};

/** Each of these in a process of its own, four at a time (every trip has folders of its own); how many failed. */
int sideBySide(QStringList names)
{
    const qsizetype all = names.size();
    const int lanes = qBound(1, QThread::idealThreadCount() - 2, 4);
    int failed = 0;
    QList<QPair<QString, QProcess *>> running;
    while (!names.isEmpty() || !running.isEmpty()) {
        while (!names.isEmpty() && running.size() < lanes) {
            auto *p = new QProcess;
            p->setProcessChannelMode(QProcess::MergedChannels);
            p->start(QCoreApplication::applicationFilePath(), {names.first()});
            running.append({names.takeFirst(), p});
        }
        for (qsizetype i = running.size() - 1; i >= 0; --i) {
            QProcess *p = running.at(i).second;
            if (!p->waitForFinished(50) && p->state() != QProcess::NotRunning) continue;
            const bool fine = p->error() != QProcess::FailedToStart && p->exitStatus() == QProcess::NormalExit && p->exitCode() == 0;
            if (!fine) ++failed;
            for (const QByteArray &line : p->readAll().split('\n'))        // what each said about itself, without the same frame forty times
                if (!line.isEmpty() && !line.startsWith("Config:") && !line.startsWith("***") && !line.startsWith("Totals:") && !line.contains("initTestCase") && !line.contains("cleanupTestCase")) printf("%s\n", line.constData());
            if (!fine) printf("FAILED: %s\n", qPrintable(running.at(i).first));
            fflush(stdout);
            delete p;
            running.removeAt(i);
        }
    }
    printf("%lld of %lld passed\n", static_cast<long long>(all - failed), static_cast<long long>(all));
    return failed;
}

class TestTravel : public QObject
{
    Q_OBJECT
    struct World
    {
        QTemporaryDir dir;
        QByteArray root, home, base, world, store;
        // QTemporaryDir can't remove names that aren't text, nor what's in a read-only folder
        ~World()
        {
            QProcess::execute("chmod", {"-R", "u+rwX", dir.path()});
            QProcess::execute("rm", {"-rf", "--one-file-system", dir.path()});
        }
        World()
        {
            root = dir.path().toLocal8Bit();
            home = root + "/home/ana";
            base = home + "/.local/share/zirah/travel";
            world = root + "/world";
            store = root + "/Blue/Zirah Travel/trip1";
            makeFolders(home, 0755);
            makeFolders(world, 0755);
            makeFolders(root + "/Blue", 0755);
            put(world + "/keyring.json", R"({"bank": "b", "train": "t", "shop": "s", "work": "w", "old": "o"})");
            put(world + "/traces.json", R"({"recent": ["Work/plan.txt"]})");
            const QByteArray w = home + "/Work";
            put(w + "/plan.txt", "Plan A\n");
            put(w + "/empty", "");
            put(w + "/deep/er/one.bin", random(3 * 1024 * 1024 + 17, 1));
            put(w + "/read only.txt", "only reading", 0400);
            put(w + "/bad\xff name\nwith a line.txt", "odd", 0640);
            put(w + "/\xd8\xae\xd9\x84\xd8\xa7\xd8\xb5\xdb\x81.txt", "\xd8\xb3\xd9\x84\xd8\xa7\xd9\x85");
            put(w + "/run.sh", "#!/bin/sh\n", 0755);
            put(w + "/tagged.txt", "red");
            ::setxattr((w + "/tagged.txt").constData(), "user.xdg.tags", "red,blue", 8, 0);
            ::symlink("plan.txt", (w + "/link").constData());
            ::symlink("/nowhere at all", (w + "/broken").constData());
            put(w + "/twin a", random(70000, 2));
            ::link((w + "/twin a").constData(), (w + "/twin b").constData());
            makeFolders(w + "/empty folder", 0750);
            {
                const int fd = ::open((w + "/holes").constData(), O_RDWR | O_CREAT, 0644);
                (void)::pwrite(fd, "start", 5, 0);
                (void)::pwrite(fd, "end", 3, 5 * 1024 * 1024);
                ::close(fd);
            }
            put(home + "/Pictures/Family/a.jpg", random(200000, 3));
            put(home + "/Pictures/2026/b.jpg", random(1000, 4));
            put(home + "/Documents/letter.txt", "Dear all");
            ::chmod((home + "/Documents").constData(), 0711);                  // (stays, empty: as open as it was)
            put(home + "/.config/zirah/clouds/drives.json", "{}", 0600);
            put(home + "/Trips/plan.txt", "stays here");
            for (const char *f : {"/plan.txt", "/deep/er/one.bin", "/read only.txt", "/twin a"}) old(w + f, 1600000000);
            makeFolders(w + "/locked", 0755);
            put(w + "/locked/in.txt", "in a folder nobody writes to", 0444);
            ::chmod((w + "/locked").constData(), 0555);
        }
        QJsonObject run(const QByteArray &op, const QByteArray &kill = {}, const QByteArray &password = "velvet-harbour-nine-comet-lamp", bool *killed = nullptr)
        {
            QProcess p;
            QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
            e.insert("ZIRAH_TRAVEL_KILL_AT", QString::fromLatin1(kill));
            p.setProcessEnvironment(e);
            p.setProcessChannelMode(QProcess::ForwardedErrorChannel);
            QStringList args;
            for (const QByteArray &a : {op, home, base, world, store, password}) args << QString::fromLocal8Bit(a);
            args << "Work" << "Pictures/Family" << "+Documents" << ".config/zirah/clouds";
            p.start(QCoreApplication::applicationDirPath() + "/zirah-travel-trial", args);
            p.waitForFinished(120000);
            if (killed) *killed = p.exitStatus() == QProcess::CrashExit;
            return QJsonDocument::fromJson(p.readAllStandardOutput().trimmed().split('\n').last()).object();
        }
        bool gone() const
        {
            struct stat st;
            return ::lstat((home + "/Work").constData(), &st) != 0 && ::lstat((home + "/Pictures/Family").constData(), &st) != 0
                   && ::lstat((home + "/.config/zirah/clouds").constData(), &st) != 0 && ::lstat((home + "/Documents/letter.txt").constData(), &st) != 0;
        }
        /** What must be the same before and after: the whole home but the trip's own folder, and the world. */
        QMap<QByteArray, QByteArray> all() const
        {
            QMap<QByteArray, QByteArray> p = picture(home);
            for (auto it = p.begin(); it != p.end();) it = it.key().startsWith("/.local") ? p.erase(it) : std::next(it);
            for (const char *n : {"keyring.json", "traces.json"})
                p.insert(QByteArray("world/") + n, QJsonDocument(QJsonDocument::fromJson(readFile(world + '/' + n)).object()).toJson(QJsonDocument::Compact));
            return p;
        }
    };
    static bool haveRestic() { return QFile::exists(Restic::program()); }
    /** A bad spot in the biggest pack of this store. */
    static void damage(const QByteArray &store)
    {
        QByteArray pack;
        qint64 size = 0;
        Manifest m;
        QList<WalkProblem> p;
        walk(store, "data", &m, &p);
        for (const Entry &e : m.entries) if (e.type == 'f' && e.size > size) { size = e.size; pack = store + '/' + e.path; }
        ::chmod(pack.constData(), 0600);
        const int fd = ::open(pack.constData(), O_WRONLY);
        QCOMPARE(qint64(::pwrite(fd, "damage", 6, size / 3)), qint64(6));
        ::close(fd);
    }

  private slots:
    void manifestKeepsOddNames()
    {
        Manifest m;
        Entry e;
        e.path = "Work/a b\n\xff%.txt";
        e.hash = "abc";
        e.size = 12;
        e.xattrs = {{"user.xdg.tags", "a,b=c"}};
        m.add(e);
        Entry l;
        l.type = 'l';
        l.path = "Work/link";
        l.hash = percent("../x y");
        m.add(l);
        Manifest back;
        QVERIFY(Manifest::fromText(m.toText(), &back));
        QCOMPARE(back.entries.size(), size_t(2));
        QCOMPARE(back.entries[0].path, e.path);
        QCOMPARE(back.entries[0].xattrs, e.xattrs);
        QCOMPARE(unpercent(back.at("Work/link")->hash), QByteArray("../x y"));
        QVERIFY(!Manifest::fromText(m.toText().chopped(6), &back));       // cut short
        QByteArray out = m.toText();
        out.replace("Work/link", "../../etc/passwd");
        QVERIFY(!Manifest::fromText(out, &back));
    }

    // While the empty space is written over the disk looks full: nobody may make room for that
    void sweepingIsSeen()
    {
        QTemporaryDir d;
        const QByteArray note = QFile::encodeName(d.filePath("sweep.json"));
        QVERIFY(!zirah::travel::sweeping(note.constData()));
        put(note, "{\"done\":1,\"total\":9,\"left\":0,\"finished\":false}\n");
        QVERIFY(zirah::travel::sweeping(note.constData()));
        old(note, ::time(nullptr) - 300);                                      // stopped halfway, long ago
        QVERIFY(!zirah::travel::sweeping(note.constData()));
        put(note, "{\"done\":9,\"total\":9,\"left\":0,\"finished\":true}\n");
        QVERIFY(!zirah::travel::sweeping(note.constData()));
    }
    void tarInPieces()
    {
        QTemporaryDir d;
        const QByteArray root = d.path().toLocal8Bit();
        const QByteArray longName = QByteArray("in/") + QByteArray(120, 'n') + "/" + QByteArray(130, 'f') + ".txt";
        put(root + "/in/a", "hello");
        put(root + "/" + longName, random(5000, 9));
        ::symlink("a", (root + "/in/l").constData());
        QProcess tar;
        tar.start("tar", {"-C", d.path(), "--format=pax", "-cf", "-", "in"});
        QVERIFY(tar.waitForFinished());
        const QByteArray bytes = tar.readAllStandardOutput();
        for (const int piece : {1, 7, 511, 512, 513, 100000}) {
            QMap<QByteArray, QByteArray> files;
            QByteArray at;
            TarStream t;
            t.onHeader = [&](const TarStream::Header &h) { at = h.path; if (h.type == 'f') files[at] = ""; if (h.type == 'l') files[at] = "-> " + h.target; return true; };
            t.onData = [&](const char *p, qint64 n) { files[at].append(p, n); return true; };
            for (qsizetype i = 0; i < bytes.size(); i += piece) QVERIFY(t.feed(bytes.constData() + i, std::min<qint64>(piece, bytes.size() - i)));
            QVERIFY(t.complete());
            QCOMPARE(files.value("in/a"), QByteArray("hello"));
            QCOMPARE(files.value(longName), random(5000, 9));
            QCOMPARE(files.value("in/l"), QByteArray("-> a"));
        }
        TarStream bad;
        QByteArray broken = bytes;
        broken[10] = char(broken[10] ^ 1);
        QVERIFY(!bad.feed(broken.constData(), broken.size()));
    }

    void eraseWritesOverAndSparesOtherNames()
    {
        QTemporaryDir d("/var/tmp/zirah-travel-test-XXXXXX");
        const QByteArray root = d.path().toLocal8Bit();
        put(root + "/gone/a", random(2500000, 5));
        put(root + "/gone/ro/b", "x", 0400);
        ::chmod((root + "/gone/ro").constData(), 0500);
        put(root + "/stays", "another name for it");
        ::link((root + "/stays").constData(), (root + "/gone/1").constData());
        ::link((root + "/stays").constData(), (root + "/gone/2").constData());
        ::symlink("../stays", (root + "/gone/l").constData());
        // What's written into the blocks is seen through a second name, kept open here
        const int seen = ::open((root + "/gone/a").constData(), O_RDONLY);
        EraseStats s;
        QVERIFY(eraseTree(root + "/gone", &s));
        struct stat st;
        QVERIFY(::lstat((root + "/gone").constData(), &st) != 0);
        QCOMPARE(readFile(root + "/stays"), QByteArray("another name for it"));
        QCOMPARE(s.sharedElsewhere, 2);
        QByteArray now(2500000, '\0');
        QCOMPARE(qint64(::pread(seen, now.data(), size_t(now.size()), 0)), qint64(now.size()));
        const QByteArray was = random(2500000, 5);
        int same = 0;
        for (qsizetype i = 0; i + 16 <= was.size(); i += 16) same += now.mid(i, 16) == was.mid(i, 16);
        QCOMPARE(same, 0);
        ::close(seen);
        QVERIFY(eraseTree(root + "/gone", &s));                            // again: nothing to do
    }

    void leasesSeePrograms()
    {
        QTemporaryDir d("/var/tmp/zirah-travel-test-XXXXXX");
        const QByteArray f = d.path().toLocal8Bit() + "/f";
        put(f, "x");
        int fd = ::open(f.constData(), O_RDONLY);
        QVERIFY(!inUse(fd, false));
        const int writer = ::open(f.constData(), O_WRONLY);
        QVERIFY(inUse(fd, false));
        ::close(writer);
        QVERIFY(!inUse(fd, false));
        ::close(fd);
    }

    void besideNames()
    {
        QCOMPARE(Trip::besideName("report.odt", 1), QByteArray("report (from home).odt"));
        QCOMPARE(Trip::besideName("a.tar.gz", 2), QByteArray("a (from home 2).tar.gz"));
        QCOMPARE(Trip::besideName("README", 1), QByteArray("README (from home)"));
        QCOMPARE(Trip::besideName(".hidden", 1), QByteArray(".hidden (from home)"));
        const QByteArray urdu = QByteArray("\xd8\xae").repeated(127);
        const QByteArray b = Trip::besideName(urdu, 1);
        QVERIFY(b.size() <= 255);
        QVERIFY(!QString::fromUtf8(b).contains(QChar::ReplacementCharacter));
    }

    void refusesWhatItCantPack()
    {
        World w;
        FakeHelpers h(w.world);
        Trip t(w.home, w.base, &h);
        QVERIFY(t.check({{"Work"}, {"Documents"}}).ok);
        QVERIFY(!t.check({{"Work"}, {"Work/deep"}}).ok);
        QVERIFY(!t.check({{".local"}}).ok);                                // the trip itself is in there
        QVERIFY(!t.check({{"../ana/Work"}}).ok);
        QCOMPARE(t.check({{"Nothing"}}).kind, QString("missing"));
        ::symlink("Work", (w.home + "/Alias").constData());
        QVERIFY(!t.check({{"Alias"}}).ok);
        if (::geteuid() != 0) {
            ::chmod((w.home + "/Work/plan.txt").constData(), 0);
            QCOMPARE(t.check({{"Work"}}).kind, QString("unreadable"));
        }
    }

    void thereAndBack()
    {
        if (!haveRestic()) QSKIP("restic isn't installed here: this trip was NOT tested (Debian package restic)");
        World w;
        const auto before = w.all();
        QJsonObject o = w.run("pack");
        QVERIFY2(o.value("ok").toBool(), QJsonDocument(o).toJson().constData());
        QCOMPARE(o.value("phase").toString(), QString("away"));
        QVERIFY(w.gone());
        QVERIFY(QFile::exists(w.home + "/Documents"));                       // the standard folder stays, empty
        QVERIFY(QFile::exists(w.home + "/Pictures/2026/b.jpg"));
        QCOMPARE(FakeHelpers(w.world).read("keyring.json").keys(), QStringList({"bank", "train"}));
        QVERIFY(!QFile::exists(w.world + "/traces.json"));
        // Nothing left behind names what stayed at home
        QProcess grep;
        grep.start("grep", {"-r", "-a", "-l", "-e", "Work", "-e", "Family", QString::fromLocal8Bit(w.base)});
        grep.waitForFinished();
        QCOMPARE(grep.readAllStandardOutput(), QByteArray());
        o = w.run("unpack", {}, "wrong-password");
        QCOMPARE(o.value("kind").toString(), QString("password"));
        QCOMPARE(o.value("phase").toString(), QString("away"));
        o = w.run("unpack");
        QVERIFY2(o.value("ok").toBool(), QJsonDocument(o).toJson().constData());
        QCOMPARE(o.value("phase").toString(), QString("home"));
        QCOMPARE(difference(before, w.all()), QByteArray());
        QVERIFY(QFile::exists(w.store + "/config"));                         // the drive keeps its copy
        QString why;
        QCOMPARE(storesOn(w.root + "/Blue").size(), 1);
        QVERIFY2(removeStore(w.store, &why), qPrintable(why));
        QVERIFY(!QFile::exists(w.root + "/Blue/Zirah Travel"));
    }

    void killedWhilePacking_data()
    {
        QTest::addColumn<QByteArray>("at");
        for (const char *k : packingSteps)
            QTest::newRow(k) << QByteArray(k);
    }
    void killedWhilePacking()
    {
        if (!haveRestic()) QSKIP("restic isn't installed here: this trip was NOT tested (Debian package restic)");
        QFETCH(QByteArray, at);
        World w;
        const auto before = w.all();
        bool killed = false;
        w.run("pack", at, "velvet-harbour-nine-comet-lamp", &killed);
        QVERIFY2(killed, "it never got there");
        // At that moment: either nothing has left (home, or moved aside whole), or everything was compared
        QJsonObject job = QJsonDocument::fromJson(readFile(w.base + "/job.json")).object();
        const QString phase = job.value("phase").toString();
        QVERIFY(!phase.isEmpty());
        if (phase == "packing") QCOMPARE(difference(before, w.all()), QByteArray());
        QJsonObject o = w.run(phase == "packing" ? "pack" : "goon");
        QVERIFY2(o.value("ok").toBool(), QJsonDocument(o).toJson().constData());
        QCOMPARE(o.value("phase").toString(), QString("away"));
        QVERIFY(w.gone());
        QCOMPARE(storesOn(w.root + "/Blue").size(), 1);
        o = w.run("unpack");
        QVERIFY2(o.value("ok").toBool(), QJsonDocument(o).toJson().constData());
        QCOMPARE(difference(before, w.all()), QByteArray());
        QVERIFY(!QFile::exists(w.base + "/arriving"));
        QVERIFY(!QFile::exists(w.base + "/leaving"));
    }

    void killedWhileUnpacking_data()
    {
        QTest::addColumn<QByteArray>("at");
        for (const char *k : unpackingSteps)
            QTest::newRow(k) << QByteArray(k);
    }
    void killedWhileUnpacking()
    {
        if (!haveRestic()) QSKIP("restic isn't installed here: this trip was NOT tested (Debian package restic)");
        QFETCH(QByteArray, at);
        World w;
        const auto before = w.all();
        QVERIFY(w.run("pack").value("ok").toBool());
        bool killed = false;
        w.run("unpack", at, "velvet-harbour-nine-comet-lamp", &killed);
        QVERIFY2(killed, "it never got there");
        const QJsonObject o = w.run("unpack");
        if (at != "home") QVERIFY2(o.value("ok").toBool(), QJsonDocument(o).toJson().constData());
        QCOMPARE(difference(before, w.all()), QByteArray());
        QVERIFY(!QFile::exists(w.base + "/arriving"));
    }

    void bothStayWhenTheTripMadeOneToo()
    {
        if (!haveRestic()) QSKIP("restic isn't installed here: this trip was NOT tested (Debian package restic)");
        World w;
        QVERIFY(w.run("pack").value("ok").toBool());
        put(w.home + "/Documents/letter.txt", "Written on the trip");
        put(w.home + "/Documents/new.txt", "new");
        put(w.home + "/Pictures/Family/a.jpg", random(200000, 3));            // the same picture again
        const QJsonObject o = w.run("unpack");
        QVERIFY2(o.value("ok").toBool(), QJsonDocument(o).toJson().constData());
        QCOMPARE(readFile(w.home + "/Documents/letter.txt"), QByteArray("Written on the trip"));
        QCOMPARE(readFile(w.home + "/Documents/letter (from home).txt"), QByteArray("Dear all"));
        QCOMPARE(readFile(w.home + "/Documents/new.txt"), QByteArray("new"));
        QCOMPARE(o.value("report").toObject().value("both").toInt(), 1);
        QVERIFY(!QFile::exists(w.home + "/Pictures/Family/a (from home).jpg"));
    }

    void aDamagedDriveLosesOnlyWhatItLost()
    {
        if (!haveRestic()) QSKIP("restic isn't installed here: this trip was NOT tested (Debian package restic)");
        World w;
        const auto before = w.all();
        QVERIFY(w.run("pack").value("ok").toBool());
        // A bad spot in the biggest pack: in the middle of one.bin
        QByteArray pack;
        qint64 size = 0;
        Manifest m;
        QList<WalkProblem> p;
        walk(w.store, "data", &m, &p);
        for (const Entry &e : m.entries) if (e.type == 'f' && e.size > size) { size = e.size; pack = w.store + '/' + e.path; }
        ::chmod(pack.constData(), 0600);
        const int fd = ::open(pack.constData(), O_WRONLY);
        QCOMPARE(qint64(::pwrite(fd, "damage", 6, size / 3)), qint64(6));
        ::close(fd);
        const QJsonObject o = w.run("unpack");
        QVERIFY2(o.value("ok").toBool(), QJsonDocument(o).toJson().constData());
        const QJsonArray damaged = o.value("report").toObject().value("damaged").toArray();
        QVERIFY2(damaged.size() >= 1 && damaged.size() <= 4, QJsonDocument(o).toJson().constData());
        auto expected = before;
        for (const QJsonValue &v : damaged) expected.remove("/" + v.toString().toUtf8());
        QCOMPARE(difference(expected, w.all()), QByteArray());                 // nothing half-right was put in place
    }

    void damagedSettingsAreSaid_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::addColumn<QString>("said");
        QTest::newRow("the accounts") << QByteArray("traces.json") << QStringLiteral("settingsDamaged");
        QTest::newRow("the passwords") << QByteArray("passwords") << QStringLiteral("passwordsDamaged");
    }
    void damagedSettingsAreSaid()
    {
        if (!haveRestic()) QSKIP("restic isn't installed here: this trip was NOT tested (Debian package restic)");
        QFETCH(QByteArray, name);
        QFETCH(QString, said);
        World w;
        QVERIFY(w.run("pack").value("ok").toBool());
        qputenv("ZIRAH_TRAVEL_SPOIL", w.base + "/arriving/files:" + name);
        const QJsonObject o = w.run("unpack");
        qunsetenv("ZIRAH_TRAVEL_SPOIL");
        QVERIFY2(o.value("ok").toBool(), QJsonDocument(o).toJson().constData());
        const QJsonObject report = o.value("report").toObject();
        QVERIFY2(report.value(said).toBool(), QJsonDocument(o).toJson().constData());
        QVERIFY(!report.contains("damaged"));                                  // (none of the person's own files)
        QCOMPARE(readFile(w.home + "/Documents/letter.txt"), QByteArray("Dear all"));
    }

    void aSecondDriveHasItToo_data()
    {
        QTest::addColumn<QByteArray>("at");
        for (const char *k : {"", "second", "second:4"}) QTest::newRow(*k ? k : "all the way") << QByteArray(k);
    }
    void aSecondDriveHasItToo()
    {
        if (!haveRestic()) QSKIP("restic isn't installed here: this trip was NOT tested (Debian package restic)");
        QFETCH(QByteArray, at);
        World w;
        const auto before = w.all();
        const QByteArray second = w.root + "/Green/Zirah Travel/trip1";
        qputenv("ZIRAH_TRAVEL_SECOND", second);
        if (!at.isEmpty()) {
            bool killed = false;
            w.run("pack", at, "velvet-harbour-nine-comet-lamp", &killed);
            QVERIFY2(killed, "it never got there");
            QCOMPARE(difference(before, w.all()), QByteArray());
        }
        QJsonObject o = w.run("pack");
        QVERIFY2(o.value("ok").toBool(), QJsonDocument(o).toJson().constData());
        QCOMPARE(storesOn(w.root + "/Green").size(), 1);
        // The first one gets a bad spot: the second has those files
        QByteArray pack;
        qint64 size = 0;
        Manifest m;
        QList<WalkProblem> p;
        walk(w.store, "data", &m, &p);
        for (const Entry &e : m.entries) if (e.type == 'f' && e.size > size) { size = e.size; pack = w.store + '/' + e.path; }
        ::chmod(pack.constData(), 0600);
        const int fd = ::open(pack.constData(), O_WRONLY);
        QCOMPARE(qint64(::pwrite(fd, "damage", 6, size / 3)), qint64(6));
        ::close(fd);
        o = w.run("unpack");
        qunsetenv("ZIRAH_TRAVEL_SECOND");
        QVERIFY2(o.value("ok").toBool(), QJsonDocument(o).toJson().constData());
        QVERIFY(!o.value("report").toObject().contains("damaged"));
        QVERIFY(o.value("report").toObject().value("second").toInt() >= 1);
        QCOMPARE(difference(before, w.all()), QByteArray());
    }

    // Only the first one was plugged in: what it couldn't give comes from the other one, later
    void theOtherDriveLater_data()
    {
        QTest::addColumn<QByteArray>("at");
        for (const char *k : {"", "restored", "placed:3"}) QTest::newRow(*k ? k : "all the way") << QByteArray(k);
    }
    void theOtherDriveLater()
    {
        if (!haveRestic()) QSKIP("restic isn't installed here: this trip was NOT tested (Debian package restic)");
        QFETCH(QByteArray, at);
        World w;
        const auto before = w.all();
        const QByteArray second = w.root + "/Green/Zirah Travel/trip1";
        qputenv("ZIRAH_TRAVEL_SECOND", second);
        QJsonObject o = w.run("pack");
        qunsetenv("ZIRAH_TRAVEL_SECOND");
        QVERIFY2(o.value("ok").toBool(), QJsonDocument(o).toJson().constData());
        damage(w.store);
        o = w.run("unpack");
        QVERIFY(o.value("ok").toBool());
        QVERIFY(o.value("report").toObject().value("damaged").toArray().size() >= 1);
        const auto almost = w.all();
        w.store = second;
        QCOMPARE(w.run("other", {}, "not the password at all").value("kind").toString(), QStringLiteral("password"));
        QCOMPARE(difference(almost, w.all()), QByteArray());
        if (!at.isEmpty()) {
            bool killed = false;
            w.run("other", at, "velvet-harbour-nine-comet-lamp", &killed);
            QVERIFY2(killed, "it never got there");
        }
        o = w.run("other");
        QVERIFY2(o.value("ok").toBool(), QJsonDocument(o).toJson().constData());
        QCOMPARE(o.value("phase").toString(), QStringLiteral("home"));
        QVERIFY(!o.value("report").toObject().contains("damaged"));
        QVERIFY(!o.value("report").toObject().contains("both"));
        QCOMPARE(o.value("extra").toObject().value("second").toObject().value("driveUuid").toString(), QStringLiteral("AA-1"));
        QCOMPARE(difference(before, w.all()), QByteArray());
    }

    // ---- the stricter locks (../locks: zirah-securityd's overlay) ------------------------------------
    void theLocksGoBack()
    {
        Locks l;
        QVERIFY(!l.anyone("finger"));
        QVERIFY(!l.setWanted(1000, "nothing", false));
        QVERIFY(!l.setAway(0, true));                                 // nobody's but a person's
        // A switch turned off before the trip is remembered, and loosens nothing
        QVERIFY(!l.loosens(1000, "vpn", false));
        QVERIFY(l.setWanted(1000, "vpn", false));
        QVERIFY(l.setAway(1000, true));
        QVERIFY(!l.setAway(1000, true));                              // once is enough
        for (const QString &n : Locks::names()) QCOMPARE(l.has(1000, n), n != "vpn");
        QVERIFY(!l.has(1001, "finger"));                              // another person here isn't away
        QVERIFY(l.anyone("idle"));
        QVERIFY(l.loosens(1000, "usb", false));                       // now a password is asked
        QVERIFY(!l.loosens(1000, "vpn", true));
        QVERIFY(l.setWanted(1000, "usb", false));
        // After a restart it's the same
        Locks again;
        again.load(QJsonDocument::fromJson(QJsonDocument(l.saved()).toJson()).object());
        QCOMPARE(again.toJson(1000), l.toJson(1000));
        QVERIFY(again.has(1000, "finger") && !again.has(1000, "usb") && !again.has(1000, "vpn"));
        // Somebody else leaves too; the first comes home: what holds for the computer stays until both are
        QVERIFY(again.setAway(1001, true));
        QVERIFY(again.setAway(1000, false));
        QVERIFY(!again.has(1000, "finger") && again.has(1001, "finger") && again.anyone("idle"));
        QVERIFY(again.setAway(1001, false));
        for (const QString &n : Locks::names()) QVERIFY(!again.anyone(n));
        // Nothing of what was chosen before was touched, so there's nothing to put back; rubbish in the file is nobody's
        Locks odd;
        odd.load({{"root", QJsonObject{{"away", true}}}, {"0", QJsonObject{{"away", true}}}, {"1000", "away"}});
        for (const QString &n : Locks::names()) QVERIFY(!odd.anyone(n));
    }

    void foldersNobodyWritesTo()
    {
        if (!haveRestic()) QSKIP("restic isn't installed here: this trip was NOT tested (Debian package restic)");
        World w;
        ::chmod((w.home + "/Work").constData(), 0555);
        const auto before = w.all();
        QJsonObject o = w.run("pack");
        QVERIFY2(o.value("ok").toBool(), QJsonDocument(o).toJson().constData());
        QVERIFY(w.gone());
        // The trip made folders of the same names, one of them shut too
        put(w.home + "/Work/on the trip.txt", "new");
        makeFolders(w.home + "/Work/locked", 0755);
        ::chmod((w.home + "/Work/locked").constData(), 0555);
        o = w.run("unpack");
        QVERIFY2(o.value("ok").toBool(), QJsonDocument(o).toJson().constData());
        QCOMPARE(readFile(w.home + "/Work/on the trip.txt"), QByteArray("new"));
        ::unlink((w.home + "/Work/on the trip.txt").constData());
        ::chmod((w.home + "/Work").constData(), 0555);
        QCOMPARE(difference(before, w.all()), QByteArray());
        QVERIFY(!QFile::exists(w.base + "/arriving"));
    }

    // The disk can't take what was written, once, at each place where that is asked: nothing is said to be done that isn't
    void aDiskThatFailsOnce()
    {
        if (!haveRestic()) QSKIP("restic isn't installed here: this trip was NOT tested (Debian package restic)");
        World w;
        const auto before = w.all();
        int failed = 0;
        auto until = [&](const QString &want) {
            QJsonObject job;
            QSet<QString> been;                 // (a step reached for the first time: its first flush fails next, then its second…)
            for (int n = 1; n < 40;) {
                const QString phase = job.value("phase").toString();
                qputenv("ZIRAH_TRAVEL_DISK_FAILS", QByteArray::number(n));
                const QJsonObject o = w.run(want == "home" ? "unpack" : phase.isEmpty() || phase == "packing" ? "pack" : "goon");
                qunsetenv("ZIRAH_TRAVEL_DISK_FAILS");
                job = QJsonDocument::fromJson(readFile(w.base + "/job.json")).object();
                if (o.value("ok").toBool()) return job.value("phase").toString() == want;
                ++failed;
                // What it says in memory is what it has written down
                if (!job.isEmpty() && (o.value("phase") != job.value("phase") || o.value("step") != job.value("step"))) { qWarning() << "said" << o << "written" << job; return false; }
                const QString now = job.value("phase").toString();
                if ((now.isEmpty() || now == "packing") && !difference(before, w.all()).isEmpty()) { qWarning() << "packing, and" << difference(before, w.all()); return false; }
                if (now == "away" && !w.gone()) { qWarning() << "away, and not gone"; return false; }
                const QString step = now + job.value("step").toString();
                n = been.contains(step) ? n + 1 : 1;
                been.insert(step);
            }
            return false;
        };
        QVERIFY(until("away"));
        QVERIFY(w.gone());
        QVERIFY(until("home"));
        QCOMPARE(difference(before, w.all()), QByteArray());
        QVERIFY(!QFile::exists(w.base + "/arriving"));
        QVERIFY(!QFile::exists(w.base + "/leaving"));
        QVERIFY2(failed > 25, QByteArray::number(failed).constData());
    }

    void aDriveThatLiesKeepsEverythingHere()
    {
        if (!haveRestic()) QSKIP("restic isn't installed here: this trip was NOT tested (Debian package restic)");
        World w;
        const auto before = w.all();
        // A restic whose dump changes one byte, as a bad drive would (its own checks aside)
        const QByteArray liar = w.root + "/restic";
        put(liar, "#!/bin/sh\ncase \" $* \" in *\" dump \"*) /usr/bin/restic \"$@\" | sed 's/Plan A/Plan B/';; *) exec /usr/bin/restic \"$@\";; esac\n", 0755);
        qputenv("ZIRAH_RESTIC", liar);
        const QJsonObject o = w.run("pack");
        qunsetenv("ZIRAH_RESTIC");
        QVERIFY(!o.value("ok").toBool());
        QCOMPARE(o.value("phase").toString(), QString("packing"));
        QCOMPARE(difference(before, w.all()), QByteArray());
    }

    void anOpenFileStopsIt()
    {
        if (!haveRestic()) QSKIP("restic isn't installed here: this trip was NOT tested (Debian package restic)");
        World w;
        const auto before = w.all();
        const int fd = ::open((w.home + "/Work/plan.txt").constData(), O_WRONLY | O_APPEND);
        const QJsonObject o = w.run("pack");
        QCOMPARE(o.value("kind").toString(), QString("busy"));
        QCOMPARE(o.value("names").toArray().at(0).toString(), QString("Work/plan.txt"));
        QCOMPARE(difference(before, w.all()), QByteArray());
        ::close(fd);
        QVERIFY(w.run("pack").value("ok").toBool());
        QVERIFY(w.gone());
    }

    void tracesOut()
    {
        const QByteArray json = R"({"recent":["/home/ana/Work/plan.txt","/home/ana/Trips/a.txt",{"path":"file:///home/ana/Work/a%20b.txt","at":1}],"other":{"/home/ana/Work/x":3,"keep":true},"last":"/home/ana/Workshop/no"})";
        TextTraces t({"/home/ana/Work", "/home/ana/Pictures/Family"});
        QJsonObject removed;
        const QByteArray rest = t.fromJson(json, &removed);
        const QJsonObject o = QJsonDocument::fromJson(rest).object();
        QCOMPARE(o.value("recent").toArray().size(), 1);
        QCOMPARE(o.value("other").toObject().keys(), QStringList("keep"));
        QCOMPARE(o.value("last").toString(), QString("/home/ana/Workshop/no"));
        QVERIFY(!rest.contains("plan.txt"));
        const QByteArray back = t.intoJson(rest, removed);
        const QJsonObject b = QJsonDocument::fromJson(back).object();
        QCOMPARE(b.value("recent").toArray().size(), 3);
        QCOMPARE(b.value("recent").toArray().at(0).toString(), QString("/home/ana/Work/plan.txt"));
        QCOMPARE(b.value("other").toObject().value("/home/ana/Work/x").toInt(), 3);
        QCOMPARE(QJsonDocument::fromJson(t.intoJson(back, removed)), QJsonDocument::fromJson(back));   // twice is once

        QByteArray lines = "100 /home/ana/Work/plan.txt\n200 /home/ana/Trips/a.txt\n", gone;
        const QByteArray left = t.fromLines(lines, &gone);
        QCOMPARE(left, QByteArray("200 /home/ana/Trips/a.txt\n"));
        QCOMPARE(t.intoLines(left, gone).count('\n'), 2);
        QCOMPARE(t.intoLines(t.intoLines(left, gone), gone).count('\n'), 2);
    }
};

// Two programs of one file: killing a trip at every step takes minutes, so it's
// zirah-travel-kills-tests; the rest is zirah-travel-tests. Names of tests on
// the command line run those.
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    TestTravel t;
    QStringList args = app.arguments();
    bool named = false;
    for (int i = 1; i < args.size(); ++i) named = named || !args.at(i).startsWith(u'-');
#ifdef ZIRAH_TRAVEL_KILLS
    const bool kills = true;
#else
    const bool kills = false;
#endif
    if (!named) {
        QStringList all;
        for (int i = TestTravel::staticMetaObject.methodOffset(); i < TestTravel::staticMetaObject.methodCount(); ++i) {
            const QMetaMethod m = TestTravel::staticMetaObject.method(i);
            const QString name = QString::fromLatin1(m.name());
            if (m.access() != QMetaMethod::Private || m.parameterCount() != 0 || name.endsWith(u"_data") || (name.startsWith(u"killed") || name.startsWith(u"aDiskThatFails")) != kills) continue;
            if (name == "killedWhilePacking") for (const char *k : packingSteps) all << name + u':' + QLatin1String(k);
            else if (name == "killedWhileUnpacking") for (const char *k : unpackingSteps) all << name + u':' + QLatin1String(k);
            else if (name == "aDiskThatFailsOnce") all.prepend(name);                // the longest first
            else all << name;
        }
        return sideBySide(all);
    }
    return QTest::qExec(&t, args);
}
#include "tst_travel.moc"
