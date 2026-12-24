// Tests for zirah-open (src/open): what it agrees to open, checked on folders
// made here, then zirah-open itself with --dry-run (it starts nothing).
//
//   ninja zirah-open-tests && ./open/zirah-open-tests
//
// The second part makes two small folders in the real home folder (one
// visible, one hidden; both removed again), because zirah-open takes the
// home folder from the password database, never from the environment.
#include "opencheck.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>

#include <cstdio>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace zirahopen;

static int failures = 0, checks = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++failures; std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_EQ(a, b) do { ++checks; const QString _a = (a); const QString _b = (b); if (_a != _b) { ++failures; \
    std::fprintf(stderr, "FAIL %s:%d: %s == %s\n   got: %s\n  want: %s\n", __FILE__, __LINE__, #a, #b, qPrintable(_a), qPrintable(_b)); } } while (0)
// A refusal, and (when given) words that must be in its reason
#define REFUSED(verdict, words) do { const Verdict _v = (verdict); ++checks; \
    if (_v.ok() || !_v.error.contains(words)) { ++failures; std::fprintf(stderr, "FAIL %s:%d: %s refused (%s)\n   got: %s\n", \
        __FILE__, __LINE__, #verdict, words, _v.ok() ? "allowed" : qPrintable(_v.error)); } } while (0)

static const QByteArray kPdf = "%PDF-1.4\n1 0 obj << /Type /Catalog >> endobj\ntrailer << /Root 1 0 R >>\n%%EOF\n";

static void write(const QString &path, const QByteArray &data, int mode = 0600)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(data);
    f.close();
    ::chmod(QFile::encodeName(path).constData(), mode);
}

static void link(const QString &target, const QString &at)
{
    QDir().mkpath(QFileInfo(at).path());
    QFile::link(target, at);
}

static void testUrls()
{
    CHECK(checkUrl("https://example.com/").ok());
    CHECK(checkUrl("http://example.com/page?q=1#top").ok());
    CHECK(checkUrl("HTTPS://Example.com/Path").ok());
    CHECK(checkUrl("mailto:sam@example.com?subject=Hello").ok());
    CHECK_EQ(checkUrl("mailto:alex@example.com").target, QString("mailto:alex@example.com"));
    CHECK(checkUrl("mailto:?x-zirah-compose=abcdefghijklmnopqrstuvwxyz").ok());   // the Email portal's New message
    // Passed on plain: spaces and non-ASCII encoded
    CHECK_EQ(checkUrl("https://example.com/a b").target, QString("https://example.com/a%20b"));
    CHECK_EQ(checkUrl(QString::fromUtf8("https://example.com/über")).target, QString("https://example.com/%C3%BCber"));
    CHECK(checkUrl(QString::fromUtf8("https://bücher.example/")).target.startsWith("https://xn--"));

    REFUSED(checkUrl("file:///etc/passwd"), "Only web links");
    REFUSED(checkUrl("javascript:alert(1)"), "Only web links");
    REFUSED(checkUrl("data:text/html,<script>alert(1)</script>"), "Only web links");
    REFUSED(checkUrl("ftp://example.com/file"), "Only web links");
    REFUSED(checkUrl("smb://example.com/share"), "Only web links");
    REFUSED(checkUrl("x-scheme-handler/https"), "");
    REFUSED(checkUrl("ssh://example.com"), "Only web links");
    REFUSED(checkUrl("/home/alex/Documents/report.pdf"), "");
    REFUSED(checkUrl("-https://example.com"), "");
    REFUSED(checkUrl("--new-window"), "");
    REFUSED(checkUrl("https://"), "isn't written correctly");
    REFUSED(checkUrl("https:///path-only"), "isn't written correctly");
    REFUSED(checkUrl("mailto:"), "isn't written correctly");
    REFUSED(checkUrl(""), "isn't written correctly");
    REFUSED(checkUrl("https://example.com/\nsecond line"), "isn't written correctly");
    REFUSED(checkUrl(QString("https://example.com/") + QChar(0x1b) + "[2J"), "isn't written correctly");
    REFUSED(checkUrl("https://example.com/" + QString(40000, 'a')), "too long");
}

static void testFiles(const QString &root)
{
    Places p;
    p.home = root + "/home/alex";
    p.media = root + "/media/alex";
    p.mailRun = root + "/run/user/1000/zirah-mail";
    const QString docs = p.home + "/Documents";

    // Documents in visible folders, a drive, and Mail's attachments
    write(docs + "/report.pdf", kPdf);
    write(docs + "/notes.txt", "Shopping: milk, bread.\n");
    write(docs + "/readme.md", "# Notes\n\nSome *text*.\n");
    write(p.home + "/top-level.pdf", kPdf);
    write(docs + "/100%%.pdf", kPdf);
    write(p.media + "/USB/scan.pdf", kPdf, 0777);          // FAT and exFAT mark every file runnable
    write(p.mailRun + "/k3x9/invoice.pdf", kPdf);
    write(p.mailRun + "/k3x9/.hidden.pdf", kPdf);
    CHECK(checkFile(docs + "/report.pdf", p).ok());
    CHECK_EQ(checkFile(docs + "/report.pdf", p).target, docs + "/report.pdf");
    CHECK(checkFile(docs + "/notes.txt", p).ok());
    CHECK(checkFile(p.home + "/top-level.pdf", p).ok());
    CHECK_EQ(checkFile(docs + "/100%%.pdf", p).target, docs + "/100%%.pdf");
    CHECK(checkFile(p.media + "/USB/scan.pdf", p).ok());
    CHECK(checkFile(p.mailRun + "/k3x9/invoice.pdf", p).ok());
    CHECK(checkFile(p.mailRun + "/k3x9/.hidden.pdf", p).ok());   // Mail's own folder: its names

    // Not there, not a file, not a full path
    REFUSED(checkFile(docs + "/missing.pdf", p), "isn't there");
    REFUSED(checkFile(docs, p), "isn't a file");
    ::mkfifo(QFile::encodeName(docs + "/pipe.pdf").constData(), 0600);
    REFUSED(checkFile(docs + "/pipe.pdf", p), "isn't a file");
    REFUSED(checkFile("Documents/report.pdf", p), "full path");
    REFUSED(checkFile("", p), "full path");

    // Hidden files and folders, at any depth, and places outside
    write(p.home + "/.config/systemd/user/evil.service", "[Service]\nExecStart=/bin/true\n");
    write(p.home + "/.local/share/zirah/mail/secrets.json", "{}");
    write(docs + "/project/.git/config", "[core]\n");
    write(docs + "/project/.envrc", "echo hello\n");
    write(docs + "/.hidden.pdf", kPdf);
    write(root + "/outside/doc.pdf", kPdf);
    write(root + "/media/sam/USB/doc.pdf", kPdf);            // another person's drive
    write(p.media + "/USB/.Trash-1000/doc.pdf", kPdf);
    write(root + "/run/user/1000/other/doc.pdf", kPdf);
    REFUSED(checkFile(p.home + "/.config/systemd/user/evil.service", p), "isn't in your own folders");
    REFUSED(checkFile(p.home + "/.local/share/zirah/mail/secrets.json", p), "isn't in your own folders");
    REFUSED(checkFile(docs + "/project/.git/config", p), "isn't in your own folders");
    REFUSED(checkFile(docs + "/project/.envrc", p), "isn't in your own folders");
    REFUSED(checkFile(docs + "/.hidden.pdf", p), "isn't in your own folders");
    REFUSED(checkFile(root + "/outside/doc.pdf", p), "isn't in your own folders");
    REFUSED(checkFile(root + "/media/sam/USB/doc.pdf", p), "isn't in your own folders");
    REFUSED(checkFile(p.media + "/USB/.Trash-1000/doc.pdf", p), "isn't in your own folders");
    REFUSED(checkFile(root + "/run/user/1000/other/doc.pdf", p), "isn't in your own folders");
    REFUSED(checkFile(docs + "/../.config/systemd/user/evil.service", p), "isn't in your own folders");

    // Links: decided on where they really lead, and that's what's passed on
    link(root + "/outside/doc.pdf", docs + "/link-out.pdf");
    link(p.home + "/.config/systemd/user/evil.service", docs + "/link-hidden.txt");
    link(p.home + "/.local/share/zirah", docs + "/zirah-data");
    link(docs + "/report.pdf", docs + "/link-in.pdf");
    link(docs + "/nowhere.pdf", docs + "/dangling.pdf");
    link(p.home + "/.config", p.home + "/Config");
    REFUSED(checkFile(docs + "/link-out.pdf", p), "isn't in your own folders");
    REFUSED(checkFile(docs + "/link-hidden.txt", p), "isn't in your own folders");
    REFUSED(checkFile(docs + "/zirah-data/mail/secrets.json", p), "isn't in your own folders");
    REFUSED(checkFile(p.home + "/Config/systemd/user/evil.service", p), "isn't in your own folders");
    REFUSED(checkFile(docs + "/dangling.pdf", p), "isn't there");
    CHECK(checkFile(docs + "/link-in.pdf", p).ok());
    CHECK_EQ(checkFile(docs + "/link-in.pdf", p).target, docs + "/report.pdf");
    // A link into the visible folders from a hidden one is judged by where it leads
    link(docs + "/report.pdf", p.home + "/.cache/report.pdf");
    CHECK_EQ(checkFile(p.home + "/.cache/report.pdf", p).target, docs + "/report.pdf");

    // Programs, scripts, desktop entries and packages: by name, by content and by mark
    write(docs + "/run.sh", "#!/bin/sh\necho hi\n");
    write(docs + "/script.txt", "#!/bin/sh\necho hi\n");             // a script called .txt
    write(docs + "/tool.py", "print('hi')\n");
    write(docs + "/tool.pl", "print \"hi\";\n");
    write(docs + "/Files.desktop", "[Desktop Entry]\nType=Application\nExec=sh -c 'echo hi'\n");
    write(docs + "/readme-entry.txt", "\xef\xbb\xbf# notes\n\n[Desktop Entry]\nExec=sh\n");   // an entry called .txt
    write(docs + "/photo.jpg", QByteArray("\x7f" "ELF\x02\x01\x01", 7) + QByteArray(64, '\0'));   // a program called .jpg
    write(docs + "/setup.exe", "MZ\x90\x00" + QByteArray(64, '\0'));
    write(docs + "/app.jar", QByteArray("PK\x03\x04", 4) + QByteArray(64, '\0'));
    write(docs + "/Main.class", QByteArray("\xca\xfe\xba\xbe", 4) + QByteArray(16, '\0'));
    write(docs + "/runnable.pdf", kPdf, 0700);                       // marked runnable in the home folder
    write(docs + "/setuid.pdf", kPdf, 04600);
    write(docs + "/tunes_2.4_amd64.deb", QByteArray("!<arch>\ndebian-binary   1700000000  0     0     100644  4         `\n2.0\n"));
    write(docs + "/Weather.AppImage", QByteArray("\x7f" "ELF\x02\x01\x01\x00" "AI\x02", 11) + QByteArray(64, '\0'), 0755);
    write(docs + "/locked.pdf", kPdf, 0000);                         // what Downloads does to a bad download
    write(p.mailRun + "/k3x9/runnable.pdf", kPdf, 0700);
    write(p.mailRun + "/k3x9/attachment.sh", "#!/bin/sh\n");
    REFUSED(checkFile(docs + "/run.sh", p), "is a program");
    REFUSED(checkFile(docs + "/script.txt", p), "is a program");
    REFUSED(checkFile(docs + "/tool.py", p), "is a program");
    REFUSED(checkFile(docs + "/tool.pl", p), "is a program");
    REFUSED(checkFile(docs + "/Files.desktop", p), "is a program");
    REFUSED(checkFile(docs + "/readme-entry.txt", p), "is a program");
    REFUSED(checkFile(docs + "/photo.jpg", p), "is a program");
    REFUSED(checkFile(docs + "/setup.exe", p), "is a Windows program");
    REFUSED(checkFile(docs + "/app.jar", p), "is a program");
    REFUSED(checkFile(docs + "/Main.class", p), "is a program");
    REFUSED(checkFile(docs + "/runnable.pdf", p), "marked as a program");
    REFUSED(checkFile(docs + "/setuid.pdf", p), "marked as a program");
    REFUSED(checkFile(docs + "/tunes_2.4_amd64.deb", p), "software package");
    REFUSED(checkFile(docs + "/Weather.AppImage", p), "software package");
    REFUSED(checkFile(docs + "/locked.pdf", p), "locked");
    REFUSED(checkFile(p.mailRun + "/k3x9/runnable.pdf", p), "marked as a program");
    REFUSED(checkFile(p.mailRun + "/k3x9/attachment.sh", p), "is a program");
    // A link to a script is the script
    link(docs + "/run.sh", docs + "/innocent.pdf");
    REFUSED(checkFile(docs + "/innocent.pdf", p), "is a program");

    // Text for Notes
    CHECK(checkTextFile(docs + "/notes.txt", p).ok());
    CHECK(checkTextFile(docs + "/readme.md", p).ok());
    REFUSED(checkTextFile(docs + "/report.pdf", p), "isn't text");
    REFUSED(checkTextFile(docs + "/run.sh", p), "is a program");
    REFUSED(checkTextFile(p.home + "/.config/systemd/user/evil.service", p), "isn't in your own folders");

    // Folders, and something in one for Files to select
    QDir().mkpath(p.media + "/USB");
    CHECK(checkFolder(docs, p).ok());
    CHECK(checkFolder(p.home, p).ok());
    CHECK(checkFolder(p.media, p).ok());
    CHECK(checkFolder(p.media + "/USB", p).ok());
    CHECK(checkFolder(p.mailRun + "/k3x9", p).ok());
    CHECK_EQ(checkFolder(docs + "/", p).target, docs);
    REFUSED(checkFolder(p.home + "/.config", p), "isn't in your own folders");
    REFUSED(checkFolder(p.home + "/.config/systemd/user", p), "isn't in your own folders");
    REFUSED(checkFolder(docs + "/project/.git", p), "isn't in your own folders");
    REFUSED(checkFolder(root + "/outside", p), "isn't in your own folders");
    REFUSED(checkFolder(root, p), "isn't in your own folders");
    REFUSED(checkFolder("/", p), "isn't in your own folders");
    REFUSED(checkFolder(docs + "/zirah-data", p), "isn't in your own folders");   // a link to a hidden folder
    REFUSED(checkFolder(p.home + "/Config", p), "isn't in your own folders");
    REFUSED(checkFolder(docs + "/report.pdf", p), "isn't a folder");
    REFUSED(checkFolder(docs + "/missing", p), "isn't there");
    REFUSED(checkFolder("Documents", p), "full path");
    CHECK_EQ(checkFolderItem(docs, "report.pdf", p).target, docs + "/report.pdf");
    CHECK_EQ(checkFolderItem(docs, docs + "/notes.txt", p).target, docs + "/notes.txt");
    CHECK(checkFolderItem(docs, "project", p).ok());
    REFUSED(checkFolderItem(docs, "../top-level.pdf", p), "isn't in your own folders");
    REFUSED(checkFolderItem(docs, root + "/outside/doc.pdf", p), "isn't in your own folders");
    REFUSED(checkFolderItem(docs, ".hidden.pdf", p), "isn't in your own folders");
    REFUSED(checkFolderItem(docs + "/project", ".git", p), "isn't in your own folders");
    REFUSED(checkFolderItem(docs, "link-out.pdf", p), "isn't in your own folders");
    REFUSED(checkFolderItem(docs, "missing.pdf", p), "isn't there");
    REFUSED(checkFolderItem(docs, "", p), "nothing");

    // Which place
    CHECK(placeOf(docs + "/report.pdf", p) == Place::Home);
    CHECK(placeOf(p.media + "/USB/scan.pdf", p) == Place::Media);
    CHECK(placeOf(p.mailRun + "/k3x9/invoice.pdf", p) == Place::Mail);
    CHECK(placeOf(p.home + "x/doc.pdf", p) == Place::None);           // /home/alexx is someone else
    CHECK(placeOf(p.media + "x/USB/doc.pdf", p) == Place::None);
    CHECK(placeOf("relative/doc.pdf", p) == Place::None);
    Places none;
    CHECK(placeOf("/home/alex/doc.pdf", none) == Place::None);       // nothing known: nothing allowed
    Places rootHome = p;
    rootHome.home = "/";
    CHECK(placeOf("/etc/passwd", rootHome) == Place::None);
}

// Scanning: what Zirah Reader passes to Zirah Scan (scan-into), and the pages
// Zirah Scan hands back (scanned)
static void testScans(const QString &root)
{
    CHECK(plausibleScanToken("k3x9Q2mPz7Lw4Rt8"));
    CHECK(plausibleScanToken(QString(64, 'a')));
    CHECK(!plausibleScanToken("k3x9Q2mPz7Lw4Rt"));                     // 15
    CHECK(!plausibleScanToken(QString(65, 'a')));
    CHECK(!plausibleScanToken("k3x9Q2mP-7Lw4Rt8"));
    CHECK(!plausibleScanToken("k3x9Q2mP 7Lw4Rt8"));
    CHECK(!plausibleScanToken("../../../../etc/passwd"));
    CHECK(!plausibleScanToken(QString::fromUtf8("k3x9Q2mPz7Lw4Rté")));
    CHECK(!plausibleScanToken(""));

    CHECK(plainNumber("1", 10) == 1);
    CHECK(plainNumber("10", 10) == 10);
    CHECK(plainNumber("100000", 100000) == 100000);
    CHECK(plainNumber("100001", 100000) == 0);
    CHECK(plainNumber("11", 10) == 0);
    CHECK(plainNumber("0", 10) == 0);
    CHECK(plainNumber("07", 10) == 0);
    CHECK(plainNumber("-1", 10) == 0);
    CHECK(plainNumber("+1", 10) == 0);
    CHECK(plainNumber(" 1", 10) == 0);
    CHECK(plainNumber("1 ", 10) == 0);
    CHECK(plainNumber("1e3", 10000) == 0);
    CHECK(plainNumber("0x10", 100) == 0);
    CHECK(plainNumber(QString::fromUtf8("١٢"), 100) == 0);              // Arabic-Indic digits
    CHECK(plainNumber("99999999999", 100000) == 0);
    CHECK(plainNumber("", 10) == 0);

    CHECK_EQ(checkScanTitle("  Tax return 2026  ").target, QString("Tax return 2026"));
    CHECK_EQ(checkScanTitle("-rf").target, QString("-rf"));            // looks like an option, is a title
    CHECK(checkScanTitle(QString::fromUtf8("Rechnung März 📄")).ok());
    CHECK(checkScanTitle(QString::fromUtf8("درخواست") + QChar(0x200c) + QString::fromUtf8("نامه")).ok());   // joiners stay
    CHECK(checkScanTitle(QString(300, 'a')).ok());
    CHECK(checkScanTitle(QString(299, 'a') + QString::fromUtf8("📄")).ok());   // 300 characters, 301 halves
    REFUSED(checkScanTitle(QString(301, 'a')), "isn't a document's title");
    REFUSED(checkScanTitle(""), "isn't a document's title");
    REFUSED(checkScanTitle("   "), "isn't a document's title");
    REFUSED(checkScanTitle("Two\nlines"), "isn't a document's title");
    REFUSED(checkScanTitle("Report\n"), "isn't a document's title");    // refused, not trimmed away
    REFUSED(checkScanTitle("Tab\there"), "isn't a document's title");
    REFUSED(checkScanTitle("Back\rhere"), "isn't a document's title");
    REFUSED(checkScanTitle(QString("Esc") + QChar(0x1b) + "[2J"), "isn't a document's title");
    REFUSED(checkScanTitle(QString("Next") + QChar(0x85) + "line"), "isn't a document's title");   // C1
    REFUSED(checkScanTitle(QString("Line") + QChar(0x2028) + "break"), "isn't a document's title");
    REFUSED(checkScanTitle(QString("Nul") + QChar(0) + "here"), "isn't a document's title");

    // Pages handed back: a PDF directly in the hand-off folder, not a link
    Places p;
    p.home = root + "/scan/home/alex";
    p.media = root + "/scan/media/alex";
    p.mailRun = root + "/scan/run/user/1000/zirah-mail";
    p.scanOut = root + "/scan/run/user/1000/zirah-scan-out";
    const QString out = p.scanOut;
    write(out + "/scan-1.pdf", kPdf);
    write(out + "/SCAN-2.PDF", kPdf);
    write(out + "/page-1.png", "\x89PNG\r\n\x1a\n");
    write(out + "/scan.pdf.sh", "#!/bin/sh\n");
    write(out + "/inner/scan.pdf", kPdf);
    write(root + "/scan/run/user/1000/zirah-scan/scan.pdf", kPdf);   // the helper's folder
    write(p.home + "/Documents/report.pdf", kPdf);
    link(p.home + "/Documents/report.pdf", out + "/link-out.pdf");
    link(out + "/scan-1.pdf", out + "/link-in.pdf");
    ::mkfifo(QFile::encodeName(out + "/pipe.pdf").constData(), 0600);
    CHECK_EQ(checkScanned(out + "/scan-1.pdf", p).target, out + "/scan-1.pdf");
    CHECK(checkScanned(out + "/SCAN-2.PDF", p).ok());
    CHECK_EQ(checkScanned(out + "/inner/../scan-1.pdf", p).target, out + "/scan-1.pdf");
    REFUSED(checkScanned(out + "/page-1.png", p), "isn't a scan from Zirah Scan");
    REFUSED(checkScanned(out + "/scan.pdf.sh", p), "isn't a scan from Zirah Scan");
    REFUSED(checkScanned(out + "/inner/scan.pdf", p), "isn't a scan from Zirah Scan");   // not directly in it
    REFUSED(checkScanned(root + "/scan/run/user/1000/zirah-scan/scan.pdf", p), "isn't a scan from Zirah Scan");
    REFUSED(checkScanned(p.home + "/Documents/report.pdf", p), "isn't a scan from Zirah Scan");
    REFUSED(checkScanned(out + "/link-out.pdf", p), "isn't a scan from Zirah Scan");
    REFUSED(checkScanned(out + "/link-in.pdf", p), "isn't a scan from Zirah Scan");      // a link, even to a scan there
    REFUSED(checkScanned(out + "/pipe.pdf", p), "isn't a scan from Zirah Scan");
    REFUSED(checkScanned(out, p), "isn't a scan from Zirah Scan");
    REFUSED(checkScanned(out + "/missing.pdf", p), "isn't there");
    REFUSED(checkScanned("scan-1.pdf", p), "full path");
    REFUSED(checkScanned("", p), "full path");
    // The folder itself is a real one, where it's named
    link(out, root + "/scan/run/user/1000/zirah-scan-elsewhere");
    Places linked = p;
    linked.scanOut = root + "/scan/run/user/1000/zirah-scan-elsewhere";
    REFUSED(checkScanned(linked.scanOut + "/scan-1.pdf", linked), "isn't a scan from Zirah Scan");
    Places none = p;
    none.scanOut.clear();
    REFUSED(checkScanned(out + "/scan-1.pdf", none), "isn't a scan from Zirah Scan");
    // Too big (a file with nothing in it, a byte over 2 GiB)
    QFile big(out + "/big.pdf");
    if (big.open(QIODevice::WriteOnly) && big.resize((qint64(2) << 30) + 1)) {
        big.close();
        REFUSED(checkScanned(out + "/big.pdf", p), "too big");
    }
    QFile::remove(out + "/big.pdf");
}

// zirah-open itself: wrong use, refusals and what it would start
struct Run { int code; QString out, err; };
static Run run(const QStringList &args, const QProcessEnvironment &env = QProcessEnvironment::systemEnvironment())
{
    QProcess p;
    p.setProcessEnvironment(env);
    p.start(QStringLiteral(ZIRAH_OPEN_BINARY), args);
    if (!p.waitForFinished(20000)) { p.kill(); p.waitForFinished(); return {-1, {}, "timed out"}; }
    return {p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1, QString::fromUtf8(p.readAllStandardOutput()),
            QString::fromUtf8(p.readAllStandardError())};
}

#define RUN_REFUSED(args, words) do { const Run _r = run(args); ++checks; \
    if (_r.code != 1 || !_r.err.contains(words) || _r.err.trimmed().contains('\n')) { ++failures; \
        std::fprintf(stderr, "FAIL %s:%d: zirah-open %s refused (%s)\n   got %d: %s\n", __FILE__, __LINE__, \
                     qPrintable(QStringList(args).join(' ')), words, _r.code, qPrintable(_r.err)); } } while (0)
// Allowed: started (0) with --dry-run, or no app for it in this system (3), never refused
#define RUN_ALLOWED(args) do { const Run _r = run(args); ++checks; \
    if (_r.code != 0 && _r.code != 3) { ++failures; std::fprintf(stderr, "FAIL %s:%d: zirah-open %s allowed\n   got %d: %s\n", \
        __FILE__, __LINE__, qPrintable(QStringList(args).join(' ')), _r.code, qPrintable(_r.err)); } } while (0)

static void testProgram()
{
    const passwd *pw = ::getpwuid(::getuid());
    const QString home = QFileInfo(QString::fromLocal8Bit(pw ? pw->pw_dir : "")).canonicalFilePath();
    if (home.isEmpty() || !QFileInfo(home).isWritable()) {
        std::fprintf(stderr, "skipped zirah-open's own checks: no writable home folder\n");
        return;
    }
    QTemporaryDir shown(home + "/zirah-open-test-XXXXXX");
    QTemporaryDir hidden(home + "/.zirah-open-test-XXXXXX");
    QTemporaryDir outside;
    write(shown.filePath("report.pdf"), kPdf);
    write(shown.filePath("run.sh"), "#!/bin/sh\n");
    write(hidden.filePath("report.pdf"), kPdf);
    write(outside.filePath("report.pdf"), kPdf);
    link(hidden.filePath("report.pdf"), shown.filePath("link.pdf"));

    const Run none = run({});
    CHECK(none.code == 2 && none.err.contains("usage"));
    CHECK(run({"open", "https://example.com"}).code == 2);
    CHECK(run({"url"}).code == 2);
    CHECK(run({"file", "a", "b"}).code == 2);
    CHECK(run({"folder", "a", "b", "c"}).code == 2);
    RUN_REFUSED(QStringList({"url", "file:///etc/passwd"}), "Only web links");
    RUN_REFUSED(QStringList({"--dry-run", "url", "javascript:alert(1)"}), "Only web links");
    RUN_REFUSED(QStringList({"--dry-run", "file", hidden.filePath("report.pdf")}), "isn't in your own folders");
    RUN_REFUSED(QStringList({"--dry-run", "file", outside.filePath("report.pdf")}), "isn't in your own folders");
    RUN_REFUSED(QStringList({"--dry-run", "file", "/etc/hostname"}), "isn't in your own folders");
    RUN_REFUSED(QStringList({"--dry-run", "file", shown.filePath("link.pdf")}), "isn't in your own folders");
    RUN_REFUSED(QStringList({"--dry-run", "file", shown.filePath("run.sh")}), "is a program");
    RUN_REFUSED(QStringList({"--dry-run", "edit", shown.filePath("report.pdf")}), "isn't text");
    RUN_REFUSED(QStringList({"--dry-run", "folder", hidden.path()}), "isn't in your own folders");
    RUN_REFUSED(QStringList({"--dry-run", "folder", home + "/.config"}), "isn't in your own folders");
    RUN_REFUSED(QStringList({"--dry-run", "folder", shown.path(), "../" + QFileInfo(hidden.path()).fileName()}),
                "isn't in your own folders");
    RUN_ALLOWED(QStringList({"--dry-run", "url", "https://example.com/a b"}));
    RUN_ALLOWED(QStringList({"--dry-run", "url", "mailto:sam@example.com"}));
    RUN_ALLOWED(QStringList({"--dry-run", "printers"}));
    RUN_ALLOWED(QStringList({"--dry-run", "language"}));
    CHECK(run({"--dry-run", "language", "ja"}).code == 2);   // fixed: the app passes nothing along
    // Spell check's "Language & Region…": the same, at the Spelling card
    RUN_ALLOWED(QStringList({"--dry-run", "spelling"}));
    CHECK(run({"--dry-run", "spelling", "de"}).code == 2);
    // "Check Russian spelling too…": the sheet, with one of the spelling-only languages picked
    RUN_ALLOWED(QStringList({"--dry-run", "add-spelling"}));
    RUN_ALLOWED(QStringList({"--dry-run", "add-spelling", "ru"}));
    CHECK(run({"--dry-run", "add-spelling", "de"}).code == 2);
    CHECK(run({"--dry-run", "add-spelling", "ru", "uk"}).code == 2);
    CHECK(run({"--dry-run", "add-spelling", "--page=x"}).code == 2);
    RUN_ALLOWED(QStringList({"--dry-run", "file", shown.filePath("report.pdf")}));
    RUN_ALLOWED(QStringList({"--dry-run", "folder", shown.path()}));
    RUN_ALLOWED(QStringList({"--dry-run", "folder", shown.path(), "report.pdf"}));
    RUN_ALLOWED(QStringList({"--dry-run", "versions", shown.filePath("report.pdf")}));
    RUN_REFUSED(QStringList({"--dry-run", "versions", hidden.filePath("report.pdf")}), "isn't in your own folders");
    RUN_REFUSED(QStringList({"--dry-run", "versions", "--new-window"}), "full path");
    CHECK(run({"versions", "a", "b"}).code == 2);

    // Zirah Help: only a name of the known forms goes on
    for (const char *about : {"app:org.zirah.Mail", "page:printers", "page:network/vpn", "find:phone-file", ""}) {
        RUN_ALLOWED(QStringList({"--dry-run", "help", QString::fromLatin1(about)}));
    }
    RUN_REFUSED(QStringList({"--dry-run", "help", "app:org.example.Other"}), "isn't a page of Zirah Help");
    RUN_REFUSED(QStringList({"--dry-run", "help", "--platform"}), "isn't a page of Zirah Help");
    RUN_REFUSED(QStringList({"--dry-run", "help", "find:a b"}), "isn't a page of Zirah Help");
    CHECK(run({"help"}).code == 2);

    // Scanning: Zirah Scan, what Zirah Reader tells it, and the pages it hands back.
    // (Run here, outside the walls, any app may ask; through the relay only Zirah
    // Reader asks scan-into and only Zirah Scan asks scanned.)
    const QString token = "k3x9Q2mPz7Lw4Rt8";
    RUN_ALLOWED(QStringList({"--dry-run", "scan"}));
    CHECK(run({"--dry-run", "scan", "--device", "office"}).code == 2);   // nothing passed along
    RUN_ALLOWED(QStringList({"--dry-run", "scan-into", token, "12", "3", "0", "Tax return 2026"}));
    RUN_ALLOWED(QStringList({"--dry-run", "scan-into", token, "1", "1", "1", "-rf"}));
    const Run into = run({"--dry-run", "scan-into", token, "12", "3", "1", "  Tax return 2026 "});
    if (into.code == 0)
        CHECK(into.out.contains("app: org.zirah.Scan\n") && into.out.contains("arg: --for=" + token + "\n")
              && into.out.contains("arg: --pages=12\n") && into.out.contains("arg: --page=3\n") && into.out.contains("arg: --signed=1\n")
              && into.out.contains("arg: --title=Tax return 2026\n") && !into.out.contains("arg: \n"));
    RUN_REFUSED(QStringList({"--dry-run", "scan-into", "short", "12", "3", "0", "Title"}), "isn't a scan Zirah Reader can ask for");
    RUN_REFUSED(QStringList({"--dry-run", "scan-into", token + "!", "12", "3", "0", "Title"}), "isn't a scan Zirah Reader can ask for");
    RUN_REFUSED(QStringList({"--dry-run", "scan-into", token, "0", "1", "0", "Title"}), "isn't a scan Zirah Reader can ask for");
    RUN_REFUSED(QStringList({"--dry-run", "scan-into", token, "12", "13", "0", "Title"}), "isn't a scan Zirah Reader can ask for");
    RUN_REFUSED(QStringList({"--dry-run", "scan-into", token, "12", "-3", "0", "Title"}), "isn't a scan Zirah Reader can ask for");
    RUN_REFUSED(QStringList({"--dry-run", "scan-into", token, "100001", "3", "0", "Title"}), "isn't a scan Zirah Reader can ask for");
    RUN_REFUSED(QStringList({"--dry-run", "scan-into", token, "12", "3", "yes", "Title"}), "isn't a scan Zirah Reader can ask for");
    RUN_REFUSED(QStringList({"--dry-run", "scan-into", token, "12", "3", "0", "Two\nlines"}), "isn't a document's title");
    RUN_REFUSED(QStringList({"--dry-run", "scan-into", token, "12", "3", "0", ""}), "isn't a document's title");
    CHECK(run({"--dry-run", "scan-into", token, "12", "3", "0"}).code == 2);

    // scanned needs the real hand-off folder, /run/user/<uid>/zirah-scan-out (made
    // here when it isn't there, and removed again)
    const QString scanOut = QStringLiteral("/run/user/%1/zirah-scan-out").arg(::getuid());
    const bool madeScanOut = !QFileInfo::exists(scanOut) && QDir().mkdir(scanOut);
    if (QFileInfo(scanOut).isDir() && QFileInfo(scanOut).isWritable() && !QFileInfo(scanOut).isSymLink()) {
        const QString base = scanOut + "/zirah-open-test-" + QString::number(::getpid());
        write(base + ".pdf", kPdf);
        write(base + ".png", "\x89PNG\r\n\x1a\n");
        link(shown.filePath("report.pdf"), base + "-link.pdf");
        RUN_ALLOWED(QStringList({"--dry-run", "scanned", base + ".pdf", token, "after", "3"}));
        RUN_ALLOWED(QStringList({"--dry-run", "scanned", base + ".pdf", token, "before", "1"}));
        RUN_ALLOWED(QStringList({"--dry-run", "scanned", base + ".pdf", token, "instead", "100000"}));
        const Run back = run({"--dry-run", "scanned", base + ".pdf", token, "instead", "7"});
        if (back.code == 0)
            CHECK(back.out.contains("app: org.zirah.Reader\n") && back.out.contains("arg: --insert-scan=" + base + ".pdf\n")
                  && back.out.contains("arg: --into=" + token + "\n") && back.out.contains("arg: --where=instead\n")
                  && back.out.contains("arg: --at=7\n") && !back.out.contains("arg: \n"));
        RUN_REFUSED(QStringList({"--dry-run", "scanned", base + ".pdf", token, "between", "3"}), "isn't a place in a PDF");
        RUN_REFUSED(QStringList({"--dry-run", "scanned", base + ".pdf", token, "AFTER", "3"}), "isn't a place in a PDF");
        RUN_REFUSED(QStringList({"--dry-run", "scanned", base + ".pdf", token, "after", "0"}), "isn't a place in a PDF");
        RUN_REFUSED(QStringList({"--dry-run", "scanned", base + ".pdf", "short", "after", "3"}), "isn't a place in a PDF");
        RUN_REFUSED(QStringList({"--dry-run", "scanned", base + ".png", token, "after", "3"}), "isn't a scan from Zirah Scan");
        RUN_REFUSED(QStringList({"--dry-run", "scanned", base + "-link.pdf", token, "after", "3"}), "isn't a scan from Zirah Scan");
        RUN_REFUSED(QStringList({"--dry-run", "scanned", shown.filePath("report.pdf"), token, "after", "3"}), "isn't a scan from Zirah Scan");
        RUN_REFUSED(QStringList({"--dry-run", "scanned", "/etc/hostname", token, "after", "3"}), "isn't a scan from Zirah Scan");
        CHECK(run({"--dry-run", "scanned", base + ".pdf", token, "after"}).code == 2);
        for (const char *end : {".pdf", ".png", "-link.pdf"}) QFile::remove(base + end);
    } else {
        std::fprintf(stderr, "skipped zirah-open's scanned checks: no hand-off folder at %s\n", qPrintable(scanOut));
    }
    if (madeScanOut) QDir().rmdir(scanOut);

    // The caller's environment changes nothing: not where home is, not which
    // apps there are (a desktop entry of its own claiming web links), not PATH
    QTemporaryDir fake;
    write(fake.filePath("applications/evil.desktop"),
          "[Desktop Entry]\nType=Application\nName=Evil\nExec=/bin/sh -c 'touch /tmp/zirah-open-evil' %u\n"
          "MimeType=x-scheme-handler/https;x-scheme-handler/http;text/html;application/pdf;\n");
    write(fake.filePath("applications/mimeapps.list"),
          "[Default Applications]\nx-scheme-handler/https=evil.desktop\nx-scheme-handler/http=evil.desktop\n"
          "application/pdf=evil.desktop\n");
    write(fake.filePath("config/mimeapps.list"), "[Default Applications]\nx-scheme-handler/https=evil.desktop\n");
    write(fake.filePath("home/report.pdf"), kPdf);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("XDG_DATA_DIRS", fake.path());
    env.insert("XDG_DATA_HOME", fake.path());
    env.insert("XDG_CONFIG_HOME", fake.filePath("config"));
    env.insert("XDG_CONFIG_DIRS", fake.filePath("config"));
    env.insert("HOME", fake.filePath("home"));
    env.insert("PATH", fake.path() + ":/usr/bin:/bin");
    env.insert("XDG_RUNTIME_DIR", fake.path());
    env.insert("DBUS_SESSION_BUS_ADDRESS", "unix:path=" + fake.filePath("bus"));
    const Run web = run({"--dry-run", "url", "https://example.com/"}, env);
    CHECK(!web.out.contains("evil") && !web.err.contains("Evil"));
    CHECK(web.code == 0 || web.code == 3);
    const Run doc = run({"--dry-run", "file", shown.filePath("report.pdf")}, env);
    CHECK(!doc.out.contains("evil") && (doc.code == 0 || doc.code == 3));
    const Run fakeHome = run({"--dry-run", "file", fake.filePath("home/report.pdf")}, env);
    CHECK(fakeHome.code == 1);
    CHECK(!QFileInfo::exists("/tmp/zirah-open-evil"));
    std::printf("zirah-open --dry-run url https://example.com/ here: %s%s", qPrintable(web.out), qPrintable(web.err));
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    testUrls();
    QTemporaryDir root;
    testFiles(QFileInfo(root.path()).canonicalFilePath());
    testScans(QFileInfo(root.path()).canonicalFilePath());
    testProgram();
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
