#pragma once
// What a software package holds, for Files and the installer
// (src/installer): the app's own name, version, size and icon, read from
// inside the package without running anything in it, and whether Zirah can
// install it here.
//
//   Debian packages   dpkg-deb -f for the fields; the data archive is read
//                     in one pass for the app's .desktop entry, its icon, its
//                     AppStream ids and what it would add to the system
//                     (kernel modules, system services, setuid helpers…),
//                     and its maintainer scripts are read for the same
//   RPM packages      the header is read here (no rpm tools on Zirah): name,
//                     version, files with their modes, scripts; the payload
//                     (libarchive, when built with it) for the .desktop entry
//                     and icon
//   single-file apps  ELF + "AI\x02"; the name comes from the file name
//                     (it would have to run to tell more)
//   Windows programs  .exe, .msi, .lnk, .bat, .msix: read by peinfo.h (its own
//                     name, maker, version and icon; the signature and the
//                     verdict in check()); they go into Windows apps
//                     (zirah-windows, src/windows), never a Linux box
//   others            the name from the file name (or a Flatpak reference's Title)
//
// Packages no longer install into Zirah's own system: Debian packages and
// single-file apps go into the person's Debian apps box, RPM packages into a
// Fedora box (Lockers' rootless Podman; see src/lockers/appsbox.h). check()
// refuses a package that needs the system itself, since a sealed system
// can't take it and a box can't hold it, and says which other way fits.
//
// Results are cached by path, modification time and size: in memory, and
// under ~/.cache/zirah/packages/<SHA-256 of those>/ (info.json and the
// icon), so Files shows the app at once the next time.
#include "packagekind.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace zirah
{
struct PackageInfo
{
    QString path;
    QString kind;              // see packagekind.h; "" = not a package
    QString name;              // the app's name ("Tunes"), never the file's
    QString version;           // "2.4", or ""
    QString package;           // Debian package name ("tunes")
    QString arch;              // the package's architecture ("arm64", "all")
    QString appId;             // desktop file id inside it ("tunes"), or what the installer will use
    QString iconPath;          // the extracted icon (cache), or ""
    qint64 sizeBytes = 0;      // the file's size
    qint64 installedBytes = 0; // after installing, when known
    bool complete = false;     // read from inside the package (not just guessed)
    bool hasApp = false;       // it has an app entry (shows in Applications)

    // Debian fields, for the installer's checks
    QString depends, preDepends, conflicts, breaks, replaces, provides;
    bool essential = false, protectedPackage = false;
    QString homepage, summary, section;
    QString publisher;         // Windows programs: who made it (CompanyName, an MSI's Manufacturer)
    QVariantMap windows;       // Windows programs: peinfo::Facts::toMap() (kind, arch, installer, signed, verdict…)
    QStringList desktopIds;    // every app entry's id inside ("org.example.Tally")
    QStringList metainfoIds;   // AppStream component ids it ships

    // What it would add to the system itself (read from its files and
    // scripts): codes kernel, firmware, service, init, setuid, pam, printer,
    // scanner, script; needsWhat is the kind of thing it is, for the other
    // way: vpn, printer, scanner, graphics, virt, server, system
    QStringList needs;
    QString needsWhat;
    QStringList needsDetails;   // a few of the paths or lines that showed it
    QString box;                // where it goes: "debian", "fedora", "windows" or "printer" (the printer box,
                                // src/printbox: a maker's printer or scanner driver) (after check())
    QStringList elfArches;      // the chips its programs and libraries are made for (amd64, arm64, i386, armhf, unknown)
    QString printBlock;         // a printer driver the printer box can't take on this chip: "intel", "arm",
                                // "arm32" or "other" (src/printbox/fits.h)

    // From check(): can it be installed here, for whom, and if not, why
    bool checked = false;
    bool canInstall = false;
    bool forMe = false;        // "Only me" is possible
    bool forEveryone = false;  // "Everyone on this computer" is possible
    QString reason;            // why not, in plain words
    QString details;           // a "Details" line (package names), when one helps
    QString note;              // "Tunes 2.3 is installed; this updates it."
    QString installedVersion;
    QStringList missingDeps;
    QString sha256;            // of the file, when asked for (the installer passes it to the helper)

    QVariantMap toMap() const;
    QJsonObject toJson() const;
    static PackageInfo fromJson(const QJsonObject &o);
};

/** What's known without reading the package: cache, or a guess from the file name. Fast. */
PackageInfo cachedPackageInfo(const QString &path);

/** Read the package (slow for big ones: run it off the main thread) and cache what it holds. */
PackageInfo readPackageInfo(const QString &path);

/** readPackageInfo() plus whether and how it can be installed here, and its SHA-256. */
PackageInfo checkPackage(const QString &path);

/** "38 MB", "4.2 MB", "500 kB" */
QString packageSizeText(qint64 bytes);

/** Where single-file apps go (~/Applications) and their entries (~/.local/share/applications). */
QString userAppsFolder();
QString userEntriesFolder();

/** "Weather" -> "weather": the id part of zirah-app-ID.desktop and similar. */
QString appIdPart(const QString &name);
}
