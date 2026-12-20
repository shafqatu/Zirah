// The computer's memory, counted one way everywhere (common/memory.h):
// make tests APP=memory
#include "memory.h"

#include <QTemporaryDir>
#include <QtTest>

using namespace ferrix;

static constexpr qint64 GB = 1024LL * 1024 * 1024, MB = 1024LL * 1024;

class TestMemory : public QObject {
    Q_OBJECT
    // A 32 GB laptop with nothing open, like the one that said 33 GB (20 Dec 2026)
    const QByteArray laptop = "MemTotal:       32720000 kB\nMemFree:        28900000 kB\nMemAvailable:   30580000 kB\n"
                              "Buffers:           60000 kB\nCached:          2100000 kB\nSwapCached:            0 kB\n"
                              "SwapTotal:             0 kB\nSwapFree:              0 kB\nShmem:            180000 kB\n"
                              "KReclaimable:      90000 kB\nSReclaimable:      90000 kB\nCommitted_AS:    3400000 kB\n";
private slots:
    void initTestCase() { QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom)); }
    void thePartsAddUp()
    {
        const Memory m = readMemory(laptop, 32 * GB);
        QCOMPARE(m.used + m.cached + m.free, m.total);
        QCOMPARE(m.cached, (60000 + 2100000 + 90000 - 180000) * 1024LL);
        QCOMPARE(memorySize(m.used), QStringLiteral("1.7 GB"));
        QCOMPARE(memorySize(m.installed), QStringLiteral("32 GB"));
        QCOMPARE(m.setAside(), 32 * GB - 32720000 * 1024LL);
        QCOMPARE(qRound(m.percent()), 5);
        QCOMPARE(m.swapTotal, 0);
        QCOMPARE(m.committed, 3400000 * 1024LL);
    }
    void swap()
    {
        const Memory m = readMemory("MemTotal: 4000000 kB\nMemFree: 1000000 kB\nSwapTotal: 2000000 kB\nSwapFree: 1500000 kB\n", 0);
        QCOMPARE(m.swapUsed, 500000 * 1024LL);
    }
    void whatIsInstalled_data()
    {
        QTest::addColumn<qint64>("total");
        QTest::addColumn<qint64>("blocks");
        QTest::addColumn<qint64>("installed");
        QTest::newRow("32 GB") << qint64(31.2 * GB) << 32 * GB << 32 * GB;
        QTest::newRow("a block over") << qint64(15.4 * GB) << 16 * GB + 128 * MB << 16 * GB;
        QTest::newRow("a block short") << qint64(15.4 * GB) << 16 * GB - 128 * MB << 16 * GB;
        QTest::newRow("24 GB") << qint64(23.3 * GB) << 24 * GB << 24 * GB;
        QTest::newRow("4 GB") << qint64(3.82 * GB) << 4 * GB << 4 * GB;
        QTest::newRow("3 GB given to a virtual machine") << qint64(2.9 * GB) << 3 * GB << 3 * GB;
        QTest::newRow("the kernel doesn't say") << qint64(7.6 * GB) << qint64(0) << qint64(7.6 * GB);
        QTest::newRow("fewer blocks than memory") << qint64(7.6 * GB) << 4 * GB << qint64(7.6 * GB);
        QTest::newRow("far too many") << qint64(7.6 * GB) << 64 * GB << qint64(7.6 * GB);
    }
    void whatIsInstalled()
    {
        QFETCH(qint64, total);
        QFETCH(qint64, blocks);
        QFETCH(qint64, installed);
        const qint64 kB = total / 1024;
        const Memory m = readMemory("MemTotal: " + QByteArray::number(kB) + " kB\n", blocks);
        QCOMPARE(m.installed, installed == total ? kB * 1024 : installed);
        QVERIFY(m.installed >= m.total);
    }
    void blocks()
    {
        QTemporaryDir d;
        auto put = [&](const QString &name, const QByteArray &text) {
            QDir(d.path()).mkpath(QFileInfo(name).path());
            QFile f(d.filePath(name));
            return f.open(QIODevice::WriteOnly) && f.write(text) == text.size();
        };
        QCOMPARE(memoryBlocks(d.path()), 0);
        QVERIFY(put("block_size_bytes", "8000000\n") && put("memory0/online", "1\n") && put("memory1/online", "1\n")
                && put("memory7/online", "0\n") && put("power/online", "1\n"));
        QCOMPARE(memoryBlocks(d.path()), 256 * MB);
    }
    void nothingToRead()
    {
        const Memory m = readMemory({}, 0);
        QCOMPARE(m.total, 0);
        QCOMPARE(m.percent(), 0.0);
        QCOMPARE(m.setAside(), 0);
    }
    void sizes_data()
    {
        QTest::addColumn<qint64>("bytes");
        QTest::addColumn<QString>("text");
        QTest::newRow("none") << qint64(0) << "0 kB";
        QTest::newRow("kB") << 963 * 1024LL << "963 kB";
        QTest::newRow("small") << qint64(2.44 * MB) << "2.4 MB";
        QTest::newRow("MB") << 317 * MB << "317 MB";
        QTest::newRow("nearly a GB") << 999 * MB << "999 MB";
        QTest::newRow("1 GB") << 1000 * MB << "1.0 GB";
        QTest::newRow("4 GB") << 4 * GB << "4 GB";
        QTest::newRow("nearly 1 GB") << 1 * GB + 3 * MB << "1.0 GB";
        QTest::newRow("3.8") << qint64(3.82 * GB) << "3.8 GB";
        QTest::newRow("31") << qint64(31.2 * GB) << "31 GB";
        QTest::newRow("32") << 32 * GB << "32 GB";
    }
    void sizes()
    {
        QFETCH(qint64, bytes);
        QFETCH(QString, text);
        QCOMPARE(memorySize(bytes), text);
    }
    void hereAndNow()
    {
        const Memory m = memoryNow();
        QVERIFY(m.total > 0);
        QCOMPARE(m.used + m.cached + m.free, m.total);
        QVERIFY(m.used > 0 && m.installed >= m.total);
    }
};
QTEST_GUILESS_MAIN(TestMemory)
#include "tst_memory.moc"
