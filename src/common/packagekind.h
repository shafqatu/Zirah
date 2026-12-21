#pragma once
// Is this file a software package, and of which kind? Read from the file's
// first bytes (never by running it), so a renamed file is still known. Header
// only: the opener (src/common/opener.cpp) uses it in every Zirah program,
// and PackageInfo (packageinfo.h) builds on it.
//
// Kinds (for Zirah's own code; people only ever see "Software package"):
//   "deb"       a Debian package
//   "appimage"  a single-file app (AppImage type 2)
//   "rpm"       an RPM package
//   "flatpak"   a Flatpak bundle or a Flatpak reference file
//   "other"     a package Zirah can't read (an old type-1 AppImage)
//   "windows"   a Windows program: .exe, .msi, .lnk, .bat/.cmd, .msix/.appx (people
//               see "Windows program"; src/common/peinfo.h reads it)
//   ""          not a software package
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

namespace zirah
{
/**
 * Is this a Windows program, and which kind: "exe" (MZ: PE, NE or DOS), "msi" (an
 * OLE compound file whose root is a Windows Installer database), "lnk" (a Windows
 * shortcut), "bat" (.bat/.cmd, by name), "msix" (.msix/.appx and their bundles, a
 * zip), or "". Libraries (.dll, .ocx, .cpl) and EFI programs (.efi, a kernel's
 * EFI stub) aren't programs people start, so they're ""; drivers (.sys) are
 * "exe" so the Installer can say why they can't go in.
 */
inline QString windowsProgramKind(const QString &path)
{
    const QFileInfo info(path);
    if (!info.isFile()) return {};
    const QString suffix = info.suffix().toLower();
    if (suffix == QLatin1String("bat") || suffix == QLatin1String("cmd")) return QStringLiteral("bat");
    if (info.size() < 64) return {};
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QByteArray head = f.read(1024);
    auto u16 = [](const QByteArray &b, qsizetype at) { return at + 2 <= b.size() ? quint16(quint8(b.at(at)) | (quint8(b.at(at + 1)) << 8)) : quint16(0); };
    auto u32 = [&](const QByteArray &b, qsizetype at) { return at + 4 <= b.size() ? quint32(u16(b, at) | (quint32(u16(b, at + 2)) << 16)) : quint32(0); };
    if (head.startsWith("MZ")) {
        const quint32 lfanew = u32(head, 0x3c);
        QByteArray nt;
        if (lfanew >= 0x40 && lfanew < quint32(info.size()) && f.seek(lfanew)) nt = f.read(256);
        if (nt.startsWith(QByteArray("PE\0\0", 4))) {
            const quint16 characteristics = u16(nt, 22), magic = u16(nt, 24), subsystem = u16(nt, 24 + 68);
            if (magic != 0x10b && magic != 0x20b) return QStringLiteral("exe");   // damaged: the Installer says so
            if (subsystem >= 10 && subsystem <= 13) return {};                     // EFI programs and drivers
            if ((characteristics & 0x2000) && subsystem != 1) return {};           // a library (IMAGE_FILE_DLL), not a driver
            return QStringLiteral("exe");
        }
        // NE / LE / LX (Windows 3.x, VxDs, OS/2) or a DOS program: refused by the Installer, with why
        if (nt.startsWith("NE") || nt.startsWith("LE") || nt.startsWith("LX")) return QStringLiteral("exe");
        return suffix == QLatin1String("exe") || suffix == QLatin1String("com") ? QStringLiteral("exe") : QString();
    }
    // OLE compound file: a Windows Installer database has its own class at the root
    // (Word and Excel's old files are compound files too, with other classes)
    if (head.startsWith("\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1")) {
        const quint16 shift = u16(head, 0x1e);
        const quint32 dirSector = u32(head, 0x30);
        if ((shift == 9 || shift == 12) && dirSector < 0xfffffffa) {
            const qint64 at = (qint64(dirSector) + 1) << shift;
            if (at + 0x60 <= info.size() && f.seek(at + 0x50)
                && f.read(16) == QByteArray("\x84\x10\x0c\x00\x00\x00\x00\x00\xc0\x00\x00\x00\x00\x00\x00\x46", 16))
                return QStringLiteral("msi");
        }
        return suffix == QLatin1String("msi") ? QStringLiteral("msi") : QString();
    }
    // Shell link: header size 0x4C and the shell link class
    if (head.startsWith(QByteArray("\x4c\x00\x00\x00\x01\x14\x02\x00\x00\x00\x00\x00\xc0\x00\x00\x00\x00\x00\x00\x46", 20)))
        return QStringLiteral("lnk");
    if (head.startsWith("PK\x03\x04")) {
        static const QStringList store{QStringLiteral("msix"), QStringLiteral("appx"), QStringLiteral("msixbundle"), QStringLiteral("appxbundle")};
        if (store.contains(suffix)) return QStringLiteral("msix");
    }
    return {};
}

inline QString packageKind(const QString &path)
{
    const QFileInfo info(path);
    if (!info.isFile() || info.size() < 16) {
        // A tiny .bat is still a Windows program
        if (info.isFile() && !windowsProgramKind(path).isEmpty()) return QStringLiteral("windows");
        return {};
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QByteArray head = f.read(512);
    // An ar archive whose first member is "debian-binary"
    if (head.startsWith("!<arch>\n") && head.mid(8, 6) == "debian") return QStringLiteral("deb");
    if (head.startsWith("\xed\xab\xee\xdb")) return QStringLiteral("rpm");
    if (head.startsWith(QByteArray("flatpak\0\1\0\x89\xe5", 12)) || head.startsWith(QByteArray("xdg-app\0\1\0\x89\xe5", 12)))
        return QStringLiteral("flatpak");
    if (head.left(256).contains("[Flatpak Ref]")) return QStringLiteral("flatpak");
    // ELF with "AI" and the type at byte 8
    if (head.startsWith("\x7f" "ELF") && head.mid(8, 2) == "AI") {
        if (head.at(10) == 2) return QStringLiteral("appimage");
        if (head.at(10) == 1) return QStringLiteral("other");
    }
    if (!windowsProgramKind(path).isEmpty()) return QStringLiteral("windows");
    return {};
}

/**
 * An app's name from a package's file name, when nothing better is known:
 * "Weather-3.0-x86_64.AppImage" -> "Weather", "tunes_2.4_amd64.deb" ->
 * "Tunes", "sketch-pad-1.9-1.fc40.aarch64.rpm" -> "Sketch Pad". The version,
 * if one shows, goes to @version.
 */
inline QString guessAppName(const QString &fileName, QString *version = nullptr)
{
    QString base = fileName;
    const bool debian = fileName.endsWith(QLatin1String(".deb"), Qt::CaseInsensitive)
                     || fileName.endsWith(QLatin1String(".udeb"), Qt::CaseInsensitive);
    static const QRegularExpression ext(QStringLiteral("\\.(deb|udeb|rpm|appimage|flatpak|flatpakref|xdgapp)$"),
                                        QRegularExpression::CaseInsensitiveOption);
    base.remove(ext);
    // Windows programs: "npp.8.7.1.Installer.x64.exe" -> "npp 8.7.1 Installer x64"
    static const QRegularExpression windowsExt(QStringLiteral("\\.(exe|msi|msix|appx|msixbundle|appxbundle|lnk|bat|cmd)$"),
                                               QRegularExpression::CaseInsensitiveOption);
    if (base.contains(windowsExt)) {
        base.remove(windowsExt);
        static const QRegularExpression dots(QStringLiteral("\\.(?!\\d)|(?<!\\d)\\."));
        base.replace(dots, QStringLiteral(" "));
        base.replace(QRegularExpression(QStringLiteral("[-_ ]+$")), QString());
    }
    // Debian names: package_version_arch
    const QStringList debParts = base.split(u'_');
    if (debian && debParts.size() == 3) {
        if (version) *version = debParts.at(1).section(u':', -1).section(u'-', 0, 0);
        base = debParts.at(0);
    }
    static const QRegularExpression arch(
        QStringLiteral("(^|[-_. ])(x86[-_]64|amd64|aarch64|arm64|armhf|armv7l|i[3-6]86|x64|noarch|universal)(?=$|[-_. ])"),
        QRegularExpression::CaseInsensitiveOption);
    base.replace(arch, QStringLiteral("\\1"));
    QStringList words;
    static const QRegularExpression versionLike(QStringLiteral("^v?\\d"), QRegularExpression::CaseInsensitiveOption);
    for (const QString &token : base.split(QRegularExpression(QStringLiteral("[-_ ]+")), Qt::SkipEmptyParts)) {
        if (versionLike.match(token).hasMatch()) {
            if (version && version->isEmpty()) {
                QString v = token.startsWith(u'v', Qt::CaseInsensitive) ? token.mid(1) : token;
                while (v.endsWith(u'.')) v.chop(1);
                *version = v;
            }
            break;   // everything after the version is build detail
        }
        words << token;
    }
    if (words.isEmpty()) words << base;
    // all-lowercase names get capitals; names with their own capitals stay
    QString name = words.join(u' ').trimmed();
    if (name == name.toLower()) {
        QStringList titled;
        for (QString w : name.split(u' ', Qt::SkipEmptyParts)) {
            w[0] = w.at(0).toUpper();
            titled << w;
        }
        name = titled.join(u' ');
    }
    return name;
}
}   // namespace zirah
