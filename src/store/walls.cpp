#include "walls.h"

#include <QCoreApplication>
#include <QSettings>
#include <QStringList>
#include <QTemporaryFile>
#include <QVariantList>

namespace store
{
namespace
{
QString tr(const char *s) { return QCoreApplication::translate("Walls", s); }

QVariantMap item(const QString &kind, const QString &label, const QString &sub, const QString &icon)
{
    return {{"kind", kind}, {"label", label}, {"sub", sub}, {"icon", icon}};
}

// A tiny key file reader: [Group] key=value;value;
struct KeyFile
{
    QHash<QString, QHash<QString, QString>> groups;
    explicit KeyFile(const QByteArray &text)
    {
        QString group;
        for (const QByteArray &raw : text.split('\n')) {
            const QString line = QString::fromUtf8(raw).trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
            if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) { group = line.mid(1, line.size() - 2); continue; }
            const int eq = line.indexOf(QLatin1Char('='));
            if (eq > 0) groups[group].insert(line.left(eq).trimmed(), line.mid(eq + 1).trimmed());
        }
    }
    QStringList list(const QString &g, const QString &k) const
    {
        QStringList out;
        for (const QString &v : groups.value(g).value(k).split(QLatin1Char(';'), Qt::SkipEmptyParts)) out << v.trimmed();
        return out;
    }
};

const char *folderWord(const QString &f)
{
    if (f.startsWith(QLatin1String("xdg-download"))) return QT_TRANSLATE_NOOP("Walls", "Downloads");
    if (f.startsWith(QLatin1String("xdg-pictures"))) return QT_TRANSLATE_NOOP("Walls", "Pictures");
    if (f.startsWith(QLatin1String("xdg-music"))) return QT_TRANSLATE_NOOP("Walls", "Music");
    if (f.startsWith(QLatin1String("xdg-videos"))) return QT_TRANSLATE_NOOP("Walls", "Videos");
    if (f.startsWith(QLatin1String("xdg-documents"))) return QT_TRANSLATE_NOOP("Walls", "Documents");
    if (f.startsWith(QLatin1String("xdg-desktop"))) return QT_TRANSLATE_NOOP("Walls", "Desktop");
    if (f.startsWith(QLatin1String("xdg-public-share"))) return QT_TRANSLATE_NOOP("Walls", "Public");
    if (f.startsWith(QLatin1String("xdg-templates"))) return QT_TRANSLATE_NOOP("Walls", "Templates");
    return nullptr;
}
}   // namespace

QVariantMap wallsFrom(const QByteArray &metadata)
{
    const KeyFile kf(metadata);
    const QString ctx = QStringLiteral("Context");
    const QStringList shared = kf.list(ctx, QStringLiteral("shared"));
    const QStringList sockets = kf.list(ctx, QStringLiteral("sockets"));
    const QStringList devices = kf.list(ctx, QStringLiteral("devices"));
    const QStringList fs = kf.list(ctx, QStringLiteral("filesystems"));
    const QStringList features = kf.list(ctx, QStringLiteral("features"));
    const QHash<QString, QString> session = kf.groups.value(QStringLiteral("Session Bus Policy"));
    const QHash<QString, QString> system = kf.groups.value(QStringLiteral("System Bus Policy"));

    const bool network = shared.contains(QLatin1String("network"));
    auto hasFs = [&](const char *name) {
        for (const QString &f : fs) {
            const QString base = f.section(QLatin1Char(':'), 0, 0);
            if (base == QLatin1String(name)) return true;
        }
        return false;
    };
    const bool host = hasFs("host");
    const bool home = hasFs("home") || hasFs("~");
    // Read only: it can read everything there (keys and other apps' data too), not change it
    auto readOnly = [&](const char *name) {
        for (const QString &f : fs)
            if (f.section(QLatin1Char(':'), 0, 0) == QLatin1String(name)) return f.endsWith(QLatin1String(":ro"));
        return false;
    };
    const bool filesRo = (host && readOnly("host")) || (!host && home && (readOnly("home") || readOnly("~")));
    const bool hostOs = hasFs("host-os") || hasFs("host-etc");
    QStringList folders;
    QStringList otherPaths;
    for (const QString &f : fs) {
        if (f.startsWith(QLatin1Char('!'))) continue;
        if (const char *w = folderWord(f)) { if (!folders.contains(tr(w))) folders << tr(w); }
        else if (!f.startsWith(QLatin1String("host")) && f.section(QLatin1Char(':'), 0, 0) != QLatin1String("home") && f != QLatin1String("~"))
            otherPaths << f.section(QLatin1Char(':'), 0, 0);
    }
    const bool allDevices = devices.contains(QLatin1String("all"));
    const bool sound = sockets.contains(QLatin1String("pulseaudio"));
    const bool x11 = sockets.contains(QLatin1String("x11"));
    const bool wayland = sockets.contains(QLatin1String("wayland"));
    const bool bus = sockets.contains(QLatin1String("session-bus")) || sockets.contains(QLatin1String("system-bus"));
    const bool escape = session.contains(QLatin1String("org.freedesktop.Flatpak")) || session.contains(QLatin1String("org.freedesktop.Flatpak.*"));
    const bool notifications = session.contains(QLatin1String("org.freedesktop.Notifications"));
    const bool secrets = session.contains(QLatin1String("org.freedesktop.secrets"));
    const bool ssh = sockets.contains(QLatin1String("ssh-auth"));
    const bool gpg = sockets.contains(QLatin1String("gpg-agent"));
    const bool printing = sockets.contains(QLatin1String("cups"));
    const bool bluetooth = features.contains(QLatin1String("bluetooth"));
    const bool kvm = devices.contains(QLatin1String("kvm"));
    const bool gpu = devices.contains(QLatin1String("dri")) || allDevices;

    // What it gets (left side), most telling first
    QVariantList gets;
    if (network) gets << item("ok", tr("The internet"), tr("To send and receive"), "globe");
    if (host) gets << item("open", filesRo ? tr("Reads all your files") : tr("All your files"), tr("Home and drives"), "folder");
    else if (home) gets << item("open", filesRo ? tr("Reads all your files") : tr("All your files"), tr("Your whole home folder"), "folder");
    if (host || home) gets << item("open", tr("Hidden settings"), tr("Other apps’ data too"), "eye");
    if (!host && !home && !folders.isEmpty())
        gets << item("ok", folders.size() == 1 ? tr("Your %1 folder").arg(folders.first()) : tr("Some folders"),
                     folders.size() == 1 ? tr("Without asking") : folders.mid(0, 3).join(QStringLiteral(", ")), "folder");
    if (notifications) gets << item("ok", tr("Notifications"), tr("To tell you things"), "bell");
    if (sound) gets << item("ok", tr("Sound, microphone"), tr("Top-bar light when it listens"), "sound");
    gets << item("ok", tr("Files you pick"), tr("In Zirah’s file chooser"), "pick");

    // What asks first, or stays walled off (right side); holes first
    QVariantList right;
    if (allDevices) right << item("open", tr("All devices"), tr("Cameras, mics, USB"), "usb");
    if (escape) right << item("open", tr("Programs outside"), tr("It can start them unwalled"), "door");
    if (bus) right << item("open", tr("System messages"), tr("All of them, unfiltered"), "door");
    if (x11 && !wayland) right << item("open", tr("Other windows"), tr("Older X11 apps can watch them"), "window");
    if (!allDevices) right << item("ask", tr("Camera"), tr("Asks you first"), "camera");
    if (!host && !home) right << item("no", tr("Your other files"), tr("Walled off"), "folder");
    if (hostOs) right << item("open", tr("The system’s files"), tr("To read"), "cog");
    else right << item("no", host || home || allDevices ? tr("The system") : tr("System, other apps"), host || home || allDevices ? tr("Still walled off") : tr("Walled off"), "cog");
    if (host || home || allDevices) right << item("no", tr("Other people’s files"), tr("Still walled off"), "people");
    if (!network) right << item("no", tr("The internet"), tr("Walled off"), "globe");

    QVariantList items;
    for (int i = 0; i < 3 && i < gets.size(); ++i) { QVariantMap m = gets.at(i).toMap(); m.insert("side", "L"); items << m; }
    for (int i = 0; i < 3 && i < right.size(); ++i) { QVariantMap m = right.at(i).toMap(); m.insert("side", "R"); items << m; }

    // Everything, for the list under the drawing
    QVariantList all;
    for (const QVariant &v : gets) all << v;
    for (const QVariant &v : right) all << v;
    if (gpu && !allDevices) all << item("ok", tr("Graphics chip"), tr("For drawing fast"), "chip");
    if (kvm) all << item("open", tr("Virtual machines"), tr("The processor’s VM support (kvm)"), "chip");
    if (bluetooth) all << item("ok", tr("Bluetooth"), tr("Talks to devices nearby"), "bluetooth");
    if (printing) all << item("ok", tr("Printers"), tr("Prints directly"), "printer");
    if (secrets) all << item("ok", tr("Saved passwords"), tr("Its own, in the keyring"), "key");
    if (ssh) all << item("open", tr("Your SSH keys"), tr("Through the key agent"), "key");
    if (gpg) all << item("open", tr("Your GPG keys"), tr("Through the key agent"), "key");
    for (const QString &p : otherPaths.mid(0, 4)) all << item("ok", p, tr("A folder it names"), "folder");
    if (!system.isEmpty()) all << item("ok", tr("System services"), QStringList(system.keys()).mid(0, 2).join(QStringLiteral(", ")), "cog");

    const bool risky = host || home || allDevices || escape;
    QVariantList rows;
    if (host || home)
        rows << QVariantMap{{"icon", "folder"}, {"title", filesRo ? tr("Reads all your files:") : tr("Full access to your files:")},
                            {"text", (host ? tr("everything in your home folder, other apps’ data and hidden settings included, and any drive you plug in.")
                                           : tr("everything in your home folder, other apps’ data and hidden settings included."))
                                         + (filesRo ? tr(" It can’t change them.") : QString())}};
    if (allDevices)
        rows << QVariantMap{{"icon", "usb"}, {"title", tr("All devices:")}, {"text", tr("cameras, microphones and every USB device, without asking first.")}};
    if (escape)
        rows << QVariantMap{{"icon", "door"}, {"title", tr("Programs outside its walls:")}, {"text", tr("it can start programs on this computer that aren’t walled at all.")}};

    bool opened = false;
    for (const QVariant &v : items)
        if (v.toMap().value("kind") == QLatin1String("open")) opened = true;

    QString filesWord = host || home ? (filesRo ? tr("Reads all your files") : tr("Full access to your files"))
                      : folders.isEmpty() ? tr("Sees only the files you open")
                      : tr("Sees the files you open and %1").arg(folders.mid(0, 2).join(QStringLiteral(", ")));
    return {{"items", items}, {"all", all}, {"risky", risky}, {"riskyRows", rows}, {"opened", opened},
            {"filesWord", filesWord}, {"filesOpen", host || home}, {"x11Only", x11 && !wayland && !sockets.contains(QLatin1String("fallback-x11"))}};
}
}
