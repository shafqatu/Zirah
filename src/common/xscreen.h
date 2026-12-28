#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// An X screen of its own (G2 on the Gaming board, 28 Dec 2026). Zirah's
// desktop runs no X11 (wayfire.ini xwayland = false: X11 apps can watch each
// other's keys and windows). Steam's window, and Windows games under Wine and
// Proton from Steam, Heroic and Lutris, only draw the old X11 way; so does a
// Flatpak app that asks for X11 and not Wayland. Such an app is started
// through /usr/libexec/zirah/zirah-xscreen (src/games/xscreen.cpp): one
// xwayland-satellite of its own, the way Linux boxes have theirs, that only
// it can reach (its own network namespace, so no abstract socket for others,
// and Flatpak gives the socket only to that app), gone when the app closes.
// Qt Core only: the shell's launcher, the Store's Open and src/common/opener.
#include <QFile>
#include <QStandardPaths>
#include <QString>
#include <QStringList>

namespace zirah::xscreen
{
inline constexpr char kProgram[] = "/usr/libexec/zirah/zirah-xscreen";

// The game launchers whose games need X11 (their own windows may be Wayland)
inline bool launcher(const QString &appId)
{
    return appId == QLatin1String("com.valvesoftware.Steam") || appId == QLatin1String("com.heroicgameslauncher.hgl")
        || appId == QLatin1String("net.lutris.Lutris");
}

// The Flatpak app a command runs: `flatpak run [options] APPID …`
inline QString flatpakApp(const QStringList &argv)
{
    int i = 0;
    if (argv.size() > 1 && argv.first().endsWith(QLatin1String("/env"))) ++i;   // (env flatpak run …)
    if (i >= argv.size() || !(argv.at(i) == QLatin1String("flatpak") || argv.at(i).endsWith(QLatin1String("/flatpak")))) return {};
    if (argv.value(i + 1) != QLatin1String("run")) return {};
    for (int j = i + 2; j < argv.size(); ++j) {
        const QString &a = argv.at(j);
        if (a.startsWith(u'-')) continue;   // --branch=… --arch=… --command=…
        return a;
    }
    return {};
}

// [Context] sockets of an installed Flatpak app, the system's or the person's
inline QStringList sockets(const QString &appId)
{
    for (const QString &root : {QStringLiteral("/var/lib/flatpak/app/"),
                                QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/flatpak/app/")}) {
        QFile f(root + appId + QStringLiteral("/current/active/metadata"));
        if (!f.open(QIODevice::ReadOnly)) continue;
        bool context = false;
        for (const QByteArray &raw : f.read(65536).split('\n')) {
            const QByteArray line = raw.trimmed();
            if (line.startsWith('[')) { context = line == "[Context]"; continue; }
            if (context && line.startsWith("sockets="))
                return QString::fromUtf8(line.mid(8)).split(u';', Qt::SkipEmptyParts);
        }
        return {};
    }
    return {};
}

// It needs an X screen: a games launcher, or X11 without Wayland
inline bool needed(const QString &appId)
{
    if (appId.isEmpty()) return false;
    if (launcher(appId)) return true;
    const QStringList s = sockets(appId);
    return s.contains(QLatin1String("x11")) && !s.contains(QLatin1String("wayland")) && !s.contains(QLatin1String("fallback-x11"));
}

// The command as it should start: through zirah-xscreen when it's needed
// (and there; a development machine may not have it)
inline QStringList wrap(const QStringList &argv)
{
    const QString app = flatpakApp(argv);
    if (!needed(app) || !QFile::exists(QString::fromLatin1(kProgram))) return argv;
    return QStringList{QString::fromLatin1(kProgram), QStringLiteral("--app=") + app, QStringLiteral("--")} + argv;
}
} // namespace zirah::xscreen
