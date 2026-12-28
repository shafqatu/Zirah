// The printer box's decisions that need no box: which chip a driver fits
// (fits.h, the board's pick P6), ELF headers, makers' names, printers' keys
// (the same as Control Panel's), and reading a .deb (made here with dpkg-deb
// when it's there).
#include "common.h"
#include "debcheck.h"
#include "fits.h"
#include "makers.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace printbox;

class TestPrintBox : public QObject
{
    Q_OBJECT
private slots:
    void chips()
    {
        // On ARM: Intel/AMD-only drivers are said so before anything goes in
        QCOMPARE(chipBlock("amd64", {}, "arm64"), QStringLiteral("intel"));
        QCOMPARE(chipBlock("i386", {"i386"}, "arm64"), QStringLiteral("intel"));
        QCOMPARE(chipBlock("armhf", {}, "arm64"), QStringLiteral("arm32"));
        QCOMPARE(chipBlock("arm64", {"arm64"}, "arm64"), QString());
        QCOMPARE(chipBlock("all", {}, "arm64"), QString());   // PPDs and scripts only
        QCOMPARE(chipBlock("all", {"amd64"}, "arm64"), QStringLiteral("intel"));
        QCOMPARE(chipBlock("all", {"amd64", "arm64"}, "arm64"), QString());
        QCOMPARE(chipBlock("mips64el", {}, "arm64"), QStringLiteral("other"));
        // On Intel/AMD: ARM-only drivers
        QCOMPARE(chipBlock("arm64", {}, "amd64"), QStringLiteral("arm"));
        QCOMPARE(chipBlock("all", {"armhf"}, "amd64"), QStringLiteral("arm"));
        QCOMPARE(chipBlock("i386", {"i386"}, "amd64"), QString());
        QCOMPARE(chipBlock("amd64", {"amd64"}, "amd64"), QString());
        // 32-bit Intel programs need Debian's 32-bit libraries in the box
        QVERIFY(needs32bit("i386", {}, "amd64"));
        QVERIFY(needs32bit("amd64", {"amd64", "i386"}, "amd64"));
        QVERIFY(!needs32bit("amd64", {"amd64"}, "amd64"));
        QVERIFY(!needs32bit("i386", {"i386"}, "arm64"));
    }

    void elf()
    {
        char h[20] = {0x7f, 'E', 'L', 'F', 2, 1, 1};
        h[18] = 0x3e;
        QCOMPARE(elfChip(h, 20), QStringLiteral("amd64"));
        h[18] = char(0xb7);
        QCOMPARE(elfChip(h, 20), QStringLiteral("arm64"));
        h[18] = 0x03;
        QCOMPARE(elfChip(h, 20), QStringLiteral("i386"));
        h[18] = 0x28;
        QCOMPARE(elfChip(h, 20), QStringLiteral("armhf"));
        h[18] = 0x08;
        QCOMPARE(elfChip(h, 20), QStringLiteral("unknown"));
        QCOMPARE(elfChip("#!/bin/sh\nexit 0\n\n\n", 20), QString());
        QCOMPARE(elfChip(h, 10), QString());
    }

    void makers()
    {
        QCOMPARE(QString::fromLatin1(makerIn("Canon Inc. <support@canon.co.jp>")->name), QStringLiteral("Canon"));
        QCOMPARE(QString::fromLatin1(makerIn("Brother Industries, Ltd.")->name), QStringLiteral("Brother"));
        QCOMPARE(QString::fromLatin1(makerIn("HP Inc.")->name), QStringLiteral("HP"));
        QVERIFY(!makerIn("Debian Printing Team"));
        QVERIFY(!makerIn("hpijs-ppds"));   // whole words only
    }

    void keys()
    {
        // As Control Panel's keyOf (src/controlpanel/printing.cpp) and the add-on's key_of
        QCOMPARE(keyOf("Brother", "HL-L2300D series"), QStringLiteral("brother|hll2300d"));
        QCOMPARE(keyOf("Hewlett-Packard", "HP LaserJet 1020"), QStringLiteral("hp|laserjet1020"));
        QCOMPARE(keyOf("Canon", "LBP2900"), QStringLiteral("canon|lbp2900"));
        QCOMPARE(keyOfName("Canon LBP2900"), QStringLiteral("canon|lbp2900"));
        QCOMPARE(keyOf("", "x"), QString());
        QCOMPARE(queueName("Canon LBP2900 (box)"), QStringLiteral("Canon_LBP2900_box"));
        QCOMPARE(queueName("…"), QStringLiteral("Printer"));
    }

    // A pretend maker's driver, as a .deb: a PPD, a filter, a backend, a SANE driver, an init script
    void readDebFile()
    {
        if (QStandardPaths::findExecutable("dpkg-deb").isEmpty()) QSKIP("no dpkg-deb here");
        QTemporaryDir dir;
        const QString root = dir.filePath("pkg");
        QDir().mkpath(root + "/DEBIAN");
        QDir().mkpath(root + "/usr/share/ppd/acme");
        QDir().mkpath(root + "/usr/lib/cups/filter");
        QDir().mkpath(root + "/usr/lib/cups/backend");
        QDir().mkpath(root + "/usr/lib/aarch64-linux-gnu/sane");
        QDir().mkpath(root + "/etc/init.d");
        auto write = [&](const QString &rel, const QByteArray &data, bool exec = false) {
            QFile f(root + rel);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(data);
            f.close();
            if (exec) f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
        };
        write("/DEBIAN/control", "Package: acme-printer-driver\nVersion: 1.2-3\nArchitecture: all\nMaintainer: Canon Inc. <x@example.com>\n"
                                 "Description: Canon pretend driver\n");
        write("/usr/share/ppd/acme/acme1000.ppd", "*PPD-Adobe: \"4.3\"\n");
        write("/usr/lib/cups/filter/rastertoacme", "#!/bin/sh\ncat\n", true);
        write("/usr/lib/cups/backend/acmenet", "#!/bin/sh\nexit 0\n", true);
        QByteArray elf(64, 0);
        elf[0] = 0x7f, elf[1] = 'E', elf[2] = 'L', elf[3] = 'F', elf[4] = 2, elf[5] = 1, elf[18] = char(0xb7);
        write("/usr/lib/aarch64-linux-gnu/sane/libsane-acme.so.1", elf);
        write("/etc/init.d/acmed", "#!/bin/sh\n", true);
        QProcess p;
        p.start("dpkg-deb", {"--root-owner-group", "-b", root, dir.filePath("acme.deb")});
        QVERIFY(p.waitForFinished(60000));
        QCOMPARE(p.exitCode(), 0);
        const DebFacts d = readDeb(dir.filePath("acme.deb"));
        QVERIFY2(d.ok, qPrintable(d.error));
        QCOMPARE(d.package, QStringLiteral("acme-printer-driver"));
        QCOMPARE(d.arch, QStringLiteral("all"));
        QVERIFY(d.printer());
        QVERIFY(d.scanner());
        QVERIFY(d.ppds.contains("/usr/share/ppd/acme/acme1000.ppd"));
        QVERIFY(d.filters.contains("/usr/lib/cups/filter/rastertoacme"));
        QVERIFY(d.backends.contains("/usr/lib/cups/backend/acmenet"));
        QCOMPARE(d.services, QStringList{"acmed"});
        QVERIFY(d.kernel.isEmpty());
        QCOMPARE(d.elf, QStringList{"arm64"});
        QCOMPARE(makerOf(d), QStringLiteral("Canon"));
        QCOMPARE(chipBlock(d.arch, d.elf, "amd64"), QStringLiteral("arm"));
        QCOMPARE(chipBlock(d.arch, d.elf, "arm64"), QString());
        // Not a .deb at all
        QFile junk(dir.filePath("junk.deb"));
        QVERIFY(junk.open(QIODevice::WriteOnly));
        junk.write(QByteArray(4096, 'x'));
        junk.close();
        QVERIFY(!readDeb(dir.filePath("junk.deb")).ok);
    }
};

QTEST_GUILESS_MAIN(TestPrintBox)
#include "tst_printbox.moc"
