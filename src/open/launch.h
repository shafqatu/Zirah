#pragma once
// Starting an app the way Zirah's launcher does (a transient user service in
// app.slice, as `systemd-run --user` makes), by asking systemd --user over the
// session bus itself. zirah-open runs with AT_SECURE (it's entered through a
// Px rule), so systemd-run would ignore $DBUS_SESSION_BUS_ADDRESS and
// $XDG_RUNTIME_DIR; and its profile then needs no exec rule at all.
#include <QString>
#include <QStringList>

namespace zirahopen
{
/** Start @p argv (argv[0] a full path) as app-zirah-<appId>-<n>.service in app.slice,
 *  in the home folder, with the service manager's own environment (nothing of the
 *  caller's but @p activationToken, as XDG_ACTIVATION_TOKEN). Returns "" or why not,
 *  in plain words. */
QString startApp(const QStringList &argv, const QString &appId, const QString &appName, const QString &home,
                 const QString &activationToken = {});

/** Zirah Pictures' "Set as wallpaper": the shell's SetWallpaperFromFile on the
 *  session bus, for a picture already checked. Returns "" or why not, in plain
 *  words (the shell's own reason when it refuses). */
QString setWallpaper(const QString &path);
// Zirah Camera's Wi-Fi code, to the shell's card (org.zirah.Shell JoinWifiCode); "" or why not
QString joinWifiCode(const QString &code);
/** One of the shell's own actions ("voice-typing"), as its shortcut does; "" or why not */
QString shellAction(const QString &name);
}
