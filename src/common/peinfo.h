#pragma once
// Reading Windows programs without running them, for the Installer, Files and
// zirah-windows (src/windows). Pure file reading: no Wine, no other programs,
// any host (x86-64 or arm64). Everything here is untrusted data: every offset
// is checked, every list is capped.
//
//   .exe (PE)    machine (i386, x86_64, arm64, arm64ec), subsystem (GUI, console,
//                native = a driver), .NET, 16-bit NE / DOS-only programs; the
//                version resource (ProductName, CompanyName, FileDescription,
//                ProductVersion, OriginalFilename); the largest icon of the
//                first RT_GROUP_ICON (PNG or a BMP DIB with its AND mask, 256 px
//                when it has one); which installer made it (Inno Setup, NSIS,
//                InstallShield, Squirrel, WiX Burn, 7-Zip SFX) or a portable
//                program; Authenticode (the security directory's PKCS#7, the
//                PE's own digest, the chain against /etc/ssl/certs, a timestamp
//                for an expired certificate)
//   .msi         an OLE compound file: SummaryInformation (Subject, Author,
//                Template's platform), the Property table (ProductName,
//                Manufacturer, ProductVersion), the product's icon, and its
//                Authenticode signature (\005DigitalSignature)
//   .lnk         MS-SHLLINK: the target (Windows form), arguments, working
//                folder, icon location, description
//   .bat .cmd    kind "bat" only
//   .msix .appx  a zip with AppxManifest.xml: kind "msix" (refused)
//
// The verdict says whether Windows apps on Zirah can take it ("ok") or not
// ("refused"), and why in plain words: drivers, kernel anti-cheat, Microsoft
// Store packages, 16-bit programs, ARM programs on an x86-64 computer, parts
// of programs (DLLs), and signed programs changed after they were signed.
//
// Link with Qt6::Core, Qt6::Gui (QImage only) and OpenSSL::Crypto.
#include <QImage>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace peinfo
{
/** A program's version resource (an .exe's or a .dll's). Empty strings when it has none. */
struct VersionInfo
{
    QString product;           // ProductName
    QString company;           // CompanyName
    QString description;       // FileDescription
    QString productVersion;    // ProductVersion ("8.7.1"), or the fixed one when the text is missing
    QString fileVersion;       // FileVersion
    QString originalFilename;  // OriginalFilename
    QString internalName;      // InternalName
    QString comments;          // Comments
    bool isEmpty() const { return product.isEmpty() && company.isEmpty() && description.isEmpty() && productVersion.isEmpty(); }
};

/** A Windows shortcut (.lnk), as MS-SHLLINK writes it. */
struct Shortcut
{
    bool ok = false;           // it is a shortcut and could be read
    QString target;            // "C:\Program Files\Notepad++\notepad++.exe", or "\\server\share\x.exe"
    QString arguments;
    QString workingDir;
    QString iconLocation;      // "C:\…\app.exe" or "%SystemRoot%\…", or ""
    int iconIndex = 0;         // as Windows writes it: negative = a resource id
    QString description;       // the shortcut's own comment (NAME_STRING)
    QString relativePath;      // the target relative to the shortcut, when it says
};

/** Who signed it (Authenticode). */
struct Signature
{
    // "good": signed, unchanged since, and the chain checks out (now, or when timestamped);
    // "none": not signed; "bad": changed after it was signed, or the signature is broken;
    // "unknown": signed and unchanged, but the chain can't be checked here (an expired
    // certificate with no timestamp, a root Zirah doesn't have, a missing middle certificate)
    QString state = QStringLiteral("none");
    QString signer;            // the signing certificate's common name ("Notepad++")
    QString issuer;            // who issued it ("GlobalSign GCC R45 CodeSigning CA 2020")
    bool timestamped = false;
    QString detail;            // for logs and --probe, not for people
    QVariantMap toMap() const;
};

enum class Check
{
    Quick,      // no signature check (Files' listing): Signature.state is "unknown" when it has one, else "none"
    Signature,  // everything, including Authenticode (reads the whole file)
};

struct Facts
{
    QString path;
    QString kind;              // "exe", "msi", "lnk", "bat", "msix", or "" (not a Windows program)
    QString arch;              // "x86_64", "i386", "arm64", "arm64ec", "other", or "" (not known: .lnk, .bat)
    QString subsystem;         // "gui", "console", "native", "efi", "other", or ""
    bool dotnet = false;       // a .NET program (CLR header)
    bool dll = false;          // a library, not a program
    bool sixteenBit = false;   // NE (Windows 3.x), LE/LX or a DOS-only program
    VersionInfo version;
    // "inno", "nsis", "msi", "installshield", "squirrel", "wix", "7zip", "portable", "unknown"
    QString installer;
    bool setupLike = false;    // its names say setup or install (an installer Zirah doesn't know by its engine)
    QImage icon;               // the largest of its main icon (256 px when it has one), or null
    Signature signature;
    Shortcut shortcut;         // .lnk only
    QString msiTemplate;       // .msi: SummaryInformation's Template ("x64;1033")
    QString msiCreator;        // .msi: the tool that made it ("Windows Installer XML Toolset (3.11…)")

    QString name;              // what people call it: ProductName, else FileDescription, else from the file's name
    QString publisher;         // CompanyName (or the MSI's Manufacturer), else ""
    QString versionText;       // "8.7.1", or ""
    int bits = 0;              // 64 or 32 (0: not known)

    QString verdict = QStringLiteral("ok");   // "ok" or "refused"
    QString refusal;           // why, as a code: driver, efi, anticheat, msix, 16bit, arm64, arch, dll, tampered, damaged, notwindows
    QString why;               // why, in plain words (only when refused)

    /** As `zirah-windows info` prints it (CONTRACT.md), without the icon, plus the extra facts. */
    QJsonObject toJson() const;
    QVariantMap toMap() const { return toJson().toVariantMap(); }
};

/** Everything Zirah reads from a Windows program, with the verdict for this computer
 *  (hostArch "x86_64" or "arm64"; empty = this one). */
Facts read(const QString &path, Check check = Check::Signature, const QString &hostArch = QString());

/** Cheap: "exe", "msi", "lnk", "bat", "msix" or "" (the same as zirah::windowsProgramKind). */
QString kindOf(const QString &path);

/**
 * An icon of a program (.exe, .dll) or an .ico file, scaled to size × size.
 * index >= 0: that icon group in the order Windows counts them; index < 0: the group
 * with resource id -index (as in a shortcut's IconLocation, or "app.exe,-101").
 * A null QImage when there's none.
 */
QImage icon(const QString &exePath, int index = 0, int size = 256);

/** A shortcut's target, arguments, working folder, icon and description. */
Shortcut readShortcut(const QString &lnkPath);

/** A program's version resource. */
VersionInfo readVersion(const QString &exePath);

/** The libraries a program (or library) needs before it can start: the names in its
 *  import table, as written ("MSVBVM60.DLL"), once each. Libraries it loads later
 *  (delay-loaded, or by LoadLibrary) aren't among them. */
struct Imports
{
    bool ok = false;     // a Windows program or library that could be read
    int bits = 0;        // 32 or 64
    QStringList dlls;
};
Imports readImports(const QString &path);
Imports readImports(const QByteArray &data);
}   // namespace peinfo
