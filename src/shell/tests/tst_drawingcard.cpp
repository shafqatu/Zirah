// SPDX-License-Identifier: GPL-3.0-or-later
// src/common/drawingcard.h and /usr/bin/zirah-gpu-accelerated on made-up
// computers: which card the desktop draws on (Quick Settings' "Graphics:"),
// whether it draws itself, with the cards in either order, and that the
// script and the header say the same (and have the same list of drivers)
#include "drawingcard.h"

#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>

using namespace zirah::drawingcard;

static const QString kScript = QStringLiteral(ZIRAH_SRC "/../mkosi/mkosi.extra/usr/bin/zirah-gpu-accelerated");

class TestDrawingCard : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    int m_n = 0;
    QString m_root;

    void put(const QString &path, const QString &value)
    {
        QVERIFY(QDir().mkpath(QFileInfo(m_root + path).path()));
        QFile f(m_root + path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(value.toLatin1() + '\n');
    }
    // A card as the kernel shows it: its device's driver a link to the
    // driver's folder, boot_vga only on PCI cards (-1: none), a connector beside it
    void card(const QString &name, const QString &driver, int bootVga = -1)
    {
        const QString dev = m_root + QStringLiteral("/sys/class/drm/") + name + QStringLiteral("/device");
        QVERIFY(QDir().mkpath(dev));
        QVERIFY(QDir().mkpath(m_root + QStringLiteral("/sys/class/drm/") + name + QStringLiteral("-HDMI-A-1")));
        if (!driver.isEmpty()) {
            const QString at = m_root + QStringLiteral("/sys/bus/pci/drivers/") + driver;
            QVERIFY(QDir().mkpath(at));
            QVERIFY(QFile::link(at, dev + QStringLiteral("/driver")));
        }
        if (bootVga >= 0) put(QStringLiteral("/sys/class/drm/") + name + QStringLiteral("/device/boot_vga"), QString::number(bootVga));
    }
    // What zirah-gpu-accelerated says about this made-up computer
    bool script()
    {
        QProcess p;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("ZIRAH_TEST_ROOT"), m_root);
        p.setProcessEnvironment(env);
        p.start(QStringLiteral("/bin/sh"), {kScript});
        if (!p.waitForFinished(10000) || p.exitStatus() != QProcess::NormalExit) {
            qWarning() << "zirah-gpu-accelerated didn't finish";
            return false;
        }
        return p.exitCode() == 0;
    }

private slots:
    void initTestCase() { QVERIFY2(QFile::exists(kScript), qPrintable(kScript)); }
    void init() { m_root = m_dir.filePath(QStringLiteral("pc-") + QString::number(++m_n)); QVERIFY(QDir().mkpath(m_root)); }

    void cards_data()
    {
        QTest::addColumn<QStringList>("cards");   // name:driver:boot_vga ("" none, - no boot_vga)
        QTest::addColumn<QString>("drawn");
        QTest::addColumn<QString>("driver");
        QTest::addColumn<bool>("accelerated");
        QTest::newRow("laptop, Intel first") << QStringList{"card0:i915:1", "card1:nvidia:0"} << "card0" << "i915" << true;
        QTest::newRow("laptop, NVIDIA first") << QStringList{"card0:nvidia:0", "card1:i915:1"} << "card1" << "i915" << true;
        QTest::newRow("laptop, NVIDIA draws") << QStringList{"card0:i915:0", "card1:nvidia:1"} << "card1" << "nvidia" << true;
        QTest::newRow("AMD and NVIDIA desktop") << QStringList{"card0:nvidia:0", "card1:amdgpu:1"} << "card1" << "amdgpu" << true;
        QTest::newRow("server, BMC first") << QStringList{"card0:ast:1", "card1:nvidia:0"} << "card0" << "ast" << false;
        QTest::newRow("server, BMC second") << QStringList{"card0:nvidia:0", "card1:ast:1"} << "card1" << "ast" << false;
        QTest::newRow("server, BMC alone") << QStringList{"card0:mgag200:1"} << "card0" << "mgag200" << false;
        QTest::newRow("arm64 board: no boot_vga") << QStringList{"card0:rockchip-drm:-", "card1:panthor:-"} << "card0" << "rockchip-drm" << true;
        QTest::newRow("no boot_vga, USB display first") << QStringList{"card0:udl:-", "card1:i915:-"} << "card0" << "udl" << false;
        QTest::newRow("first has no driver") << QStringList{"card0::-", "card1:i915:-"} << "card1" << "i915" << true;
        QTest::newRow("QEMU") << QStringList{"card0:virtio_gpu:1"} << "card0" << "virtio_gpu" << false;
        QTest::newRow("Hyper-V") << QStringList{"card0:hyperv_drm:-"} << "card0" << "hyperv_drm" << false;
        QTest::newRow("QEMU's Cirrus") << QStringList{"card0:cirrus-qemu:1"} << "card0" << "cirrus-qemu" << false;
        QTest::newRow("no card") << QStringList{} << "" << "" << false;
    }
    void cards()
    {
        QFETCH(QStringList, cards);
        QFETCH(QString, drawn);
        QFETCH(QString, driver);
        QFETCH(bool, accelerated);
        for (const QString &c : cards) {
            const QStringList f = c.split(u':');
            card(f[0], f[1], f[2] == QLatin1String("-") ? -1 : f[2].toInt());
        }
        const Card d = drawing(m_root);
        QCOMPARE(d.name, drawn);
        QCOMPARE(d.driver, driver);
        QCOMPARE(d.found(), !drawn.isEmpty());
        QCOMPARE(zirah::drawingcard::accelerated(m_root), accelerated);
        QCOMPARE(script(), accelerated);
    }

    // The boot menu's "Zirah (safe graphics)": software on any card, the card still named
    void safeGraphics()
    {
        card(QStringLiteral("card0"), QStringLiteral("nvidia"), 0);
        card(QStringLiteral("card1"), QStringLiteral("i915"), 1);
        put(QStringLiteral("/proc/cmdline"), QStringLiteral("root=PARTUUID=1234 quiet splash"));
        QVERIFY(!softwareAsked(m_root));
        QVERIFY(zirah::drawingcard::accelerated(m_root));
        QVERIFY(script());
        put(QStringLiteral("/proc/cmdline"), QStringLiteral("root=PARTUUID=1234 zirah.graphics=softwarex quiet"));
        QVERIFY(!softwareAsked(m_root));
        QVERIFY(script());
        put(QStringLiteral("/proc/cmdline"), QStringLiteral("root=PARTUUID=1234 quiet zirah.graphics=software nouveau.noaccel=1"));
        QVERIFY(softwareAsked(m_root));
        QCOMPARE(drawing(m_root).driver, QStringLiteral("i915"));   // still named on the Graphics line
        QVERIFY(!zirah::drawingcard::accelerated(m_root));
        QVERIFY(!script());
    }

    // Every driver on the list, alone: both say software
    void everySoftwareDriver()
    {
        for (const QString &driver : softwareDrivers()) {
            init();
            card(QStringLiteral("card0"), driver, 1);
            QVERIFY2(!zirah::drawingcard::accelerated(m_root), qPrintable(driver));
            QVERIFY2(!script(), qPrintable(driver));
        }
    }

    // The script's list is the header's
    void sameList()
    {
        QFile f(kScript);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(f.readAll());
        const QRegularExpressionMatch m = QRegularExpression(QStringLiteral("\n\\s*\"\"\\|([a-z0-9_|-]+)\\) exit 1 ;;")).match(text);
        QVERIFY2(m.hasMatch(), "no list of drivers in zirah-gpu-accelerated");
        QStringList script = m.captured(1).split(u'|');
        QStringList header = softwareDrivers();
        script.sort();
        header.sort();
        QCOMPARE(script, header);
    }
};

QTEST_GUILESS_MAIN(TestDrawingCard)
#include "tst_drawingcard.moc"
