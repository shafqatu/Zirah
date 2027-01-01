#include "security.h"
#include "passwordwait.h"
#include "sysfacts.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QLocale>
#include <QRegularExpression>
#include <QTimer>

#include <sys/stat.h>
#include <sys/sysmacros.h>

namespace {
// The verified system (sealed Zirah): /usr is a dm-verity device, every
// block checked against a root hash that comes from the signed start file's
// command line (usrhash=), so nothing can change Zirah's system unseen. The
// development image's /usr is an ordinary folder.
bool usrVerified()
{
    // The lowest /usr mount: with add-ons merged, /usr itself is systemd-sysext's
    // overlay (device 0:N) on top of the verified erofs, so stat("/usr") can't
    // tell. mountinfo lists mounts in order, so the first /usr line is the one
    // underneath. (readAll: /proc files report size 0, so atEnd() is true at once.)
    QFile mi(QStringLiteral("/proc/self/mountinfo"));
    if (!mi.open(QIODevice::ReadOnly)) return false;
    QString dev;
    for (const QByteArray &row : mi.readAll().split('\n')) {
        const QList<QByteArray> f = row.split(' ');
        if (f.size() > 4 && f.at(4) == "/usr") { dev = QString::fromLatin1(f.at(2)); break; }
    }
    if (dev.isEmpty() || dev.startsWith(QLatin1String("0:"))) return false;
    const QString uuid = zirah::readLine(QStringLiteral("/sys/dev/block/%1/dm/uuid").arg(dev));
    return uuid.startsWith(QLatin1String("CRYPT-VERITY-")) && zirah::readLine(QStringLiteral("/proc/cmdline")).contains(QLatin1String("usrhash="));
}

// Whether the firmware's chain trusts Zirah's Secure Boot key: its
// certificate (/usr/share/zirah/secureboot/zirah-mok.der, sealed Zirah)
// in MokManager's list, which shim hands to Linux (MokListRT, or the MOK
// table under /sys/firmware/efi/mok-variables when the list is long), or in
// the firmware's own db. 1 yes, 0 no, -1 can't tell (no certificate here).
int zirahKeyEnrolled()
{
    QFile cert(QStringLiteral("/usr/share/zirah/secureboot/zirah-mok.der"));
    if (!cert.open(QIODevice::ReadOnly)) return -1;
    const QByteArray der = cert.readAll();
    if (der.size() < 64) return -1;
    QStringList lists{QStringLiteral("/sys/firmware/efi/mok-variables/MokListRT"),
                      QStringLiteral("/sys/firmware/efi/efivars/db-d719b2cb-3d3a-4596-a3bc-dad00e67656f")};
    for (const QString &suffix : {QString(), QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3")})
        lists << QStringLiteral("/sys/firmware/efi/efivars/MokListRT%1-605dab50-e046-4300-abb6-3dd810dd8b23").arg(suffix);
    for (const QString &path : lists) {
        QFile f(path);
        if (f.open(QIODevice::ReadOnly) && f.readAll().contains(der)) return 1;
    }
    return 0;
}

const QString kService = QStringLiteral("org.zirah.Security");
const QString kPath = QStringLiteral("/org/zirah/Security");
const QString kInterface = QStringLiteral("org.zirah.Security1");
const QString kUsb = QStringLiteral("org.usbguard1");
const QString kUsbDevices = QStringLiteral("/org/usbguard1/Devices");
const QString kUsbPolicy = QStringLiteral("/org/usbguard1/Policy");

QVariant callJson(const QString &method, const QVariantList &args = {})
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, method);
    m.setArguments(args);
    const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 3000);
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return {};
    return QJsonDocument::fromJson(r.arguments().first().toString().toUtf8()).toVariant();
}

// What systemd-resolved does about encrypted DNS right now (its DNSOverTLS: yes,
// opportunistic or no), or "" when it doesn't answer. The level only asks for it
// (src/securityd writes resolved.conf.d); this is what the resolver took.
QString resolverDnsOverTls()
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.resolve1"), QStringLiteral("/org/freedesktop/resolve1"),
                                                    QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    m << QStringLiteral("org.freedesktop.resolve1.Manager") << QStringLiteral("DNSOverTLS");
    const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 3000);
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return {};
    return r.arguments().first().value<QDBusVariant>().variant().toString();
}

// What the level asked the resolver for (the security service's file), to know
// when resolved hasn't taken a new level yet
QString askedDnsOverTls()
{
    QFile f(QStringLiteral("/etc/systemd/resolved.conf.d/60-zirah-security.conf"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    for (const QByteArray &row : f.readAll().split('\n'))
        if (row.trimmed().startsWith("DNSOverTLS=")) return QString::fromLatin1(row.trimmed().mid(11));
    return {};
}

// After how many seconds idle the screen locks: the shell's swayidle reads
// /etc/xdg/swayidle/config (the security service writes it for the level and
// for Travel). 0: no timeout there locks it; -1: no such file.
int lockSeconds()
{
    QFile f(QStringLiteral("/etc/xdg/swayidle/config"));
    if (!f.open(QIODevice::ReadOnly)) return -1;
    static const QRegularExpression timeout(QStringLiteral("^\\s*timeout\\s+(\\d+)\\s.*zirah-lock"));
    int least = 0;
    for (const QByteArray &row : f.readAll().split('\n')) {
        const QRegularExpressionMatch m = timeout.match(QString::fromUtf8(row));
        if (!m.hasMatch()) continue;
        const int secs = m.captured(1).toInt();
        if (secs > 0 && (least == 0 || secs < least)) least = secs;
    }
    return least;
}

// usbguard-dbus answers a(us): (id, rule)
QList<QPair<uint, QString>> idRules(const QString &path, const QString &iface, const QString &method, const QString &query)
{
    QList<QPair<uint, QString>> out;
    QDBusMessage m = QDBusMessage::createMethodCall(kUsb, path, iface, method);
    m << query;
    const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 3000);
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return out;
    const QDBusArgument arg = r.arguments().first().value<QDBusArgument>();
    arg.beginArray();
    while (!arg.atEnd()) {
        uint id = 0;
        QString rule;
        arg.beginStructure();
        arg >> id >> rule;
        arg.endStructure();
        out.append({id, rule});
    }
    arg.endArray();
    return out;
}

QString ruleField(const QString &rule, const QString &field)
{
    const int at = rule.indexOf(field + QStringLiteral(" \""));
    return at < 0 ? QString() : rule.mid(at + field.size() + 2).section(u'"', 0, 0);
}

QString deviceKind(const QString &rule)
{
    static const QRegularExpression triple(QStringLiteral("\\b([0-9a-f]{2}):([0-9a-f]{2}):([0-9a-f]{2})\\b"));
    bool types = false, network = false, storage = false, mouse = false;
    for (auto m = triple.globalMatch(rule.section(QStringLiteral("with-interface"), 1).toLower()); m.hasNext();) {
        const auto x = m.next();
        const QString cls = x.captured(1), sub = x.captured(2), proto = x.captured(3);
        if (cls == QLatin1String("03")) { if (sub == QLatin1String("01") && proto == QLatin1String("02")) mouse = true; else types = true; }
        else if (cls == QLatin1String("02") || cls == QLatin1String("0a") || cls == QLatin1String("e0") || cls == QLatin1String("ef")) network = true;
        else if (cls == QLatin1String("08")) storage = true;
    }
    if (types) return QStringLiteral("keyboard");
    if (network) return QStringLiteral("network");
    if (storage) return QStringLiteral("storage");
    if (mouse) return QStringLiteral("mouse");
    return QStringLiteral("device");
}
}   // namespace

SecurityStatus::SecurityStatus(QObject *parent) : QObject(parent)
{
    QDBusConnection::systemBus().connect(kService, kPath, kInterface, QStringLiteral("Changed"), this, SLOT(serviceChanged()));
    for (const char *signal : {"DevicePresenceChanged", "DevicePolicyChanged"})
        QDBusConnection::systemBus().connect(kUsb, kUsbDevices, QStringLiteral("org.usbguard.Devices1"), QString::fromLatin1(signal), this, SLOT(serviceChanged()));
    refresh();
}

void SecurityStatus::serviceChanged()
{
    m_dnsLookedAgain = false;   // (a new level: the resolver may be a moment behind again)
    refresh();
}

QString SecurityStatus::when(qint64 secs) const
{
    if (secs <= 0) return {};
    const QDateTime t = QDateTime::fromSecsSinceEpoch(secs);
    const QDate today = QDate::currentDate();
    if (t.date() == today) return QLocale().toString(t.time(), QLocale::ShortFormat);
    if (t.date() == today.addDays(-1)) return tr("Yesterday");
    if (t.date().daysTo(today) < 7) return QLocale().dayName(t.date().dayOfWeek(), QLocale::ShortFormat);
    return QLocale().toString(t.date(), QStringLiteral("d MMM"));
}

void SecurityStatus::refresh()
{
    m_status = callJson(QStringLiteral("Status")).toMap();
    const bool service = !m_status.isEmpty();
    m_level = m_status.value(QStringLiteral("level")).toString();
    const bool strict = m_level == QLatin1String("strict");

    QVariantList items;
    int later = 0, warns = 0;
    // key: which guard it is, for the page's picture (service, firewall, appfirewall, usb, remote, apparmor,
    // dns, lock, windows, encryption, secureboot, mac, verified, dev)
    QString key;
    auto add = [&](const QString &title, const QString &detail, const QString &value, const QString &kind) {
        items << QVariantMap{{"key", key}, {"title", title}, {"detail", detail}, {"value", value}, {"kind", kind}};
        if (kind == QLatin1String("none")) ++later;
        if (kind == QLatin1String("warn")) ++warns;
    };

    if (!service) {
        key = "service";
        add(tr("Security service"), tr("Zirah’s security service isn’t running, so the app firewall and the switches below can’t work."), tr("Off"), "warn");
    }
    // Firewall (nftables): Zirah's table, read by the service
    key = "firewall";
    if (m_status.value(QStringLiteral("firewall")).toBool())
        add(tr("Firewall"), tr("Connections from outside are blocked. Always on."), tr("On"), "ok");
    else
        add(tr("Firewall"), tr("Its rules aren’t loaded, so connections from outside aren’t blocked."), tr("Off"), "warn");
    // App firewall (OpenSnitch's engine, answered by the service)
    key = "appfirewall";
    if (m_status.value(QStringLiteral("engine")).toMap().value(QStringLiteral("connected")).toBool())
        add(tr("App firewall"), strict ? tr("Every app asks before it goes online the first time.") : tr("Apps you install ask before they go online the first time."), tr("Ask"), "ok");
    else
        add(tr("App firewall"), tr("Its engine isn’t running, so apps go online without asking."), tr("Off"), "warn");
    // USB control (USBGuard)
    key = "usb";
    if (m_status.value(QStringLiteral("usb")).toBool())
        add(tr("USB devices"), strict ? tr("Every new device asks. Blocked while locked.") : tr("New keyboards and network adapters ask. Blocked while locked."), tr("Ask"), "ok");
    else
        add(tr("USB devices"), tr("USB control isn’t running, so any device works when plugged in."), tr("Off"), "warn");
    // Remote access (Control Panel › Remote access): off, or on with until when and
    // who is connected. It's amber while on, but not counted as a problem:
    // someone here turned it on.
    if (service) {
        const QVariantMap remote = m_status.value(QStringLiteral("remote")).toMap();
        const QVariantMap login = remote.value(QStringLiteral("login")).toMap(), desk = remote.value(QStringLiteral("desktop")).toMap();
        const bool lo = login.value(QStringLiteral("on")).toBool(), de = desk.value(QStringLiteral("on")).toBool();
        if (strict || (!lo && !de)) {
            items << QVariantMap{{"key", "remote"}, {"title", tr("Remote access")}, {"value", tr("Off")}, {"kind", "ok"}, {"link", tr("Remote access")}, {"page", "remote"},
                                 {"detail", strict ? tr("Strict keeps remote login and remote desktop off.") : tr("Nobody can log in or see the screen from another computer.")}};
        } else {
            QStringList parts;
            const auto until = [](const QVariantMap &p) {
                const qint64 t = p.value(QStringLiteral("until")).toLongLong();
                return t > 0 ? tr(" until %1").arg(QDateTime::fromSecsSinceEpoch(t).toString(QStringLiteral("HH:mm"))) : QString();
            };
            if (lo) {
                const int n = login.value(QStringLiteral("sessions")).toList().size();
                parts << tr("Remote login") + until(login) + (n > 0 ? tr(" · %1 connected").arg(n) : QString());
            }
            if (de) parts << tr("Remote desktop") + until(desk) + (desk.value(QStringLiteral("ask"), true).toBool() ? tr(", asks first") : QString());
            items << QVariantMap{{"key", "remote"}, {"title", tr("Remote access")}, {"value", tr("On")}, {"kind", "attention"}, {"link", tr("Open Remote access")}, {"page", "remote"},
                                 {"detail", parts.join(QStringLiteral("; "))}};
        }
    }
    // App isolation (AppArmor): Zirah's profiles for the apps that open files from strangers
    const bool apparmor = zirah::readLine(QStringLiteral("/sys/module/apparmor/parameters/enabled")) == QLatin1String("Y");
    const int confined = QDir(QStringLiteral("/etc/apparmor.d")).entryList({QStringLiteral("zirah.*")}, QDir::Files).size();
    key = "apparmor";
    if (apparmor && confined > 0)
        add(tr("App isolation"), tr("Zirah Reader, Mail and the Installer are confined by AppArmor."), tr("On"), "ok");
    else if (apparmor)
        add(tr("App isolation"), tr("AppArmor is on, but Zirah’s profiles aren’t installed."), tr("On"), "warn");
    else
        add(tr("App isolation"), tr("AppArmor is off in this kernel."), tr("Off"), "warn");
    // Encrypted DNS and the screen lock: as the resolver and the shell's swayidle have them,
    // not as the level says (Travel locks sooner, and a level just changed may not have reached them)
    key = "dns";
    const QString dot = resolverDnsOverTls();
    if (dot == QLatin1String("yes"))
        add(tr("Encrypted DNS"), tr("Names are looked up encrypted, or not at all."), tr("Always"), "ok");
    else if (dot == QLatin1String("opportunistic"))
        add(tr("Encrypted DNS"), tr("Names are looked up encrypted when the network allows it."), tr("When possible"), "ok");
    else
        add(tr("Encrypted DNS"), tr("Names are looked up without encryption, so the network can see them."), tr("Off"), "warn");
    // resolved reloads a moment after the service writes its file: look again once
    const QString asked = askedDnsOverTls();
    if (!asked.isEmpty() && asked != dot && !m_dnsLookedAgain) {
        m_dnsLookedAgain = true;
        QTimer::singleShot(3000, this, &SecurityStatus::refresh);
    }
    key = "lock";
    const int secs = lockSeconds();
    const int mins = secs > 0 ? (secs + 59) / 60 : 0;
    if (mins == 2)
        add(tr("Screen lock"), tr("Locks after 2 minutes and when the lid closes."), tr("2 min"), "ok");
    else if (mins == 5)
        add(tr("Screen lock"), tr("Locks after 5 minutes and when the lid closes."), tr("5 min"), "ok");
    else if (mins > 0)
        add(tr("Screen lock"), tr("Locks after %n minutes and when the lid closes.", nullptr, mins), tr("%1 min").arg(mins), "ok");
    else
        add(tr("Screen lock"), tr("The screen doesn’t lock by itself after a while."), tr("Off"), "warn");
    // Window isolation: Wayland only
    key = "windows";
    add(tr("Window isolation"), tr("Apps can’t read other windows or keystrokes."), tr("On"), "ok");
    // Disk encryption: how the disk unlocks and whether there's a recovery
    // key, from zirah-disk-helper's status (/run/zirah/disk.json, written at
    // start-up; the DiskKey singleton reads the same and makes a key)
    key = "encryption";
    QVariantMap disk;
    {
        QFile f(qEnvironmentVariable("ZIRAH_DISK_STATUS_TEST", QStringLiteral("/run/zirah/disk.json")));   // tests: another file
        if (f.open(QIODevice::ReadOnly)) disk = QJsonDocument::fromJson(f.readAll()).toVariant().toMap();
    }
    const bool encrypted = disk.isEmpty() ? zirah::rootIsEncrypted() : disk.value(QStringLiteral("encrypted")).toBool();
    const int sb = zirah::secureBootState();
    if (encrypted && !disk.isEmpty()) {
        const bool chip = disk.value(QStringLiteral("chip")).toBool(), pin = disk.value(QStringLiteral("hasPin")).toBool();
        const bool password = disk.value(QStringLiteral("hasPassword")).toBool(), keyMade = disk.value(QStringLiteral("hasRecoveryKey")).toBool();
        // The chip didn't unlock it at this start (reset or replaced): the recovery key did
        const bool chipFailed = chip && disk.value(QStringLiteral("tpm")).toBool() && disk.value(QStringLiteral("chipFailed")).toBool();
        // The chip refused because Secure Boot's settings changed (PCR 7) and the key wasn't sealed
        // again by itself: Secure Boot is off now ("sb-off": only "Set up anyway"), or Strict ("pin")
        const QString sealWait = chip ? disk.value(QStringLiteral("sealWait")).toString() : QString();
        const bool sbOffWait = sealWait == QLatin1String("sb-off"), pinWait = sealWait == QLatin1String("pin");
        // Something was added to this start (PCR 12): rightly refused, nothing to set up
        const bool extra = sealWait == QLatin1String("extra");
        // No chip and no password: it opens by itself (emptyKey), or that couldn't be checked
        // (emptyKeyKnown false: too little free memory for the check at that moment)
        const bool unchecked = !chip && !password && disk.value(QStringLiteral("emptyKeyKnown"), true).toBool() == false;
        const bool open = !chip && !password && !unchecked;
        QString how = extra ? tr("Something was added to this start, so the chip didn’t unlock it. A normal start unlocks by itself.")
                    : sbOffWait ? tr("Secure Boot is off, so the chip won’t unlock this computer by itself until it’s back on.")
                    : pinWait ? tr("Secure Boot’s settings changed: set the chip up again with your PIN.")
                    : chipFailed ? tr("The chip didn’t unlock it at this start.")
                    : chip ? (pin ? tr("The chip and your PIN unlock it.") : tr("The security chip unlocks it."))
                    : password ? tr("Your start-up password unlocks it.")
                    : unchecked ? tr("Zirah couldn’t check how it unlocks: too little memory was free. Close some apps, then look again.")
                               : tr("It opens without a password, so anyone with this computer can read your files.");
        if (chip && sealWait.isEmpty() && !chipFailed && disk.value(QStringLiteral("resealed")).toBool())
            how = tr("Sealed to the chip again by itself: Secure Boot’s settings had changed.");
        // Without Secure Boot the chip alone is the weaker lock: a PIN (Strict) keeps the disk shut
        else if (chip && !pin && !chipFailed && sealWait.isEmpty() && sb != 1)
            how += QLatin1Char(' ') + (sb == 0 ? tr("Secure Boot is off here: Strict adds a PIN at start.")
                                               : tr("This PC has no Secure Boot: Strict adds a PIN at start."));
        const QString keyText = keyMade ? tr("Recovery key made.") : tr("No recovery key.");
        const QString kind = (chipFailed || !sealWait.isEmpty() || !keyMade || (!chip && !password)) ? QStringLiteral("warn") : QStringLiteral("ok");
        // What can be done there, the most needed first (the tile shows two)
        QVariantList actions;
        if (open) actions << QVariantMap{{"id", "setpassword"}, {"text", tr("Set a start-up password…")}};
        if (sbOffWait) actions << QVariantMap{{"id", "chip"}, {"text", tr("Set up anyway…")}};
        else if (chipFailed || pinWait) actions << QVariantMap{{"id", "chip"}, {"text", tr("Set up the chip…")}};
        if (!keyMade) actions << QVariantMap{{"id", "recoverykey"}, {"text", tr("Make a recovery key…")}};
        if (chip && pin && !chipFailed && sealWait.isEmpty()) actions << QVariantMap{{"id", "pin"}, {"text", tr("Change PIN…")}};
        if (!chip && password) actions << QVariantMap{{"id", "password"}, {"text", tr("Change password…")}};
        items << QVariantMap{{"key", key}, {"title", tr("Disk encryption")}, {"detail", how + QLatin1Char(' ') + keyText},
                             {"value", sbOffWait ? tr("Waiting") : chipFailed || pinWait ? tr("Set up") : unchecked ? tr("Not checked") : open ? tr("Open", "disk encryption: it opens without a password or chip") : keyMade ? tr("On") : tr("No key")}, {"kind", kind},
                             {"actions", actions.mid(0, 2)},
                             {"unlocks", chip ? (pin ? "chip+pin" : "chip") : password ? "password" : "none"}, {"keyMade", keyMade}};
        if (kind == QLatin1String("warn")) ++warns;
    } else if (encrypted) {
        add(tr("Disk encryption"), tr("Your files can’t be read if the disk is taken out."), tr("On"), "ok");
    } else if (QFile host(QStringLiteral("/run/zirah-mac/host.json")); host.open(QIODevice::ReadOnly)) {
        // Zirah for Mac: Zirah's disk is a file on the Mac, so the Mac's FileVault is its lock
        // (src/mac/macd.h; the Mac app says whether it's on)
        if (QJsonDocument::fromJson(host.read(1 << 16)).object().value(QLatin1String("fileVault")).toBool())
            add(tr("Disk encryption"), tr("Zirah’s disk is a file on your Mac, and FileVault keeps the Mac’s disk locked."), tr("FileVault"), "ok");
        else
            add(tr("Disk encryption"), tr("Zirah’s disk is a file on your Mac. Turn on FileVault in the Mac’s System Settings › Privacy & Security to lock it."), tr("Off"), "warn");
    } else {
        add(tr("Disk encryption"), tr("Set up when Zirah is installed on a disk."), tr("Later"), "none");
    }
    key = "secureboot";
    const int sbKey = sb >= 0 ? zirahKeyEnrolled() : -1;
    const bool onMac = QFileInfo::exists(QStringLiteral("/run/zirah-mac"));
    if (onMac && sb != 1)
        // Zirah for Mac: Apple's machines start without Secure Boot, and nothing in them can turn it on
        add(tr("Secure Boot"), tr("Apple’s virtual machines have none. Zirah for Mac checked both of Zirah’s signatures when it downloaded it, and updates are checked the same way."),
            tr("Not on a Mac"), "none");
    else if (sb == 1)
        add(tr("Secure Boot"), sbKey == 1 ? tr("Only signed start-up files can start this computer. Zirah’s key is enrolled.")
                                          : tr("Only signed start-up files can start this computer."), tr("On"), "ok");
    else if (sb == 0)
        add(tr("Secure Boot"), sbKey == 1 ? tr("Off in the firmware settings. Zirah’s key is enrolled, so you can turn it on there.")
                               : sbKey == 0 ? tr("Off in the firmware settings. Zirah’s key isn’t enrolled yet, so Zirah wouldn’t start with it on.")
                                            : tr("Off in the firmware settings."), tr("Off"), "warn");
    // Zirah for Mac: its own machine on the Mac, which sees only the folders shared with it
    key = "mac";
    if (onMac)
        add(tr("Running on a Mac"), tr("Zirah runs in a machine of its own on your Mac. It sees only the Mac folders you share with it, and the Mac’s apps can’t see into it."),
            tr("Walled"), "ok");
    key = "verified";
    if (usrVerified())
        add(tr("Verified system"), sb == 1 ? tr("Zirah’s system is checked block by block against its signed fingerprint, and Secure Boot checks the signature at every start.")
                                           : tr("Zirah’s system is checked block by block against its signed fingerprint, so nothing can change it unseen."),
            tr("On"), "ok");
    else
        add(tr("Verified system"), tr("Arrives with automatic updates."), tr("Later"), "none");
    const bool dev = QFileInfo::exists(QStringLiteral("/home/dev"));
    key = "dev";
    if (dev) add(tr("Development build"), tr("This is a test build with a “dev” account whose password is public."), tr("Test only"), "warn");

    QVariantMap overall;
    const int realWarns = warns - (dev ? 1 : 0);
    if (realWarns > 0) {
        overall = {{"title", tr("Some protection is off")}, {"sub", tr("What’s off is marked in amber below, with why.")}, {"kind", "warn"}};
    } else if (dev) {
        overall = {{"title", tr("Protected, but this is a development build")},
                   {"sub", later == 1 ? tr("It has a test account with a known password. One part still to come.")
                           : later > 1 ? tr("It has a test account with a known password. %1 parts still to come.").arg(later)
                                       : tr("It has a test account with a known password.")}, {"kind", "warn"}};
    } else if (later > 0) {
        // (Plural words written out: there's no English translation file to pick them)
        overall = {{"title", later == 1 ? tr("Protected, with one part still to come") : tr("Protected, with %1 parts still to come").arg(later)},
                   {"sub", strict ? tr("Strict: every app and every new device asks first.") : tr("Standard: protected without getting in your way.")}, {"kind", "ok"}};
    } else {
        overall = {{"title", tr("This computer is protected")}, {"sub", tr("Everything below is on.")}, {"kind", "ok"}};
    }

    m_items = items;
    m_overall = overall;
    m_apps = service ? callJson(QStringLiteral("Apps")).toList() : QVariantList();
    m_activity = service ? callJson(QStringLiteral("Activity")).toList().mid(0, 30) : QVariantList();
    readDevices();
    emit changed();
}

void SecurityStatus::readDevices()
{
    m_devices.clear();
    const auto present = idRules(kUsbDevices, QStringLiteral("org.usbguard.Devices1"), QStringLiteral("listDevices"), QStringLiteral("match"));
    const auto remembered = idRules(kUsbPolicy, QStringLiteral("org.usbguard.Policy1"), QStringLiteral("listRules"), QString());
    QSet<QString> rememberedHashes;
    QHash<QString, uint> ruleByHash;
    for (const auto &[id, rule] : remembered) {
        const QString hash = ruleField(rule, QStringLiteral("hash"));
        if (!hash.isEmpty()) { rememberedHashes.insert(hash); ruleByHash.insert(hash, id); }
    }
    QSet<QString> shown;
    for (const auto &[id, rule] : present) {
        const QString name = ruleField(rule, QStringLiteral("name"));
        const QString hash = ruleField(rule, QStringLiteral("hash"));
        const QString kind = deviceKind(rule);
        if (kind == QLatin1String("device") && rule.contains(QLatin1String("with-interface 09:"))) continue;   // hubs
        if (name.isEmpty() && rule.contains(QLatin1String("09:00:"))) continue;
        const bool allowed = rule.startsWith(QLatin1String("allow"));
        const bool isRemembered = rememberedHashes.contains(hash);
        shown.insert(hash);
        m_devices << QVariantMap{{"id", id}, {"ruleId", ruleByHash.value(hash)}, {"name", name.isEmpty() ? tr("A USB device") : name}, {"kind", kind},
                                 {"state", allowed ? "allow" : "block"}, {"present", true}, {"remembered", isRemembered},
                                 {"sub", isRemembered ? (allowed ? tr("Allowed by you · remembered") : tr("Blocked by you · remembered"))
                                         : allowed ? tr("Connected now") : tr("Blocked until someone allows it")}};
    }
    for (const auto &[id, rule] : remembered) {
        const QString hash = ruleField(rule, QStringLiteral("hash"));
        if (shown.contains(hash)) continue;
        m_devices << QVariantMap{{"id", 0u}, {"ruleId", id}, {"name", ruleField(rule, QStringLiteral("name"))}, {"kind", deviceKind(rule)},
                                 {"state", rule.startsWith(QLatin1String("allow")) ? "allow" : "block"}, {"present", false}, {"remembered", true},
                                 {"sub", rule.startsWith(QLatin1String("allow")) ? tr("Allowed by you · not plugged in") : tr("Blocked by you · not plugged in")}};
    }
}

void SecurityStatus::call(const QString &method, const QVariantList &args, bool interactive)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, method);
    m.setArguments(args);
    if (interactive) m.setInteractiveAuthorizationAllowed(true);
    // A password may take a while (passwordwait.h: the service gives up first)
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, interactive ? ZirahPassword::kCallerWaitMs : 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        m_error = r.type() == QDBusMessage::ErrorMessage
                      ? (r.errorName() == QLatin1String("org.freedesktop.DBus.Error.AccessDenied") ? tr("That needs an administrator’s password.") : r.errorMessage())
                      : QString();
        refresh();
    });
}

void SecurityStatus::setLevel(const QString &level) { call(QStringLiteral("SetLevel"), {level}, true); }

void SecurityStatus::setAppRule(const QString &key, const QString &verdict) { call(QStringLiteral("SetAppRule"), {key, verdict}); }

void SecurityStatus::setDevice(uint id, bool allow)
{
    // USBGuard asks for an administrator's password here (only the shell's
    // cards answer without one: 50-zirah-security.rules), so wait for it
    QDBusMessage m = QDBusMessage::createMethodCall(kUsb, kUsbDevices, QStringLiteral("org.usbguard.Devices1"), QStringLiteral("applyDevicePolicy"));
    m << id << uint(allow ? 0 : 1) << true;
    m.setInteractiveAuthorizationAllowed(true);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        refresh();
    });
}

void SecurityStatus::forgetDevice(uint ruleId)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kUsb, kUsbPolicy, QStringLiteral("org.usbguard.Policy1"), QStringLiteral("removeRule"));
    m << ruleId;
    QDBusConnection::systemBus().call(m, QDBus::Block, 5000);
    refresh();
}
