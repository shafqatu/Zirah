#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Which game is playing (G6 on the Gaming board: game mode starts by itself
// for launchers' and Store games). Read from the processes of the apps the
// desktop started (their cgroups in app.slice), never from anything an app
// says about itself:
//   Steam      its "reaper" starts each game: reaper SteamLaunch AppId=N -- …
//   Heroic     legendary launch APP (Epic), gogdl launch PATH ID (GOG),
//              nile launch ID (Amazon)
//   Lutris     lutris-wrapper NAME …
//   a Store app whose desktop entry says Game: the app itself
// Steam's own tools (Proton, the runtime, the shader compiler) are not games.
#include <QList>
#include <QString>
#include <QStringList>

namespace zirah::games
{
struct Proc
{
    int pid = 0;
    QStringList argv;   // /proc/PID/cmdline
};

struct Playing
{
    QString launcher;   // steam, heroic, lutris, store, gamemode
    QString key;        // steam:N, heroic:APP, lutris:NAME, store:APPID, pid:N
    QString name;       // shown; may be empty until it's looked up (Steam's names)
    QString steamAppId; // for "Will it play?"
    QString epicId;
    int pid = 0;
    bool valid() const { return !key.isEmpty(); }
};

// The cgroup's flatpak app id (app-flatpak-ID-NUMBER.scope) or the shell's
// unit hint (app-zirah-HINT-NUMBER.service); empty for others
QString appOfCgroup(const QString &dirName);

// The game among a launcher's processes, if one plays
Playing gameAmong(const QString &launcherAppId, const QList<Proc> &procs);

// A Steam app id that is one of Steam's own tools, not a game: Proton, the
// Steam Linux Runtime, Steamworks redistributables
bool steamTool(const QString &appId);

// A game's name from Steam's appmanifest_N.acf text ("name" "…")
QString steamManifestName(const QByteArray &acf);
} // namespace zirah::games
