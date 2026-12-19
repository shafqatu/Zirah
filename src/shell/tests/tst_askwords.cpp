// What a password card says will happen (askwords.h).
//
//   make tests APP=askwords
#include "askwords.h"

#include <QTest>

using askwords::what;

class AskWordsTest : public QObject
{
    Q_OBJECT

private slots:
    void known_data()
    {
        QTest::addColumn<QString>("action");
        QTest::addColumn<QString>("message");
        QTest::addColumn<QString>("said");
        const auto row = [](const char *action, const char *message, const char *said) {
            QTest::addRow("%s", action) << QString::fromUtf8(action) << QString::fromUtf8(message) << QString::fromUtf8(said);
        };
        row("org.usbguard.Devices1.applyDevicePolicy", "Prevents applying a policy to a device in USBGuard", "To allow or block a USB device.");
        row("org.usbguard.Policy1.appendRule", "Prevents appending rules to the USBGuard policy", "To allow or block a USB device.");
        row("org.freedesktop.timedate1.set-timezone", "Authentication is required to set the system timezone.", "To change this computer’s clock or time zone.");
        row("org.freedesktop.hostname1.set-static-hostname", "Authentication is required to set the statically configured local hostname, as well as the pretty hostname.", "To change this computer’s name.");
        row("org.freedesktop.systemd1.manage-units", "Authentication is required to stop 'cups.service'.", "To start or stop “cups”, a part of the system.");
        row("org.freedesktop.udisks2.filesystem-mount-system", "Authentication is required to mount Samsung SSD 980 (/dev/nvme0n1p2)", "To open or close a disk that isn’t yours alone.\nTo mount Samsung SSD 980 (/dev/nvme0n1p2).");
        row("org.freedesktop.login1.reboot-ignore-inhibit", "Authentication is required to reboot the system while an application is inhibiting this.", "To shut down or sleep although an app asks to wait.");
        row("org.freedesktop.login1.power-off-multiple-sessions", "Authentication is required to power off the system while other users are logged in.", "To shut down while other people are signed in.");
        // Not known: the message, without what the title says already
        row("org.freedesktop.resolve1.set-dns-servers", "Authentication is required to set DNS servers.", "To set DNS servers.");
        row("org.dpkg.pkexec.update-alternatives", "Authentication is required to run update-alternatives", "To run update-alternatives.");
        row("org.ferrix.users.add", "An administrator’s password is needed to add a person to this computer.", "To add a person to this computer.");
        row("org.ferrix.diary.less", "Your password is needed to clear the diary or write less in it, so that no app can hide what it did.", "To clear the diary or write less in it, so that no app can hide what it did.");
        row("org.ferrix.disks.set-up", "Setting up a disk needs an administrator’s password.", "Setting up a disk needs an administrator’s password.");
        row("com.example.other", "Zum Ändern ist eine Anmeldung nötig.", "Zum Ändern ist eine Anmeldung nötig.");
        row("org.freedesktop.login1.set-wall-message", "", "To change something for everyone on this computer.");
    }
    void known()
    {
        QFETCH(QString, action); QFETCH(QString, message); QFETCH(QString, said);
        QCOMPARE(what(action, message), said);
    }

    // Something else done to a unit isn't said to be starting it
    void units()
    {
        const QString a = QStringLiteral("org.freedesktop.systemd1.manage-units"), other = QStringLiteral("To change which parts of the system run.");
        QCOMPARE(what(a, {}), other);
        QCOMPARE(what(a, QStringLiteral("Authentication is required to manage system services or other units.")), other);
        QCOMPARE(what(a, QStringLiteral("Authentication is required to set properties on 'a.service'.")), other);
        QVERIFY(what(a, QStringLiteral("Authentication is required to restart 'a.timer'.")).contains(QStringLiteral("“a.timer”")));
        QCOMPARE(what(QStringLiteral("org.freedesktop.udisks2.modify-device-system"), QStringLiteral("Authentication is required to modify a device")),
                 QStringLiteral("To change or erase a disk."));
    }

    // pkexec: the command, whole, and who it runs as
    void commands()
    {
        const QString a = QStringLiteral("org.freedesktop.policykit.exec");
        auto c = askwords::commandOf(a, QStringLiteral("Authentication is needed to run `/usr/bin/id -u' as the super user"));
        QVERIFY(c.ok);
        QCOMPARE(c.command, QStringLiteral("/usr/bin/id -u"));
        QVERIFY(c.user.isEmpty());
        // An argument that looks like the end of the sentence is still part of the command
        c = askwords::commandOf(a, QStringLiteral("Authentication is needed to run `/bin/sh -c x' as the super user\n; y' as user Alex Morgan (alex)"));
        QVERIFY(c.ok);
        QCOMPARE(c.command, QStringLiteral("/bin/sh -c x' as the super user\\n; y"));
        QCOMPARE(c.user, QStringLiteral("Alex Morgan"));
        QVERIFY(!askwords::commandOf(QStringLiteral("org.ferrix.users.add"), QStringLiteral("Authentication is needed to run `x' as the super user")).ok);
        QVERIFY(!askwords::commandOf(a, QStringLiteral("Legitimierung ist nötig")).ok);
    }

    // Names a program chose can't hide or turn the text around
    void invisible()
    {
        bool odd = false;
        QCOMPARE(askwords::visibleText(QStringLiteral("a b-c.d/é"), &odd), QStringLiteral("a b-c.d/é"));
        QVERIFY(!odd);
        QCOMPARE(askwords::visibleText(QStringLiteral("a\n\tb\u202ec"), &odd), QStringLiteral("a\\n\\tb\\u{202e}c"));
        QVERIFY(odd);
        QVERIFY(!what(QStringLiteral("org.freedesktop.udisks2.modify-device-system"), QStringLiteral("Authentication is required to modify x\u202ey (/dev/sda)")).contains(QChar(0x202e)));
    }
};

QTEST_GUILESS_MAIN(AskWordsTest)
#include "tst_askwords.moc"
