// SPDX-License-Identifier: GPL-3.0-or-later
#include "safetyread.h"
#include "findings.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMap>

namespace doctor::safety
{
namespace
{
struct Words
{
    Q_DECLARE_TR_FUNCTIONS(DoctorSafety)
};

// A state's words inside a sentence: only the first letter goes small, so a
// German "Nach 5 Minuten" stays "nach 5 Minuten"
QString inSentence(const QString &s) { return s.isEmpty() ? s : s.left(1).toLower() + s.mid(1); }

QString text(const QString &path, qint64 most = 256 * 1024)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    // readAll-like for /proc and /sys, whose files say they're empty
    return QString::fromUtf8(f.read(most));
}

QString firstLine(const QString &path) { return text(path, 4096).section(u'\n', 0, 0).trimmed(); }

QJsonObject json(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.read(1 << 20)).object();
}

// resolved.conf's drop-ins: by file name across its three folders; a name in
// /etc hides the same name in /run, which hides /usr/lib's (systemd.unit(5))
QStringList resolvedConfigs(const QString &root)
{
    QStringList out{text(root + QStringLiteral("/etc/systemd/resolved.conf"))};
    QMap<QString, QString> byName;
    for (const char *dir : {"/usr/lib/systemd/resolved.conf.d", "/run/systemd/resolved.conf.d", "/etc/systemd/resolved.conf.d"}) {
        const QDir d(root + QLatin1String(dir));
        for (const QString &name : d.entryList({QStringLiteral("*.conf")}, QDir::Files | QDir::Readable, QDir::Name))
            byName.insert(name, d.filePath(name));   // later folders win
    }
    for (const QString &path : std::as_const(byName)) out << text(path);
    return out;
}
}

int lockSeconds(const QString &config, bool *onSleep)
{
    // "timeout 300 'zirah-lock -f && …'" and "before-sleep 'zirah-lock -f && …'"
    int seconds = -1;
    bool sleep = false;
    for (QString line : config.split(u'\n')) {
        line = line.simplified();
        if (line.isEmpty() || line.startsWith(u'#')) continue;
        const QString first = line.section(u' ', 0, 0);
        if (first == QLatin1String("before-sleep")) {
            if (line.section(u' ', 1).contains(QLatin1String("lock"))) sleep = true;
        } else if (first == QLatin1String("timeout") && line.section(u' ', 2).contains(QLatin1String("lock"))) {
            bool ok = false;
            const int n = line.section(u' ', 1, 1).toInt(&ok);
            if (ok && n > 0 && (seconds < 0 || n < seconds)) seconds = n;
        }
    }
    if (onSleep) *onSleep = sleep;
    return seconds;
}

QString dnsOverTls(const QStringList &configs)
{
    QString value = QStringLiteral("no");
    for (const QString &conf : configs) {
        bool inResolve = false;
        for (QString line : conf.split(u'\n')) {
            line = line.trimmed();
            if (line.isEmpty() || line.startsWith(u'#') || line.startsWith(u';')) continue;
            if (line.startsWith(u'[')) { inResolve = line == QLatin1String("[Resolve]"); continue; }
            if (!inResolve || !line.startsWith(QLatin1String("DNSOverTLS"))) continue;
            const QString key = line.section(u'=', 0, 0).trimmed();
            if (key != QLatin1String("DNSOverTLS")) continue;
            const QString v = line.section(u'=', 1).trimmed().toLower();
            if (v.isEmpty() || v == QLatin1String("no") || v == QLatin1String("false") || v == QLatin1String("0") || v == QLatin1String("off"))
                value = QStringLiteral("no");
            else if (v == QLatin1String("yes") || v == QLatin1String("true") || v == QLatin1String("1") || v == QLatin1String("on"))
                value = QStringLiteral("yes");
            else if (v == QLatin1String("opportunistic"))
                value = v;
        }
    }
    return value;
}

QString lowestUsr(const QString &mountinfo)
{
    for (const QString &row : mountinfo.split(u'\n')) {
        const QStringList f = row.split(u' ');
        if (f.size() > 4 && f.at(4) == QLatin1String("/usr")) return f.at(2);
    }
    return {};
}

bool isSealed(const QString &root)
{
    // The seal: /usr is dm-verity's ("CRYPT-VERITY-…"), with its root hash from the signed start file
    const QString dev = lowestUsr(text(root + QStringLiteral("/proc/self/mountinfo"), 4 << 20));
    if (dev.isEmpty() || dev.startsWith(QLatin1String("0:"))) return false;
    const QString uuid = firstLine(root + QStringLiteral("/sys/dev/block/%1/dm/uuid").arg(dev));
    return uuid.startsWith(QLatin1String("CRYPT-VERITY-")) && text(root + QStringLiteral("/proc/cmdline"), 16384).contains(QLatin1String("usrhash="));
}

Facts readFiles(const QString &root)
{
    Facts f;
    f.apparmor = firstLine(root + QStringLiteral("/sys/module/apparmor/parameters/enabled")) == QLatin1String("Y");
    f.profiles = int(QDir(root + QStringLiteral("/etc/apparmor.d")).entryList({QStringLiteral("zirah.*")}, QDir::Files).size());

    f.disk = json(root + QStringLiteral("/run/zirah/disk.json"));
    if (f.disk.contains(QLatin1String("encrypted"))) f.encrypted = f.disk.value(QLatin1String("encrypted")).toBool() ? 1 : 0;

    const QString idle = root + QStringLiteral("/etc/xdg/swayidle/config");
    f.lockRead = QFileInfo::exists(idle);
    if (f.lockRead) f.lockSeconds = lockSeconds(text(idle), &f.lockOnSleep);

    f.dnsOverTls = dnsOverTls(resolvedConfigs(root));

    f.sealed = isSealed(root);

    f.dev = QFileInfo::exists(root + QStringLiteral("/home/dev"));
    f.onMac = QFileInfo::exists(root + QStringLiteral("/run/zirah-mac"));
    const QJsonObject host = json(root + QStringLiteral("/run/zirah-mac/host.json"));
    if (host.contains(QLatin1String("fileVault"))) f.macFileVault = host.value(QLatin1String("fileVault")).toBool() ? 1 : 0;
    return f;
}

QList<Row> rows(const Facts &f)
{
    QList<Row> out;
    const QString cp = QStringLiteral("cp:security");
    const QString open = Words::tr("Open Security Center");
    auto add = [&](const QString &key, const QString &name, const QString &tone, const QString &state, const QString &detail, int weight = 0,
                   const QString &button = QString()) {
        Row r{key, name, tone, state, detail, tone == QLatin1String("ok") || tone == QLatin1String("none") ? QString() : cp, button, weight};
        if (!r.action.isEmpty() && r.button.isEmpty()) r.button = open;
        out << r;
    };

    // ---- Firewall (nftables, kept by the security service) and the app firewall (OpenSnitch's engine)
    if (!f.service)
        add(QStringLiteral("firewall"), Words::tr("Firewall"), QStringLiteral("warn"), Words::tr("Not known"),
            Words::tr("Zirah’s security service isn’t answering, so the firewall can’t be read."), 80);
    else if (!f.firewall)
        add(QStringLiteral("firewall"), Words::tr("Firewall"), QStringLiteral("bad"), Words::tr("Off"),
            Words::tr("Its rules aren’t loaded, so connections from outside aren’t blocked."), 95);
    else if (!f.appFirewall)
        add(QStringLiteral("firewall"), Words::tr("Firewall"), QStringLiteral("warn"), Words::tr("On, partly"),
            Words::tr("Connections from outside are blocked, but apps go online without asking: the app firewall isn’t running."), 60);
    else
        add(QStringLiteral("firewall"), Words::tr("Firewall"), QStringLiteral("ok"), Words::tr("On"),
            Words::tr("Blocks what you didn’t start; apps ask before they go online"));

    // ---- Secure Boot
    if (f.onMac && f.secureBoot != 1)
        add(QStringLiteral("secureboot"), Words::tr("Secure Boot"), QStringLiteral("none"), Words::tr("Not on a Mac"),
            Words::tr("Apple’s virtual machines have none; Zirah for Mac checks Zirah’s signatures itself."));
    else if (f.secureBoot == 1)
        add(QStringLiteral("secureboot"), Words::tr("Secure Boot"), QStringLiteral("ok"), Words::tr("On"), Words::tr("Only Zirah’s signed start-up runs"));
    else if (f.secureBoot == 0)
        add(QStringLiteral("secureboot"), Words::tr("Secure Boot"), QStringLiteral("warn"), Words::tr("Off"),
            Words::tr("It’s off in the firmware settings, so a start-up that isn’t Zirah’s signed one could run."), 50);
    else
        add(QStringLiteral("secureboot"), Words::tr("Secure Boot"), QStringLiteral("none"), Words::tr("None here"),
            Words::tr("This computer’s firmware has no Secure Boot."));

    // ---- Disk encryption: how it unlocks, from zirah-disk-helper's note (as Security Center reads it)
    const QString enc = QStringLiteral("encryption"), encName = Words::tr("Disk encryption");
    if (f.encrypted == 1 && !f.disk.isEmpty()) {
        const auto b = [&f](const char *k) { return f.disk.value(QLatin1String(k)).toBool(); };
        const bool chip = b("chip"), pin = b("hasPin"), password = b("hasPassword"), keyMade = b("hasRecoveryKey");
        const bool chipFailed = chip && b("tpm") && b("chipFailed");
        const QString wait = chip ? f.disk.value(QLatin1String("sealWait")).toString() : QString();
        const bool unchecked = !chip && !password && f.disk.value(QLatin1String("emptyKeyKnown")).toBool(true) == false;
        if (!chip && !password && !unchecked)
            add(enc, encName, QStringLiteral("warn"), Words::tr("Opens without a password"),
                Words::tr("It’s encrypted, but it opens by itself, so anyone with this computer can read your files."), 75);
        else if (chipFailed)
            add(enc, encName, QStringLiteral("warn"), Words::tr("Set up the chip"),
                Words::tr("The chip didn’t unlock it at this start; the recovery key did. Security Center sets the chip up again."), 70);
        else if (wait == QLatin1String("sb-off"))
            add(enc, encName, QStringLiteral("warn"), Words::tr("Waiting"),
                Words::tr("Secure Boot is off, so the chip won’t unlock it by itself until Secure Boot is back on."), 65);
        else if (wait == QLatin1String("pin"))
            add(enc, encName, QStringLiteral("warn"), Words::tr("Set up the chip"),
                Words::tr("Secure Boot’s settings changed: set the chip up again with your PIN."), 65);
        else if (!keyMade)
            add(enc, encName, QStringLiteral("warn"), Words::tr("No recovery key"),
                Words::tr("It’s encrypted, but there’s no recovery key: if the chip or the password fails, your files stay locked."), 60);
        else if (unchecked)
            add(enc, encName, QStringLiteral("none"), Words::tr("Not checked"),
                Words::tr("Too little memory was free at start to check how it unlocks."));
        else
            add(enc, encName, QStringLiteral("ok"), Words::tr("On"),
                chip && pin ? Words::tr("The chip and your PIN unlock it, only for an untouched Zirah")
                : chip      ? Words::tr("The chip unlocks it only for an untouched Zirah")
                            : Words::tr("Your start-up password unlocks it"));
    } else if (f.encrypted == 1) {
        add(enc, encName, QStringLiteral("ok"), Words::tr("On"), Words::tr("Your files can’t be read if the disk is taken out"));
    } else if (f.onMac && f.macFileVault == 1) {
        add(enc, encName, QStringLiteral("ok"), Words::tr("FileVault"), Words::tr("Zirah’s disk is a file on your Mac, and FileVault locks the Mac’s disk"));
    } else if (f.onMac && f.macFileVault == 0) {
        add(enc, encName, QStringLiteral("warn"), Words::tr("Off"),
            Words::tr("Zirah’s disk is a file on your Mac. Turn on FileVault in the Mac’s System Settings › Privacy & Security to lock it."), 60);
    } else {
        add(enc, encName, QStringLiteral("none"), Words::tr("Off"), Words::tr("It comes when Zirah is installed on a disk."));
    }

    // ---- Screen lock
    if (!f.lockRead)
        add(QStringLiteral("lock"), Words::tr("Screen lock"), QStringLiteral("none"), Words::tr("Not known"), Words::tr("Its settings aren’t on this computer."));
    else if (f.lockSeconds > 0) {
        const int minutes = f.lockSeconds / 60;
        const QString after = f.lockSeconds == 60 ? Words::tr("After 1 minute")
                            : f.lockSeconds % 60 == 0 ? Words::tr("After %n minutes", nullptr, minutes)
                            : f.lockSeconds == 1 ? Words::tr("After 1 second") : Words::tr("After %n seconds", nullptr, f.lockSeconds);
        add(QStringLiteral("lock"), Words::tr("Screen lock"), QStringLiteral("ok"), after,
            f.lockOnSleep ? Words::tr("And before it sleeps, as when the lid closes") : Words::tr("But not before it goes to sleep"));
    }
    else
        add(QStringLiteral("lock"), Words::tr("Screen lock"), QStringLiteral("warn"), Words::tr("Never by itself"),
            Words::tr("The screen doesn’t lock when you step away; only Super+L locks it."), 45);

    // ---- USB guard
    if (f.usbGuard)
        add(QStringLiteral("usb"), Words::tr("USB guard"), QStringLiteral("ok"), Words::tr("Asks"),
            f.level == QLatin1String("strict") ? Words::tr("A new USB device can’t do anything until you say so")
                                               : Words::tr("A new USB keyboard or network adapter can’t type or connect until you say so"));
    else
        add(QStringLiteral("usb"), Words::tr("USB guard"), QStringLiteral("warn"), Words::tr("Off"),
            Words::tr("Any USB device works the moment it’s plugged in."), 40);

    // ---- App walls (AppArmor)
    if (f.apparmor && f.profiles > 0)
        add(QStringLiteral("walls"), Words::tr("App walls"), QStringLiteral("ok"), Words::tr("On"),
            Words::tr("AppArmor walls in %n of Zirah’s programs", nullptr, f.profiles));
    else if (f.apparmor)
        add(QStringLiteral("walls"), Words::tr("App walls"), QStringLiteral("warn"), Words::tr("Not set up"),
            Words::tr("AppArmor is on, but Zirah’s walls for its programs aren’t installed."), 40);
    else
        add(QStringLiteral("walls"), Words::tr("App walls"), QStringLiteral("warn"), Words::tr("Off"),
            Words::tr("AppArmor is off in this kernel, so apps aren’t walled in."), 45);

    // ---- Encrypted DNS
    if (f.dnsOverTls == QLatin1String("yes"))
        add(QStringLiteral("dns"), Words::tr("Encrypted DNS"), QStringLiteral("ok"), Words::tr("Always"), Words::tr("Names are looked up encrypted, or not at all"));
    else if (f.dnsOverTls == QLatin1String("opportunistic"))
        add(QStringLiteral("dns"), Words::tr("Encrypted DNS"), QStringLiteral("ok"), Words::tr("When possible"),
            Words::tr("Encrypted whenever the name server offers it; otherwise as before"));
    else
        add(QStringLiteral("dns"), Words::tr("Encrypted DNS"), QStringLiteral("warn"), Words::tr("Off"),
            Words::tr("Your internet provider can see which sites you visit."), 30);

    // ---- The seal
    if (f.sealed)
        add(QStringLiteral("sealed"), Words::tr("Sealed system"), QStringLiteral("ok"), Words::tr("Sealed"),
            Words::tr("The system is checked block by block against Zirah’s signature"));
    else
        add(QStringLiteral("sealed"), Words::tr("Sealed system"), QStringLiteral("none"), Words::tr("Not sealed"),
            f.dev ? Words::tr("A development build: its system can be changed.") : Words::tr("It comes with Zirah’s signed updates."));

    // ---- A development build: worth knowing, never counted
    if (f.dev)
        out << Row{QStringLiteral("dev"), Words::tr("Test build"), QStringLiteral("warn"), Words::tr("Test only"),
                   Words::tr("It has a “dev” account whose password is public: fine for trying Zirah, never for your own files."), {}, {}, 0};
    return out;
}

void count(const QList<Row> &rows, int *on, int *of)
{
    int n = 0, all = 0;
    for (const Row &r : rows) {
        if (r.tone == QLatin1String("none") || r.key == QLatin1String("dev")) continue;
        ++all;
        if (r.tone == QLatin1String("ok")) ++n;
    }
    if (on) *on = n;
    if (of) *of = all;
}

QVariantList findings(const QList<Row> &rows)
{
    QVariantList out;
    for (const Row &r : rows) {
        if (r.key == QLatin1String("dev") || (r.tone != QLatin1String("warn") && r.tone != QLatin1String("bad"))) continue;
        QString title;
        if (r.key == QLatin1String("firewall"))
            title = r.tone == QLatin1String("bad") ? Words::tr("The firewall is off")
                  : r.weight == 80             ? Words::tr("The security service isn’t answering")
                                               : Words::tr("Apps go online without asking");
        else if (r.key == QLatin1String("secureboot")) title = Words::tr("Secure Boot is off");
        else if (r.key == QLatin1String("encryption")) title = Words::tr("Disk encryption: %1").arg(inSentence(r.state));
        else if (r.key == QLatin1String("lock")) title = Words::tr("The screen never locks by itself");
        else if (r.key == QLatin1String("usb")) title = Words::tr("USB guard is off");
        else if (r.key == QLatin1String("walls")) title = Words::tr("Apps aren’t walled in");
        else if (r.key == QLatin1String("dns")) title = Words::tr("Names are looked up unencrypted");
        else title = r.name;
        QVariantMap f = doctor::finding(QStringLiteral("safety.") + r.key, QStringLiteral("safety"), r.tone, title, r.detail, r.weight,
                                        r.action.isEmpty() ? QVariantList() : QVariantList{doctor::action(r.action, r.button, true)});
        f.insert(QStringLiteral("short"), r.name + QStringLiteral(": ") + inSentence(r.state));
        out << f;
    }
    return out;
}

QVariantList fine(const QList<Row> &rows)
{
    QVariantList out;
    for (const Row &r : rows) {
        if (r.tone != QLatin1String("ok")) continue;
        QString line;
        if (r.key == QLatin1String("firewall")) line = Words::tr("Firewall on");
        else if (r.key == QLatin1String("secureboot")) line = Words::tr("Secure Boot on");
        else if (r.key == QLatin1String("encryption")) line = Words::tr("Disk encrypted");
        else if (r.key == QLatin1String("lock")) line = Words::tr("Screen locks %1").arg(inSentence(r.state));
        else if (r.key == QLatin1String("usb")) line = Words::tr("USB guard asks");
        else if (r.key == QLatin1String("walls")) line = Words::tr("App walls on");
        else if (r.key == QLatin1String("dns")) line = Words::tr("Encrypted DNS: %1").arg(inSentence(r.state));
        else if (r.key == QLatin1String("sealed")) line = Words::tr("System sealed");
        else continue;
        out << doctor::fine(QStringLiteral("safety"), line);
    }
    return out;
}

QVariantMap glance(const QList<Row> &rows)
{
    static const char *const shown[][2] = {{"firewall", QT_TRANSLATE_NOOP("DoctorSafety", "Firewall")},
                                           {"secureboot", QT_TRANSLATE_NOOP("DoctorSafety", "Secure Boot")},
                                           {"encryption", QT_TRANSLATE_NOOP("DoctorSafety", "Disk encrypted")},
                                           {"lock", QT_TRANSLATE_NOOP("DoctorSafety", "Screen lock")},
                                           {"usb", QT_TRANSLATE_NOOP("DoctorSafety", "USB guard")},
                                           {"dns", QT_TRANSLATE_NOOP("DoctorSafety", "Encrypted DNS")}};
    QVariantList items;
    QList<Row> shownRows;
    for (const auto &s : shown) {
        for (const Row &r : rows) {
            if (r.key != QLatin1String(s[0])) continue;
            items << QVariantMap{{QStringLiteral("name"), Words::tr(s[1])}, {QStringLiteral("tone"), r.tone}};
            shownRows << r;
        }
    }
    QString tone = QStringLiteral("ok");
    for (const Row &r : rows) {
        if (r.key == QLatin1String("dev")) continue;
        if (r.tone == QLatin1String("bad")) tone = r.tone;
        else if (r.tone == QLatin1String("warn") && tone == QLatin1String("ok")) tone = r.tone;
    }
    // The card's foot counts the dots it shows (the page counts every row)
    int on = 0, of = 0;
    count(shownRows, &on, &of);
    const QString toneText = tone == QLatin1String("bad") ? Words::tr("Do it today") : tone == QLatin1String("warn") ? Words::tr("Worth a look") : Words::tr("Fine", "result");
    return {{QStringLiteral("tone"), tone}, {QStringLiteral("toneText"), toneText},
            {QStringLiteral("foot"), Words::tr("%1 of %2 on").arg(on).arg(of)}, {QStringLiteral("items"), items},
            {QStringLiteral("on"), on}, {QStringLiteral("of"), of}};
}

QVariantList toList(const QList<Row> &rows)
{
    QVariantList out;
    for (const Row &r : rows)
        out << QVariantMap{{QStringLiteral("key"), r.key}, {QStringLiteral("name"), r.name}, {QStringLiteral("tone"), r.tone},
                           {QStringLiteral("state"), r.state}, {QStringLiteral("detail"), r.detail}, {QStringLiteral("action"), r.action},
                           {QStringLiteral("button"), r.button}};
    return out;
}
}
