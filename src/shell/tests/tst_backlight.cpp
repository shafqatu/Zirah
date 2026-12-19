// SPDX-License-Identifier: GPL-3.0-or-later
// src/common/backlight.h on made-up laptops: which lamp is the screen's, and what is written to it
#include "backlight.h"

#include <QTemporaryDir>
#include <QTest>

using namespace ferrix::backlight;

class TestBacklight : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    int m_n = 0;
    QString m_root;
    void put(const QString &name, const QString &value)
    {
        const QString path = m_root + "/sys/class/backlight/" + name;
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(value.toLatin1() + '\n');
    }
    void lamp(const QString &name, const QString &type, int max, int now, const QString &enabled = {})
    {
        put(name + "/type", type);
        put(name + "/max_brightness", QString::number(max));
        put(name + "/brightness", QString::number(now));
        if (!enabled.isEmpty()) put(name + "/device/enabled", enabled);
    }

private slots:
    void init() { m_root = m_dir.filePath(QString::number(++m_n)); QVERIFY(QDir().mkpath(m_root)); }

    void none()
    {
        QVERIFY(!read(m_root).present());
        QCOMPARE(read(m_root).percent(), -1);
        QCOMPARE(Lamp{}.valueFor(50), 0);
        lamp("broken", "raw", 0, 0);
        QVERIFY(!read(m_root).present());
    }
    void one()
    {
        lamp("intel_backlight", "raw", 19200, 9600, "enabled");
        const Lamp l = read(m_root);
        QCOMPARE(l.device, QStringLiteral("intel_backlight"));
        QCOMPARE(l.percent(), 50);
        QCOMPARE(l.valueFor(100), 19200);
        QCOMPARE(l.valueFor(1), 192);
        QCOMPARE(l.valueFor(0), 192);          // never off
        QCOMPARE(l.valueFor(900), 19200);
    }
    void fewSteps()
    {
        lamp("acpi_video0", "firmware", 7, 7);
        QCOMPARE(read(m_root).percent(), 100);
        QCOMPARE(read(m_root).valueFor(1), 1); // rounds to 0: one step, not off
        QCOMPARE(read(m_root).valueFor(50), 4);
    }
    // Two graphics cards: the one whose connector shows the picture, whatever comes first by name
    void twoCards()
    {
        lamp("amdgpu_bl0", "raw", 255, 255, "disabled");
        lamp("nvidia_0", "raw", 100, 40, "enabled");
        QCOMPARE(read(m_root).device, QStringLiteral("nvidia_0"));
        QCOMPARE(read(m_root).percent(), 40);
    }
    void firmwareFirst()
    {
        lamp("intel_backlight", "raw", 1000, 10, "enabled");
        lamp("apple-panel", "platform", 500, 100);
        QCOMPARE(read(m_root).device, QStringLiteral("apple-panel"));
        lamp("nvidia_wmi_ec_backlight", "firmware", 100, 70);
        QCOMPARE(read(m_root).device, QStringLiteral("nvidia_wmi_ec_backlight"));
    }
    void nobodySaysEnabled()
    {
        lamp("b", "raw", 10, 5);
        lamp("a", "raw", 10, 1);
        QCOMPARE(read(m_root).device, QStringLiteral("a"));
    }
};

QTEST_GUILESS_MAIN(TestBacklight)
#include "tst_backlight.moc"
