// What the store keeps, merges and lets go of, and how an open is told a read
// from a write. The watching itself needs root and a disk: tests/trial.cpp.
#include "../core/opens.h"
#include "../core/store.h"

#include <QDateTime>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <fcntl.h>
#include <unistd.h>

using namespace versions;

namespace
{
constexpr uint kAlex = 1000, kSam = 1001;
qint64 at(const char *when) { return QDateTime::fromString(QString::fromLatin1(when), QStringLiteral("yyyy-MM-dd hh:mm")).toMSecsSinceEpoch(); }
}

class Tests : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    std::unique_ptr<Store> m_store;
    int m_n = 0;

    qint64 save(const QByteArray &path, const QByteArray &words, qint64 saved, qint64 replaced, bool pending = false, bool fixed = false, uint uid = kAlex, bool *fresh = nullptr)
    {
        State s;
        s.uid = uid;
        s.path = path;
        s.copy = m_store->newFolder() + QStringLiteral("/t%1").arg(++m_n);
        QFile f(s.copy);
        (void)f.open(QIODevice::WriteOnly);
        f.write(words);
        f.close();
        s.time = saved;
        s.size = words.size();
        s.hash = "h:" + words;
        s.pending = pending;
        s.fixed = fixed;
        return m_store->add(s, replaced, fresh);
    }
    QByteArray words(qint64 id, uint uid = kAlex)
    {
        const int fd = m_store->openVersion(uid, id);
        if (fd < 0) return "(none)";
        QFile f;
        (void)f.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle);
        return f.readAll();
    }
    QByteArrayList all(const QByteArray &path, uint uid = kAlex)
    {
        QByteArrayList out;
        for (const Kept &k : m_store->list(uid, path)) out += words(k.id, uid);
        return out;
    }

  private slots:
    void init()
    {
        m_store = std::make_unique<Store>(m_dir.filePath(QStringLiteral("store%1").arg(++m_n)));
        QString why;
        QVERIFY2(m_store->open(&why), qPrintable(why));
        m_store->setCap(100 << 20);
    }

    void namesLeftAlone()
    {
        for (const char *n : {"letter.odt", "Budget 2026.xlsx", "notes", "photo.raw", "archive.tar.gz", "résumé.pdf"}) QVERIFY2(fileKept(n), n);
        for (const char *n : {".bashrc", "letter.odt~", "~$letter.docx", "#draft#", "film.mkv.part", "x.CRDOWNLOAD", "disk.qcow2", "main.o", ""}) QVERIFY2(!fileKept(n), n);
        QVERIFY(folderKept("Documents") && !folderKept("node_modules") && !folderKept(".config"));
        QVERIFY(within("/home/alex/a/b", "/home/alex/a") && within("/home/alex/a", "/home/alex/a") && !within("/home/alex/ab", "/home/alex/a"));
    }

    void readOrWrite()
    {
        const auto how = [](void *, unsigned long address, unsigned long long *flags) { *flags = address; return address != 0xbad; };
#if defined(__aarch64__)
        QCOMPARE(intentFrom("56 0xffffffffffffff9c 0xaaaa 0x80000 0x0 0x0 0x0 0x1 0x2", how, nullptr), Intent::Read);
        QCOMPARE(intentFrom("56 0xffffffffffffff9c 0xaaaa 0x241 0x1b6 0x0 0x0 0x1 0x2", how, nullptr), Intent::Write);
        QCOMPARE(intentFrom("56 0xffffffffffffff9c 0xaaaa 0x200 0x0 0x0 0x0 0x1 0x2", how, nullptr), Intent::Write);   // read, but emptied first
        QCOMPARE(intentFrom("56 0xffffffffffffff9c 0xaaaa 0x441 0x1b6 0x0 0x0 0x1 0x2", how, nullptr), Intent::Append);
        QCOMPARE(intentFrom("221 0xaaaa 0xbbbb 0xcccc 0x0 0x0 0x0 0x1 0x2", how, nullptr), Intent::Read);
#elif defined(__x86_64__)
        QCOMPARE(intentFrom("257 0xffffffffffffff9c 0xaaaa 0x80000 0x0 0x0 0x0 0x1 0x2", how, nullptr), Intent::Read);
        QCOMPARE(intentFrom("257 0xffffffffffffff9c 0xaaaa 0x241 0x1b6 0x0 0x0 0x1 0x2", how, nullptr), Intent::Write);
        QCOMPARE(intentFrom("2 0xaaaa 0x2 0x0 0x0 0x0 0x0 0x1 0x2", how, nullptr), Intent::Write);
        QCOMPARE(intentFrom("2 0xaaaa 0x441 0x0 0x0 0x0 0x0 0x1 0x2", how, nullptr), Intent::Append);
        QCOMPARE(intentFrom("59 0xaaaa 0xbbbb 0xcccc 0x0 0x0 0x0 0x1 0x2", how, nullptr), Intent::Read);
#endif
        QCOMPARE(intentFrom("437 0xffffff9c 0xaaaa 0x0 0x18 0x0 0x0 0x1 0x2", how, nullptr), Intent::Read);
        QCOMPARE(intentFrom("437 0xffffff9c 0xaaaa 0x1 0x18 0x0 0x0 0x1 0x2", how, nullptr), Intent::Write);
        QCOMPARE(intentFrom("437 0xffffff9c 0xaaaa 0xbad 0x18 0x0 0x0 0x1 0x2", how, nullptr), Intent::Unknown);
        for (const char *odd : {"", "running", "-1 0x0 0x0", "426 0x1 0x2 0x3 0x4 0x5 0x6", "56"}) QCOMPARE(intentFrom(odd, how, nullptr), Intent::Unknown);
    }

    void everySaveIsKept()
    {
        save("/h/a", "one", at("2026-12-10 10:00"), at("2026-12-10 11:00"));
        save("/h/a", "two!", at("2026-12-10 11:00"), at("2026-12-10 12:00"));
        QCOMPARE(all("/h/a"), (QByteArrayList{"one", "two!"}));
        QCOMPARE(m_store->used(), 8192);
    }

    void fiveMinutesCountAsOne()
    {
        const qint64 t = at("2026-12-10 10:00");
        for (int minute = 0; minute <= 11; ++minute) save("/h/a", "words " + QByteArray(20 + minute, 'x'), t + minute * kMinute, t + (minute + 1) * kMinute);
        QCOMPARE(all("/h/a").size(), 3);   // 10:04, 10:09 and 10:11
        QCOMPARE(m_store->list(kAlex, "/h/a").at(0).time, t + 4 * kMinute);
        QCOMPARE(m_store->list(kAlex, "/h/a").at(1).time, t + 9 * kMinute);
    }

    void whatWasLostIsKept()
    {
        // Everything deleted by mistake, saved by itself a minute later, and again
        const qint64 t = at("2026-12-10 10:00");
        save("/h/a", QByteArray(5000, 'a'), t, t + kMinute);
        save("/h/a", "x", t + kMinute, t + 2 * kMinute);
        save("/h/a", "xy", t + 2 * kMinute, t + 3 * kMinute);
        const QByteArrayList now = all("/h/a");
        QCOMPARE(now.size(), 2);
        QCOMPARE(now.first().size(), 5000);
        QCOMPARE(now.last(), "xy");
    }

    void theSameAgainIsOne()
    {
        const qint64 a = save("/h/a", "same", at("2026-12-10 10:00"), at("2026-12-10 11:00"));
        bool fresh = true;
        QCOMPARE(save("/h/a", "same", at("2026-12-10 10:00"), at("2026-12-10 12:00"), false, false, kAlex, &fresh), a);
        QVERIFY(!fresh);
        QCOMPARE(save("/h/a", "same", at("2026-12-10 11:30"), at("2026-12-10 12:00")), a);   // saved again, unchanged
        QCOMPARE(all("/h/a").size(), 1);
        QVERIFY(QDir(m_store->newFolder()).isEmpty());
    }

    void aChangeThatNeverCame()
    {
        const qint64 t = at("2026-12-10 10:00");
        const qint64 first = save("/h/a", "one", t, t + 2 * kMinute);
        const qint64 waiting = save("/h/a", "two", t + 2 * kMinute, t + 3 * kMinute, true);
        QCOMPARE(all("/h/a").size(), 2);   // the first isn't given up for it yet
        m_store->drop(waiting);
        QCOMPARE(all("/h/a"), (QByteArrayList{"one"}));
        const qint64 again = save("/h/a", "two", t + 2 * kMinute, t + 3 * kMinute, true);
        m_store->settle(again);
        QCOMPARE(all("/h/a"), (QByteArrayList{"two"}));   // within five minutes: now it is
        QCOMPARE(words(first), "(none)");
    }

    // A copy kept as a spare (the file opened to write, and left as it was): no version till the change comes
    void aSpareIsNoVersionYet()
    {
        const qint64 t = at("2026-12-10 10:00");
        const qint64 first = save("/h/a", "one", t, t + kMinute);
        const qint64 spare = save("/h/a", "two", t + 2 * kMinute, t + 3 * kMinute, true);
        save("/h/b", "only waiting", t, t + 3 * kMinute, true);
        QCOMPARE(m_store->waiting(spare), 1);
        QCOMPARE(m_store->waiting(first), 0);
        QCOMPARE(m_store->versionsOf(kAlex), 1);
        QCOMPARE(m_store->filesOf(kAlex), 1);
        QCOMPARE(m_store->recent(kAlex, 10).size(), 1);
        // Saved again without a change, an hour on: the same copy, at that time
        QVERIFY(m_store->retime(spare, t + kHour));
        QCOMPARE(m_store->list(kAlex, "/h/a").last().time, t + kHour);
        QVERIFY(!m_store->retime(spare, t - kHour));   // never before the one before it
        QVERIFY(!m_store->retime(first, t + kHour));   // nor one that counts already
        // The change came: it counts, once only though asked twice
        m_store->settle(spare);
        m_store->settle(spare);
        QCOMPARE(all("/h/a"), (QByteArrayList{"one", "two"}));
        QCOMPARE(m_store->versionsOf(kAlex), 2);
        QCOMPARE(m_store->hashOf(spare), QByteArray("h:two"));   // (what lists ask of one at the file's time and size)
        QVERIFY(!m_store->drop(spare));   // it counts now: not dropped
        QCOMPARE(all("/h/a"), (QByteArrayList{"one", "two"}));
        // Kept on purpose while it waited: it counts, and stays
        const qint64 kept = save("/h/c", "three", t, t + kMinute, true);
        bool fresh = true;
        QCOMPARE(save("/h/c", "three", t, t + 2 * kMinute, false, true, kAlex, &fresh), kept);
        QVERIFY(!fresh);
        QCOMPARE(m_store->waiting(kept), 0);
        QVERIFY(!m_store->drop(kept));
        QCOMPARE(all("/h/c"), (QByteArrayList{"three"}));
        // Gone with everything else of the person's: nothing to drop
        m_store->forgetAll(kAlex);
        QCOMPARE(m_store->waiting(spare), -1);
        QVERIFY(m_store->drop(spare));
        QVERIFY(m_store->hashOf(spare).isEmpty());
    }

    void keptOnPurposeStays()
    {
        const qint64 t = at("2026-12-10 10:00");
        save("/h/a", "before", t, t + kMinute, false, true);
        save("/h/a", "after!", t + kMinute, t + 2 * kMinute);
        QCOMPARE(all("/h/a"), (QByteArrayList{"before", "after!"}));
    }

    void putBackAndUndone()
    {
        const qint64 t = at("2026-12-10 10:00");
        save("/h/a", "Friday's", t, t + kHour);
        const qint64 mine = save("/h/a", "mine", t + kHour, t + 2 * kHour, false, true);   // kept before Friday's is put back
        bool fresh = true;
        // Undone a moment later: Friday's, which stood there meanwhile, is on the shelf already
        save("/h/a", "Friday's", t + 2 * kHour, t + 2 * kHour + kMinute, true, false, kAlex, &fresh);
        QVERIFY(!fresh);
        QCOMPARE(all("/h/a"), (QByteArrayList{"Friday's", "mine"}));
        QCOMPARE(words(mine), "mine");
        // Kept as it was for an hour, though, it's a state of its own
        save("/h/a", "Friday's", t + 2 * kHour, t + 3 * kHour);
        QCOMPARE(all("/h/a"), (QByteArrayList{"Friday's", "mine", "Friday's"}));
    }

    void aWeekThenDaysThenGone()
    {
        const qint64 now = at("2026-12-31 12:00");
        for (int day = 45; day >= 0; --day)
            for (const int hour : {9, 11, 15}) {
                const qint64 t = now - day * kDay + (hour - 12) * kHour;
                if (t < now) save("/h/a", "day " + QByteArray::number(day * 100 + hour), t, t + kMinute);
            }
        m_store->thin(now);
        int lastWeek = 0, before = 0;
        for (const Kept &k : m_store->list(kAlex, "/h/a")) {
            QVERIFY(now - k.kept <= 30 * kDay);
            if (now - k.kept <= 7 * kDay) ++lastWeek;
            else {
                ++before;
                QCOMPARE(QDateTime::fromMSecsSinceEpoch(k.time).time().hour(), 15);   // the last of its day
            }
        }
        QVERIFY(lastWeek >= 20);
        QVERIFY(before >= 22 && before <= 24);
        Choice week;
        week.days = 7;
        m_store->setChoice(kAlex, week);
        m_store->thin(now);
        for (const Kept &k : m_store->list(kAlex, "/h/a")) QVERIFY(now - k.kept <= 7 * kDay);
    }

    void aRenamedFileKeepsThem()
    {
        save("/h/Documents/a.txt", "one", at("2026-12-10 10:00"), at("2026-12-10 11:00"));
        save("/h/Documents/deep/b.txt", "two", at("2026-12-10 10:00"), at("2026-12-10 11:00"));
        save("/h/Documents2/c.txt", "three", at("2026-12-10 10:00"), at("2026-12-10 11:00"));
        m_store->moved(kAlex, "/h/Documents/a.txt", "/h/Documents/letter.txt", false);
        QCOMPARE(all("/h/Documents/letter.txt"), (QByteArrayList{"one"}));
        m_store->moved(kAlex, "/h/Documents", "/h/Papers", true);
        QCOMPARE(all("/h/Papers/letter.txt"), (QByteArrayList{"one"}));
        QCOMPARE(all("/h/Papers/deep/b.txt"), (QByteArrayList{"two"}));
        QCOMPARE(all("/h/Documents2/c.txt"), (QByteArrayList{"three"}));
        QVERIFY(!m_store->known(kAlex, "/h/Documents/a.txt"));
        // Put over a file with versions of its own: one shelf
        m_store->moved(kAlex, "/h/Papers/letter.txt", "/h/Papers/deep/b.txt", false);
        QCOMPARE(all("/h/Papers/deep/b.txt"), (QByteArrayList{"one", "two"}));
    }

    void eachPersonsOwn()
    {
        const qint64 id = save("/h/a", "Alex's", at("2026-12-10 10:00"), at("2026-12-10 11:00"));
        save("/h/a", "Sam's", at("2026-12-10 10:00"), at("2026-12-10 11:00"), false, false, kSam);
        QCOMPARE(words(id, kSam), "(none)");
        m_store->forgetAll(kSam);
        QCOMPARE(all("/h/a"), (QByteArrayList{"Alex's"}));
        QCOMPARE(all("/h/a", kSam).size(), 0);
    }

    void forgottenAndHidden()
    {
        const qint64 now = at("2026-12-10 12:00");
        const qint64 id = save("/h/Trash/a", "one", at("2026-12-10 10:00"), at("2026-12-10 11:00"));
        save("/h/Trash/folder/b", "two", at("2026-12-10 10:00"), at("2026-12-10 11:00"));
        m_store->hide(kAlex, "/h/Trash/a", false, now);
        QCOMPARE(all("/h/Trash/a").size(), 0);
        QCOMPARE(words(id), "(none)");
        QCOMPARE(m_store->filesOf(kAlex), 1);
        QVERIFY(m_store->usedBy(kAlex) > 4096);   // still there for a week
        m_store->thin(now + 8 * kDay);
        QCOMPARE(m_store->usedBy(kAlex), 4096);
        m_store->forget(kAlex, "/h/Trash/folder", true);
        QCOMPARE(m_store->used(), 0);
        QCOMPARE(m_store->filesOf(kAlex), 0);
    }

    void lostWhileNobodyWatched()
    {
        QTemporaryDir bin;
        const QByteArray there = QFile::encodeName(bin.filePath("there")), gone = QFile::encodeName(bin.filePath("folder/gone"));
        QFile f(bin.filePath("there"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        for (const QByteArray &path : {there, gone, QByteArray("/h/elsewhere")}) save(path, "one", at("2026-12-10 10:00"), at("2026-12-10 11:00"));
        QVERIFY(m_store->hideLost(kAlex, QFile::encodeName(bin.path()), at("2026-12-10 12:00")));
        QCOMPARE(all(there).size(), 1);
        QCOMPARE(all(gone).size(), 0);
        QCOMPARE(all("/h/elsewhere").size(), 1);
        QVERIFY(!m_store->hideLost(kAlex, QFile::encodeName(bin.path()), at("2026-12-10 12:00")));
    }

    void roomIsMadeFromTheOldest()
    {
        m_store->setCap(40 * 4096);
        const qint64 now = at("2026-12-10 12:00");
        for (int i = 0; i < 30; ++i) save("/h/old" + QByteArray::number(i), "old " + QByteArray::number(i), now - 5 * kDay, now - 3 * kDay + i);
        for (int i = 0; i < 20; ++i) QVERIFY(save("/h/new" + QByteArray::number(i), "new " + QByteArray::number(i), now - kHour, now + i));
        QVERIFY(m_store->used() <= m_store->cap());
        QCOMPARE(all("/h/old0").size(), 0);
        QCOMPARE(all("/h/old29").size(), 1);
        // A program that rewrites everything: the last day's aren't pushed out for it
        int kept = 0;
        for (int i = 0; i < 100; ++i) kept += save("/h/flood" + QByteArray::number(i), "x", now, now + kMinute) ? 1 : 0;
        QCOMPARE(kept, 20);
        for (int i = 0; i < 20; ++i) QCOMPARE(all("/h/new" + QByteArray::number(i)).size(), 1);
        QVERIFY(m_store->used() <= m_store->cap());
        // Asked for room by a full disk: the same
        QCOMPARE(m_store->trim(now + kMinute, 1 << 30), 0);
        QVERIFY(m_store->trim(now + 2 * kDay, 5 * 4096) >= 5);
    }

    void oneFileCantTakeItAll()
    {
        m_store->setCap(400 * 4096);
        const qint64 now = at("2026-12-10 12:00");
        for (int i = 0; i < 60; ++i) QVERIFY(save("/h/big", QByteArray(4096 * 4, char('a' + i % 20)) + QByteArray::number(i), now + i * kHour, now + i * kHour + kMinute));
        QVERIFY(m_store->used() <= 100 * 4096);
        QCOMPARE(save("/h/huge", QByteArray(4096 * 101, 'h'), now, now), 0);
        QVERIFY(!m_store->known(kAlex, "/h/huge"));
    }

    void choicesAreRemembered()
    {
        Choice c;
        c.on = false;
        c.days = 90;
        c.left = {"/h/Books", QByteArray("/h/caf\xe9 %")};   // a name that isn't words in any language
        m_store->setChoice(kAlex, c);
        const QString folder = QFileInfo(m_store->newFolder()).path();
        m_store.reset();
        m_store = std::make_unique<Store>(folder);
        QVERIFY(m_store->open(nullptr));
        const Choice back = m_store->choice(kAlex);
        QCOMPARE(back.on, false);
        QCOMPARE(back.days, 90);
        QCOMPARE(back.left, c.left);
        QCOMPARE(m_store->choice(kSam).on, true);
        QCOMPARE(m_store->choice(kSam).days, 30);
    }

    void afterAPowerCut()
    {
        const qint64 a = save("/h/a", "one", at("2026-12-10 10:00"), at("2026-12-10 11:00"));
        save("/h/b", "two", at("2026-12-10 10:00"), at("2026-12-10 11:00"), true);
        const QString folder = QFileInfo(m_store->newFolder()).path();
        m_store.reset();
        QVERIFY(QFile::remove(folder + QStringLiteral("/objects/%1/%2").arg(uint(a & 0xff), 2, 16, QLatin1Char('0')).arg(a)));
        for (const QString &stray : {folder + "/new/77", folder + "/objects/99999"}) {
            QFile f(stray);
            QVERIFY(f.open(QIODevice::WriteOnly));
        }
        m_store = std::make_unique<Store>(folder);
        QVERIFY(m_store->open(nullptr));
        QVERIFY(!m_store->known(kAlex, "/h/a"));
        QCOMPARE(all("/h/b"), (QByteArrayList{"two"}));
        QCOMPARE(m_store->used(), 4096);
        QVERIFY(!QFile::exists(folder + "/new/77") && !QFile::exists(folder + "/objects/99999"));
    }

    // Travel mode: a folder's versions leave for good, and come back at their places
    void packedAndBack()
    {
        save("/h/Work/a", "one, the secret words", at("2026-12-10 10:00"), at("2026-12-10 11:00"));
        save("/h/Work/a", "two", at("2026-12-11 10:00"), at("2026-12-11 11:00"));
        save("/h/Work/deep/b", "three", at("2026-12-11 10:00"), at("2026-12-11 12:00"));
        save("/h/Working", "another folder's", at("2026-12-11 10:00"), at("2026-12-11 12:00"));
        save("/h/Work/a", "Sam's", at("2026-12-11 10:00"), at("2026-12-11 12:00"), false, false, kSam);
        const QList<KeptIn> packed = m_store->listIn(kAlex, "/h/Work");
        QCOMPARE(packed.size(), 3);
        QCOMPARE(packed.at(0).path, QByteArray("/h/Work/a"));
        QByteArrayList bytes;
        for (const KeptIn &k : packed) bytes += words(k.version.id);
        const qint64 before = m_store->used();

        // (a second name for the bytes, to see that they were written over and not only unlinked)
        const QString objects = QFileInfo(m_store->newFolder()).path() + "/objects", seen = m_dir.filePath(QStringLiteral("seen%1").arg(m_n));
        QVERIFY(QFile::copy(objects + QStringLiteral("/%1/%2").arg(uint(packed.at(0).version.id & 0xff), 2, 16, QLatin1Char('0')).arg(packed.at(0).version.id), seen));
        const int held = m_store->openVersion(kAlex, packed.at(0).version.id);
        m_store->scrub(kAlex, "/h/Work");
        char now[64] = {};
        QCOMPARE(::pread(held, now, sizeof now, 0), ssize_t(bytes.at(0).size()));
        QVERIFY(QByteArray(now, bytes.at(0).size()) != bytes.at(0));
        ::close(held);
        QVERIFY(m_store->listIn(kAlex, "/h/Work").isEmpty());
        QCOMPARE(all("/h/Working"), (QByteArrayList{"another folder's"}));
        QCOMPARE(all("/h/Work/a", kSam), (QByteArrayList{"Sam's"}));
        QVERIFY(m_store->used() < before);
        for (const char *f : {"/index.db", "/index.db-wal"}) {
            QFile db(QFileInfo(m_store->newFolder()).path() + QLatin1String(f));
            if (db.open(QIODevice::ReadOnly)) QVERIFY2(!db.readAll().contains("/h/Work/deep"), f);
        }
        m_store->scrub(kAlex, "/h/Work");   // again, after a power cut

        // One was kept on the trip; the packed ones go before it
        save("/h/Work/a", "on the trip", at("2026-12-13 10:00"), at("2026-12-13 11:00"));
        const auto back = [&] {
            for (int i = 0; i < packed.size(); ++i) {
                State s;
                s.uid = kAlex;
                s.path = packed.at(i).path;
                s.copy = m_store->newFolder() + QStringLiteral("/b%1").arg(++m_n);
                QFile f(s.copy);
                QVERIFY(f.open(QIODevice::WriteOnly));
                f.write(bytes.at(i));
                f.close();
                s.time = packed.at(i).version.time;
                s.size = packed.at(i).version.size;
                QVERIFY(m_store->putBack(s, packed.at(i).version.kept, at("2026-12-14 10:00")) > 0);
            }
        };
        back();
        back();   // twice: no doubles
        QCOMPARE(all("/h/Work/a"), (QByteArrayList{"one, the secret words", "two", "on the trip"}));
        QCOMPARE(all("/h/Work/deep/b"), (QByteArrayList{"three"}));
        const QList<Kept> list = m_store->list(kAlex, "/h/Work/a");
        QCOMPARE(list.at(0).kept, at("2026-12-10 11:00"));
        QCOMPARE(list.at(2).kept, at("2026-12-13 11:00"));
        // Long past the days it's kept: not taken back
        State old;
        old.uid = kAlex;
        old.path = "/h/Work/a";
        old.copy = m_store->newFolder() + QStringLiteral("/old");
        QFile f(old.copy);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        QCOMPARE(m_store->putBack(old, at("2026-01-01 10:00"), at("2026-12-14 10:00")), 0);
    }
};

int runCompareTests(int argc, char **argv);   // compare.cpp

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    Tests t;
    const int failed = QTest::qExec(&t, argc, argv);
    return failed + runCompareTests(argc, argv);
}
#include "tests.moc"
