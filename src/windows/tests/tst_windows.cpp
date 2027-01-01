// Tests of zirah-windows' text rules: the registry files it changes and
// Windows' command lines (make tests APP=windows); crash.h: an app that closed
// by itself, told from the other endings; and the parts of Windows from Microsoft
// (parts.h, unpack.h), with made-up cabinets. Microsoft's own files, when the build
// VM has them (never run, only read), in /var/tmp/zirah-windows-tests
// (ZIRAH_WINDOWS_TESTS= another folder): WindowsXP-KB936929-SP3-x86-ENU.exe, msvbvm60.dl_.
#include "crash.h"
#include "parts.h"
#include "regfile.h"
#include "unpack.h"
#include "winrules.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

using namespace zirahwindows;

namespace
{
// A cabinet (Microsoft's .cab) of files kept as they are, in one folder, no checksums
QByteArray cabinet(const QList<QPair<QByteArray, QByteArray>> &files)
{
    const auto le16 = [](QByteArray &b, quint16 v) { char c[2]; qToLittleEndian(v, c); b.append(c, 2); };
    const auto le32 = [](QByteArray &b, quint32 v) { char c[4]; qToLittleEndian(v, c); b.append(c, 4); };
    QByteArray entries, data;
    quint32 at = 0;
    for (const auto &f : files) {
        le32(entries, quint32(f.second.size()));
        le32(entries, at);
        le16(entries, 0);        // its folder
        le16(entries, 0x5a21);   // 1 Jan 2025
        le16(entries, 0);
        le16(entries, 0x20);     // archive
        entries += f.first + '\0';
        at += quint32(f.second.size());
        data += f.second;
    }
    QByteArray blocks;
    int count = 0;
    for (qsizetype i = 0; i < data.size() || count == 0; i += 32768, ++count) {
        const QByteArray piece = data.mid(i, 32768);
        le32(blocks, 0);
        le16(blocks, quint16(piece.size()));
        le16(blocks, quint16(piece.size()));
        blocks += piece;
    }
    const quint32 header = 36, folder = 8, filesAt = header + folder, dataAt = filesAt + quint32(entries.size());
    QByteArray cab("MSCF");
    le32(cab, 0);
    le32(cab, dataAt + quint32(blocks.size()));
    le32(cab, 0);
    le32(cab, filesAt);
    le32(cab, 0);
    cab += char(3);
    cab += char(1);
    le16(cab, 1);
    le16(cab, quint16(files.size()));
    le16(cab, 0);
    le16(cab, 0);
    le16(cab, 0);
    le32(cab, dataAt);
    le16(cab, quint16(count));
    le16(cab, 0);   // kept as it is
    return cab + entries + blocks;
}

QString sha(const QByteArray &b) { return QString::fromLatin1(QCryptographicHash::hash(b, QCryptographicHash::Sha256).toHex()); }

QString realFile(const QString &name)
{
    const QString d = qEnvironmentVariable("ZIRAH_WINDOWS_TESTS", QStringLiteral("/var/tmp/zirah-windows-tests"));
    if (!QDir(d).exists()) return {};
    QDirIterator it(d, {name}, QDir::Files, QDirIterator::Subdirectories);
    return it.hasNext() ? it.next() : QString();
}
}   // namespace

class TestWindows : public QObject
{
    Q_OBJECT

private slots:
    void regFileChangesAndAdds()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("user.reg");
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("WINE REGISTRY Version 2\n;; All keys relative to \\\\User\\\\S-1-5-21-0-0-0-1000\n\n#arch=win64\n\n"
                "[Software\\\\Wine\\\\Drivers] 1733900000\n#time=1db4b7e0e2c3f00\n\"Graphics\"=\"x11\"\n\n"
                "[Control Panel\\\\Desktop] 1733900000\n\"LogPixels\"=dword:00000060\n");
        f.close();

        RegFile reg;
        QVERIFY(reg.load(path));
        reg.set("software\\wine\\drivers", "graphics", RegFile::str("wayland"));        // any case
        reg.set("Software\\Wine\\WineBrowser", "Browsers", RegFile::str("/usr/libexec/zirah-windows-link"));
        reg.set("Control Panel\\Desktop", "LogPixels", RegFile::dword(144));
        reg.set("Software\\Wine\\Fonts\\Replacements", "Arial", RegFile::str("Liberation \"Sans\""));
        reg.remove("Software\\Wine\\Drivers", "Audio");   // not there: nothing happens
        QVERIFY(reg.save());

        QFile g(path);
        QVERIFY(g.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(g.readAll());
        QVERIFY(text.contains("\"graphics\"=\"wayland\""));
        QVERIFY(!text.contains("\"Graphics\"=\"x11\""));
        QCOMPARE(text.count("[Software\\\\Wine\\\\Drivers]"), 1);
        QVERIFY(text.contains("[Software\\\\Wine\\\\WineBrowser]"));
        QVERIFY(text.contains("\"LogPixels\"=dword:00000090"));
        QVERIFY(text.contains("\"Arial\"=\"Liberation \\\"Sans\\\"\""));
        // The value lands after the section's #time line, inside the section
        const int head = text.indexOf("[Software\\\\Wine\\\\Drivers]");
        QVERIFY(text.indexOf("#time=", head) < text.indexOf("\"graphics\"", head));
        QVERIFY(text.indexOf("\"graphics\"", head) < text.indexOf("[Control Panel"));

        RegFile again;
        QVERIFY(again.load(path));
        QCOMPARE(again.value("Software\\Wine\\Drivers", "Graphics"), QString("\"wayland\""));
        QCOMPARE(again.value("Software\\Wine\\Nothing", "X"), QString());
    }

    void commandLines_data()
    {
        QTest::addColumn<QString>("line");
        QTest::addColumn<QStringList>("args");
        QTest::newRow("plain") << "-multiInst -nosession" << QStringList{"-multiInst", "-nosession"};
        QTest::newRow("quoted") << "\"C:\\Program Files\\X\\a b.txt\" /s" << QStringList{"C:\\Program Files\\X\\a b.txt", "/s"};
        QTest::newRow("empty quotes") << "a \"\" b" << QStringList{"a", "", "b"};
        QTest::newRow("escaped quote") << "say \\\"hi\\\"" << QStringList{"say", "\"hi\""};
        QTest::newRow("backslashes") << "C:\\dir\\ next" << QStringList{"C:\\dir\\", "next"};
        QTest::newRow("nothing") << "   " << QStringList{};
    }

    void commandLines()
    {
        QFETCH(QString, line);
        QFETCH(QStringList, args);
        QCOMPARE(splitArgs(line), args);
    }

    void openCommands()
    {
        QCOMPARE(commandProgram("\"C:\\Program Files\\Notepad++\\notepad++.exe\" \"%1\""), QString("C:\\Program Files\\Notepad++\\notepad++.exe"));
        QCOMPARE(commandProgram("C:\\Tools\\viewer.EXE %1"), QString("C:\\Tools\\viewer.EXE"));
        QCOMPARE(regUnescape("C:\\\\Program Files\\\\X \\\"q\\\""), QString("C:\\Program Files\\X \"q\""));
    }

    // ---- Closed by itself (crash.h). The moments are those of the real runtime:
    // the debugger is there for 150 ms and more, the app's end within 10 ms of its
    void crashOfTheApp()
    {
        CrashWatch w;
        CrashWatch::Crash c;
        w.started(100, 1000);
        w.ended(101, "wineboot.exe", 1020, 1300);
        QVERIFY(!w.due(5000, false, &c));
        w.ended(102, "conhost.exe", 9010, 9170);
        w.ended(100, "tiny.exe", 1000, 9210);       // the app first, then the debugger
        QCOMPARE(w.wait(9210), CrashWatch::ms(-1));
        w.ended(103, "winedbg", 9000, 9215);
        QVERIFY(w.due(9215, false, &c));
        QVERIFY(c.first);
        QCOMPARE(c.from, CrashWatch::ms(9000));
        QCOMPARE(c.gone, CrashWatch::ms(9210));
        QCOMPARE(c.run, CrashWatch::ms(1000));
        QVERIFY(!w.due(20000, false, &c));          // once
        // The other way round, and a slow one
        w.started(200, 30000);
        w.ended(201, "winedbg", 40000, 52000);
        QVERIFY(!w.due(52000, false, &c));
        QCOMPARE(w.wait(52000), CrashWatch::kTogether);
        w.ended(200, "tiny.exe", 30000, 52300);
        QVERIFY(w.due(52300, false, &c));
        QVERIFY(c.first);
    }

    // Several threads fall, then the programs it had started: one crash
    void oneCrashIsOne()
    {
        CrashWatch w;
        CrashWatch::Crash c;
        w.started(100, 1000);
        w.ended(110, "winedbg", 5000, 5200);
        w.ended(111, "winedbg", 4990, 5300);
        w.ended(100, "tiny.exe", 1000, 5310);
        QVERIFY(w.due(5310, false, &c));
        QCOMPARE(c.from, CrashWatch::ms(4990));
        w.ended(112, "winedbg", 6000, 6200);
        QVERIFY(!w.due(8000, false, &c));
        QCOMPARE(w.wait(8000), CrashWatch::ms(-1));
        // Opened again at once, and it falls again: another
        w.started(120, 7000);
        w.ended(121, "winedbg", 9000, 9200);
        w.ended(120, "tiny.exe", 7000, 9201);
        QVERIFY(w.due(9201, false, &c));
        QCOMPARE(c.run, CrashWatch::ms(7000));
    }

    // A helper inside the app: told as not its first program (the diary asks
    // whether its window went too)
    void crashOfAHelper()
    {
        CrashWatch w;
        CrashWatch::Crash c;
        w.started(100, 1000);
        w.ended(105, "helper.exe", 1500, 5200);
        w.ended(110, "winedbg", 5000, 5205);
        QVERIFY(!w.due(5205, false, &c));
        QVERIFY(!w.due(6100, false, &c));
        QVERIFY(w.due(6205, false, &c));
        QVERIFY(!c.first);
        QCOMPARE(c.gone, CrashWatch::ms(5205));
        // Closed by the person much later: nothing
        w.ended(100, "tiny.exe", 1000, 60000);
        QVERIFY(!w.due(70000, true, &c));
        // A program that started the real one and went: not the first one's crash either
        CrashWatch l;
        l.started(100, 1000);
        l.ended(100, "launcher.exe", 1000, 1400);
        l.ended(110, "winedbg", 5000, 5205);
        QVERIFY(l.due(5400, true, &c));             // nothing runs any more: no waiting
        QVERIFY(!c.first);
        QCOMPARE(c.run, CrashWatch::ms(1000));
    }

    // Every other ending
    void notACrash()
    {
        CrashWatch w;
        CrashWatch::Crash c;
        w.started(100, 1000);
        w.ended(100, "tiny.exe", 1000, 9000);       // closed by the person, whatever it ended with
        QVERIFY(!w.due(20000, true, &c));
        // Stop, signing out, putting back: also when it falls over while it's ended
        w.started(101, 21000);
        w.stopping();
        w.ended(110, "winedbg", 22000, 22200);
        w.ended(101, "tiny.exe", 21000, 22205);
        QVERIFY(!w.due(30000, true, &c));
        // Asked to stop while a crash was being looked at
        CrashWatch v;
        v.started(101, 1000);
        v.ended(110, "winedbg", 2000, 2200);
        v.stopping();
        QVERIFY(!v.due(9000, true, &c));
    }

    // The table: Visual Basic 6's runtime, from Microsoft's own HTTPS server, pinned
    void partsTable()
    {
        const Part p = partFor(QStringLiteral("MSVBVM60.DLL"));
        QCOMPARE(p.key, QStringLiteral("vb6"));
        QVERIFY(p.url.startsWith(QLatin1String("https://catalog.s.download.windowsupdate.com/")));
        QCOMPARE(p.sha256.size(), 64);
        QCOMPARE(p.dllSha256.size(), 64);
        QCOMPARE(p.size, qint64(331805736));
        QCOMPARE(p.dllSize, qint64(1384479));
        QCOMPARE(p.system, QStringLiteral("syswow64"));
        QVERIFY(partFor(QStringLiteral("kernel32.dll")).key.isEmpty());
        QCOMPARE(partNamed(QStringLiteral("vb6")).dll, QStringLiteral("msvbvm60.dll"));
        // A made-up table, for tests from a build folder
        QTemporaryDir dir;
        QFile f(dir.filePath("parts.json"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("[{\"key\": \"test\", \"dll\": \"TEST.DLL\", \"title\": \"A test part\", \"url\": \"http://127.0.0.1:8123/t.cab\", \"size\": 10}]");
        f.close();
        qputenv("ZIRAH_WINDOWS_PARTS_FILE", f.fileName().toUtf8());
        QCOMPARE(partFor(QStringLiteral("test.dll")).key, QStringLiteral("test"));
        QCOMPARE(partNamed(QStringLiteral("test")).system, QStringLiteral("syswow64"));
        QVERIFY(partNamed(QStringLiteral("vb6")).key.isEmpty());
        qunsetenv("ZIRAH_WINDOWS_PARTS_FILE");
    }

    // The library out of a cabinet inside a cabinet, as Microsoft packs it
    void unpacking()
    {
#ifndef ZIRAH_HAVE_ARCHIVE
        QSKIP("no libarchive");
#else
        QByteArray dll("MZ");
        for (int i = 0; i < 20000; ++i) dll += QByteArray::number(i * 7919);   // more than one block
        const QByteArray inner = cabinet({{"msvbvm60.dll", dll}});
        const QByteArray outer = cabinet({{"i386\\readme.txt", "hello"}, {"i386\\msvbvm60.dl_", inner}, {"i386\\other.dl_", "x"}});
        QTemporaryDir dir;
        QFile f(dir.filePath("sp.cab"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("MZ" + QByteArray(35328 - 2, '\0') + outer);   // at the end of a program, as the real one is
        f.close();
        Part p;
        p.dll = QStringLiteral("msvbvm60.dll");
        p.inner = QStringLiteral("i386/msvbvm60.dl_");
        p.dllSize = dll.size();
        QCOMPARE(sha(unpackPart(f.fileName(), p)), sha(dll));
        // Not in it, too big, or not a cabinet at all: nothing
        Part wrong = p;
        wrong.inner = QStringLiteral("i386/nothere.dl_");
        QVERIFY(unpackPart(f.fileName(), wrong).isEmpty());
        Part small = p;
        small.dllSize = dll.size() - 1;
        QVERIFY(unpackPart(f.fileName(), small).isEmpty());
        QVERIFY(unpackPart(dir.filePath("missing.cab"), p).isEmpty());
        // A library kept as it is in the file (not a cabinet of its own)
        QFile g(dir.filePath("plain.cab"));
        QVERIFY(g.open(QIODevice::WriteOnly));
        g.write(cabinet({{"i386\\msvbvm60.dl_", dll}}));
        g.close();
        QCOMPARE(sha(unpackPart(g.fileName(), p)), sha(dll));
#endif
    }

    // Microsoft's real files, when they're here (LZX-compressed, as Microsoft made them)
    void microsoftsFiles()
    {
#ifndef ZIRAH_HAVE_ARCHIVE
        QSKIP("no libarchive");
#else
        const Part vb6 = partNamed(QStringLiteral("vb6"));
        const QString dl = realFile(QStringLiteral("msvbvm60.dl_"));
        const QString sp3 = realFile(QStringLiteral("WindowsXP-KB936929-SP3-x86-ENU.exe"));
        if (dl.isEmpty() && sp3.isEmpty()) QSKIP("Microsoft's files aren't here");
        if (!dl.isEmpty()) {
            Part p = vb6;
            p.inner = vb6.dll;   // the .dl_ is the cabinet the library is in
            QCOMPARE(sha(unpackPart(dl, p)), vb6.dllSha256);
        }
        if (!sp3.isEmpty()) QCOMPARE(sha(unpackPart(sp3, vb6)), vb6.dllSha256);
#endif
    }
};

QTEST_GUILESS_MAIN(TestWindows)
#include "tst_windows.moc"
