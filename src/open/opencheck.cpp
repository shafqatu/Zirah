#include "opencheck.h"

#include "opener.h"
#include "packagekind.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QStringList>
#include <QUrl>

#include <optional>

#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace zirahopen
{
namespace
{
QString tr(const char *s) { return QCoreApplication::translate("zirah::Open", s); }

constexpr qsizetype kMaxUrl = 32 * 1024;   // a long search or sign-in link fits; a document doesn't
constexpr qint64 kMaxScan = qint64(2) << 30;   // a scan handed back: 2 GiB (hundreds of pages in colour)

// A path as it really is (every link followed), or the path tidied when it isn't there
QString realOr(const QString &path)
{
    const QString real = QFileInfo(path).canonicalFilePath();
    return real.isEmpty() ? QDir::cleanPath(path) : real;
}

// What follows @p root in @p path ("" for the root itself); nothing when it isn't under it
std::optional<QString> under(const QString &path, const QString &root)
{
    if (root.isEmpty() || root == QLatin1String("/")) return std::nullopt;
    if (path == root) return QString();
    if (path.startsWith(root + u'/')) return path.mid(root.size() + 1);
    return std::nullopt;
}

bool visible(const QString &rest)
{
    for (const QString &part : rest.split(u'/', Qt::SkipEmptyParts))
        if (part.startsWith(u'.')) return false;
    return true;
}

bool isRegularFile(const QString &path)
{
    struct stat st;
    return ::lstat(QFile::encodeName(path).constData(), &st) == 0 && S_ISREG(st.st_mode);
}

// Types that run (or install, or start something) rather than being read. Their
// kinds count too: scripts are kinds of application/x-executable.
bool isProgramType(const QMimeType &type)
{
    static const QStringList programs{
        "application/x-executable", "application/x-pie-executable", "application/x-sharedlib", "application/x-object",
        "application/x-shellscript", "application/x-csh", "application/x-perl", "text/x-python", "text/x-python3",
        "application/x-python-bytecode", "application/x-ruby", "application/x-desktop", "application/vnd.appimage",
        "application/x-iso9660-appimage", "application/x-ms-dos-executable", "application/x-msdownload",
        "application/x-ms-ne-executable", "application/x-msi", "application/x-ms-shortcut", "application/x-bat",
        // Windows programs (they open in the Installer from Files, never from here)
        "application/vnd.microsoft.portable-executable", "application/x-dosexec", "application/x-win-lnk",
        "application/bat", "application/msix", "application/appx",
        "application/x-java-archive", "application/java-archive", "application/x-java", "application/x-java-jnlp-file",
        "application/vnd.debian.binary-package", "application/x-deb", "application/x-rpm",
        "application/x-redhat-package-manager", "application/vnd.flatpak", "application/vnd.flatpak.ref",
        "application/vnd.flatpak.repo", "application/vnd.snap"};
    if (!type.isValid()) return false;
    QStringList names{type.name()};
    names += type.aliases();
    names += type.allAncestors();
    for (const QString &name : std::as_const(names))
        if (programs.contains(name)) return true;
    return false;
}

// Programs by their first bytes, whatever the file is called
bool startsLikeProgram(const QByteArray &head)
{
    return head.startsWith("#!")                       // a script the kernel runs
        || head.startsWith("\x7f" "ELF")               // Linux programs and libraries
        || head.startsWith("MZ")                       // Windows programs
        || head.startsWith("\xca\xfe\xba\xbe");        // Java classes
}

// A desktop entry ("[Desktop Entry]" on a line of its own), whatever it's called
bool hasDesktopEntry(const QByteArray &head)
{
    QByteArray text = head;
    if (text.startsWith("\xef\xbb\xbf")) text.remove(0, 3);
    for (const QByteArray &line : text.split('\n')) {
        const QByteArray t = line.trimmed();
        if (t == "[Desktop Entry]" || t == "[KDE Desktop Entry]") return true;
    }
    return false;
}

QString outsideMessage(const QString &name)
{
    return tr("“%1” isn't in your own folders, on your drives or among Mail's attachments, so it isn't opened from here.")
        .arg(name);
}
}   // namespace

Places Places::forUser()
{
    Places p;
    const uid_t uid = ::getuid();
    QString user;
    if (const passwd *pw = ::getpwuid(uid)) {
        p.home = QString::fromLocal8Bit(pw->pw_dir);
        user = QString::fromLocal8Bit(pw->pw_name);
    }
    // Compared with real paths, so real themselves (a home folder may be a link)
    p.home = p.home.startsWith(u'/') && p.home != QLatin1String("/") ? realOr(p.home) : QString();
    if (!user.isEmpty() && !user.contains(u'/') && !user.startsWith(u'.')) p.media = realOr("/media/" + user);
    p.mailRun = realOr(QStringLiteral("/run/user/%1/zirah-mail").arg(uid));
    // As it's named, not followed: checkScanned wants it to be a real folder
    p.scanOut = QStringLiteral("/run/user/%1/zirah-scan-out").arg(uid);
    return p;
}

Place placeOf(const QString &realPath, const Places &places)
{
    if (!realPath.startsWith(u'/')) return Place::None;
    // Mail's own folder: what it wrote there, whatever it's called
    if (under(realPath, places.mailRun)) return Place::Mail;
    if (const auto rest = under(realPath, places.media); rest && visible(*rest)) return Place::Media;
    if (const auto rest = under(realPath, places.home); rest && visible(*rest)) return Place::Home;
    return Place::None;
}

Verdict checkUrl(const QString &text)
{
    const QString wrong = tr("That link isn't written correctly, so it isn't opened.");
    if (text.size() > kMaxUrl) return {{}, tr("That link is too long to open.")};
    if (text.trimmed().isEmpty()) return {{}, wrong};
    for (const QChar c : text)
        if (c.unicode() < 0x20 || c.unicode() == 0x7f) return {{}, wrong};   // no line breaks or control characters
    const QUrl url(text.trimmed(), QUrl::TolerantMode);
    if (!url.isValid()) return {{}, wrong};
    const QString scheme = url.scheme().toLower();
    if (scheme != QLatin1String("http") && scheme != QLatin1String("https") && scheme != QLatin1String("mailto"))
        return {{}, tr("Only web links (http and https) and email links (mailto) are opened from here.")};
    // mailto: needs someone to write to, or what to write ("mailto:?subject=…", RFC 6068;
    // Mail's New message for another app is mailto:?x-zirah-compose=…)
    if (scheme == QLatin1String("mailto") ? url.path().isEmpty() && url.query().isEmpty() : url.host().isEmpty()) return {{}, wrong};
    // Passed on in one plain form: ASCII only, no spaces, and starting with the scheme
    const QString out = url.toString(QUrl::FullyEncoded);
    if (!out.startsWith(scheme + u':') || out.size() > kMaxUrl) return {{}, wrong};
    return {out, {}};
}

QString programReason(const QString &realPath, bool removable)
{
    const QString name = QFileInfo(realPath).fileName();
    const QString program = tr("“%1” is a program or a script, so it isn't started from here. "
                               "If you trust it, save it and start it from Terminal.").arg(name);
    // What Files refuses too: programs by type, and downloads that didn't match their checksum
    if (const QString why = zirah::refusalFor(realPath); !why.isEmpty()) return why;
    // Files opens packages and Windows programs in the installer when the person
    // chooses them there; not from here
    if (!zirah::windowsProgramKind(realPath).isEmpty())
        return tr("“%1” is a Windows program, so it isn't opened from here. "
                  "Save it, then open it from Files if you trust it.").arg(name);
    if (!zirah::packageKind(realPath).isEmpty())
        return tr("“%1” is a software package, so it isn't opened from here. "
                  "Save it, then open it from Files if you trust it.").arg(name);
    QFile f(realPath);
    if (!f.open(QIODevice::ReadOnly)) return tr("“%1” can't be read, so it can't be checked.").arg(name);
    const QByteArray head = f.read(4096);
    f.close();
    if (startsLikeProgram(head) || hasDesktopEntry(head)) return program;
    // By name and by content, separately: neither may be a program
    static QMimeDatabase mimes;
    QList<QMimeType> types = mimes.mimeTypesForFileName(name);
    types << mimes.mimeTypeForFile(realPath, QMimeDatabase::MatchContent) << mimes.mimeTypeForFile(realPath);
    for (const QMimeType &t : std::as_const(types))
        if (isProgramType(t)) return program;
    // Names Linux or other systems run, in case the type database doesn't know one
    static const QStringList suffixes{"desktop", "kdelnk", "sh", "bash", "zsh", "csh", "ksh", "fish", "run", "appimage",
                                      "exe", "msi", "bat", "cmd", "ps1", "vbs", "scr", "lnk", "jar", "jnlp", "class",
                                      "py", "pyw", "pyc", "pl", "rb", "command", "deb", "rpm", "flatpak", "flatpakref",
                                      "flatpakrepo", "snap"};
    if (suffixes.contains(QFileInfo(realPath).suffix().toLower())) return program;
    // Marked runnable. Not on drives: FAT, exFAT and NTFS mark every file so.
    if (!removable) {
        struct stat st;
        if (::stat(QFile::encodeName(realPath).constData(), &st) != 0) return tr("“%1” can't be read, so it can't be checked.").arg(name);
        if (st.st_mode & (S_IXUSR | S_IXGRP | S_IXOTH) || st.st_mode & (S_ISUID | S_ISGID))
            return tr("“%1” is marked as a program (it could be run), so it isn't opened from here.").arg(name);
    }
    return {};
}

Verdict checkFile(const QString &path, const Places &places)
{
    if (!path.startsWith(u'/')) return {{}, tr("Zirah's opener needs a file's full path.")};
    const QFileInfo given(path);
    const QString name = given.fileName();
    // Everything is decided on the real file (every link followed), and that is what's passed on
    const QString real = given.canonicalFilePath();
    if (real.isEmpty()) return {{}, tr("“%1” isn't there any more.").arg(name)};
    if (!isRegularFile(real)) return {{}, tr("“%1” isn't a file.").arg(name)};
    const Place place = placeOf(real, places);
    if (place == Place::None) return {{}, outsideMessage(name)};
    if (const QString why = programReason(real, place == Place::Media); !why.isEmpty()) return {{}, why};
    return {real, {}};
}

Verdict checkTextFile(const QString &path, const Places &places)
{
    Verdict v = checkFile(path, places);
    if (!v.ok()) return v;
    static QMimeDatabase mimes;
    QList<QMimeType> types = mimes.mimeTypesForFileName(QFileInfo(v.target).fileName());
    types << mimes.mimeTypeForFile(v.target, QMimeDatabase::MatchContent);
    for (const QMimeType &t : std::as_const(types))
        if (t.name() == QLatin1String("text/plain") || t.inherits(QStringLiteral("text/plain"))) return v;
    return {{}, tr("“%1” isn't text, so Notes can't open it.").arg(QFileInfo(path).fileName())};
}

Verdict checkFolder(const QString &path, const Places &places)
{
    if (!path.startsWith(u'/')) return {{}, tr("Zirah's opener needs a folder's full path.")};
    const QString name = QFileInfo(path).fileName().isEmpty() ? path : QFileInfo(path).fileName();
    const QString real = QFileInfo(path).canonicalFilePath();
    if (real.isEmpty()) return {{}, tr("“%1” isn't there any more.").arg(name)};
    if (!QFileInfo(real).isDir()) return {{}, tr("“%1” isn't a folder.").arg(name)};
    if (placeOf(real, places) == Place::None) return {{}, outsideMessage(name)};
    return {real, {}};
}

Verdict checkFolderItem(const QString &folderReal, const QString &item, const Places &places)
{
    if (item.isEmpty()) return {{}, tr("Zirah's opener was asked to show nothing.")};
    const QString path = item.startsWith(u'/') ? item : folderReal + u'/' + item;
    const QString name = QFileInfo(path).fileName();
    const QString real = QFileInfo(path).canonicalFilePath();
    if (real.isEmpty()) return {{}, tr("“%1” isn't there any more.").arg(name)};
    // Directly in that folder, also once links are followed, and in an allowed place itself
    if (QFileInfo(real).absolutePath() != folderReal || placeOf(real, places) == Place::None)
        return {{}, outsideMessage(name)};
    return {real, {}};
}

bool plausibleScanToken(const QString &token)
{
    if (token.size() < 16 || token.size() > 64) return false;
    for (const QChar c : token) {
        const char16_t u = c.unicode();
        if (!((u >= u'0' && u <= u'9') || (u >= u'A' && u <= u'Z') || (u >= u'a' && u <= u'z'))) return false;
    }
    return true;
}

int plainNumber(const QString &text, int most)
{
    if (text.isEmpty() || text.size() > 9 || text.at(0) == u'0') return 0;
    for (const QChar c : text)
        if (c.unicode() < u'0' || c.unicode() > u'9') return 0;
    const int n = text.toInt();
    return n >= 1 && n <= most ? n : 0;
}

Verdict checkScanTitle(const QString &title)
{
    const QString wrong = tr("That isn't a document's title.");
    // Looked at before trimming: a line break at the end is refused too, not
    // quietly cut off. Counted in whole characters (an emoji is one).
    for (const uint c : title.toUcs4()) {
        const QChar::Category kind = QChar::category(char32_t(c));
        if (kind == QChar::Other_Control || kind == QChar::Separator_Line || kind == QChar::Separator_Paragraph) return {{}, wrong};
    }
    const QString t = title.trimmed();
    const qsizetype length = t.toUcs4().size();
    if (length < 1 || length > 300) return {{}, wrong};
    return {t, {}};
}

Verdict checkScanned(const QString &path, const Places &places)
{
    const QString name = QFileInfo(path).fileName();
    const QString wrong = tr("“%1” isn't a scan from Zirah Scan, so it isn't handed on.").arg(name);
    if (!path.startsWith(u'/')) return {{}, tr("Zirah's opener needs a file's full path.")};
    const uid_t uid = ::getuid();
    // The hand-off folder: a real folder of the person's, where it's named
    // (no link anywhere on the way to it)
    struct stat st;
    if (places.scanOut.isEmpty() || ::lstat(QFile::encodeName(places.scanOut).constData(), &st) != 0 || !S_ISDIR(st.st_mode)
        || st.st_uid != uid || QFileInfo(places.scanOut).canonicalFilePath() != places.scanOut)
        return {{}, wrong};
    // The file itself, not a link to one, the person's; directly in that
    // folder once every link on the way is followed
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0) return {{}, tr("“%1” isn't there any more.").arg(name)};
    if (!S_ISREG(st.st_mode) || st.st_uid != uid) return {{}, wrong};
    const QString real = QFileInfo(path).canonicalFilePath();
    if (real.isEmpty() || QFileInfo(real).absolutePath() != places.scanOut) return {{}, wrong};
    if (!real.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive)) return {{}, wrong};
    if (st.st_size > kMaxScan) return {{}, tr("“%1” is too big to hand on.").arg(name)};
    return {real, {}};
}
}
