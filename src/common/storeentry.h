#pragma once
// A store app's menu entry. Flatpak puts it in its exports folder; a copy of
// the same name in the person's own folder takes its place. Zirah makes such
// copies itself for Chromium-based apps (chromiumflags.h), and people make them
// too. Whether an app is from the store is asked of Flatpak's entry, never of
// where the one in use happens to be.
#include <QDir>
#include <QFileInfo>
#include <QString>

namespace zirah {

/** Flatpak's own entry called @p file ("com.example.App.desktop"), installed
    for everyone or for this person; empty when no installed app has it. */
inline QString storeEntry(const QString &file)
{
    if (file.isEmpty() || file.contains(u'/')) return {};
    for (const QString &dir : {QStringLiteral("/var/lib/flatpak/exports/share/applications/"),
                               QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/applications/")})
        if (QFileInfo::exists(dir + file)) return dir + file;   // (a link to an app that's gone doesn't exist)
    return {};
}

/** Where the app behind an entry is from: Flatpak's entry for a store app's
    copy, @p path itself for everything else. Empty for a copy Zirah made
    (@p made, X-Zirah-Wayland-Switches) whose app is gone.
    @p flatpak is the entry's X-Flatpak. */
inline QString entryOrigin(const QString &path, const QString &flatpak, const QString &made)
{
    if (flatpak.isEmpty() || path.contains(QLatin1String("/flatpak/exports/"))) return path;
    const QString theirs = storeEntry(QFileInfo(path).fileName());
    if (!theirs.isEmpty()) return theirs;
    return made == QLatin1String("made") ? QString() : path;
}

}   // namespace zirah
