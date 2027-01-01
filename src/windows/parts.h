#pragma once
// Parts of Windows that Windows programs need and Zirah's runtime doesn't have,
// which Zirah fetches from Microsoft the first time a program needs one, after
// the person says yes on its card (the Installer's "part" step). CONTRACT.md,
// "Parts from Microsoft".
//
// Each comes inside a bigger file of Microsoft's, pinned here by size and
// SHA-256, and so is the library taken out of it: a file that isn't exactly
// this one is thrown away, whoever hands it over. Only the library is kept
// (~/.local/share/zirah/windows/parts/<key>/), once per account, and copied onto
// the C: drive of each app that needs it.
//
// Tests: ZIRAH_WINDOWS_PARTS_FILE=<json> (a list of parts, the fields below) gives
// a made-up table instead, only to programs run from a build folder (not /usr).
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QString>

#include <cstring>
#include <unistd.h>

namespace zirahwindows
{
struct Part
{
    QString key;          // "vb6": its folder, and what zirah-windows part … names it by
    QString dll;          // the library it gives, lower case: "msvbvm60.dll"
    QString title;        // what people call it (English: zirah-windows' tr() at the use)
    QString maker;        // "Microsoft"
    QString url;          // Microsoft's file it comes in (HTTPS only)
    QString sha256;       // of that file
    qint64 size = 0;      // of that file, bytes
    QString inner;        // the compressed library inside it, as libarchive names it
    QString dllSha256;    // of the library
    qint64 dllSize = 0;
    QString version;      // the library's version
    QString page;         // Microsoft's page about it
    QString system;       // where it goes on a drive: "syswow64" (a 32-bit library) or "system32"
    QString package;      // Microsoft's name of the file it comes in, whose licence terms the person accepts
};

// A program from a build folder may be given a made-up table (tests); the installed one never
inline bool partsFromBuildFolder()
{
    char exe[4096];
    const ssize_t n = ::readlink("/proc/self/exe", exe, sizeof exe - 1);
    return n > 0 && std::strncmp(exe, "/usr/", 5) != 0;
}

inline QList<Part> knownParts()
{
    if (const QString test = qEnvironmentVariable("ZIRAH_WINDOWS_PARTS_FILE"); !test.isEmpty() && partsFromBuildFolder()) {
        QList<Part> out;
        QFile f(test);
        if (f.open(QIODevice::ReadOnly))
            for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array()) {
                const QJsonObject o = v.toObject();
                out.append({o.value("key").toString(), o.value("dll").toString().toLower(), o.value("title").toString(),
                            o.value("maker").toString(), o.value("url").toString(), o.value("sha256").toString(),
                            qint64(o.value("size").toDouble()), o.value("inner").toString(), o.value("dllSha256").toString(),
                            qint64(o.value("dllSize").toDouble()), o.value("version").toString(), o.value("page").toString(),
                            o.value("system").toString(QStringLiteral("syswow64")), o.value("package").toString()});
            }
        return out;
    }
    return {
        // Visual Basic 6's runtime, which every program made with Visual Basic 6 starts
        // with (msvbvm60.dll; Windows has had it since Windows 2000). Microsoft
        // no longer offers it on its own (vbrun60sp6.exe is gone): it comes from
        // Windows XP Service Pack 3, on Microsoft Update's own server (the Update
        // Catalog's, the only one of them with HTTPS), version 6.0.98.2, the one every
        // later Windows has. The same file winetricks takes it from (its checksum).
        // 332 MB is fetched and 1.4 MB kept; the rest is thrown away at once.
        {QStringLiteral("vb6"), QStringLiteral("msvbvm60.dll"),
         QString::fromUtf8(QT_TRANSLATE_NOOP("zirah::Windows", "Visual Basic 6 runtime")), QStringLiteral("Microsoft"),
         QStringLiteral("https://catalog.s.download.windowsupdate.com/msdownload/update/software/dflt/2008/04/"
                        "windowsxp-kb936929-sp3-x86-enu_c81472f7eeea2eca421e116cd4c03e2300ebfde4.exe"),
         QStringLiteral("62e524a552db9f6fd22d469010ea4d7e28ee06fa615a1c34362129f808916654"), 331805736,
         QStringLiteral("i386/msvbvm60.dl_"), QStringLiteral("b18870f6f2471b0c3a2dafe28f74d3c4bb3fc4edf333e9f2a0909096c8453aed"), 1384479,
         QStringLiteral("6.0.98.2"),
         QStringLiteral("https://learn.microsoft.com/en-us/previous-versions/visualstudio/visual-basic-6/visual-basic-6-support-policy"),
         QStringLiteral("syswow64"), QStringLiteral("Windows XP Service Pack 3")},
    };
}

inline Part partNamed(const QString &key)
{
    for (const Part &p : knownParts())
        if (p.key == key) return p;
    return {};
}

// The part that gives a library ("MSVBVM60.DLL"), or one with an empty key
inline Part partFor(const QString &dll)
{
    for (const Part &p : knownParts())
        if (p.dll.compare(dll, Qt::CaseInsensitive) == 0) return p;
    return {};
}
}   // namespace zirahwindows
