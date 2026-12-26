#pragma once
// Zirah was called Ferrix until 21 Dec 2026, and Whiteboard used that name in
// its files, its settings folder, the keychain and configuration profiles.
// What still reads the old names is all here, so that people's boards,
// settings, this computer's key and their organization's settings carry over.
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

namespace Wb::OldNames
{
inline constexpr char kBoardFormat[] = "ferrix-board";               // board files, boards in PNGs (board.cpp)
inline constexpr char kMime[] = "application/x-ferrix-board";         // the clipboard (canvasedit.cpp)
inline constexpr char kDeviceKeyTag[] = "org.ferrix.Whiteboard.device";   // this Mac's key in the keychain (identity.cpp)
inline constexpr char kPolicyDomain[] = "org.ferrix.Whiteboard";      // configuration profiles on the Mac (policy.cpp)
inline constexpr char kPolicyFile[] = "/etc/ferrix/whiteboard.conf";  // the organization's settings on Zirah

// One of our files in this account's settings folder: ~/.config/zirah (on the
// Mac ~/Library/Preferences/zirah). The first time it is asked for, a copy of
// the one kept under ferrix/, if there is one. The old one stays, for an older
// Whiteboard. (QFile::copy writes it private first, then gives it the old one's
// permissions, so a key never lies open.)
inline QString configFile(const QString &name)
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (base.isEmpty()) base = QDir::homePath() + QStringLiteral("/.config");
    const QString path = base + QStringLiteral("/zirah/") + name;
    const QString old = base + QStringLiteral("/ferrix/") + name;
    if (!QFileInfo::exists(path) && QFileInfo(old).isFile() && QDir().mkpath(base + QStringLiteral("/zirah"))) QFile::copy(old, path);
    return path;
}
}
