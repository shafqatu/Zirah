#pragma once
// Who is asking. xdg-desktop-portal passes the app id it knows: a Flatpak's
// id, or for apps outside a sandbox what it reads from the app's systemd unit
// name (often nothing). The request's object path also carries the app's own
// bus connection, which gives its process: its unit (the id Zirah's launcher
// gave it) and its program file. The card names the app from its desktop
// file; the program file is kept so "Always allow" can't be borrowed by
// another program that names itself after an allowed app.
#include <QDBusConnection>
#include <QString>
#include <QStringList>

namespace portal
{
struct DesktopEntry
{
    QString id;       // file name without .desktop
    QString name;
    QString icon;
    QStringList exec; // the Exec line split into words, field codes dropped
    QString wmClass;  // StartupWMClass
    bool valid() const { return !id.isEmpty(); }
};

/** Installed apps' desktop files (read once, then looked up). */
class DesktopEntries
{
  public:
    static DesktopEntry byId(const QString &id);
    /** For a window's Wayland app id: the file of that name, or the app that says it makes such windows. */
    static DesktopEntry forWindow(const QString &waylandAppId);
    /** Read fresh next time (an app was installed). */
    static void reload();
};

struct AppInfo
{
    QString key;      // the name screen-apps.json keeps it under; "" = can't be remembered
    QString id;       // desktop id when known
    QString name;     // as the card says it ("Meetly")
    QString icon;     // desktop Icon=, for the card's tile
    QString busName;  // the app's own connection (":1.42")
    int pid = 0;
    QString exe;      // its program file, as /proc says
};

/**
 * Names the app behind a portal call. appId is what xdg-desktop-portal
 * passed; handle is the call's request or session object path.
 */
AppInfo identifyApp(const QString &appId, const QString &handle, const QDBusConnection &bus);

/** The same for a process that asked some other way (Screenshot's D-Bus service). */
AppInfo identifyProcess(int pid);

/** ":1.42" from "/org/freedesktop/portal/desktop/request/1_42/token"; "" if the path isn't one. */
QString senderFromHandle(const QString &handle);
/** The process behind a bus connection, 0 when the bus won't say. */
int pidOfBusName(const QDBusConnection &bus, const QString &name);
/** The program file a process runs; "" when it can't be read (other user, non-dumpable). */
QString exeOfPid(int pid);
/** The app id in the process's systemd unit name (app-<launcher>-<id>-<random>.service), "" if none. */
QString appIdFromUnit(const QString &unit);
QString unitOfPid(int pid);
}
