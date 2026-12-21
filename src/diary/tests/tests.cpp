// zirah-diary-tests: the records, what goes and when, and putting a locker
// back, stopped at every step of the way (as by a power cut).
#include "../core/book.h"
#include "../core/keys.h"
#include "../core/ways.h"
#include "../../common/diarytell.h"
#include "../../common/storeentry.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <unistd.h>

using namespace diary;

namespace
{
QDateTime on(const char *day, const char *time) { return QDateTime(QDate::fromString(QLatin1String(day), Qt::ISODate), QTime::fromString(QLatin1String(time), QStringLiteral("HH:mm:ss"))); }

void put(const QString &path, const QByteArray &text)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));   // (in place, as Windows programs do)
    f.write(text);
}

QByteArray get(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("(none)");
}

// As if it had been there a while
void aged(const QString &path)
{
    const timespec t[2] = {{1700000000, 0}, {1700000000, 0}};
    ::utimensat(AT_FDCWD, QFile::encodeName(path).constData(), t, 0);
}

// Everything in a folder, names and contents, as one text
QByteArray all(const QString &dir)
{
    QByteArrayList out;
    QDirIterator it(dir, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo f = it.fileInfo();
        const QByteArray rel = QDir(dir).relativeFilePath(it.filePath()).toUtf8();
        out << rel + (f.isSymLink() ? " -> " + f.readSymLink().toUtf8() : f.isDir() ? QByteArray("/") : " = " + get(it.filePath()));
    }
    std::sort(out.begin(), out.end());
    return out.join('\n');
}

quint64 ino(const QString &path)
{
    struct stat st{};
    return ::lstat(QFile::encodeName(path).constData(), &st) == 0 ? quint64(st.st_ino) : 0;
}

struct Stop {};

// A made-up locker: two folders, and a version kept elsewhere
struct Fake : Locker
{
    QString dir;
    bool starts_ = true, programWorks = true, share = false;
    explicit Fake(const QString &d) : dir(d) {}
    QList<Part> parts() override
    {
        TreeRules r;
        if (share) r.share = [](const QByteArray &p, qint64) { return p.startsWith("usr/"); };
        r.skip = [](const QByteArray &p, bool) { return p == "cache"; };
        return {{QStringLiteral("drive"), dir + QStringLiteral("/drive"), r}, {QStringLiteral("home"), dir + QStringLiteral("/home"), r}};
    }
    QJsonObject state() override { return {{"version", QString::fromUtf8(get(dir + QStringLiteral("/version")))}}; }
    bool close(QString *) override { return true; }
    bool program(const QJsonObject &to, QString *why) override
    {
        if (!programWorks) {
            *why = QStringLiteral("no internet");
            return false;
        }
        put(dir + QStringLiteral("/version"), to.value(QLatin1String("version")).toString().toUtf8());
        return true;
    }
    bool starts(QString *why) override
    {
        if (!starts_) *why = QStringLiteral("it closed by itself");
        return starts_;
    }
};

struct Place
{
    QTemporaryDir tmp;
    Fake app{tmp.path() + QStringLiteral("/app")};
    Ways ways{tmp.path() + QStringLiteral("/ways"), QStringLiteral("windows_tiny")};
    QString monday;

    // Monday's locker kept, then changed as an update changes one
    void monday_(bool share = false)
    {
        app.share = share;
        put(app.dir + QStringLiteral("/drive/app.exe"), "two point three");
        put(app.dir + QStringLiteral("/drive/settings.ini"), "colour=blue");
        put(app.dir + QStringLiteral("/drive/only monday"), "x");
        put(app.dir + QStringLiteral("/drive/usr/lib.so"), "library one");
        aged(app.dir + QStringLiteral("/drive/usr/lib.so"));
        put(app.dir + QStringLiteral("/drive/cache/big"), "cached");
        put(app.dir + QStringLiteral("/home/list"), "one task");
        QCOMPARE(::symlink("app.exe", QFile::encodeName(app.dir + QStringLiteral("/drive/link")).constData()), 0);
        put(app.dir + QStringLiteral("/version"), "2.3");
        Way w;
        w.at = on("2026-12-14", "09:04:00").toSecsSinceEpoch();
        w.why = QStringLiteral("update");
        w.state = app.state();
        w.version = QStringLiteral("2.3");
        QString why;
        QVERIFY2(ways.take(app.parts(), &w, &why), qPrintable(why));
        monday = w.id;
        put(app.dir + QStringLiteral("/drive/app.exe"), "two point four!");
        put(app.dir + QStringLiteral("/drive/settings.ini"), "colour=red and more");
        QFile::remove(app.dir + QStringLiteral("/drive/only monday"));
        put(app.dir + QStringLiteral("/drive/new/thing"), "new");
        put(app.dir + QStringLiteral("/home/list"), "one task, three more");
        QFile::remove(app.dir + QStringLiteral("/drive/usr/lib.so"));   // (replaced, as apt does)
        put(app.dir + QStringLiteral("/drive/usr/lib.so"), "library two, longer");
        aged(app.dir + QStringLiteral("/drive/usr/lib.so"));
        put(app.dir + QStringLiteral("/version"), "2.4");
    }
    QByteArray now() const { return all(app.dir); }
};
}

class DiaryTests : public QObject
{
    Q_OBJECT
  private slots:
    // ---- Names
    void keys()
    {
        QCOMPARE(parseKey(QStringLiteral("windows:tiny-tasks")).id, QStringLiteral("tiny-tasks"));
        QCOMPARE(parseKey(QStringLiteral("flatpak:org.example.Paint")).text(), QStringLiteral("flatpak:org.example.Paint"));
        const Key k = parseKey(QStringLiteral("box:debian-apps:org.example.Calc"));
        QCOMPARE(k.box, QStringLiteral("debian-apps"));
        QCOMPARE(k.locker(), QStringLiteral("box:debian-apps"));
        QCOMPARE(k.fileName(), QStringLiteral("box_debian-apps"));
        QVERIFY(parseKey(QStringLiteral("box:debian-apps")).valid());
        for (const char *bad : {"", "windows:", "windows:../x", "windows:a/b", "flatpak:nodots", "box:", "box:x:", "app:org.zirah.Files", "windows:a b", "flatpak:org..x"})
            QVERIFY2(!parseKey(QLatin1String(bad)).valid(), bad);
    }

    // ---- The records
    void spans()
    {
        QList<Span> s;
        addSpan(&s, {100, 200});
        addSpan(&s, {300, 400});
        addSpan(&s, {10, 20});
        QCOMPARE(s.size(), 3);
        QCOMPARE(s.first().from, 10);
        addSpan(&s, {150, 350});
        QCOMPARE(s.size(), 2);
        QCOMPARE(s.last(), (Span{100, 400}));
        QCOMPARE(seconds(s), 310);
        addSpan(&s, {401, 500}, 2);
        QCOMPARE(s.last(), (Span{100, 500}));
    }

    void records()
    {
        QTemporaryDir tmp;
        const QString key = QStringLiteral("windows:tiny"), doc = QStringLiteral("/home/alex/Documents/Budget.ods");
        {
            Book b(tmp.path());
            b.span(on("2026-12-18", "13:00:00"), on("2026-12-18", "13:55:00"), key, QStringLiteral("Tiny"), {}, QStringLiteral("open"));
            b.file(on("2026-12-18", "13:10:00"), key, {}, {}, doc, false);
            b.file(on("2026-12-18", "13:12:00"), key, {}, {}, doc, true);
            b.span(on("2026-12-18", "23:59:00"), on("2026-12-19", "00:02:00"), key, {}, {}, QStringLiteral("mic"));
            QVERIFY(b.save());
        }
        Book b(tmp.path());
        const AppDay d = b.day(QDate(2026, 12, 18)).value(key);
        QCOMPARE(d.name, QStringLiteral("Tiny"));
        QCOMPARE(d.files.size(), 1);
        QVERIFY(d.files.value(doc).changed);
        QCOMPARE(d.files.value(doc).n, 2);
        QCOMPARE(seconds(d.mic), 60);
        QCOMPARE(seconds(b.day(QDate(2026, 12, 19)).value(key).mic), 120);
        const QJsonObject w = b.week(7, QDate(2026, 12, 19));
        QCOMPARE(w[QLatin1String("days")].toArray().size(), 7);
        const QJsonObject app = w[QLatin1String("apps")].toArray().first().toObject();
        QCOMPARE(app[QLatin1String("total")][QLatin1String("minutes")].toInt(), 55);
        QCOMPARE(app[QLatin1String("total")][QLatin1String("mic")].toInt(), 180);
        QCOMPARE(b.appDay(key, QDate(2026, 12, 18))[QLatin1String("files")].toArray().size(), 1);
        // Only the person's own service reads it
        QVERIFY((QFileInfo(tmp.path() + QStringLiteral("/2026-12-18.json")).permissions() & (QFileDevice::ReadGroup | QFileDevice::ReadOther)) == QFileDevice::Permissions{});
    }

    void manyFiles()
    {
        QTemporaryDir tmp;
        Book b(tmp.path());
        for (int i = 0; i < kMostFiles + 500; ++i) b.file(on("2026-12-18", "10:00:00"), QStringLiteral("windows:x"), {}, {}, QStringLiteral("/home/a/%1").arg(i), false);
        for (int i = 0; i < kMostFiles + 500; ++i) b.file(on("2026-12-18", "11:00:00"), QStringLiteral("windows:x"), {}, {}, QStringLiteral("/home/a/%1").arg(i), false);
        const AppDay d = b.day(QDate(2026, 12, 18)).value(QStringLiteral("windows:x"));
        QCOMPARE(d.files.size(), kMostFiles);
        QCOMPARE(d.fileCount(), kMostFiles + 500);
    }

    void choices()
    {
        QTemporaryDir tmp;
        Book b(tmp.path());
        const QString key = QStringLiteral("box:debian-apps:calc");
        b.file(on("2026-12-18", "10:00:00"), key, {}, {}, QStringLiteral("/home/a/x"), false);
        Settings s = b.settings(), next = s;
        QVERIFY(!s.less(s));
        QCOMPARE(next.apply({{"days", 12}}), QStringLiteral("7, 30 or 90 days."));
        QVERIFY(next.apply({{"days", 90}}).isEmpty());
        QVERIFY(!s.less(next));
        QVERIFY(next.less(s));
        QVERIFY(next.apply({{"leftOut", QJsonArray{"box:debian-apps"}}}).isEmpty());
        QVERIFY(s.less(next));
        QVERIFY(!next.apply({{"leftOut", QJsonArray{"app:org.zirah.Files"}}}).isEmpty());
        // A box left out takes its apps along, and what was written is forgotten
        QVERIFY(b.setSettings(next));
        QVERIFY(!b.day(QDate(2026, 12, 18)).contains(key));
        b.file(on("2026-12-18", "10:00:00"), key, {}, {}, QStringLiteral("/home/a/x"), false);
        QVERIFY(!b.day(QDate(2026, 12, 18)).contains(key));
        QCOMPARE(Book(tmp.path()).settings().leftOut, QStringList{QStringLiteral("box:debian-apps")});
        // No files: no files
        next.apply({{"leftOut", QJsonArray{}}, {"files", false}});
        b.setSettings(next);
        b.file(on("2026-12-18", "10:00:00"), key, {}, {}, QStringLiteral("/home/a/x"), false);
        QVERIFY(!b.day(QDate(2026, 12, 18)).contains(key));
    }

    void oldDays()
    {
        QTemporaryDir tmp;
        Book b(tmp.path());
        const QDate today(2026, 12, 18);
        for (int i = 0; i < 60; ++i) b.span(QDateTime(today.addDays(-i), QTime(10, 0)), QDateTime(today.addDays(-i), QTime(10, 5)), QStringLiteral("windows:x"), {}, {}, QStringLiteral("open"));
        b.save();
        QCOMPARE(b.tidy(today), 30);
        const QStringList left = QDir(tmp.path()).entryList({QStringLiteral("2026-*.json")});
        QCOMPARE(left.size(), 30);
        QCOMPARE(left.first(), QStringLiteral("2026-11-19.json"));
        QCOMPARE(b.tidy(today), 0);
        b.clear({});
        QVERIFY(QDir(tmp.path()).entryList({QStringLiteral("2026-*.json")}).isEmpty());
    }

    // Travel mode: the names under a packed folder go, and come back beside what's new
    void packedFolders()
    {
        QTemporaryDir tmp;
        Book b(tmp.path());
        const QString app = QStringLiteral("windows:tinytasks"), work = QStringLiteral("/home/a/Documents/Work");
        b.file(on("2026-12-17", "09:00:00"), app, QStringLiteral("Tiny Tasks"), {}, work + QStringLiteral("/secret plan.odt"), true);
        b.file(on("2026-12-17", "09:01:00"), app, {}, {}, QStringLiteral("/home/a/Documents/Workshop.txt"), false);
        b.write(on("2026-12-17", "09:02:00"), app)->passwords << Asked{32520, QStringLiteral("org.x"), QStringLiteral("Open ") + work + QStringLiteral("/a"), false};
        b.save();
        const QJsonObject out = b.takeOut({work + u'/', QStringLiteral("relative"), QStringLiteral("/")});
        QCOMPARE(b.day(QDate(2026, 12, 17))[app].files.size(), 2);          // nothing is removed yet
        const QJsonObject taken = out[QLatin1String("days")][QLatin1String("2026-12-17")][app].toObject();
        QCOMPARE(taken[QLatin1String("files")].toArray().size(), 1);
        b.forget({work});
        b.forget({work});
        QCOMPARE(b.day(QDate(2026, 12, 17))[app].files.keys(), QStringList{QStringLiteral("/home/a/Documents/Workshop.txt")});
        QVERIFY(b.day(QDate(2026, 12, 17))[app].passwords.isEmpty());
        QFile f(tmp.path() + QStringLiteral("/2026-12-17.json"));
        QVERIFY(f.open(QIODevice::ReadOnly) && !f.readAll().contains("secret"));
        QVERIFY(QDir(tmp.path()).entryList({QStringLiteral("*.going")}, QDir::Files | QDir::Hidden).isEmpty());
        // Back home, twice; and what it was while away stays
        b.file(on("2026-12-17", "11:00:00"), app, {}, {}, work + QStringLiteral("/secret plan.odt"), false);
        for (int i = 0; i < 2; ++i) QVERIFY(b.putBack(out, QStringLiteral("/home/a"), QDate(2026, 12, 18)));
        const FileUse back = b.day(QDate(2026, 12, 17))[app].files.value(work + QStringLiteral("/secret plan.odt"));
        QCOMPARE(back.first, 9 * 3600);
        QCOMPARE(back.last, 11 * 3600);
        QVERIFY(back.changed);
        QCOMPARE(b.day(QDate(2026, 12, 17))[app].passwords.size(), 1);
        // Too old by now: dropped. And what isn't the diary's: ignored
        QVERIFY(b.putBack(out, QStringLiteral("/home/a"), QDate(2027, 2, 1)));
        const auto with = [](const QString &key, const QString &path) {
            return QJsonObject{{"v", 1}, {"days", QJsonObject{{"2026-12-18", QJsonObject{{key, QJsonObject{{"files", QJsonArray{QJsonObject{{"path", path}, {"first", -5}, {"last", 999999}, {"n", -1}}}}}}}}}}};
        };
        QVERIFY(!b.putBack({{"v", 2}}, QStringLiteral("/home/a"), QDate(2026, 12, 18)));
        for (const QString &bad : {QStringLiteral("/etc/passwd"), QStringLiteral("/home/a/../b/x"), QStringLiteral("/home/a/.ssh/id"), QStringLiteral("x")}) b.putBack(with(app, bad), QStringLiteral("/home/a"), QDate(2026, 12, 18));
        b.putBack(with(QStringLiteral("../../etc"), QStringLiteral("/home/a/x")), QStringLiteral("/home/a"), QDate(2026, 12, 18));
        QVERIFY(b.day(QDate(2026, 12, 18))[app].files.isEmpty());
        QCOMPARE(b.day(QDate(2026, 12, 18)).size(), 1);
        b.putBack(with(app, QStringLiteral("/home/a/ok")), QStringLiteral("/home/a"), QDate(2026, 12, 18));
        const FileUse ok = b.day(QDate(2026, 12, 18))[app].files.value(QStringLiteral("/home/a/ok"));
        QCOMPARE(ok.first, 0);
        QCOMPARE(ok.last, 24 * 3600 - 1);
        QCOMPARE(ok.n, 1);
    }

    void unusual()
    {
        QVERIFY(!outOfTheOrdinary(214, {3, 5}));          // its first days
        QVERIFY(outOfTheOrdinary(214, {3, 5, 12}));
        QVERIFY(!outOfTheOrdinary(20, {3, 5, 2}));        // a handful
        QVERIFY(!outOfTheOrdinary(40, {3, 5, 20}));
        QTemporaryDir tmp;
        Book b(tmp.path());
        const QString photo = QStringLiteral("flatpak:org.example.Photo"), orbit = QStringLiteral("flatpak:org.example.Orbit");
        for (int d = 0; d < 5; ++d)
            for (int f = 0; f < (d == 4 ? 214 : 12); ++f)
                b.file(QDateTime(QDate(2026, 12, 10 + d), QTime(12, 0)), photo, QStringLiteral("Lumen Photo"), {}, QStringLiteral("/home/a/Pictures/%1-%2").arg(d).arg(f), false);
        AppDay *u = b.write(on("2026-12-14", "09:00:00"), orbit, QStringLiteral("Orbit Browser"));
        u->updates.append(QJsonObject{{"at", 32400}, {"from", "126.0"}, {"to", "126.1"}});
        u->crashes << 30000;   // before the update: doesn't count
        u->crashes << 40000 << 41000;
        QCOMPARE(b.week(7, QDate(2026, 12, 14))[QLatin1String("unusual")].toArray().size(), 1);
        b.write(on("2026-12-15", "09:00:00"), orbit)->crashes << 100;
        const QJsonArray list = b.week(7, QDate(2026, 12, 15))[QLatin1String("unusual")].toArray();
        QCOMPARE(list.size(), 2);
        QCOMPARE(list.at(0)[QLatin1String("kind")].toString(), QStringLiteral("crashes"));
        QCOMPARE(list.at(0)[QLatin1String("n")].toInt(), 3);
        QCOMPARE(list.at(0)[QLatin1String("update")].toString(), QStringLiteral("2026-12-14"));
        QCOMPARE(list.at(1)[QLatin1String("n")].toInt(), 214);
        QCOMPARE(list.at(1)[QLatin1String("usual")].toInt(), 12);
        // Put back: counted from there
        b.write(on("2026-12-15", "10:00:00"), orbit)->putBack.append(QJsonObject{{"at", 36000}, {"to", "2026-12-14"}});
        QCOMPARE(b.week(7, QDate(2026, 12, 15))[QLatin1String("unusual")].toArray().size(), 1);
    }

    // An update of its own is noticed only after the app has closed, its first
    // crash with it: that one counts too, the old version's crashes don't
    void crashesOfItsOwnUpdate()
    {
        QTemporaryDir tmp;
        Book b(tmp.path());
        const QString tiny = QStringLiteral("windows:tiny-1a2b");
        const qint64 midnight = on("2026-12-14", "00:00:00").toSecsSinceEpoch();
        AppDay *a = b.write(on("2026-12-14", "09:00:00"), tiny, QStringLiteral("Tiny Tasks"));
        a->crashes << 30000 << 40000;
        a->updates.append(QJsonObject{{"at", 40020}, {"from", "2.3"}, {"to", "2.4"}, {"after", midnight + 35000}});
        a->crashes << 41000;
        QVERIFY(b.week(7, QDate(2026, 12, 14))[QLatin1String("unusual")].toArray().isEmpty());
        a->crashes << 42000;
        const QJsonArray list = b.week(7, QDate(2026, 12, 14))[QLatin1String("unusual")].toArray();
        QCOMPARE(list.size(), 1);
        QCOMPARE(list.at(0)[QLatin1String("n")].toInt(), 3);
        QCOMPARE(list.at(0)[QLatin1String("since")].toString(), QStringLiteral("update"));
    }

    // A Windows app's walls say that it fell over; whether it closed by itself
    // for the person is also its window's word
    void windowsAppThatFellOver()
    {
        const qint64 run = 1000000, gone = run + 60000;
        // Its window went with it, as the desktop heard a moment later
        QVERIFY(closedByItself(true, run, gone, false, gone + 40));
        QVERIFY(closedByItself(true, run, gone, false, gone + 900));   // (a busy desktop)
        // Before it showed a window; it had been closed an hour ago, or never yet
        QVERIFY(closedByItself(true, run, gone, false, 0));
        QVERIFY(closedByItself(true, run, gone, false, run - 3600000));
        // One of two windows of it, or it's open again already
        QVERIFY(closedByItself(true, run, gone, true, 0));
        // Closed by the person, and it stumbled on its way out
        QVERIFY(!closedByItself(true, run, gone, false, gone - 2000));
        QVERIFY(!closedByItself(true, run, gone, false, gone - 80));
        // A helper inside it: its window stays, or had gone before
        QVERIFY(!closedByItself(false, run, gone, true, 0));
        QVERIFY(!closedByItself(false, run, gone, false, gone - 2000));
        QVERIFY(!closedByItself(false, run, gone, false, 0));
        // …or took the window along: the real program behind a launcher
        QVERIFY(closedByItself(false, run, gone, false, gone + 40));
    }

    // ---- What goes and when
    void whatGoes()
    {
        const auto way = [](const char *day, const char *why) {
            Way w;
            w.day = QLatin1String(day);
            w.why = QLatin1String(why);
            w.at = on(day, "12:00:00").toSecsSinceEpoch();
            return Kept{QStringLiteral("x"), w};
        };
        const QList<Kept> all{way("2026-12-10", "day"), way("2026-12-11", "day"), way("2026-12-12", "update"), way("2026-12-18", "undo"), way("2026-12-18", "day")};
        QCOMPARE(tooOld(all, QDate(2026, 12, 18), 7).size(), 2);
        QCOMPARE(tooOld(all, QDate(2026, 12, 18), 14).size(), 0);
        const QList<Kept> order = inOrderToGo(all);
        QCOMPARE(order.first().way.day, QStringLiteral("2026-12-10"));
        QCOMPARE(order.last().way.why, QStringLiteral("undo"));

        Room r;
        r.total = 500e9;
        r.left = 200e9;
        r.used = 3000000000;
        QCOMPARE(r.over(), 0);
        QVERIFY(!r.full(1000000000));
        r.used = kMostRoom + 5;
        QCOMPARE(r.over(), 5);
        r.used = 3000000000;
        r.left = 5.5e9;                 // a nearly full disk: they go, however few
        QCOMPARE(r.over(), 500000000);
        QVERIFY(r.full(1));
        r.left = 1e9;
        QCOMPARE(r.over(), 3000000000); // never more than there is
        const Room big{0, kMostRoom, 200e9, 500e9};
        QVERIFY(big.full(kMostRoom + 1));
    }

    // ---- The copies
    void copies()
    {
        Place p;
        p.monday_();
        const QString a = p.ways.folder() + QStringLiteral("/way-") + p.monday + QStringLiteral("/drive");
        QCOMPARE(get(a + QStringLiteral("/app.exe")), QByteArray("two point three"));   // changed in place since: the copy wasn't
        QVERIFY(!QFileInfo::exists(a + QStringLiteral("/cache")));
        Way w;
        w.why = QStringLiteral("day");
        QString why;
        QVERIFY(p.ways.take(p.app.parts(), &w, &why));
        QVERIFY(w.changed >= 5);
        Way again;
        again.why = QStringLiteral("day");
        QVERIFY(p.ways.take(p.app.parts(), &again, &why));
        QCOMPARE(again.bytes, 0);        // nothing changed: nothing copied
        QCOMPARE(again.changed, 0);
        QCOMPARE(p.ways.list().size(), 2);   // the same day's: only the later one is kept
        QCOMPARE(p.ways.differs(again, p.app.parts()), 0);
        QVERIFY(p.ways.differs(p.ways.list().first(), p.app.parts()) >= 5);
        // Looks the same, says something else: found out by its bytes
        const QString f = p.app.dir + QStringLiteral("/drive/settings.ini");
        struct stat st{};
        ::stat(QFile::encodeName(f).constData(), &st);
        put(f, "colour=RED and more");
        const timespec t[2] = {st.st_mtim, st.st_mtim};
        ::utimensat(AT_FDCWD, QFile::encodeName(f).constData(), t, 0);
        Way third;
        third.why = QStringLiteral("update");
        QVERIFY(p.ways.take(p.app.parts(), &third, &why));
        QCOMPARE(get(p.ways.pathOf(third, QStringLiteral("drive")) + QStringLiteral("/settings.ini")), QByteArray("colour=RED and more"));
    }

    void sharedFiles()
    {
        Place p;
        p.monday_(true);
        const QString lib = QStringLiteral("/usr/lib.so"), live = p.app.dir + QStringLiteral("/drive") + lib;
        const Way monday = p.ways.list().first();
        QCOMPARE(get(p.ways.pathOf(monday, QStringLiteral("drive")) + lib), QByteArray("library one"));
        Way w;
        w.why = QStringLiteral("day");
        QString why;
        QVERIFY(p.ways.take(p.app.parts(), &w, &why));
        QCOMPARE(ino(p.ways.pathOf(w, QStringLiteral("drive")) + lib), ino(live));   // no room at all
        // Changed in place after all: the ways that shared it are no good any more
        put(live, "library two, but patched");
        Way next;
        next.why = QStringLiteral("update");
        QVERIFY(p.ways.take(p.app.parts(), &next, &why));
        QCOMPARE(p.ways.list().size(), 1);
        QVERIFY(ino(p.ways.pathOf(next, QStringLiteral("drive")) + lib) != ino(live));
    }

    void marks()
    {
        Place p;
        p.monday_();
        const QByteArray d = QFile::encodeName(p.app.dir + QStringLiteral("/drive"));
        if (::setxattr((d + "/new").constData(), "user.overlay.opaque", "y", 1, 0) != 0) QSKIP("no marks on this file system");
        Way w;
        w.why = QStringLiteral("day");
        QString why;
        QVERIFY(p.ways.take(p.app.parts(), &w, &why));
        char v[4] = {};
        QCOMPARE(int(::getxattr(QFile::encodeName(p.ways.pathOf(w, QStringLiteral("drive")) + QStringLiteral("/new")).constData(), "user.overlay.opaque", v, 4)), 1);
        QCOMPARE(v[0], 'y');
    }

    // ---- Putting back
    void back()
    {
        Place p;
        p.monday_();
        const QByteArray today = p.now();
        QString undo, why;
        QVERIFY2(p.ways.putBack(p.app, p.monday, true, {}, &undo, &why), qPrintable(why));
        QCOMPARE(get(p.app.dir + QStringLiteral("/drive/app.exe")), QByteArray("two point three"));
        QCOMPARE(get(p.app.dir + QStringLiteral("/drive/only monday")), QByteArray("x"));
        QVERIFY(!QFileInfo::exists(p.app.dir + QStringLiteral("/drive/new")));
        QCOMPARE(get(p.app.dir + QStringLiteral("/home/list")), QByteArray("one task"));
        QCOMPARE(get(p.app.dir + QStringLiteral("/version")), QByteArray("2.3"));
        QVERIFY(!QFileInfo::exists(p.ways.folder() + QStringLiteral("/ready")));
        // The app's files are its own again: changing one changes no way back
        put(p.app.dir + QStringLiteral("/drive/app.exe"), "broken");
        QCOMPARE(get(p.ways.folder() + QStringLiteral("/way-") + p.monday + QStringLiteral("/drive/app.exe")), QByteArray("two point three"));
        // And undone
        QVERIFY2(p.ways.putBack(p.app, undo, false, {}, nullptr, &why), qPrintable(why));
        QCOMPARE(p.now().replace("drive/cache/\ndrive/cache/big = cached\n", ""), QByteArray(today).replace("drive/cache/\ndrive/cache/big = cached\n", ""));
    }

    // Trying one day after another: the last three of what was set aside stay
    void fewAside()
    {
        Place p;
        p.monday_();
        QString undo, why, last;
        for (int i = 0; i < 6; ++i) {
            QVERIFY2(p.ways.putBack(p.app, i % 2 ? last : p.monday, false, {}, &undo, &why), qPrintable(why));
            last = undo;
        }
        int aside = 0;
        for (const Way &w : p.ways.list()) aside += w.why == QLatin1String("undo");
        QCOMPARE(aside, kMostAside);
        Way w;
        QVERIFY(p.ways.find(last, &w));
        QVERIFY(p.ways.find(p.monday, &w));
    }

    void doesNotStart()
    {
        Place p;
        p.monday_();
        const QByteArray today = p.now();
        p.app.starts_ = false;
        QString undo, why;
        QVERIFY(!p.ways.putBack(p.app, p.monday, true, {}, &undo, &why));
        QCOMPARE(why, QStringLiteral("it closed by itself"));
        QCOMPARE(p.now(), today);
        QCOMPARE(p.ways.list().size(), 1);
        QVERIFY(!p.ways.unfinished());
    }

    // It doesn't start, and then its folders can't change back either (a disk's
    // fault): today's stay where they are, and the next one to look finishes it
    void cannotChangeBack()
    {
        if (::geteuid() == 0) QSKIP("root isn't held back by a folder's rights");
        Place p;
        p.monday_();
        const QByteArray today = p.now();
        p.app.starts_ = false;
        const QByteArray dir = QFile::encodeName(p.app.dir);
        p.ways.at = [&](const char *s) { if (qstrcmp(s, "swapping back") == 0) ::chmod(dir.constData(), 0500); };
        QString why;
        QVERIFY(!p.ways.putBack(p.app, p.monday, true, {}, nullptr, &why));
        QVERIFY2(why.startsWith(QStringLiteral("it closed by itself; ")), qPrintable(why));
        QVERIFY(p.ways.unfinished());
        // Again while it's stuck: refused, and nothing goes
        p.ways.at = nullptr;
        QVERIFY(!p.ways.putBack(p.app, p.monday, true, {}, nullptr, &why));
        QVERIFY(p.ways.unfinished());
        ::chmod(dir.constData(), 0700);
        QCOMPARE(p.ways.recover(p.app), QStringLiteral("undone"));
        QCOMPARE(p.now(), today);
        QVERIFY(!p.ways.unfinished());
        QCOMPARE(p.ways.list().size(), 1);
    }

    // ---- What's asked to go, and what's still there
    void goneIsLookedAt()
    {
        if (::geteuid() == 0) QSKIP("root isn't held back by a folder's rights");
        Place p;
        p.monday_();
        Way w;
        w.why = QStringLiteral("update");
        QString why;
        QVERIFY(p.ways.take(p.app.parts(), &w, &why));
        const QStringList both{p.monday, w.id};
        const QByteArray folder = QFile::encodeName(p.ways.folder());
        // Nothing can be removed here at all
        ::chmod(folder.constData(), 0500);
        QCOMPARE(p.ways.forget(both), both);
        ::chmod(folder.constData(), 0700);
        QCOMPARE(p.ways.list().size(), 2);
        // Only half of one can: no longer in the list, and still there. (A box's files
        // belong to the box's own accounts; here, folders deeper than anyone goes)
        const QString deep = QStringLiteral("/d").repeated(20), deeper = QStringLiteral("/d").repeated(210);
        QVERIFY(QDir().mkpath(p.ways.folder() + QStringLiteral("/way-") + p.monday + QStringLiteral("/drive") + deep + deeper));
        QCOMPARE(p.ways.forget(both), QStringList{p.monday});
        QVERIFY(p.ways.list().isEmpty());
        QCOMPARE(p.ways.copies(), QStringList{QStringLiteral(".going-") + p.monday});
        QVERIFY(!p.ways.gone(p.monday));
        // Tried again once it can be: the next one to clean up takes it along
        const QByteArray drive = folder + "/.going-" + p.monday.toUtf8() + "/drive";
        QCOMPARE(::rename((drive + deep.toUtf8()).constData(), (drive + "/e").constData()), 0);
        QCOMPARE(p.ways.forget({}), QStringList());
        QVERIFY(p.ways.copies().isEmpty());
        QCOMPARE(p.ways.forget({QStringLiteral("20990101-0000-day")}), QStringList());   // never was there: gone
    }

    // What a putting back in the middle needs stays, whoever asks
    void neededStays()
    {
        if (::geteuid() == 0) QSKIP("root isn't held back by a folder's rights");
        Place p;
        p.monday_();
        const QByteArray today = p.now();
        p.app.starts_ = false;
        const QByteArray dir = QFile::encodeName(p.app.dir);
        p.ways.at = [&](const char *s) { if (qstrcmp(s, "swapping back") == 0) ::chmod(dir.constData(), 0500); };
        QString why, undo;
        QVERIFY(!p.ways.putBack(p.app, p.monday, true, {}, nullptr, &why));
        p.ways.at = nullptr;
        QStringList all;
        for (const Way &x : p.ways.list()) {
            all << x.id;
            if (x.why == QLatin1String("undo")) undo = x.id;
        }
        QCOMPARE(all.size(), 2);
        QCOMPARE(p.ways.forget(all), QStringList{undo});
        QVERIFY(p.ways.copies().contains(QStringLiteral("ready")));
        ::chmod(dir.constData(), 0700);
        QVERIFY(p.ways.mayOpen(p.app));
        QCOMPARE(p.now(), today);
        QVERIFY(p.ways.copies().isEmpty());
    }

    // ---- May it be opened? (zirah-diary ready, before any app in a locker starts)
    void stuckStaysClosed()
    {
        if (::geteuid() == 0) QSKIP("root isn't held back by a folder's rights");
        Place p;
        p.monday_();
        QVERIFY(p.ways.mayOpen(p.app));   // nothing was put back at all
        const QByteArray today = p.now();
        p.app.starts_ = false;
        const QByteArray dir = QFile::encodeName(p.app.dir);
        p.ways.at = [&](const char *s) { if (qstrcmp(s, "swapping back") == 0) ::chmod(dir.constData(), 0500); };
        QString why, did;
        QVERIFY(!p.ways.putBack(p.app, p.monday, true, {}, nullptr, &why));
        p.ways.at = nullptr;
        const QByteArray between = p.now();
        for (int i = 0; i < 3; ++i) {   // however often it's tried: closed, and nothing moves
            QVERIFY(!p.ways.mayOpen(p.app, &did));
            QCOMPARE(did, QString());
            QCOMPARE(p.now(), between);
        }
        ::chmod(dir.constData(), 0700);   // the disk is all right again
        QVERIFY(p.ways.mayOpen(p.app, &did));
        QCOMPARE(did, QStringLiteral("undone"));
        QCOMPARE(p.now(), today);
        QVERIFY(p.ways.mayOpen(p.app));
    }

    // Only some of a box's folders changed back: two days in one locker
    void halfChangedStaysClosed()
    {
        if (::geteuid() == 0) QSKIP("root isn't held back by a folder's rights");
        Place p;
        p.monday_();
        const QByteArray today = p.now();
        p.app.starts_ = false;
        const QByteArray dir = QFile::encodeName(p.app.dir);
        int n = 0;
        p.ways.at = [&](const char *s) { if (qstrcmp(s, "swapping back") == 0 && ++n == 2) ::chmod(dir.constData(), 0500); };
        QString why;
        QVERIFY(!p.ways.putBack(p.app, p.monday, true, {}, nullptr, &why));
        p.ways.at = nullptr;
        QVERIFY(p.now() != today);
        QVERIFY(!p.ways.mayOpen(p.app));
        ::chmod(dir.constData(), 0700);
        QVERIFY(p.ways.mayOpen(p.app));
        QCOMPARE(p.now(), today);
    }

    // A note that was only left over never keeps an app closed
    void leftOverOpens()
    {
        for (const char *stop : {"written down", "program", "swapping", "swapped", "finish", "checking", "done"}) {
            Place p;
            p.monday_();
            p.ways.at = [&](const char *s) { if (qstrcmp(s, stop) == 0) throw Stop{}; };
            QString why;
            bool cut = false;
            try { p.ways.putBack(p.app, p.monday, true, {}, nullptr, &why); } catch (const Stop &) { cut = true; }
            QVERIFY2(cut, stop);
            p.ways.at = nullptr;
            QVERIFY2(p.ways.mayOpen(p.app), stop);
            QVERIFY2(!p.ways.unfinished(), stop);
        }
        Place p;
        p.monday_();
        const QByteArray today = p.now();
        put(p.ways.folder() + QStringLiteral("/doing.json"), "{ half a no");
        QVERIFY(p.ways.mayOpen(p.app));
        QCOMPARE(p.now(), today);
    }

    // A repaired disk lost the folder it has to change back to: made again from what was set aside
    void lostFolderIsMadeAgain()
    {
        if (::geteuid() == 0) QSKIP("root isn't held back by a folder's rights");
        const auto plain = [](QByteArray b) { return b.replace("drive/cache/\ndrive/cache/big = cached\n", ""); };
        for (bool aside : {true, false}) {
            Place p;
            p.monday_();
            const QByteArray today = p.now();
            p.app.starts_ = false;
            const QByteArray dir = QFile::encodeName(p.app.dir);
            p.ways.at = [&](const char *s) { if (qstrcmp(s, "swapping back") == 0) ::chmod(dir.constData(), 0500); };
            QString why;
            QVERIFY(!p.ways.putBack(p.app, p.monday, true, {}, nullptr, &why));
            p.ways.at = nullptr;
            ::chmod(dir.constData(), 0700);
            const QByteArray between = p.now();
            QVERIFY(QDir(p.ways.folder() + QStringLiteral("/ready/drive")).removeRecursively());
            if (!aside)
                for (const Way &w : p.ways.list())
                    if (w.why == QLatin1String("undo")) p.ways.drop(w.id);
            QCOMPARE(p.ways.mayOpen(p.app), aside);
            QCOMPARE(plain(p.now()), plain(aside ? today : between));
        }
    }

    // A copy of a Store app's entry in the person's folder is still the store's (Zirah makes
    // one for every Chromium-based app): the shell's word for "opened" and Uninstall go by it
    void copiedEntryIsTheStores()
    {
        QTemporaryDir home;
        const QByteArray before = qgetenv("HOME");
        const auto back = qScopeGuard([&] { qputenv("HOME", before); });
        qputenv("HOME", home.path().toUtf8());
        const QString exports = home.path() + QStringLiteral("/.local/share/flatpak/exports/share/applications/"), own = home.path() + QStringLiteral("/.local/share/applications/");
        const QString file = QStringLiteral("org.example.Lumen.desktop"), app = QStringLiteral("org.example.Lumen"), made = QStringLiteral("made");
        QVERIFY(QDir().mkpath(exports) && QDir().mkpath(own));
        put(own + file, "[Desktop Entry]\n");
        QCOMPARE(zirah::entryOrigin(own + file, app, made), QString());   // the app is gone: so is Zirah's copy
        QCOMPARE(zirah::entryOrigin(own + file, app, QStringLiteral("added")), own + file);   // the person's own stays
        QCOMPARE(zirah::entryOrigin(own + file, app, QString()), own + file);
        QCOMPARE(zirah::entryOrigin(own + file, QString(), QString()), own + file);   // not a store app
        put(exports + file, "[Desktop Entry]\n");
        for (const QString &mark : {made, QStringLiteral("added"), QString()}) QCOMPARE(zirah::entryOrigin(own + file, app, mark), exports + file);
        QCOMPARE(zirah::entryOrigin(own + file, QString(), QString()), own + file);
        QCOMPARE(zirah::entryOrigin(exports + file, app, QString()), exports + file);
        QCOMPARE(zirah::storeEntry(QStringLiteral("../applications/org.example.Lumen.desktop")), QString());
        QCOMPARE(zirah::storeEntry(QString()), QString());
    }

    // A Store app starts through `zirah-diary ready` while one is left in the middle, and only then
    void storeAppGoesThroughReady()
    {
        QTemporaryDir home;
        const QStringList run{QStringLiteral("/usr/bin/flatpak"), QStringLiteral("run"), QStringLiteral("--branch=stable"), QStringLiteral("org.example.Lumen"), QStringLiteral("@@"), QStringLiteral("/a b"), QStringLiteral("@@")};
        const QStringList terminal = QStringList{QStringLiteral("/usr/bin/zirah-terminal"), QStringLiteral("-e")} + run;
        const QStringList other{QStringLiteral("/usr/bin/zirah-files"), QStringLiteral("run"), QStringLiteral("org.example.Lumen")};
        QCOMPARE(zirah::readyFirst(run, home.path()), run);
        const QString ways = home.path() + QStringLiteral("/.local/share/zirah/ways/flatpak_org.example.Lumen");
        QVERIFY(QDir().mkpath(ways));
        QCOMPARE(zirah::readyFirst(run, home.path()), run);   // ways back, and nothing in the middle
        put(ways + QStringLiteral("/doing.json"), "{}");
        const QStringList first{QStringLiteral("/usr/bin/zirah-diary"), QStringLiteral("ready"), QStringLiteral("flatpak:org.example.Lumen"), QStringLiteral("--")};
        QCOMPARE(zirah::readyFirst(run, home.path()), first + run);
        QCOMPARE(zirah::readyFirst(terminal, home.path()), terminal.mid(0, 2) + first + run);
        QCOMPARE(zirah::readyFirst(other, home.path()), other);
        QCOMPARE(zirah::readyFirst({}, home.path()), QStringList());
        QVERIFY(zirah::putBackLeft(QStringLiteral("flatpak_org.example.Lumen"), home.path()));
        QVERIFY(!zirah::putBackLeft(QStringLiteral("flatpak_org.example.Other"), home.path()));
        QVERIFY(!zirah::putBackLeft(QStringLiteral("../ways/flatpak_org.example.Lumen"), home.path()));
    }

    void noInternet()
    {
        Place p;
        p.monday_();
        const QByteArray today = p.now();
        p.app.programWorks = false;
        QString why;
        QVERIFY(!p.ways.putBack(p.app, p.monday, true, {}, nullptr, &why));
        QCOMPARE(why, QStringLiteral("no internet"));
        QCOMPARE(p.now(), today);
    }

    void notWhole()
    {
        Place p;
        p.monday_();
        const QByteArray today = p.now();
        QFile::remove(p.ways.folder() + QStringLiteral("/way-") + p.monday + QStringLiteral("/drive/app.exe"));
        QString why;
        QVERIFY(!p.ways.putBack(p.app, p.monday, true, {}, nullptr, &why));
        QCOMPARE(p.now(), today);
        QVERIFY(!p.ways.putBack(p.app, QStringLiteral("20990101-0000-day"), true, {}, nullptr, &why));
    }

    // Stopped at each step, as by a power cut; whoever comes next finds the
    // locker as it was or as it should be, whole, and nothing half done
    void stoppedAnywhere_data()
    {
        QTest::addColumn<bool>("starts");
        QTest::addColumn<int>("n");
        for (bool s : {true, false})
            for (int n = 0; n < 20; ++n) QTest::newRow(qPrintable(QStringLiteral("%1, stop %2").arg(s ? QStringLiteral("it starts") : QStringLiteral("it doesn’t start")).arg(n))) << s << n;
    }
    void stoppedAnywhere()
    {
        QFETCH(bool, starts);
        QFETCH(int, n);
        Place p;
        p.monday_();
        const QByteArray today = p.now();
        // What it should be, from a run that isn't stopped
        Place q;
        q.monday_();
        QString why;
        QVERIFY(q.ways.putBack(q.app, q.monday, true, {}, nullptr, &why));
        const QByteArray monday = q.now();
        QVERIFY(monday != today);

        p.app.starts_ = starts;
        int step = 0;
        QByteArray at;
        p.ways.at = [&](const char *s) {
            if (step++ == n) {
                at = s;
                throw Stop{};
            }
        };
        bool stopped = false;
        try {
            p.ways.putBack(p.app, p.monday, true, {}, nullptr, &why);
        } catch (const Stop &) {
            stopped = true;
        }
        if (!stopped) QSKIP("fewer steps than that");
        // The next one to look: twice, as it may be stopped too
        for (int twice = 0; twice < 2; ++twice) {
            Ways next(p.tmp.path() + QStringLiteral("/ways"), QStringLiteral("windows_tiny"));
            next.recover(p.app);
            QVERIFY2(!next.unfinished(), at.constData());
            QVERIFY2(!QFileInfo::exists(next.folder() + QStringLiteral("/ready")), at.constData());
            const QByteArray now = p.now();
            QVERIFY2(now == today || now == monday, (at + ":\n" + now).constData());
            QVERIFY2(QDir(next.folder()).entryList({QStringLiteral(".making-*")}, QDir::Dirs | QDir::Hidden).isEmpty(), at.constData());
        }
        // And putting back works after it
        p.ways.at = nullptr;
        p.app.starts_ = true;
        QVERIFY2(p.ways.putBack(p.app, p.monday, true, {}, nullptr, &why), qPrintable(why));
        QCOMPARE(get(p.app.dir + QStringLiteral("/drive/app.exe")), QByteArray("two point three"));
    }

    // Stopped again while finishing
    void stoppedTwice()
    {
        for (int first = 4; first < 14; ++first)
            for (int second = 0; second < 8; ++second) {
                Place p;
                p.monday_();
                const QByteArray today = p.now();
                int step = 0, stopAt = first;
                p.ways.at = [&](const char *) { if (step++ == stopAt) throw Stop{}; };
                QString why;
                try { p.ways.putBack(p.app, p.monday, true, {}, nullptr, &why); } catch (const Stop &) {}
                step = 0;
                stopAt = second;
                try { p.ways.recover(p.app); } catch (const Stop &) {}
                p.ways.at = nullptr;
                p.ways.recover(p.app);
                const QByteArray exe = get(p.app.dir + QStringLiteral("/drive/app.exe")), list = get(p.app.dir + QStringLiteral("/home/list")), version = get(p.app.dir + QStringLiteral("/version"));
                const bool was = exe == "two point four!" && list == "one task, three more" && version == "2.4" && p.now() == today;
                const bool back = exe == "two point three" && list == "one task" && version == "2.3";
                QVERIFY2(was || back, qPrintable(QStringLiteral("%1 %2").arg(first).arg(second)));
            }
    }

    void oneAtATime()
    {
        QTemporaryDir tmp;
        Ways a(tmp.path(), QStringLiteral("x")), b(tmp.path(), QStringLiteral("x"));
        QVERIFY(a.lock(0));
        QVERIFY(!b.lock(100));
    }
};

QTEST_GUILESS_MAIN(DiaryTests)
#include "tests.moc"
