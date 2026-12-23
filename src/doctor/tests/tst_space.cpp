// SPDX-License-Identifier: GPL-3.0-or-later
// Space, exact copies and temporary files (core/spacescan.h, copyfinder.h,
// tempscan.h), on made-up folders: the commands' outputs, a home folder, a
// Trash, /proc and /sys are all written here.
#include "copyfinder.h"
#include "spacescan.h"
#include "tempscan.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QTemporaryDir>
#include <QTest>

#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

namespace
{
constexpr qint64 kDay = 24 * 3600;

void write(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(bytes);
}

// Last changed and opened `days` ago (negative: in the future)
void age(const QString &path, qint64 days)
{
    const qint64 t = QDateTime::currentSecsSinceEpoch() - days * kDay;
    struct timeval tv[2] = {{time_t(t), 0}, {time_t(t), 0}};
    ::lutimes(QFile::encodeName(path).constData(), tv);
}

// A whole folder, inside first (writing a child changes its folder's time)
void ageAll(const QString &path, qint64 days)
{
    const QFileInfo fi(path);
    if (fi.isDir() && !fi.isSymLink())
        for (const QString &c : QDir(path).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) ageAll(path + u'/' + c, days);
    age(path, days);
}

QByteArray bytes(int n, char fill, int salt = 0)
{
    QByteArray b(n, fill);
    for (int i = 0; i < n; i += 997) b[i] = char((i / 997 + salt) & 0x7f);
    return b;
}
}

class TstSpace : public QObject
{
    Q_OBJECT
private slots:
    void systemDf();
    void boxes();
    void flatpakAndLeftovers();
    void trash();
    void models();
    void segments();
    void homeWalk();
    void diskModel();
    void copies();
    void copiesKeep();
    void temps();
    void tempsSmall();
};

void TstSpace::systemDf()
{
    // podman system df --format json
    const QByteArray summary = R"([{"Type":"Images","Total":5,"Active":2,"RawSize":9000000000,"RawReclaimable":6000000000,"Size":"9GB"},
                                  {"Type":"Containers","Total":3,"Active":1,"RawSize":500000000,"RawReclaimable":0},
                                  {"Type":"Local Volumes","Total":1,"Active":1,"RawSize":200000000,"RawReclaimable":0}])";
    const doctor::space::Images a = doctor::space::parseSystemDf(summary);
    QVERIFY(a.known);
    QCOMPARE(a.unusedBytes, qint64(6000000000));
    QCOMPARE(a.unused, 3);
    QCOMPARE(a.all(), qint64(9700000000));
    // Podman's API shape, as Lockers reads it
    const QByteArray api = R"({"Images":[{"Size":100,"Containers":0},{"Size":300,"Containers":2}],"Containers":[{"RWSize":40}],"Volumes":[{"Size":7}]})";
    const doctor::space::Images b = doctor::space::parseSystemDf(api);
    QVERIFY(b.known);
    QCOMPARE(b.unusedBytes, qint64(100));
    QCOMPARE(b.unused, 1);
    QCOMPARE(b.all(), qint64(447));
    QVERIFY(!doctor::space::parseSystemDf("not json").known);
    QVERIFY(!doctor::space::parseSystemDf("{}").known);
}

void TstSpace::boxes()
{
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const QByteArray ps = QStringLiteral(R"([
        {"Names":["fedora"],"State":"exited","StartedAt":%1,"ExitedAt":%2,"Created":%3,"Labels":{"org.zirah.box":"1","org.zirah.box.system":"Fedora 41"},"Size":{"rootFsSize":900,"rwSize":700}},
        {"Names":["debian"],"State":"running","StartedAt":%4,"ExitedAt":-62135596800,"Labels":{"org.zirah.box":"1"}},
        {"Names":["web"],"State":"exited","StartedAt":%1,"Labels":{"org.zirah.lockers":"1"}}])")
                              .arg(now - 80 * kDay).arg(now - 79 * kDay).arg(now - 200 * kDay).arg(now - 1).toUtf8();
    const QList<doctor::space::Box> b = doctor::space::parseBoxes(ps);
    QCOMPARE(b.size(), 2);     // "web" is a container, not a box
    QCOMPARE(b.at(0).name, QStringLiteral("fedora"));
    QCOMPARE(b.at(0).system, QStringLiteral("Fedora 41"));
    QCOMPARE(b.at(0).bytes, qint64(700));
    QCOMPARE(b.at(0).lastUsed, now - 79 * kDay);
    QVERIFY(doctor::space::boxIsOld(b.at(0), now - 30 * kDay));
    QVERIFY(b.at(1).running);
    QVERIFY(!doctor::space::boxIsOld(b.at(1), now - 30 * kDay));
    // Never known when used: not called old
    QVERIFY(!doctor::space::boxIsOld(doctor::space::Box{}, now));
}

void TstSpace::flatpakAndLeftovers()
{
    const QSet<QString> ids = doctor::space::parseFlatpakList("org.mozilla.firefox\norg.example.Cutter\n\nApplication ID\n  org.zirah.Thing  \n");
    QCOMPARE(ids, (QSet<QString>{"org.mozilla.firefox", "org.example.Cutter", "org.zirah.Thing"}));
    QCOMPARE(doctor::space::nameFromId(QStringLiteral("org.example.PadTool")), QStringLiteral("Pad Tool"));
    QCOMPARE(doctor::space::nameFromId(QStringLiteral("com.example.old_chat")), QStringLiteral("Old chat"));

    QTemporaryDir t;
    const QString var = t.path() + QStringLiteral("/.var/app"), root = t.path() + QStringLiteral("/flatpak/app");
    write(var + QStringLiteral("/org.example.Cutter/config/a.conf"), "installed");
    write(var + QStringLiteral("/org.example.Kept/config/a.conf"), "its app folder is there");
    QDir().mkpath(root + QStringLiteral("/org.example.Kept"));
    write(var + QStringLiteral("/org.example.PadTool/data/big.bin"), QByteArray(20000, 'x'));
    write(var + QStringLiteral("/org.example.Fresh/data/new.bin"), "still written to");
    ageAll(var + QStringLiteral("/org.example.PadTool"), 40);
    ageAll(var + QStringLiteral("/org.example.Cutter"), 40);
    ageAll(var + QStringLiteral("/org.example.Kept"), 40);
    const auto left = doctor::space::findLeftovers(var, ids, {root}, QDateTime::currentSecsSinceEpoch());
    QCOMPARE(left.size(), 1);
    QCOMPARE(left.first().id, QStringLiteral("org.example.PadTool"));
    QCOMPARE(left.first().name, QStringLiteral("Pad Tool"));
    QVERIFY(left.first().bytes >= 20000);
}

void TstSpace::trash()
{
    QTemporaryDir t;
    const QString trash = t.path() + QStringLiteral("/Trash");
    write(trash + QStringLiteral("/files/old.txt"), QByteArray(5000, 'a'));
    write(trash + QStringLiteral("/files/folder/inside.txt"), QByteArray(3000, 'b'));
    write(trash + QStringLiteral("/info/old.txt.trashinfo"), "[Trash Info]\nPath=/home/sam/old.txt\nDeletionDate=2026-03-05T10:00:00\n");
    write(trash + QStringLiteral("/info/folder.trashinfo"), "[Trash Info]\nPath=/home/sam/folder\nDeletionDate=2026-11-01T09:30:00\n");
    const doctor::space::Trash tr = doctor::space::readTrash(trash);
    QCOMPARE(tr.count, 2);
    QVERIFY(tr.bytes >= 8000);
    QCOMPARE(QDateTime::fromSecsSinceEpoch(tr.oldest).date(), QDate(2026, 3, 5));
    QVERIFY(doctor::space::emptyTrash(trash));
    QCOMPARE(doctor::space::readTrash(trash).count, 0);
    QVERIFY(QDir(trash + QStringLiteral("/files")).exists());     // the folders stay, only what's in them goes
    QCOMPARE(doctor::space::readTrash(t.path() + QStringLiteral("/none")).count, 0);
}

void TstSpace::models()
{
    const QByteArray status = R"({"present":true,"model":"small","models":[
        {"id":"small","name":"Small 3B","installed":true,"inUse":true,"bytes":2000},
        {"id":"large","name":"Large 7B","installed":true,"inUse":false,"bytes":4400,"since":"2026-08-01"},
        {"id":"other","name":"Other","installed":false,"inUse":false,"bytes":9}]})";
    const auto m = doctor::space::idleModels(status);
    QCOMPARE(m.size(), 1);
    QCOMPARE(m.first().id, QStringLiteral("large"));
    QCOMPARE(m.first().bytes, qint64(4400));
    QCOMPARE(m.first().since, QStringLiteral("2026-08-01"));
    QVERIFY(doctor::space::idleModels("").isEmpty());
}

void TstSpace::segments()
{
    doctor::space::Disk d;
    d.total = 1000;
    d.free = 100;
    d.used = 900;
    const QVariantList s = doctor::space::segments(d, {{"files", 400}, {"apps", 100}, {"cango", 50}, {"system", 0}, {"lockers", -5}});
    QCOMPARE(s.size(), 4);      // apps, files, cango, other (no empty system, no negative lockers)
    QCOMPARE(s.at(0).toMap().value("kind").toString(), QStringLiteral("apps"));
    QCOMPARE(s.at(1).toMap().value("kind").toString(), QStringLiteral("files"));
    QCOMPARE(s.at(3).toMap().value("kind").toString(), QStringLiteral("other"));
    QCOMPARE(s.at(3).toMap().value("bytes").toLongLong(), qint64(350));
    QCOMPARE(s.at(1).toMap().value("share").toDouble(), 0.4);
    // Counted more than is used: never past it
    const QVariantList over = doctor::space::segments(d, {{"files", 5000}});
    QCOMPARE(over.size(), 1);
    QCOMPARE(over.first().toMap().value("bytes").toLongLong(), qint64(900));
    QVERIFY(doctor::space::segments(doctor::space::Disk{}, {{"files", 1}}).isEmpty());
}

void TstSpace::homeWalk()
{
    QTemporaryDir t;
    const QString home = t.path() + QStringLiteral("/home");
    const QString dl = home + QStringLiteral("/Downloads");
    write(dl + QStringLiteral("/old-installer.iso"), QByteArray(40000, 'i'));
    write(dl + QStringLiteral("/sub/old-photo.jpg"), QByteArray(9000, 'p'));
    write(dl + QStringLiteral("/new.pdf"), QByteArray(4000, 'n'));
    write(dl + QStringLiteral("/movie.mkv.part"), QByteArray(4000, 'm'));
    write(dl + QStringLiteral("/.zirah-download-ab12.part"), QByteArray(4000, 'z'));
    ageAll(dl + QStringLiteral("/old-installer.iso"), 120);
    ageAll(dl + QStringLiteral("/sub"), 100);
    ageAll(dl + QStringLiteral("/movie.mkv.part"), 120);
    ageAll(dl + QStringLiteral("/.zirah-download-ab12.part"), 120);
    // An old project with its node_modules, a new one, and a "build" with no project beside it
    write(home + QStringLiteral("/Code/site/package.json"), "{}");
    write(home + QStringLiteral("/Code/site/node_modules/left-pad/index.js"), QByteArray(30000, 'j'));
    ageAll(home + QStringLiteral("/Code/site"), 200);
    write(home + QStringLiteral("/Code/tool/Cargo.toml"), "[package]");
    write(home + QStringLiteral("/Code/tool/target/debug/tool"), QByteArray(30000, 'r'));
    write(home + QStringLiteral("/Code/notes/build/plan.txt"), "just a folder called build");
    ageAll(home + QStringLiteral("/Code/notes"), 200);
    // Not the person's files: hidden ones, and Lockers' data
    write(home + QStringLiteral("/.cache/big"), QByteArray(500000, 'c'));
    write(home + QStringLiteral("/Linux files/fedora/huge"), QByteArray(500000, 'l'));

    qint64 seen = 0;
    const doctor::space::HomeScan s = doctor::space::scanHome(home, dl, {home + QStringLiteral("/Linux files")},
                                                              QDateTime::currentSecsSinceEpoch() - 90 * kDay, [&](qint64 n) { seen = n; });
    QVERIFY(!s.stopped);
    QVERIFY(seen > 0);
    QVERIFY(s.files >= 40000 + 9000 + 4000 + 30000 + 30000);
    QVERIFY(s.files < 500000);      // neither .cache nor Linux files
    QCOMPARE(s.downloads.size(), 2);
    QCOMPARE(QFileInfo(s.downloads.at(0).path).fileName(), QStringLiteral("old-installer.iso"));   // the biggest first
    QCOMPARE(QFileInfo(s.downloads.at(1).path).fileName(), QStringLiteral("old-photo.jpg"));
    QCOMPARE(s.builds.size(), 1);   // the Rust one was just written; "notes/build" has no project file
    QCOMPARE(s.builds.first().kind, QStringLiteral("node"));
    QVERIFY(s.builds.first().path.endsWith(QLatin1String("/Code/site/node_modules")));
    QVERIFY(s.builds.first().bytes >= 30000);

    QCOMPARE(doctor::space::buildKind(QStringLiteral("target"), {QStringLiteral("pom.xml")}), QStringLiteral("rust"));
    QCOMPARE(doctor::space::buildKind(QStringLiteral("build"), {QStringLiteral("meson.build")}), QStringLiteral("build"));
    QVERIFY(doctor::space::buildKind(QStringLiteral("node_modules"), {}).isEmpty());
    QVERIFY(doctor::space::isPartial(QStringLiteral("a.CRDOWNLOAD")));
    QVERIFY(!doctor::space::isPartial(QStringLiteral(".part")));

    // Stopped at once: says so, and ends
    std::atomic_bool stop{true};
    QVERIFY(doctor::space::scanHome(home, dl, {}, 0, {}, &stop).stopped);
}

void TstSpace::diskModel()
{
    QTemporaryDir t;
    const QString r = t.path();
    write(r + QStringLiteral("/proc/self/mountinfo"),
          "22 1 259:2 / / rw,relatime shared:1 - ext4 /dev/nvme0n1p2 rw\n"
          "30 22 253:0 / /home rw,relatime shared:2 - ext4 /dev/mapper/home rw\n"
          "40 22 0:35 / /tmp rw shared:3 - tmpfs tmpfs rw\n");
    // /home: an encrypted part of nvme0n1
    write(r + QStringLiteral("/sys/class/block/dm-0/dm/name"), "home\n");
    QDir().mkpath(r + QStringLiteral("/sys/class/block/dm-0/slaves/nvme0n1p3"));
    write(r + QStringLiteral("/sys/class/block/nvme0n1p3/partition"), "3\n");
    write(r + QStringLiteral("/sys/class/block/nvme0n1p2/partition"), "2\n");
    write(r + QStringLiteral("/sys/class/block/nvme0n1/device/model"), "Kestrel NVMe   512GB  \n");
    QCOMPARE(doctor::space::diskModel(QStringLiteral("/home/sam"), r), QStringLiteral("Kestrel NVMe 512GB"));
    QCOMPARE(doctor::space::diskModel(QStringLiteral("/usr"), r), QStringLiteral("Kestrel NVMe 512GB"));
    QVERIFY(doctor::space::diskModel(QStringLiteral("/tmp/x"), r).isEmpty());   // memory, not a disk
    QVERIFY(doctor::space::diskModel(QStringLiteral("/home"), r + QStringLiteral("/none")).isEmpty());
}

void TstSpace::copies()
{
    QTemporaryDir t;
    const QString home = t.path() + QStringLiteral("/home");
    const QByteArray photo = bytes(300000, 'a');
    write(home + QStringLiteral("/Pictures/2026/beach.jpg"), photo);
    write(home + QStringLiteral("/Downloads/beach.jpg"), photo);
    write(home + QStringLiteral("/Desktop/beach (copy).jpg"), photo);
    // The same size and the same first and last 64 KB, but not the same in the middle
    QByteArray middle = photo;
    middle[150000] = char(middle[150000] ^ 0x55);
    write(home + QStringLiteral("/Documents/almost.jpg"), middle);
    // The same size, different at the end
    QByteArray end = photo;
    end[end.size() - 1] = char(end[end.size() - 1] ^ 0x55);
    write(home + QStringLiteral("/Documents/end.jpg"), end);
    // Not copies: a hard link, a symbolic link, hidden folders, Lockers' data, small files
    QVERIFY(::link(QFile::encodeName(home + QStringLiteral("/Pictures/2026/beach.jpg")).constData(),
                   QFile::encodeName(home + QStringLiteral("/Pictures/linked.jpg")).constData()) == 0);
    QVERIFY(QFile::link(home + QStringLiteral("/Pictures/2026/beach.jpg"), home + QStringLiteral("/Pictures/shortcut.jpg")));
    write(home + QStringLiteral("/.cache/beach.jpg"), photo);
    write(home + QStringLiteral("/Music/.hidden/beach.jpg"), photo);
    write(home + QStringLiteral("/Linux files/fedora/beach.jpg"), photo);
    write(home + QStringLiteral("/Documents/small-a.txt"), "tiny");
    write(home + QStringLiteral("/Documents/small-b.txt"), "tiny");
    // A second group: two videos, the older one kept
    const QByteArray film = bytes(200000, 'f', 7);
    write(home + QStringLiteral("/Videos/Birthday.mp4"), film);
    write(home + QStringLiteral("/Videos/Old/Birthday.mp4"), film);
    age(home + QStringLiteral("/Videos/Old/Birthday.mp4"), 300);

    int stages[2] = {0, 0};
    const doctor::copies::Progress progress = [&](int stage, qint64, qint64) { ++stages[stage]; };
    const QList<doctor::copies::File> files = doctor::copies::candidates(home, {home + QStringLiteral("/Linux files")}, 100000, progress);
    // beach ×3 + linked (a second name), almost, end, two videos
    QCOMPARE(files.size(), 8);
    doctor::copies::Counts counts;
    const QList<doctor::copies::Group> groups = doctor::copies::findCopies(files, home, progress, nullptr, &counts);
    QVERIFY(stages[0] > 0);
    QVERIFY(stages[1] > 0);
    QCOMPARE(groups.size(), 2);
    const doctor::copies::Group &beach = groups.at(0);     // the biggest waste first
    QCOMPARE(beach.files.size(), 3);
    QCOMPARE(beach.spare(), qint64(600000));
    QVERIFY(beach.files.at(beach.keep).path.contains(QLatin1String("/Pictures/")));
    for (const doctor::copies::File &f : beach.files) {
        QVERIFY(!f.path.contains(QLatin1String("almost")));
        QVERIFY(!f.path.contains(QLatin1String("end.jpg")));
    }
    const doctor::copies::Group &video = groups.at(1);
    QCOMPARE(video.files.size(), 2);
    QVERIFY(video.files.at(video.keep).path.endsWith(QLatin1String("/Old/Birthday.mp4")));
    QCOMPARE(counts.looked, qint64(8));
    QCOMPARE(counts.exact, qint64(5));
    QVERIFY(counts.sameSize >= counts.sameEdges);
    QVERIFY(counts.sameEdges >= counts.sameHash);
    QVERIFY(counts.sameHash >= counts.exact);

    QVERIFY(doctor::copies::sameBytes(home + QStringLiteral("/Pictures/2026/beach.jpg"), home + QStringLiteral("/Downloads/beach.jpg")));
    QVERIFY(!doctor::copies::sameBytes(home + QStringLiteral("/Pictures/2026/beach.jpg"), home + QStringLiteral("/Documents/almost.jpg")));
    QCOMPARE(doctor::copies::edgesHash(home + QStringLiteral("/Pictures/2026/beach.jpg"), photo.size()),
             doctor::copies::edgesHash(home + QStringLiteral("/Documents/almost.jpg"), photo.size()));
    QVERIFY(doctor::copies::fullHash(home + QStringLiteral("/Documents/almost.jpg"))
            != doctor::copies::fullHash(home + QStringLiteral("/Pictures/2026/beach.jpg")));
    QVERIFY(doctor::copies::fullHash(home + QStringLiteral("/none")).isEmpty());

    // Stopped: ends with nothing claimed
    std::atomic_bool stop{true};
    QVERIFY(doctor::copies::findCopies(files, home, {}, &stop).isEmpty());
}

void TstSpace::copiesKeep()
{
    const QString home = QStringLiteral("/home/sam");
    doctor::copies::Group g;
    g.files << doctor::copies::File{home + QStringLiteral("/Downloads/a.pdf"), 1, 100, 0, 1}
            << doctor::copies::File{home + QStringLiteral("/Documents/Home/a.pdf"), 1, 500, 0, 2}
            << doctor::copies::File{home + QStringLiteral("/Desktop/a.pdf"), 1, 50, 0, 3};
    QCOMPARE(doctor::copies::keepOf(g, home), 1);     // where it was filed, though not the oldest
    g.files << doctor::copies::File{home + QStringLiteral("/Pictures/a.pdf"), 1, 900, 0, 4};
    QCOMPARE(doctor::copies::keepOf(g, home), 3);     // Pictures first
}

void TstSpace::temps()
{
    QTemporaryDir t;
    const QString r = t.path();
    const uint me = uint(getuid());
    const qint64 now = QDateTime::currentSecsSinceEpoch() + 29 * kDay + kDay / 2;   // everything written here is 29½ days old by then
    write(r + QStringLiteral("/tmp/old-render.png"), QByteArray(20000, 'r'));
    write(r + QStringLiteral("/tmp/app-cache-x/a.bin"), QByteArray(10000, 'a'));
    write(r + QStringLiteral("/tmp/app-cache-x/deep/b.bin"), QByteArray(10000, 'b'));
    write(r + QStringLiteral("/tmp/fresh.txt"), QByteArray(3000, 'f'));
    ageAll(r + QStringLiteral("/tmp/fresh.txt"), -27);                   // 2½ days old by then
    write(r + QStringLiteral("/tmp/open-by-app.dat"), QByteArray(5000, 'o'));
    write(r + QStringLiteral("/tmp/folder-in-use/x.txt"), QByteArray(5000, 'w'));
    write(r + QStringLiteral("/tmp/.X11-unix/X0"), "live");
    write(r + QStringLiteral("/tmp/ssh-abc/agent"), "live");
    QDir().mkpath(r + QStringLiteral("/tmp/with-pipe"));
    QVERIFY(::mkfifo(QFile::encodeName(r + QStringLiteral("/tmp/with-pipe/fifo")).constData(), 0600) == 0);
    write(r + QStringLiteral("/var/tmp/kept.tmp"), QByteArray(7000, 'k'));
    const QString dl = r + QStringLiteral("/Downloads");
    write(dl + QStringLiteral("/film.mkv.part"), QByteArray(8000, 'p'));
    write(dl + QStringLiteral("/new.crdownload"), QByteArray(8000, 'n'));
    ageAll(dl + QStringLiteral("/new.crdownload"), -29);
    write(dl + QStringLiteral("/.zirah-download-keep1.part"), QByteArray(8000, 'z'));
    write(dl + QStringLiteral("/.zirah-download-gone2.part"), QByteArray(8000, 'z'));
    write(dl + QStringLiteral("/finished.pdf"), QByteArray(8000, 'd'));
    // A program of the person's holds one file open and works in one folder (a made-up /proc)
    const QString proc = r + QStringLiteral("/proc");
    QDir().mkpath(proc + QStringLiteral("/4242/fd"));
    QVERIFY(QFile::link(r + QStringLiteral("/tmp/open-by-app.dat"), proc + QStringLiteral("/4242/fd/7")));
    QVERIFY(QFile::link(r + QStringLiteral("/tmp/folder-in-use"), proc + QStringLiteral("/4242/cwd")));
    write(proc + QStringLiteral("/4242/maps"), "7f00-7f01 r--p 00000000 08:02 1234 /usr/lib/libc.so.6\n");
    QDir().mkpath(proc + QStringLiteral("/self"));   // not a number: not a program

    const doctor::temps::OpenSet open = doctor::temps::openFiles(proc, me);
    QVERIFY(open.under(r + QStringLiteral("/tmp/folder-in-use")));
    QVERIFY(!open.under(r + QStringLiteral("/tmp/folder")));
    QVERIFY(doctor::temps::openFiles(proc, me + 1).ids.isEmpty());       // someone else's programs aren't looked at

    doctor::temps::Roots roots;
    roots.tmp = r + QStringLiteral("/tmp");
    roots.varTmp = r + QStringLiteral("/var/tmp");
    roots.downloads = dl;
    roots.downloadIds = doctor::temps::downloadIds(R"({"version":1,"downloads":[{"id":"keep1","name":"big.iso"}]})");
    QCOMPARE(roots.downloadIds, QSet<QString>{QStringLiteral("keep1")});
    const doctor::temps::Scan s = doctor::temps::scan(roots, me, now, open);

    QHash<QString, doctor::temps::Item> by;
    for (const doctor::temps::Item &i : s.items) by.insert(QFileInfo(i.path).fileName(), i);
    QVERIFY(by.value("old-render.png").old);
    QVERIFY(by.value("app-cache-x").old);
    QVERIFY(by.value("app-cache-x").bytes >= 20000);
    QVERIFY(by.contains("fresh.txt") && !by.value("fresh.txt").old);
    QVERIFY(by.value("open-by-app.dat").open && !by.value("open-by-app.dat").old);
    QVERIFY(by.value("folder-in-use").open && !by.value("folder-in-use").old);
    QVERIFY(!by.contains(".X11-unix"));
    QVERIFY(!by.contains("ssh-abc"));
    QVERIFY(!by.contains("with-pipe"));
    QCOMPARE(by.value("kept.tmp").pile, QStringLiteral("vartmp"));
    QVERIFY(by.value("kept.tmp").old);
    QCOMPARE(by.value("film.mkv.part").pile, QStringLiteral("partial"));
    QVERIFY(by.value("film.mkv.part").old);
    QVERIFY(by.contains("new.crdownload") && !by.value("new.crdownload").old);
    QVERIFY(!by.contains(".zirah-download-keep1.part"));     // Zirah Downloads still lists it
    QVERIFY(by.value(".zirah-download-gone2.part").old);
    QVERIFY(!by.contains("finished.pdf"));

    QCOMPARE(s.count({}, 1), 5);                 // render, cache folder, kept.tmp, film.part, gone2.part
    QCOMPARE(s.count({}, 3), 2);                 // the open file, the folder in use
    QCOMPARE(s.count(QStringLiteral("partial"), 2), 1);
    QVERIFY(s.bytes({}, 1) >= 20000 + 20000 + 7000 + 8000 + 8000);
    qint64 aged = 0;
    for (qint64 a : s.ages) aged += a;
    QCOMPARE(aged, s.bytes());
    QVERIFY(s.ages[2] > 0);                      // 10–30 days: what was written here
    QVERIFY(s.ages[1] > 0);                      // 1–10 days: the fresh ones
}

void TstSpace::tempsSmall()
{
    const qint64 now = 1'800'000'000;
    QCOMPARE(doctor::temps::ageBucket(now - 3600, now), 0);
    QCOMPARE(doctor::temps::ageBucket(now - 5 * kDay, now), 1);
    QCOMPARE(doctor::temps::ageBucket(now - 15 * kDay, now), 2);
    QCOMPARE(doctor::temps::ageBucket(now - 60 * kDay, now), 3);
    QCOMPARE(doctor::temps::ageBucket(now - 400 * kDay, now), 4);
    QVERIFY(doctor::temps::liveName(QStringLiteral("krb5cc_1000")));
    QVERIFY(doctor::temps::liveName(QStringLiteral("systemd-private-abc-colord.service-x")));
    QVERIFY(!doctor::temps::liveName(QStringLiteral("render-123.png")));
    QVERIFY(doctor::temps::downloadIds("nonsense").isEmpty());
}

int run_space(int argc, char **argv)
{
    TstSpace t;
    return QTest::qExec(&t, argc, argv);
}

#include "tst_space.moc"
