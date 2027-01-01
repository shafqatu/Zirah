// Tests of the Windows program reader (src/common/peinfo.h, zirah::windowsProgramKind).
// Made-up files test each verdict; real programs (downloaded into the build VM, never run)
// test the version, icon, installer and signature readers:
//   /var/tmp/zirah-windows-tests/<name>/<file>   (or ZIRAH_WINDOWS_TESTS=<folder>)
// Without them those tests are skipped.
#include "packagekind.h"
#include "peinfo.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>

namespace {

void put16(QByteArray &b, qsizetype at, quint16 v) { qToLittleEndian(v, b.data() + at); }
void put32(QByteArray &b, qsizetype at, quint32 v) { qToLittleEndian(v, b.data() + at); }

struct PeSpec
{
    quint16 machine = 0x8664;
    quint16 subsystem = 2;            // GUI
    quint16 characteristics = 0x0102; // executable, 32-bit words
    bool plus = true;                 // PE32+
    bool clr = false;                 // a .NET program
    quint16 magic = 0;                // 0: the right one for plus
};

// A minimal PE file: headers, one section, nothing in it
QByteArray makePe(const PeSpec &s)
{
    QByteArray b(0x400, '\0');
    b[0] = 'M'; b[1] = 'Z';
    put32(b, 0x3c, 0x80);
    b.replace(0x80, 4, QByteArray("PE\0\0", 4));
    const quint16 optSize = s.plus ? 0xf0 : 0xe0;
    put16(b, 0x84, s.machine);
    put16(b, 0x86, 1);
    put16(b, 0x94, optSize);
    put16(b, 0x96, s.characteristics);
    const qsizetype opt = 0x98;
    put16(b, opt, s.magic ? s.magic : s.plus ? 0x20b : 0x10b);
    put32(b, opt + 60, 0x200);   // SizeOfHeaders
    put16(b, opt + 68, s.subsystem);
    const qsizetype count = s.plus ? 108 : 92, dirs = s.plus ? 112 : 96;
    put32(b, opt + count, 16);
    if (s.clr) {
        put32(b, opt + dirs + 8 * 14, 0x1000);
        put32(b, opt + dirs + 8 * 14 + 4, 0x48);
    }
    const qsizetype sec = opt + optSize;
    b.replace(sec, 5, ".text");
    put32(b, sec + 8, 0x200);
    put32(b, sec + 12, 0x1000);
    put32(b, sec + 16, 0x200);
    put32(b, sec + 20, 0x200);
    return b;
}

QByteArray utf16z(const QString &s)
{
    QByteArray out(reinterpret_cast<const char *>(s.utf16()), s.size() * 2);
    return out;
}

// A shell link (.lnk) to a program, as Windows writes them
QByteArray makeLnk(const QByteArray &target, const QString &description, const QString &relative, const QString &workDir,
                   const QString &args, const QString &iconLocation, int iconIndex)
{
    QByteArray b(0x4c, '\0');
    put32(b, 0, 0x4c);
    b.replace(4, 16, QByteArray("\x01\x14\x02\x00\x00\x00\x00\x00\xc0\x00\x00\x00\x00\x00\x00\x46", 16));
    put32(b, 20, 0x2 | 0x4 | 0x8 | 0x10 | 0x20 | 0x40 | 0x80);
    put32(b, 56, quint32(iconIndex));
    put32(b, 60, 1);
    // LinkInfo: a volume and the local path
    QByteArray volume(0x11, '\0');
    put32(volume, 0, 0x11);
    put32(volume, 4, 3);
    put32(volume, 12, 0x10);
    QByteArray info(0x1c, '\0');
    const quint32 volumeAt = 0x1c, baseAt = volumeAt + volume.size(), suffixAt = baseAt + target.size() + 1;
    put32(info, 4, 0x1c);
    put32(info, 8, 1);
    put32(info, 12, volumeAt);
    put32(info, 16, baseAt);
    put32(info, 24, suffixAt);
    info += volume + target + QByteArray(1, '\0') + QByteArray(1, '\0');
    put32(info, 0, quint32(info.size()));
    b += info;
    for (const QString &s : {description, relative, workDir, args, iconLocation}) {
        QByteArray n(2, '\0');
        put16(n, 0, quint16(s.size()));
        b += n + utf16z(s);
    }
    b += QByteArray(4, '\0');   // no extra data
    return b;
}

QString writeFile(const QTemporaryDir &dir, const QString &name, const QByteArray &data)
{
    const QString path = dir.filePath(name);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return {};
    f.write(data);
    return path;
}

// The real programs' folder, and a file in it by name
QString realDir()
{
    const QString d = qEnvironmentVariable("ZIRAH_WINDOWS_TESTS", QStringLiteral("/var/tmp/zirah-windows-tests"));
    return QDir(d).exists() ? d : QString();
}

QString realFile(const QString &name)
{
    const QString d = realDir();
    if (d.isEmpty()) return {};
    QDirIterator it(d, {name}, QDir::Files, QDirIterator::Subdirectories);
    return it.hasNext() ? it.next() : QString();
}

}   // namespace

class PeInfoTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;

  private slots:
    void notWindows()
    {
        const QString p = writeFile(m_dir, QStringLiteral("notes.txt"), "hello, not a program\n");
        QVERIFY(peinfo::kindOf(p).isEmpty());
        QVERIFY(zirah::packageKind(p) != QStringLiteral("windows"));
        const peinfo::Facts f = peinfo::read(p);
        QCOMPARE(f.verdict, QStringLiteral("refused"));
        QCOMPARE(f.refusal, QStringLiteral("notwindows"));
    }

    void portable64()
    {
        const QString p = writeFile(m_dir, QStringLiteral("Tool.exe"), makePe({}));
        QCOMPARE(peinfo::kindOf(p), QStringLiteral("exe"));
        QCOMPARE(zirah::packageKind(p), QStringLiteral("windows"));
        const peinfo::Facts f = peinfo::read(p, peinfo::Check::Signature, QStringLiteral("x86_64"));
        QCOMPARE(f.kind, QStringLiteral("exe"));
        QCOMPARE(f.arch, QStringLiteral("x86_64"));
        QCOMPARE(f.bits, 64);
        QCOMPARE(f.subsystem, QStringLiteral("gui"));
        QCOMPARE(f.installer, QStringLiteral("portable"));
        QVERIFY(!f.setupLike);
        QVERIFY(!f.dotnet);
        QCOMPARE(f.signature.state, QStringLiteral("none"));
        QCOMPARE(f.verdict, QStringLiteral("ok"));
        QCOMPARE(f.name, QStringLiteral("Tool"));
        QVERIFY(peinfo::icon(p).isNull());
        QVERIFY(peinfo::readVersion(p).isEmpty());
        const QJsonObject j = f.toJson();
        QCOMPARE(j.value(QStringLiteral("installer")).toString(), QStringLiteral("portable"));
        QCOMPARE(j.value(QStringLiteral("verdict")).toString(), QStringLiteral("ok"));
    }

    void setup32()
    {
        PeSpec s;
        s.machine = 0x14c;
        s.plus = false;
        s.subsystem = 3;
        const QString p = writeFile(m_dir, QStringLiteral("setup.exe"), makePe(s));
        const peinfo::Facts f = peinfo::read(p, peinfo::Check::Quick, QStringLiteral("x86_64"));
        QCOMPARE(f.arch, QStringLiteral("i386"));
        QCOMPARE(f.subsystem, QStringLiteral("console"));
        QVERIFY(f.setupLike);
        QCOMPARE(f.installer, QStringLiteral("unknown"));
        QCOMPARE(f.verdict, QStringLiteral("ok"));
        // x86 programs are fine on ARM computers too
        QCOMPARE(peinfo::read(p, peinfo::Check::Quick, QStringLiteral("arm64")).verdict, QStringLiteral("ok"));
    }

    void arm64()
    {
        PeSpec s;
        s.machine = 0xaa64;
        const QString p = writeFile(m_dir, QStringLiteral("armtool.exe"), makePe(s));
        const peinfo::Facts onIntel = peinfo::read(p, peinfo::Check::Quick, QStringLiteral("x86_64"));
        QCOMPARE(onIntel.arch, QStringLiteral("arm64"));
        QCOMPARE(onIntel.verdict, QStringLiteral("refused"));
        QCOMPARE(onIntel.refusal, QStringLiteral("arm64"));
        QVERIFY(!onIntel.why.isEmpty());
        QCOMPARE(peinfo::read(p, peinfo::Check::Quick, QStringLiteral("arm64")).verdict, QStringLiteral("ok"));
        // x86-64 on an ARM computer: fine
        const QString x64 = writeFile(m_dir, QStringLiteral("x64tool.exe"), makePe({}));
        QCOMPARE(peinfo::read(x64, peinfo::Check::Quick, QStringLiteral("arm64")).verdict, QStringLiteral("ok"));
        // Another processor altogether
        s.machine = 0x1c4;   // ARMv7 Thumb-2
        const QString arm32 = writeFile(m_dir, QStringLiteral("old-arm.exe"), makePe(s));
        QCOMPARE(peinfo::read(arm32, peinfo::Check::Quick, QStringLiteral("arm64")).refusal, QStringLiteral("arch"));
    }

    void driver()
    {
        PeSpec s;
        s.subsystem = 1;   // native
        s.characteristics = 0x2102;
        const QString p = writeFile(m_dir, QStringLiteral("mydevice.sys"), makePe(s));
        QCOMPARE(peinfo::kindOf(p), QStringLiteral("exe"));
        const peinfo::Facts f = peinfo::read(p, peinfo::Check::Quick, QStringLiteral("x86_64"));
        QCOMPARE(f.subsystem, QStringLiteral("native"));
        QCOMPARE(f.refusal, QStringLiteral("driver"));
        QVERIFY(f.why.contains(QStringLiteral("Hardware")));
        // A driver installer is refused by its name
        const QString named = writeFile(m_dir, QStringLiteral("Printer Driver Setup.exe"), makePe({}));
        QCOMPARE(peinfo::read(named, peinfo::Check::Quick, QStringLiteral("x86_64")).refusal, QStringLiteral("driver"));
    }

    void librariesAndEfi()
    {
        PeSpec dll;
        dll.characteristics = 0x2102;
        QVERIFY(peinfo::kindOf(writeFile(m_dir, QStringLiteral("part.dll"), makePe(dll))).isEmpty());
        PeSpec efi;
        efi.subsystem = 10;
        QVERIFY(peinfo::kindOf(writeFile(m_dir, QStringLiteral("boot.efi"), makePe(efi))).isEmpty());
    }

    void dotnet()
    {
        PeSpec s;
        s.machine = 0x14c;
        s.plus = false;
        s.clr = true;
        const peinfo::Facts f = peinfo::read(writeFile(m_dir, QStringLiteral("App.exe"), makePe(s)), peinfo::Check::Quick, QStringLiteral("x86_64"));
        QVERIFY(f.dotnet);
        QCOMPARE(f.verdict, QStringLiteral("ok"));
    }

    // The libraries a program needs (zirah-windows' parts of Windows: src/windows/parts.h)
    void imports()
    {
        PeSpec s;
        s.plus = false;
        s.machine = 0x14c;
        QByteArray b = makePe(s);
        put32(b, 0x98 + 96 + 8, 0x1000);   // the import table: at the section's start
        put32(b, 0x98 + 96 + 12, 100);
        const quint32 names[] = {0x1100, 0x1110, 0x1120, 0x1130};
        for (int i = 0; i < 4; ++i) put32(b, 0x200 + 20 * i + 12, names[i]);   // then one of zeros
        b.replace(0x300, 13, QByteArray("MSVBVM60.DLL\0", 13));
        b.replace(0x310, 13, QByteArray("KERNEL32.dll\0", 13));
        b.replace(0x320, 13, QByteArray("msvbvm60.dll\0", 13));   // the same, once
        b.replace(0x330, 8, QByteArray("../x.dl\0", 8));          // not a name
        const peinfo::Imports im = peinfo::readImports(b);
        QVERIFY(im.ok);
        QCOMPARE(im.bits, 32);
        QCOMPARE(im.dlls, (QStringList{"MSVBVM60.DLL", "KERNEL32.dll"}));
        // A 64-bit one with no import table, and something that isn't a program
        const peinfo::Imports none = peinfo::readImports(makePe({}));
        QVERIFY(none.ok);
        QCOMPARE(none.bits, 64);
        QVERIFY(none.dlls.isEmpty());
        QVERIFY(!peinfo::readImports(QByteArray("not a program")).ok);
        // A table pointing past the file's end: nothing, no crash
        put32(b, 0x98 + 96 + 8, 0x7fff0000);
        QVERIFY(peinfo::readImports(b).dlls.isEmpty());
    }

    void damaged()
    {
        PeSpec s;
        s.magic = 0x1234;
        const QString p = writeFile(m_dir, QStringLiteral("broken.exe"), makePe(s));
        QCOMPARE(peinfo::kindOf(p), QStringLiteral("exe"));
        QCOMPARE(peinfo::read(p, peinfo::Check::Quick, QStringLiteral("x86_64")).refusal, QStringLiteral("damaged"));
    }

    void sixteenBit()
    {
        QByteArray ne(0x200, '\0');
        ne[0] = 'M'; ne[1] = 'Z';
        put32(ne, 0x3c, 0x80);
        ne[0x80] = 'N'; ne[0x81] = 'E';
        const QString p = writeFile(m_dir, QStringLiteral("WRITE.EXE"), ne);
        QCOMPARE(peinfo::kindOf(p), QStringLiteral("exe"));
        const peinfo::Facts f = peinfo::read(p, peinfo::Check::Quick, QStringLiteral("x86_64"));
        QVERIFY(f.sixteenBit);
        QCOMPARE(f.refusal, QStringLiteral("16bit"));
        // A DOS program only by its name
        QByteArray dos(0x100, '\0');
        dos[0] = 'M'; dos[1] = 'Z';
        QCOMPARE(peinfo::kindOf(writeFile(m_dir, QStringLiteral("GAME.COM"), dos)), QStringLiteral("exe"));
        QVERIFY(peinfo::kindOf(writeFile(m_dir, QStringLiteral("blob.bin"), dos)).isEmpty());
    }

    void batch()
    {
        const QString p = writeFile(m_dir, QStringLiteral("start.bat"), "@echo off\r\n");
        QCOMPARE(peinfo::kindOf(p), QStringLiteral("bat"));
        QCOMPARE(zirah::packageKind(p), QStringLiteral("windows"));
        const peinfo::Facts f = peinfo::read(p);
        QCOMPARE(f.kind, QStringLiteral("bat"));
        QCOMPARE(f.verdict, QStringLiteral("ok"));
        QCOMPARE(f.name, QStringLiteral("start"));
    }

    void shortcut()
    {
        const QString p = writeFile(m_dir, QStringLiteral("Foo.lnk"),
                                    makeLnk("C:\\Program Files\\Foo\\foo.exe", QStringLiteral("Foo, the app"), QStringLiteral("..\\Foo\\foo.exe"),
                                            QStringLiteral("C:\\Program Files\\Foo"), QStringLiteral("--fast \"a b\""),
                                            QStringLiteral("C:\\Program Files\\Foo\\foo.exe"), 2));
        QCOMPARE(peinfo::kindOf(p), QStringLiteral("lnk"));
        const peinfo::Shortcut s = peinfo::readShortcut(p);
        QVERIFY(s.ok);
        QCOMPARE(s.target, QStringLiteral("C:\\Program Files\\Foo\\foo.exe"));
        QCOMPARE(s.arguments, QStringLiteral("--fast \"a b\""));
        QCOMPARE(s.workingDir, QStringLiteral("C:\\Program Files\\Foo"));
        QCOMPARE(s.description, QStringLiteral("Foo, the app"));
        QCOMPARE(s.relativePath, QStringLiteral("..\\Foo\\foo.exe"));
        QCOMPARE(s.iconLocation, QStringLiteral("C:\\Program Files\\Foo\\foo.exe"));
        QCOMPARE(s.iconIndex, 2);
        const peinfo::Facts f = peinfo::read(p);
        QCOMPARE(f.kind, QStringLiteral("lnk"));
        QCOMPARE(f.name, QStringLiteral("Foo"));
        QCOMPARE(f.verdict, QStringLiteral("ok"));
        QCOMPARE(f.toJson().value(QStringLiteral("shortcut")).toObject().value(QStringLiteral("target")).toString(), s.target);
    }

    void storePackage()
    {
        QByteArray zip("PK\x03\x04");
        zip += QByteArray(200, 'x') + "AppxManifest.xml" + QByteArray(100, '\0');
        const QString p = writeFile(m_dir, QStringLiteral("App.msix"), zip);
        QCOMPARE(peinfo::kindOf(p), QStringLiteral("msix"));
        const peinfo::Facts f = peinfo::read(p);
        QCOMPARE(f.refusal, QStringLiteral("msix"));
        QVERIFY(f.why.contains(QStringLiteral("Microsoft Store")));
        // An ordinary zip isn't a Windows program
        QVERIFY(peinfo::kindOf(writeFile(m_dir, QStringLiteral("photos.zip"), zip)).isEmpty());
    }

    void antiCheat()
    {
        for (const char *name : {"EasyAntiCheat_EOS_Setup.exe", "BEService_x64.exe", "vgc.exe", "FACEIT-setup.exe"}) {
            const QString p = writeFile(m_dir, QString::fromLatin1(name), makePe({}));
            const peinfo::Facts f = peinfo::read(p, peinfo::Check::Quick, QStringLiteral("x86_64"));
            QVERIFY2(f.refusal == QStringLiteral("anticheat"), name);
            QVERIFY(f.why.contains(QStringLiteral("anti-cheat")));
        }
    }

    void guessedNames()
    {
        QCOMPARE(zirah::guessAppName(QStringLiteral("SuperApp-Setup-2.4.1-x64.exe")).isEmpty(), false);
        const QString p = writeFile(m_dir, QStringLiteral("cool_game.exe"), makePe({}));
        QVERIFY(!peinfo::read(p, peinfo::Check::Quick, QStringLiteral("x86_64")).name.isEmpty());
    }

    // ---- real programs ----------------------------------------------------------------
    void realNotepadPlusPlus()
    {
        const QString p = realFile(QStringLiteral("npp.*.Installer.x64.exe"));
        if (p.isEmpty()) QSKIP("no Notepad++ installer in the test folder");
        QCOMPARE(zirah::packageKind(p), QStringLiteral("windows"));
        const peinfo::Facts f = peinfo::read(p, peinfo::Check::Signature, QStringLiteral("x86_64"));
        QCOMPARE(f.kind, QStringLiteral("exe"));
        QCOMPARE(f.installer, QStringLiteral("nsis"));
        QCOMPARE(f.name, QStringLiteral("Notepad++"));
        QCOMPARE(f.publisher, QStringLiteral("Don HO"));
        QCOMPARE(f.versionText, QStringLiteral("8.7.1"));
        QCOMPARE(f.bits, 64);   // by its name: the installer itself is 32-bit
        QCOMPARE(f.signature.state, QStringLiteral("good"));
        QCOMPARE(f.signature.signer, QStringLiteral("Notepad++"));
        QVERIFY(f.signature.timestamped);
        QVERIFY(!f.icon.isNull());
        QCOMPARE(f.verdict, QStringLiteral("ok"));
        // The quick read leaves the signature for later
        QCOMPARE(peinfo::read(p, peinfo::Check::Quick).signature.state, QStringLiteral("unknown"));
    }

    void real7Zip()
    {
        const QString exe = realFile(QStringLiteral("7z*-x64.exe")), msi = realFile(QStringLiteral("7z*-x64.msi"));
        if (exe.isEmpty() && msi.isEmpty()) QSKIP("no 7-Zip in the test folder");
        if (!exe.isEmpty()) {
            const peinfo::Facts f = peinfo::read(exe, peinfo::Check::Signature, QStringLiteral("x86_64"));
            QCOMPARE(f.installer, QStringLiteral("7zip"));
            QCOMPARE(f.publisher, QStringLiteral("Igor Pavlov"));
            QCOMPARE(f.name, QStringLiteral("7-Zip"));
            QCOMPARE(f.bits, 64);
            QCOMPARE(f.signature.state, QStringLiteral("none"));
            QVERIFY(!f.icon.isNull());
        }
        if (!msi.isEmpty()) {
            QCOMPARE(peinfo::kindOf(msi), QStringLiteral("msi"));
            const peinfo::Facts f = peinfo::read(msi, peinfo::Check::Signature, QStringLiteral("x86_64"));
            QCOMPARE(f.kind, QStringLiteral("msi"));
            QCOMPARE(f.installer, QStringLiteral("msi"));
            QCOMPARE(f.arch, QStringLiteral("x86_64"));
            QCOMPARE(f.publisher, QStringLiteral("Igor Pavlov"));
            QVERIFY(f.name.startsWith(QStringLiteral("7-Zip")));
            QCOMPARE(f.verdict, QStringLiteral("ok"));
        }
    }

    void realPutty()
    {
        const QString exe = realFile(QStringLiteral("putty.exe")), msi = realFile(QStringLiteral("putty-*-installer.msi"));
        if (exe.isEmpty() && msi.isEmpty()) QSKIP("no PuTTY in the test folder");
        if (!exe.isEmpty()) {
            const peinfo::Facts f = peinfo::read(exe, peinfo::Check::Signature, QStringLiteral("x86_64"));
            QCOMPARE(f.arch, QStringLiteral("x86_64"));
            QCOMPARE(f.installer, QStringLiteral("portable"));
            QCOMPARE(f.publisher, QStringLiteral("Simon Tatham"));
            QCOMPARE(f.versionText, QStringLiteral("0.81"));
            QCOMPARE(f.signature.signer, QStringLiteral("Simon Tatham"));
            QVERIFY(f.signature.state == QStringLiteral("good") || f.signature.state == QStringLiteral("unknown"));   // its root signs only programs
            const peinfo::VersionInfo v = peinfo::readVersion(exe);
            QCOMPARE(v.product, QStringLiteral("PuTTY suite"));
            QCOMPARE(v.company, QStringLiteral("Simon Tatham"));
            const QImage small = peinfo::icon(exe, 0, 64);
            QCOMPARE(small.size(), QSize(64, 64));
            QVERIFY(peinfo::icon(exe, 99).isNull());   // no 100th icon
            QVERIFY(!peinfo::icon(exe, -1).isNull() || !peinfo::icon(exe, 0).isNull());
        }
        if (!msi.isEmpty()) {
            const peinfo::Facts f = peinfo::read(msi, peinfo::Check::Signature, QStringLiteral("x86_64"));
            QCOMPARE(f.kind, QStringLiteral("msi"));
            QCOMPARE(f.arch, QStringLiteral("x86_64"));
            QCOMPARE(f.publisher, QStringLiteral("Simon Tatham"));
            QCOMPARE(f.signature.signer, QStringLiteral("Simon Tatham"));
            QVERIFY(f.signature.state != QStringLiteral("bad"));
            QVERIFY(!f.icon.isNull());
        }
    }

    void realInno()
    {
        const QString p = realFile(QStringLiteral("innosetup-*.exe"));
        if (p.isEmpty()) QSKIP("no Inno Setup-built installer in the test folder");
        const peinfo::Facts f = peinfo::read(p, peinfo::Check::Signature, QStringLiteral("x86_64"));
        QCOMPARE(f.installer, QStringLiteral("inno"));
        QCOMPARE(f.name, QStringLiteral("Inno Setup"));
        QCOMPARE(f.signature.state, QStringLiteral("good"));
        QVERIFY(!f.signature.signer.isEmpty());
        QCOMPARE(f.verdict, QStringLiteral("ok"));
    }

    void realDotnet()
    {
        const QString p = realFile(QStringLiteral("nuget.exe"));
        if (p.isEmpty()) QSKIP("no .NET program in the test folder");
        const peinfo::Facts f = peinfo::read(p, peinfo::Check::Signature, QStringLiteral("x86_64"));
        QVERIFY(f.dotnet);
        QCOMPARE(f.subsystem, QStringLiteral("console"));
        QCOMPARE(f.publisher, QStringLiteral("Microsoft Corporation"));
        QVERIFY(!f.versionText.contains(u'+'));
        QCOMPARE(f.signature.signer, QStringLiteral("Microsoft Corporation"));
        QVERIFY(f.signature.state != QStringLiteral("bad"));
    }

    // Damaged and hostile files: changed bytes (headers, resources, the signature at the
    // end) and cut-off copies of each real program are read without crashing or hanging
    void realMutations()
    {
        const QString d = realDir();
        if (d.isEmpty()) QSKIP("no real programs in the test folder");
        QDirIterator it(d, QDir::Files, QDirIterator::Subdirectories);
        QRandomGenerator rng(20261211);
        int files = 0;
        while (it.hasNext()) {
            QFile in(it.next());
            if (!in.open(QIODevice::ReadOnly)) continue;
            const QByteArray original = in.readAll();
            const QString suffix = QFileInfo(in.fileName()).suffix();
            ++files;
            const int rounds = qEnvironmentVariableIntValue("ZIRAH_PEINFO_ROUNDS") > 0 ? qEnvironmentVariableIntValue("ZIRAH_PEINFO_ROUNDS") : 60;
            for (int round = 0; round < rounds; ++round) {
                QByteArray m = original;
                const int changes = 1 + int(rng.bounded(8));
                for (int c = 0; c < changes; ++c) {
                    const quint32 zone = rng.bounded(4);
                    const qsizetype size = m.size();
                    const qsizetype at = zone == 0 ? qsizetype(rng.bounded(quint32(std::min<qsizetype>(size, 4096))))
                                       : zone == 1 ? size - 1 - qsizetype(rng.bounded(quint32(std::min<qsizetype>(size, 16384))))
                                                   : qsizetype(rng.bounded(quint32(size)));
                    m[at] = char(rng.bounded(256));
                }
                if (round % 10 == 9) m.truncate(qsizetype(rng.bounded(quint32(m.size()))));
                const QString p = writeFile(m_dir, QStringLiteral("mutant.") + suffix, m);
                const peinfo::Facts f = peinfo::read(p, peinfo::Check::Signature, QStringLiteral("x86_64"));
                QVERIFY(f.verdict == QStringLiteral("ok") || f.verdict == QStringLiteral("refused"));
                peinfo::icon(p, int(rng.bounded(4)) - 1, 48);
                peinfo::readVersion(p);
            }
        }
        QVERIFY(files > 0);
    }

    // A byte changed inside a signed program: its signature no longer fits
    void realTampered()
    {
        const QString p = realFile(QStringLiteral("npp.*.Installer.x64.exe"));
        if (p.isEmpty()) QSKIP("no Notepad++ installer in the test folder");
        QFile in(p);
        QVERIFY(in.open(QIODevice::ReadOnly));
        QByteArray d = in.readAll();
        d[0x1000] = char(d.at(0x1000) ^ 0x55);
        const peinfo::Facts f = peinfo::read(writeFile(m_dir, QStringLiteral("npp-changed.exe"), d), peinfo::Check::Signature, QStringLiteral("x86_64"));
        QCOMPARE(f.signature.state, QStringLiteral("bad"));
        QCOMPARE(f.refusal, QStringLiteral("tampered"));
    }
};

QTEST_GUILESS_MAIN(PeInfoTest)
#include "tst_peinfo.moc"
