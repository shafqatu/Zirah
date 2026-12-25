// SPDX-License-Identifier: GPL-3.0-or-later
// The only keyboard at the sign-in or lock screen (src/securityd/onlykeyboard.h):
// which devices are nothing but a keyboard, how many keyboards a made-up
// computer has, and whether its sign-in screen is in front
#include "../onlykeyboard.h"

#include <QTemporaryDir>
#include <QTest>

using namespace zirah::onlykeyboard;

class TestOnlyKeyboard : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    int m_n = 0;
    QString m_root;
    void put(const QString &path, const QByteArray &value)
    {
        QVERIFY(QDir().mkpath(QFileInfo(m_root + path).path()));
        QFile f(m_root + path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(value + '\n');
    }
    // An input device as the kernel lists it: /sys/class/input/NAME, a link to where it is
    void input(const QString &name, const QString &where, const QByteArray &keys)
    {
        put(where + "/" + name + "/capabilities/key", keys);
        QVERIFY(QDir().mkpath(m_root + "/sys/class/input"));
        QVERIFY(QFile::link(m_root + where + "/" + name, m_root + "/sys/class/input/" + name));
    }

private slots:
    void init() { m_root = m_dir.filePath(QString::number(++m_n)); QVERIFY(QDir().mkpath(m_root)); }

    void keyboardOnly_data()
    {
        QTest::addColumn<QString>("interfaces");
        QTest::addColumn<bool>("only");
        // USBGuard's words, one interface or a list
        QTest::newRow("a keyboard") << "03:01:01" << true;
        QTest::newRow("as a rule says it") << "with-interface 03:01:01" << true;
        QTest::newRow("its extra keys") << "with-interface { 03:01:01 03:00:00 }" << true;
        QTest::newRow("a receiver: keys and mouse") << "{ 03:01:01 03:01:02 03:00:00 }" << true;
        QTest::newRow("capitals: the maker's own") << "{ 03:01:01 FF:00:00 }" << false;
        QTest::newRow("a mouse") << "03:01:02" << false;
        QTest::newRow("a tablet") << "03:00:00" << false;
        QTest::newRow("a security key") << "{ 03:00:00 0b:00:00 }" << false;
        QTest::newRow("a keyboard and a drive") << "{ 03:01:01 08:06:50 }" << false;
        QTest::newRow("a drive first") << "{ 08:06:50 03:01:01 }" << false;
        QTest::newRow("a keyboard and a network") << "{ 03:01:01 02:06:00 0a:00:00 }" << false;
        QTest::newRow("a keyboard and the maker's own") << "{ 03:01:01 ff:00:00 }" << false;
        QTest::newRow("a keyboard and sound") << "{ 03:01:01 01:01:00 01:02:00 }" << false;
        QTest::newRow("a hub") << "09:00:00" << false;
        QTest::newRow("says nothing") << "" << false;
    }
    void keyboardOnly()
    {
        QFETCH(QString, interfaces);
        QFETCH(bool, only);
        QCOMPARE(zirah::onlykeyboard::keyboardOnly(interfaces), only);
    }

    void keyboards()
    {
        QCOMPARE(zirah::onlykeyboard::keyboards(m_root), 0);   // no input devices at all
        // A laptop's own (AT keyboard), and what isn't a keyboard: the power
        // button, a mouse (its buttons are high keys), a lid's hotkeys
        input("input0", "/sys/devices/platform/i8042/serio0/input", "402000000 3803078f800d001 feffffdfffefffff fffffffffffffffe");
        input("input1", "/sys/devices/LNXSYSTM:00/LNXPWRBN:00/input", "10000000000000 0");
        input("input2", "/sys/devices/pci0000:00/usb1/1-2/1-2:1.0/input", "1f0000 0 0 0 0");
        input("input3", "/sys/devices/platform/thinkpad_acpi/input", "18000 4 0 0 1500b00000c00 0 0");
        QCOMPARE(zirah::onlykeyboard::keyboards(m_root), 1);
        // A USB one let in, and a made-up one (uinput) that doesn't count
        input("input4", "/sys/devices/pci0000:00/usb1/1-3/1-3:1.0/0003:0627:0001.0002/input", "ff ffffffffffffffff fffffffffffffffe");
        input("input5", "/sys/devices/virtual/input", "ff ffffffffffffffff fffffffffffffffe");
        QCOMPARE(zirah::onlykeyboard::keyboards(m_root), 2);
        // A Bluetooth one (uhid: virtual, but not uinput's) counts
        input("input6", "/sys/devices/virtual/misc/uhid/0005:05AC:0255.0003/input", "fffffffffffffffe");
        QCOMPARE(zirah::onlykeyboard::keyboards(m_root), 3);
    }

    void signIn()
    {
        QVERIFY(signInInFront(m_root));   // no seat file: nobody's session at all
        put("/run/systemd/seats/seat0", "IS_SEAT0=1\nCAN_GRAPHICAL=1\nACTIVE=c1\nACTIVE_UID=110\nSESSIONS=c1");
        put("/run/systemd/sessions/c1", "UID=110\nUSER=_greetd\nACTIVE=1\nTYPE=wayland\nCLASS=greeter");
        QVERIFY(signInInFront(m_root));
        put("/run/systemd/seats/seat0", "IS_SEAT0=1\nACTIVE=2\nACTIVE_UID=1000\nSESSIONS=c1 2");
        put("/run/systemd/sessions/2", "UID=1000\nUSER=dev\nACTIVE=1\nTYPE=wayland\nCLASS=user");
        QVERIFY(!signInInFront(m_root));
        put("/run/systemd/seats/seat0", "IS_SEAT0=1\nACTIVE=../2\n");
        QVERIFY(!signInInFront(m_root));
        put("/run/systemd/seats/seat0", "IS_SEAT0=1\nCAN_GRAPHICAL=1\n");   // between sessions, a text console's login
        QVERIFY(signInInFront(m_root));
    }
};

QTEST_GUILESS_MAIN(TestOnlyKeyboard)
#include "tst_onlykeyboard.moc"
