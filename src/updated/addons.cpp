// zirah-updated: system add-ons (see updated.h and docs/design.md, "System
// add-ons"). An add-on is a signed systemd-sysext image built for exactly
// one Zirah version (scripts/build-addon.sh). What Zirah knows about each
// one comes from /usr/share/zirah/addons/NAME.conf; installed ones live in
// /var/lib/zirah/addons/NAME/NAME_<version>.raw, one image per version
// (the running one, the one before it for going back, the next one once
// downloaded), written by systemd-sysupdate --component=addon-NAME. At each
// start /usr/lib/zirah/zirah-addons-link links the running version's
// image into /run/extensions and says what it did in
// /run/zirah/addons-boot.json; systemd-sysext merges it only if it's signed
// by Zirah. This file reads all of that into one state per add-on, and
// keeps installed add-ons in step with updates.
#include "updated.h"
#include "powerstate.h"
#include "usrsets.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QSysInfo>
#include <QVersionNumber>

#include <algorithm>
#include <memory>

#include <sys/stat.h>
#include <unistd.h>

namespace {
const QString kAddons = QStringLiteral("/var/lib/zirah/addons");
const QString kCatalog = QStringLiteral("/usr/share/zirah/addons");
const QString kBootState = QStringLiteral("/run/zirah/addons-boot.json");
const QString kRunState = QStringLiteral("/run/zirah/addons.json");
// NVIDIA's list of cards for the driver (supported-gpus.json, reduced by
// scripts/build-addon.sh): {"10de:2786": ["NVIDIA GeForce RTX 4070", "open"]},
// with a third word, "laptop-closed", for the Turing cards (see cardKind),
// from the channel's addon-*.json (the newest one read) or a merged add-on
const QString kGpus = QStringLiteral("/var/lib/zirah-updated/addon-gpus.json");
const QRegularExpression kName(QStringLiteral("^[a-z0-9-]+$"));
constexpr int kAddonTries = 3;   // as /usr/lib/zirah/zirah-addons-link

qint64 nowSecs() { return QDateTime::currentSecsSinceEpoch(); }
int vcmp2(const QString &a, const QString &b)
{
    return QVersionNumber::compare(QVersionNumber::fromString(a), QVersionNumber::fromString(b));
}
QString archName()
{
    const QString a = QSysInfo::currentCpuArchitecture();
    if (a == QLatin1String("x86_64")) return QStringLiteral("x86-64");
    return a;   // arm64
}
QString addonDir(const QString &name) { return kAddons + QLatin1Char('/') + name; }
QString imagePath(const QString &name, const QString &version) { return addonDir(name) + QStringLiteral("/%1_%2.raw").arg(name, version); }
QString readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString();
}
QString runQuiet(const QString &program, const QStringList &args)
{
    QProcess p;
    p.start(program, args);
    if (!p.waitForFinished(10000)) {
        p.kill();
        p.waitForFinished(1000);
    }
    return QString::fromUtf8(p.readAllStandardOutput());
}
qint64 bootTime()
{
    const double up = readAll(QStringLiteral("/proc/uptime")).section(QLatin1Char(' '), 0, 0).toDouble();
    return nowSecs() - qint64(up);
}
// The devices an add-on is for: "pci:VVVV:CC" (vendor, start of the class)
struct Device {
    QString slot, driver, id;   // id: "10de:2786"
};
QList<Device> devicesFor(const QString &spec)
{
    QList<Device> out;
    const QStringList f = spec.split(QLatin1Char(':'));
    if (f.size() < 2 || f[0] != QLatin1String("pci")) return out;
    const QString vendor = f[1].toLower(), cls = f.size() > 2 ? f[2].toLower() : QString();
    // TESTS ONLY: ZIRAH_ADDONS_TEST_PCI=10de:1e84 pretends this computer has
    // that card (in slot 0000:01:00.0, with no driver), for checking which
    // add-on a card gets on a machine without one (set in a drop-in for
    // zirah-updated.service, never in an image)
    const QString fake = qEnvironmentVariable("ZIRAH_ADDONS_TEST_PCI").toLower();
    if (!fake.isEmpty()) {
        if (fake.startsWith(vendor + QLatin1Char(':'))) out << Device{QStringLiteral("0000:01:00.0"), QString(), fake};
        return out;
    }
    for (const QFileInfo &fi : QDir(QStringLiteral("/sys/bus/pci/devices")).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        const QString v = readAll(fi.filePath() + QStringLiteral("/vendor")).remove(QStringLiteral("0x")).toLower();
        const QString c = readAll(fi.filePath() + QStringLiteral("/class")).remove(QStringLiteral("0x")).toLower().rightJustified(6, QLatin1Char('0'));
        if (v != vendor || !c.startsWith(cls)) continue;
        const QString dev = readAll(fi.filePath() + QStringLiteral("/device")).remove(QStringLiteral("0x")).toLower();
        out << Device{fi.fileName(), QFileInfo(QFile::symLinkTarget(fi.filePath() + QStringLiteral("/driver"))).fileName(), v + QLatin1Char(':') + dev};
    }
    return out;
}
// Which of NVIDIA's two add-ons a card gets, from its line in the list: "open"
// or "closed". A laptop's Turing card (GTX 16, RTX 20) gets the closed
// modules, though the open ones drive it as well: only with those can it
// switch itself off while nothing uses it, which is hours of battery.
// (The user's "pick by card", 3 Dec 2026; for laptops since 18 Dec 2026.)
QString cardKind(const QJsonArray &card)
{
    if (card.at(2).toString() == QLatin1String("laptop-closed") && zirah::power::read().hasBattery) return QStringLiteral("closed");
    return card.at(1).toString();
}
// A catalog entry's Restart= units: services only ("cups.service"), nothing
// that could be taken for an option
QJsonArray restartUnits(const QString &value)
{
    static const QRegularExpression kUnit(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9@._-]*\\.service$"));
    QJsonArray out;
    for (const QString &u : value.split(QLatin1Char(' '), Qt::SkipEmptyParts))
        if (kUnit.match(u).hasMatch()) out.append(u);
    return out;
}
}   // namespace

// ---- What there is ------------------------------------------------------------

QJsonArray Updates::addonCatalog() const
{
    QJsonArray out;
    const QString arch = archName();
    for (const QFileInfo &fi : QDir(kCatalog).entryInfoList({QStringLiteral("*.conf")}, QDir::Files, QDir::Name)) {
        const QString name = fi.completeBaseName();
        if (!kName.match(name).hasMatch()) continue;
        QSettings ini(fi.filePath(), QSettings::IniFormat);
        ini.beginGroup(QStringLiteral("Addon"));
        const QStringList arches = ini.value(QStringLiteral("Architectures")).toString().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (!arches.isEmpty() && !arches.contains(arch)) continue;
        auto yes = [&](const char *k) { return ini.value(QLatin1String(k)).toString().toLower() == QLatin1String("yes"); };
        // QSettings reads a value with a comma as a list ("…modules, for cards
        // before Turing"): put it back together
        auto text = [&](const char *k, const QString &fallback = QString()) {
            const QVariant v = ini.value(QLatin1String(k), fallback);
            return v.typeId() == QMetaType::QStringList ? v.toStringList().join(QStringLiteral(", ")) : v.toString();
        };
        out.append(QJsonObject{{"name", name},
                               {"title", text("Title", name)},
                               {"variant", text("Variant")},
                               {"cards", ini.value(QStringLiteral("Cards")).toString()},
                               {"conflicts", QJsonArray::fromStringList(ini.value(QStringLiteral("Conflicts")).toString().split(QLatin1Char(' '), Qt::SkipEmptyParts))},
                               {"description", text("Description")},
                               {"kind", ini.value(QStringLiteral("Kind"), QStringLiteral("other")).toString()},
                               {"devices", ini.value(QStringLiteral("Devices")).toString()},
                               {"module", ini.value(QStringLiteral("Module")).toString()},
                               {"driver", ini.value(QStringLiteral("Driver")).toString()},
                               {"nonfree", yes("NonFree")},
                               {"hidden", yes("Hidden")},
                               // Joins the running system once downloaded (no restart): Lockers' "vm"
                               {"live", yes("Live")},
                               // Services that read what it brings only when they start, started
                               // again once it has joined the running system (Printer drivers: CUPS)
                               {"restart", restartUnits(ini.value(QStringLiteral("Restart")).toString())},
                               // Its FxIcon id (Software's list): drivers unless it says
                               {"icon", ini.value(QStringLiteral("Icon"), QStringLiteral("drivers")).toString()}});
    }
    return out;
}

QStringList Updates::installedAddons() const
{
    QStringList out;
    for (const QString &d : QDir(kAddons).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
        if (kName.match(d).hasMatch()) out << d;
    return out;
}

bool Updates::addonHas(const QString &name, const QString &version) const
{
    return !version.isEmpty() && QFileInfo(imagePath(name, version)).isFile();
}

QStringList Updates::heldVersions() const
{
    return m_state.value(QLatin1String("held")).toObject().keys();
}

// One add-on's state, from the catalog entry, its folder, this start's link
// step, the merged /usr and the hardware. state is one of:
//   none       not installed
//   installing downloading for the running version (progress)
//   ready      installed for this version; comes in at the next restart
//   on         merged into /usr (and, for a graphics add-on, driving its card)
//   waiting    installed, but there's no image for the running version yet
//              (it went in without it: a security fix); it comes when published
//   bad        it didn't load this time (reason, detail)
//   removing   removed, still merged until the restart
QJsonObject Updates::addonState(const QJsonObject &entry) const
{
    const QString name = entry.value(QLatin1String("name")).toString();
    QJsonObject o = entry;
    o.remove(QStringLiteral("devices"));
    if (o.value(QLatin1String("icon")).toString().isEmpty()) o[QStringLiteral("icon")] = QStringLiteral("drivers");
    o[QStringLiteral("home")] = QStringLiteral("addon");

    const bool installed = QFileInfo(addonDir(name)).isDir();
    QJsonArray versions;
    qint64 size = 0;
    if (installed) {
        static const QRegularExpression re(QStringLiteral("^[a-z0-9-]+_([0-9][0-9.]*)\\.raw$"));
        QStringList vs;
        QSet<quint64> seen;   // (an unchanged add-on's versions share one file)
        for (const QFileInfo &fi : QDir(addonDir(name)).entryInfoList({name + QStringLiteral("_*.raw")}, QDir::Files)) {
            const auto m = re.match(fi.fileName());
            if (!m.hasMatch()) continue;
            vs << m.captured(1);
            struct stat st {};
            if (::stat(QFile::encodeName(fi.filePath()).constData(), &st) == 0 && seen.contains(quint64(st.st_ino))) continue;
            seen.insert(quint64(st.st_ino));
            size += fi.size();
        }
        std::sort(vs.begin(), vs.end(), [](const QString &a, const QString &b) { return vcmp2(a, b) < 0; });
        versions = QJsonArray::fromStringList(vs);
    }
    o[QStringLiteral("installed")] = installed;
    o[QStringLiteral("versions")] = versions;
    o[QStringLiteral("size")] = double(size);
    o[QStringLiteral("forCurrent")] = addonHas(name, m_current);
    // What the channel has (addon-NAME_<version>.json, read at each check):
    // for the running version, and for each newer one it was asked about
    const QJsonObject info = m_state.value(QLatin1String("addonInfo")).toObject().value(name).toObject();
    const QJsonObject mine = info.value(m_current).toObject();
    o[QStringLiteral("published")] = !mine.isEmpty();
    // Why not (yet): asking, unreachable, or none (not in the channel)
    if (mine.isEmpty() && !m_infoWhy.isEmpty()) o[QStringLiteral("offer")] = m_infoWhy;
    if (!mine.isEmpty()) {
        o[QStringLiteral("downloadSize")] = mine.value(QLatin1String("size")).toDouble();
        o[QStringLiteral("installedSize")] = mine.value(QLatin1String("installedSize")).toDouble();
        if (mine.contains(QLatin1String("driver"))) o[QStringLiteral("driver")] = mine.value(QLatin1String("driver")).toString();
    }
    QJsonArray publishedFor;
    for (auto it = info.begin(); it != info.end(); ++it) publishedFor.append(it.key());
    o[QStringLiteral("publishedFor")] = publishedFor;
    o[QStringLiteral("current")] = m_current;

    // This start: linked? merged?
    const QJsonObject boot = QJsonDocument::fromJson(readAll(kBootState).toUtf8()).object().value(QLatin1String("addons")).toObject().value(name).toObject();
    const bool linked = boot.value(QLatin1String("linked")).toBool();
    const QString why = boot.value(QLatin1String("why")).toString();
    const bool merged = QFileInfo::exists(QStringLiteral("/usr/lib/extension-release.d/extension-release.") + name);
    o[QStringLiteral("linked")] = linked;
    o[QStringLiteral("merged")] = merged;
    o[QStringLiteral("tries")] = boot.value(QLatin1String("tries")).toInt();
    if (merged) o[QStringLiteral("since")] = double(bootTime());

    // The hardware it's for
    const QString spec = entry.value(QLatin1String("devices")).toString();
    const QString module = entry.value(QLatin1String("module")).toString();
    const QList<Device> devs = spec.isEmpty() ? QList<Device>() : devicesFor(spec);
    bool bound = false;
    QJsonArray devList;
    // Which of the add-on's group the card is in (NVIDIA's list): suits is
    // yes (this add-on is the one for the card), no (the other one is, or no
    // add-on: a card for an older driver), or unknown (no list yet)
    const QString cards = entry.value(QLatin1String("cards")).toString();
    const QJsonObject gpus = gpuList();
    QString suits = cards.isEmpty() ? QStringLiteral("yes") : QStringLiteral("unknown");
    for (const Device &d : devs) {
        const QJsonArray g = gpus.value(d.id).toArray();
        devList.append(QJsonObject{{"slot", d.slot}, {"driver", d.driver}, {"id", d.id}, {"name", g.at(0).toString()},
                                   {"cards", g.isEmpty() ? QJsonValue(gpus.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(QStringLiteral("none"))) : QJsonValue(cardKind(g))}});
        // The other add-on is the one for a laptop's battery (Control Panel › Drivers offers to swap them)
        if (!cards.isEmpty() && !g.isEmpty() && g.at(1).toString() == cards && cardKind(g) != cards) o[QStringLiteral("sleeps")] = false;
        if (!module.isEmpty() && d.driver == module) bound = true;
        if (!g.isEmpty() && !o.contains(QLatin1String("deviceName"))) o[QStringLiteral("deviceName")] = g.at(0).toString();
        if (!cards.isEmpty() && !gpus.isEmpty())
            suits = g.isEmpty() ? QStringLiteral("no") : cardKind(g) == cards ? QStringLiteral("yes") : QStringLiteral("no");
    }
    o[QStringLiteral("devices")] = devList;
    o[QStringLiteral("deviceFound")] = !devs.isEmpty();
    o[QStringLiteral("driverInUse")] = bound;
    if (!devs.isEmpty()) o[QStringLiteral("suits")] = suits;
    if (!devs.isEmpty() && !gpus.isEmpty() && gpus.value(devs.first().id).toArray().isEmpty())
        o[QStringLiteral("cardUnsupported")] = true;   // a card for an older (legacy) driver

    // An update waiting for it
    const QJsonObject heldMap = m_state.value(QLatin1String("held")).toObject();
    for (auto it = heldMap.begin(); it != heldMap.end(); ++it)
        if (it.value().toObject().value(QLatin1String("addons")).toArray().contains(name)) o[QStringLiteral("holding")] = it.key();

    QString state, reason, detail;
    if (!installed) {
        state = merged ? QStringLiteral("removing") : QStringLiteral("none");
    } else if ((addonBusy() && m_addonJob.name == name && m_addonJob.version == m_current)
               || std::any_of(m_addonJobs.begin(), m_addonJobs.end(), [&](const AddonJob &j) { return j.name == name && j.version == m_current; })) {
        state = QStringLiteral("installing");
        o[QStringLiteral("progress")] = addonBusy() && m_addonJob.name == name ? int(m_addonProgress) : 0;
    } else if (!addonHas(name, m_current)) {
        state = merged ? QStringLiteral("on") : QStringLiteral("waiting");
    } else if (!linked && merged && entry.value(QLatin1String("live")).toBool()) {
        state = QStringLiteral("on");   // joined the running system after it started (Live=yes)
    } else if (!linked) {
        if (why.startsWith(QLatin1String("held:"))) {
            state = QStringLiteral("bad");
            o[QStringLiteral("heldOut")] = true;   // only "Try again" brings it back
            reason = tr("It was left out after %1 starts in a row that didn't reach the desktop.").arg(kAddonTries);
        } else if (why.startsWith(QLatin1String("signature:"))) {
            // zirah-addons-link checked its signature before systemd-sysext saw it
            state = QStringLiteral("bad");
            reason = why == QLatin1String("signature:mismatched") ? tr("Its signature doesn’t belong to it, so it wasn’t used.")
                   : tr("It isn’t signed by Zirah, so it wasn’t used.");
            detail = QStringLiteral("zirah-addons-link: %1").arg(why.mid(10));
        } else if (why == QLatin1String("safe-graphics")) {
            state = QStringLiteral("bad");
            reason = tr("Zirah was started with safe graphics, so the add-on was left out this time.");
        } else {
            state = QStringLiteral("ready");   // installed since this start
        }
    } else if (!merged) {
        state = QStringLiteral("bad");
        const QString key = name + QStringLiteral("/sysext");
        if (!m_addonLog.contains(key)) {
            const QStringList lines = runQuiet(QStringLiteral("journalctl"), {QStringLiteral("-b"), QStringLiteral("-u"), QStringLiteral("systemd-sysext.service"),
                                                                               QStringLiteral("-o"), QStringLiteral("cat"), QStringLiteral("--no-pager"), QStringLiteral("-n"), QStringLiteral("40")})
                                          .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            QString found;
            for (const QString &l : lines)
                if (l.contains(name) || l.contains(QLatin1String("erity")) || l.contains(QLatin1String("signature")) || l.contains(QLatin1String("compatible")))
                    found = l.trimmed();
            m_addonLog.insert(key, found);
        }
        detail = m_addonLog.value(key);
        reason = detail.contains(QLatin1String("erity")) || detail.contains(QLatin1String("ignature")) || detail.contains(QLatin1String("policy"))
                     ? tr("Its signature isn’t Zirah’s, so it wasn’t used.")
                 : detail.contains(QLatin1String("compatible")) || detail.contains(QLatin1String("release"))
                     ? tr("It was made for another version of Zirah.")
                     : tr("The system didn’t take it at start-up.");
    } else if (!devs.isEmpty() && !module.isEmpty() && !bound) {
        state = QStringLiteral("bad");
        const QString key = name + QStringLiteral("/kernel");
        if (!m_addonLog.contains(key)) {
            const QStringList lines = runQuiet(QStringLiteral("journalctl"), {QStringLiteral("-k"), QStringLiteral("-b"), QStringLiteral("-o"), QStringLiteral("cat"),
                                                                               QStringLiteral("--no-pager"), QStringLiteral("-n"), QStringLiteral("2000")})
                                          .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            QString found;
            for (const QString &l : lines) {
                const QString low = l.toLower();
                if ((low.contains(module) || low.contains(QLatin1String("nvrm")))
                    && (low.contains(QLatin1String("fail")) || low.contains(QLatin1String("error")) || low.contains(QLatin1String("reject"))
                        || low.contains(QLatin1String("not available")) || low.contains(QLatin1String("unsupported"))))
                    found = l.trimmed();
            }
            m_addonLog.insert(key, found);
        }
        detail = m_addonLog.value(key);
        const QString low = detail.toLower();
        reason = low.contains(QLatin1String("key")) ? tr("Its kernel part isn’t signed with a key this computer trusts.")
               : low.contains(QLatin1String("firmware")) ? tr("The card’s firmware didn’t load.")
               : low.contains(QLatin1String("unsupported")) || low.contains(QLatin1String("not supported")) ? tr("This driver doesn’t support this card.")
               : tr("The driver stopped while the computer was starting.");
        if (detail.isEmpty()) detail = tr("No message from the driver.");
    } else {
        state = QStringLiteral("on");
    }
    o[QStringLiteral("state")] = state;
    if (!reason.isEmpty()) o[QStringLiteral("reason")] = reason;
    if (!detail.isEmpty()) o[QStringLiteral("detail")] = detail;
    if (m_addonErrors.contains(name)) o[QStringLiteral("error")] = m_addonErrors.value(name);
    if (addonBusy() && m_addonJob.name == name) o[QStringLiteral("job")] = QJsonObject{{"version", m_addonJob.version}, {"progress", int(m_addonProgress)}};
    for (const AddonJob &j : m_addonJobs)
        if (j.name == name && !o.contains(QLatin1String("job")))
            o[QStringLiteral("job")] = QJsonObject{{"version", j.version}, {"progress", 0}, {"behind", m_phase == QLatin1String("downloading")}};
    return o;
}

QString Updates::Addons()
{
    // An add-on fetched on first use (Live=yes: Lockers' "vm") shows its
    // size before it's installed: the channel's details for the running
    // version, read now rather than at the next check. The same for a card an
    // add-on is for, and no list of cards yet.
    bool want = false;
    const QJsonObject info = m_state.value(QLatin1String("addonInfo")).toObject();
    for (const QJsonValue &v : addonCatalog()) {
        const QJsonObject e = v.toObject();
        want = want || (e.value(QLatin1String("live")).toBool() && !info.value(e.value(QLatin1String("name")).toString()).toObject().contains(m_current));
    }
    if (!want && gpuList().isEmpty()) {
        for (const QJsonValue &v : addonCatalog()) {
            const QString spec = v.toObject().value(QLatin1String("devices")).toString();
            want = want || (!spec.isEmpty() && !devicesFor(spec).isEmpty());
        }
    }
    if (want) wantAddonInfo();
    QJsonArray out;
    QSet<QString> seen;
    for (const QJsonValue &v : addonCatalog()) {
        const QJsonObject e = v.toObject();
        const QString name = e.value(QLatin1String("name")).toString();
        seen.insert(name);
        const QJsonObject s = addonState(e);
        // Test and other hidden add-ons only once they're on this computer
        if (e.value(QLatin1String("hidden")).toBool() && !s.value(QLatin1String("installed")).toBool() && !s.value(QLatin1String("merged")).toBool()) continue;
        out.append(s);
    }
    // An add-on this version doesn't know (a newer version's): shown by its name
    for (const QString &name : installedAddons())
        if (!seen.contains(name)) out.append(addonState(QJsonObject{{"name", name}, {"title", name}, {"kind", "other"}}));
    const QByteArray json = QJsonDocument(out).toJson(QJsonDocument::Compact);
    // The same for whoever reads files (Control Panel › Software, reports)
    QDir().mkpath(QFileInfo(kRunState).path());
    QSaveFile f(kRunState);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(json);
        f.commit();
    }
    return QString::fromUtf8(json);
}

QString Updates::AddonsNamed(const QStringList &names)
{
    QSet<QString> wanted;
    for (int i = 0; i < names.size() && i < 64; ++i) wanted.insert(names.at(i));
    bool want = false;
    const QJsonObject info = m_state.value(QLatin1String("addonInfo")).toObject();
    QJsonArray out;
    for (const QJsonValue &v : addonCatalog()) {
        const QJsonObject e = v.toObject();
        const QString name = e.value(QLatin1String("name")).toString();
        if (!wanted.contains(name)) continue;
        // (its size comes from the channel's details for the running version)
        want = want || (e.value(QLatin1String("live")).toBool() && !info.value(name).toObject().contains(m_current));
        out.append(addonState(e));
    }
    if (want) wantAddonInfo();
    return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
}

// Asks the channel what it has in add-ons for the running version, and again
// when that didn't work: the desktop asks at sign-in, and a laptop's Wi-Fi is
// often not connected yet then. (Asked once per run before 0.9.5: "Get
// Tailscale" stayed grey until the next check, up to a day.)
void Updates::wantAddonInfo()
{
    if (m_infoWhy == QLatin1String("asking") || m_infoWhy == QLatin1String("none")) return;
    const qint64 ms = QDateTime::currentMSecsSinceEpoch();
    if (m_infoAsked != 0 && ms - m_infoAsked >= 0 && ms - m_infoAsked < 5000) return;   // (a window that looks every few seconds)
    m_infoAsked = ms;
    m_infoWhy = QStringLiteral("asking");
    QTimer::singleShot(0, this, [this] {
        QStringList names;
        for (const QJsonValue &v : addonCatalog())
            names << QStringLiteral("addon-%1_%2.json").arg(v.toObject().value(QLatin1String("name")).toString(), m_current);
        const QString version = m_current;
        auto left = std::make_shared<int>(int(names.size()));   // (each name is told once, when the list itself came)
        auto cut = std::make_shared<bool>(false);
        auto ended = [this, left, cut] {
            if (--*left > 0) return;
            if (!*cut) {
                m_infoTries = 0;
                m_infoRetry.stop();
                m_infoWhy = QStringLiteral("none");   // (for the ones the list doesn't have)
            } else {
                static const int kWait[] = {10, 20, 60, 5 * 60, 15 * 60};
                m_infoWhy = QStringLiteral("unreachable");
                m_infoRetry.start(kWait[std::min(m_infoTries++, 4)] * 1000);
            }
            emit Changed();
        };
        fetchListed(names, [this, version, ended](const QString &file, const QByteArray &body) {
            storeAddonInfo(version, file, body);
            ended();
        }, [left, cut, ended](const QString &why) {
            if (why != QLatin1String("unlisted")) *cut = true;
            if (why != QLatin1String("unlisted") && why != QLatin1String("mismatch")) *left = 1;   // (no list: told once for all)
            ended();
        });
    });
}

QJsonObject Updates::gpuList() const
{
    QJsonObject o = QJsonDocument::fromJson(readAll(kGpus).toUtf8()).object();
    if (!o.isEmpty()) return o;
    // A merged NVIDIA add-on carries the list it was built with
    for (const QFileInfo &fi : QDir(QStringLiteral("/usr/share/zirah/addons")).entryInfoList({QStringLiteral("*-gpus.json")}, QDir::Files)) {
        o = QJsonDocument::fromJson(readAll(fi.filePath()).toUtf8()).object();
        if (!o.isEmpty()) return o;
    }
    return {};
}

// ---- Updates come with their add-ons --------------------------------------------

void Updates::afterDownload(const QString &version)
{
    QStringList missing;
    for (const QString &name : installedAddons())
        if (!addonHas(name, version)) missing << name;
    if (missing.isEmpty()) return;
    holdVersion(version, missing);
    for (const QString &name : missing) queueAddon(name, version, false);
}

void Updates::holdVersion(const QString &version, const QStringList &names)
{
    rescan();
    if (const Entry *e = entryFor(version); e && e->left != 0) {
        // No tries: systemd-boot doesn't start it, the start-up screen and
        // wentBack() know it's held, not failed (state.json "held")
        if (!renameEntry(*e, 0, 0)) qWarning("zirah-updated: couldn't hold %s", qPrintable(version));
    }
    QJsonObject heldMap = m_state.value(QLatin1String("held")).toObject();
    QJsonObject h = heldMap.value(version).toObject();
    if (!h.contains(QLatin1String("since"))) h[QStringLiteral("since")] = double(nowSecs());
    h[QStringLiteral("addons")] = QJsonArray::fromStringList(names);
    heldMap[version] = h;
    m_state[QStringLiteral("held")] = heldMap;
    save();
    rescan();
    qInfo("zirah-updated: Zirah %s waits for its add-ons: %s", qPrintable(version), qPrintable(names.join(QLatin1String(", "))));
    emit Changed();
}

void Updates::releaseHold(const QString &version)
{
    rescan();
    if (const Entry *e = entryFor(version); e && e->left == 0) renameEntry(*e, 3, 0);
    QJsonObject heldMap = m_state.value(QLatin1String("held")).toObject();
    heldMap.remove(version);
    m_state[QStringLiteral("held")] = heldMap;
    QJsonObject rs = m_state.value(QLatin1String("readySince")).toObject();
    rs[version] = double(nowSecs());
    m_state[QStringLiteral("readySince")] = rs;
    save();
    rescan();
    qInfo("zirah-updated: Zirah %s has its add-ons; it takes over at the next restart", qPrintable(version));
    emit Changed();
}

void Updates::reconsiderHolds()
{
    const QJsonObject heldMap = m_state.value(QLatin1String("held")).toObject();
    if (heldMap.isEmpty()) return;
    const QStringList installed = installedAddons();
    QJsonObject keep;
    QStringList release;
    for (auto it = heldMap.begin(); it != heldMap.end(); ++it) {
        const QString v = it.key();
        // Its start file is gone (a newer download took its place, or it was skipped)
        if (!entryFor(v) || vcmp2(v, m_current) <= 0) continue;
        QStringList missing;
        for (const QJsonValue &n : it.value().toObject().value(QLatin1String("addons")).toArray())
            if (installed.contains(n.toString()) && !addonHas(n.toString(), v)) missing << n.toString();
        if (missing.isEmpty()) {
            release << v;
            keep[v] = it.value();
            continue;
        }
        QJsonObject h = it.value().toObject();
        h[QStringLiteral("addons")] = QJsonArray::fromStringList(missing);
        keep[v] = h;
    }
    m_state[QStringLiteral("held")] = keep;
    save();
    for (const QString &v : release) releaseHold(v);
}

void Updates::retryAddons()
{
    if (waitOnMetered() && metered() == QLatin1String("yes")) return;
    const QJsonObject heldMap = m_state.value(QLatin1String("held")).toObject();
    for (auto it = heldMap.begin(); it != heldMap.end(); ++it)
        for (const QJsonValue &n : it.value().toObject().value(QLatin1String("addons")).toArray())
            if (!addonHas(n.toString(), it.key())) queueAddon(n.toString(), it.key(), false);
    // Installed, but nothing for the running version yet (it went in without)
    for (const QString &name : installedAddons())
        if (!addonHas(name, m_current)) queueAddon(name, m_current, false);
}

// ---- Downloading add-ons (systemd-sysupdate, component addon-NAME) -------------

void Updates::queueAddon(const QString &name, const QString &version, bool install)
{
    if (addonBusy() && m_addonJob.name == name && m_addonJob.version == version) return;
    for (AddonJob &j : m_addonJobs)
        if (j.name == name && j.version == version) {
            j.install = j.install || install;
            return;
        }
    m_addonJobs.append(AddonJob{name, version, install});
    QTimer::singleShot(0, this, [this] { runAddonJobs(); });
}

void Updates::runAddonJobs()
{
    // One at a time, and not while Zirah itself downloads: that waits while
    // one the person asked for comes
    if (addonBusy() || m_addonJobs.isEmpty()) return;
    if (m_phase == QLatin1String("downloading") && !stepAside()) return;
    m_addonJob = m_addonJobs.takeFirst();
    m_addonProgress = 0;
    const AddonJob job = m_addonJob;
    QDir().mkpath(addonDir(job.name));
    // Published with no files of its own for that version (carried over from
    // an earlier one, smaller.cpp): its addon-NAME_<version>.json says whose
    // files are its own, so that first, if it isn't here yet. And the
    // channel's list itself: it's only kept while this service runs, so after
    // a start it isn't here until the next check, up to a day later (0.9.4
    // said "no add-on for Zirah 0.9.4 yet" to everything asked for then).
    const QString json = QStringLiteral("addon-%1_%2.json").arg(job.name, job.version);
    if (!job.infoTried
        && (job.install || m_sums.isEmpty()
            || (addonImage(job.name, job.version) == job.version && m_sums.contains(json)
                && !m_sums.contains(QStringLiteral("addon-%1_%2.raw.xz").arg(job.name, job.version))
                && !m_sums.contains(QStringLiteral("addon-%1_%2.raw").arg(job.name, job.version))))) {
        m_addonInfoWait = true;
        auto once = std::make_shared<bool>(false);
        auto after = [this, once, job](const QString &why) {
            if (*once) return;
            *once = true;
            m_addonInfoWait = false;
            if (!QFileInfo(addonDir(job.name)).isDir()) {   // removed meanwhile
                addonJobDone(job, 1, QString(), false);
                return;
            }
            if (m_sums.isEmpty()) {
                // No list, so nothing to check a download with
                addonJobDone(job, 1, why == QLatin1String("gpg") || why == QLatin1String("mldsa") ? QStringLiteral("DOWNLOAD INVALID")
                                                                                                  : QStringLiteral("Connection refused"), false);
                return;
            }
            AddonJob again = job;
            again.infoTried = true;
            m_addonJobs.prepend(again);
            runAddonJobs();
        };
        const QString version = job.version;
        fetchListed({json}, [this, version, after](const QString &file, const QByteArray &body) {
            storeAddonInfo(version, file, body);
            after({});
        }, after);
        emit Changed();
        return;
    }
    // Unchanged since a version here: a second name for the same file
    if (linkCarriedAddon()) return;
    // Smaller updates: from the add-on's earlier version here, only the pieces
    // that changed (smaller.cpp); the whole add-on otherwise
    if (startAddonPieces(job.name, job.version)) {
        emit Changed();
        return;
    }
    addonWhole();
}

void Updates::runAddonSysupdate(const AddonJob &job)
{
    const QString component = QStringLiteral("--component=addon-") + job.name;
    // Is it published for that version? (sysupdate lists what the server has)
    m_addonProc = new QProcess(this);
    setSysupdate(m_addonProc, {component, QStringLiteral("--json=short"), QStringLiteral("--no-pager"), QStringLiteral("list")});
    emit Changed();
    connect(m_addonProc, &QProcess::finished, this, [this, job, component](int code, QProcess::ExitStatus st) {
        QProcess *p = m_addonProc;
        p->deleteLater();
        const QString err = QString::fromUtf8(p->readAllStandardError());
        if (st != QProcess::NormalExit || code != 0) {
            m_addonProc = nullptr;
            addonJobDone(job, code ? code : 1, err, false);
            return;
        }
        QStringList all;
        for (const QJsonValue &v : QJsonDocument::fromJson(p->readAllStandardOutput()).object().value(QLatin1String("all")).toArray()) all << v.toString();
        if (!all.contains(job.version)) {
            m_addonProc = nullptr;
            addonJobDone(job, 1, QString(), true);
            return;
        }
        m_addonProc = new QProcess(this);
        setSysupdate(m_addonProc, {component, QStringLiteral("--no-pager"), QStringLiteral("update"), job.version});
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("NOTIFY_SOCKET"), QStringLiteral("/run/zirah-updated/notify"));
        m_addonProc->setProcessEnvironment(env);
        connect(m_addonProc, &QProcess::finished, this, [this, job](int code2, QProcess::ExitStatus st2) {
            QProcess *p2 = m_addonProc;
            p2->deleteLater();
            m_addonProc = nullptr;
            addonJobDone(job, st2 == QProcess::NormalExit ? code2 : -1, QString::fromUtf8(p2->readAllStandardError()), false);
        });
        m_addonProc->start();
    });
    m_addonProc->start();
}

void Updates::addonJobDone(const AddonJob &job, int code, const QString &err, bool unavailable)
{
    const bool removed = !QFileInfo(addonDir(job.name)).isDir();
    if (!removed && code == 0 && addonHas(job.name, job.version)) {
        m_addonErrors.remove(job.name);
        m_addonRetries = 0;
        qInfo("zirah-updated: add-on %s for Zirah %s is here", qPrintable(job.name), qPrintable(job.version));
        bool live = false;
        for (const QJsonValue &v : addonCatalog())
            if (v.toObject().value(QLatin1String("name")).toString() == job.name) live = v.toObject().value(QLatin1String("live")).toBool();
        if (job.install && job.version == m_current)
            addHistory(m_current, QStringLiteral("addon"), live ? tr("Added %1.").arg(job.name) : tr("Added %1; it comes in at the next restart.").arg(job.name));
        save();
        if (live && job.version == m_current) mergeLive(job.name);
        pruneAddonImages(job.name);
    } else if (!removed) {
        QString why;
        // (a version that's been overtaken: its add-ons leave the channel with it)
        const QString newer = !ready().isEmpty() ? ready() : available();
        if (unavailable && job.version == m_current && !newer.isEmpty())
            why = tr("It isn’t offered for Zirah %1 any more. Update to Zirah %2, then get it.").arg(job.version, newer);
        else if (unavailable)
            why = tr("There’s no add-on for Zirah %1 yet. Zirah checks every day.").arg(job.version);
        // (sysupdate's log always names SHA256SUMS and gpg: downloadTrouble())
        else if (const QString trouble = downloadTrouble(err); trouble == QLatin1String("unreachable"))
            why = job.install && job.version == m_current ? tr("Zirah couldn’t reach its update server. Try again once this computer is online.")
                                                          : tr("Zirah couldn’t reach its update server. It tries again later.");
        else if (trouble == QLatin1String("brokeOff"))
            // One the person asked for is undone below (Install again); the
            // others come again by themselves (m_addonRetry, then each check)
            why = job.install && job.version == m_current ? tr("The download broke off. Try again.")
                                                          : tr("The download broke off; Zirah tries again later.");
        else if (trouble == QLatin1String("invalid"))
            why = tr("The download didn’t match what Zirah signed, so it wasn’t used.");
        else if (trouble == QLatin1String("space"))
            why = tr("There isn’t enough room on the disk.");
        else
            why = tr("Downloading it stopped: %1").arg(err.trimmed().section(QLatin1Char('\n'), -1));
        qWarning("zirah-updated: add-on %s for %s: %s %s", qPrintable(job.name), qPrintable(job.version), qPrintable(why), qPrintable(err.right(1500)));
        // An add-on that isn't published yet for a version is waiting for it
        // (a held update, or Drivers' "simple graphics" card), not something
        // that went wrong; only an install the person asked for says so
        if (!(unavailable && !job.install)) m_addonErrors[job.name] = why;
        // Broken off, or the server out of reach: the add-ons still missing
        // are asked for again in 1, 5 and 15 minutes, carrying on from what
        // came (fetch.h, the pieces' folder); after that with each check
        if (!unavailable && m_addonRetries < 3 && !m_addonRetry.isActive()) {
            const QString trouble = downloadTrouble(err);
            static const int kWaitSeconds[] = {60, 5 * 60, 15 * 60};
            if (trouble == QLatin1String("brokeOff") || trouble == QLatin1String("unreachable")) m_addonRetry.start(kWaitSeconds[m_addonRetries++] * 1000);
        }
        // Asked for and nothing came: as if never installed (no empty folder
        // that would look installed)
        if (job.install && job.version == m_current && QDir(addonDir(job.name)).entryList({job.name + QStringLiteral("_*.raw")}, QDir::Files).isEmpty())
            QDir(addonDir(job.name)).removeRecursively();
    }
    reconsiderHolds();
    emit Changed();
    afterAddons();
}

// Zirah's own download waits while the add-ons the person asked for come
// (pieces that came are kept: it carries on from there). Not once the new
// version is being written, which takes a minute or two: they wait for that.
bool Updates::stepAside()
{
    if (!m_pieced || m_proc || m_pc.step == QLatin1String("writing")) return false;
    const auto asked = [](const AddonJob &j) { return j.install; };
    if (std::none_of(m_addonJobs.cbegin(), m_addonJobs.cend(), asked)) return false;
    std::stable_partition(m_addonJobs.begin(), m_addonJobs.end(), asked);
    const QString version = m_downloading;
    qInfo("zirah-updated: Zirah %s waits while %s comes", qPrintable(version), qPrintable(m_addonJobs.first().name));
    pauseDownload();
    m_aside = version;
    return true;
}

// The next add-on, or what waited for them
void Updates::afterAddons()
{
    if (!m_addonJobs.isEmpty()) {
        runAddonJobs();
        return;
    }
    const QString version = m_aside;
    m_aside.clear();
    if (!version.isEmpty() && available() == version && m_phase == QLatin1String("idle") && ready().isEmpty()) startDownload(version);
    else maybeAutoDownload();
}

// The services that were running when the set of add-ons changed see the old
// one (usrsets.h): it's lifted off /usr in each of their mount namespaces, and
// the new one is there. What they have open stays open.
static void showNewSet()
{
    const auto nsOf = [](const QString &pid, const char *kind) {
        char to[64];
        const ssize_t n = ::readlink(QStringLiteral("/proc/%1/ns/%2").arg(pid, QLatin1String(kind)).toLocal8Bit().constData(), to, sizeof to);
        return n > 0 ? QByteArray(to, n) : QByteArray();
    };
    const QByteArray users = nsOf(QStringLiteral("1"), "user");
    QSet<QByteArray> seen{nsOf(QStringLiteral("1"), "mnt"), QByteArray()};
    for (const QString &pid : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (pid.at(0) < QLatin1Char('1') || pid.at(0) > QLatin1Char('9')) continue;
        const QByteArray ns = nsOf(pid, "mnt");
        if (seen.contains(ns)) continue;
        seen.insert(ns);
        if (nsOf(pid, "user") != users) continue;   // (a box's or a browser's own walls: not Zirah's to change)
        for (int i = 0; i < 8; ++i) {
            QFile mounts(QStringLiteral("/proc/%1/mountinfo").arg(pid));
            if (!mounts.open(QIODevice::ReadOnly) || !usrsets::overtaken(mounts.readAll())) break;
            QProcess lift;
            lift.start(QStringLiteral("/usr/bin/nsenter"), {QStringLiteral("--target"), pid, QStringLiteral("--mount"), QStringLiteral("--"),
                                                           QStringLiteral("/usr/bin/umount"), QStringLiteral("--lazy"), QStringLiteral("/usr")});
            if (!lift.waitForFinished(5000) || lift.exitCode() != 0) {
                qWarning("zirah-updated: process %s keeps the add-ons it started with: %s", qPrintable(pid), lift.readAllStandardError().trimmed().constData());
                break;
            }
        }
    }
}

// An add-on that joins the running system at once (Live=yes): its signature
// checked and linked into /run/extensions by zirah-addons-link, then
// systemd-sysext merges it (systemd does the mount, in the system's own
// mount namespace; this service has one of its own). Already merged add-ons
// stay as they are: refresh merges the same set again plus this one.
void Updates::mergeLive(const QString &name)
{
    auto *link = new QProcess(this);
    connect(link, &QProcess::finished, this, [this, link, name](int code, QProcess::ExitStatus st) {
        link->deleteLater();
        if (st != QProcess::NormalExit || code != 0) {
            m_addonErrors[name] = tr("It’s downloaded, but couldn’t join the system now: %1 It comes in at the next restart.")
                                      .arg(QString::fromUtf8(link->readAllStandardError()).trimmed().section(QLatin1Char('\n'), -1));
            emit Changed();
            return;
        }
        auto *merge = new QProcess(this);
        connect(merge, &QProcess::finished, this, [this, merge, name](int code2, QProcess::ExitStatus st2) {
            merge->deleteLater();
            if (st2 != QProcess::NormalExit || code2 != 0) {
                m_addonErrors[name] = tr("It’s downloaded, but couldn’t join the system now. It comes in at the next restart.");
                qWarning("zirah-updated: merging %s now: %s", qPrintable(name), merge->readAllStandardError().constData());
            } else {
                showNewSet();
                m_addonErrors.remove(name);
                qInfo("zirah-updated: add-on %s joined the running system", qPrintable(name));
                // Its services read it only when they start: started again, if running
                // (a stopped one starts with it anyway); not waited for
                QStringList units;
                for (const QJsonValue &e : addonCatalog())
                    if (e.toObject().value(QLatin1String("name")).toString() == name)
                        for (const QJsonValue &u : e.toObject().value(QLatin1String("restart")).toArray()) units << u.toString();
                if (!units.isEmpty()) {
                    auto *again = new QProcess(this);
                    connect(again, &QProcess::finished, again, &QObject::deleteLater);
                    again->start(QStringLiteral("systemctl"), QStringList{QStringLiteral("try-restart"), QStringLiteral("--no-block")} + units);
                    qInfo("zirah-updated: %s started again for %s", qPrintable(units.join(u' ')), qPrintable(name));
                }
            }
            emit Changed();
        });
        // reload-or-restart: refresh when it's running, else start (refresh)
        merge->start(QStringLiteral("systemctl"), {QStringLiteral("reload-or-restart"), QStringLiteral("systemd-sysext.service")});
    });
    link->start(QStringLiteral("/usr/lib/zirah/zirah-addons-link"), {name});
}

// ---- What the person asks -----------------------------------------------------------

void Updates::InstallAddon(const QString &name)
{
    authorize(QStringLiteral("org.zirah.updates.addons"), [this, name] {
        bool known = false;
        for (const QJsonValue &v : addonCatalog()) known = known || v.toObject().value(QLatin1String("name")).toString() == name;
        if (!kName.match(name).hasMatch() || !known) return tr("Zirah has no add-on called “%1” for this computer.").arg(name);
        if (addonHas(name, m_current) && QFileInfo(addonDir(name)).isDir()) return QString();
        // The add-on it replaces (NVIDIA's open and closed modules): gone at
        // the next restart, as with Remove
        for (const QJsonValue &v : addonCatalog()) {
            const QJsonObject e = v.toObject();
            if (e.value(QLatin1String("name")).toString() != name) continue;
            for (const QJsonValue &c : e.value(QLatin1String("conflicts")).toArray()) {
                const QString other = c.toString();
                if (!kName.match(other).hasMatch() || !QFileInfo(addonDir(other)).isDir()) continue;
                for (int i = m_addonJobs.size() - 1; i >= 0; --i)
                    if (m_addonJobs[i].name == other) m_addonJobs.removeAt(i);
                if (m_addonJob.name == other) {
                    if (m_addonProc) m_addonProc->terminate();
                    else if (addonBusy()) stopAddonPieces();
                }
                QDir(addonDir(other)).removeRecursively();
                addHistory(m_current, QStringLiteral("addon-removed"), tr("Replaced %1 with %2; at the next restart.").arg(other, name));
            }
        }
        if (!QDir().mkpath(addonDir(name))) return tr("The add-on’s folder couldn’t be made.");
        QFile::setPermissions(addonDir(name), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadGroup | QFile::ExeGroup
                                                  | QFile::ReadOther | QFile::ExeOther);
        m_addonErrors.remove(name);
        queueAddon(name, m_current, true);
        // A version that's ready waits for it too, so the next restart
        // doesn't leave the add-on behind
        rescan();
        if (const QString rd = ready(); !rd.isEmpty() && !addonHas(name, rd)) {
            holdVersion(rd, {name});
            queueAddon(name, rd, false);
        }
        for (const QString &hv : heldVersions())
            if (!addonHas(name, hv)) queueAddon(name, hv, false);
        reconsiderHolds();
        emit Changed();
        return QString();
    });
}

void Updates::RemoveAddon(const QString &name)
{
    authorize(QStringLiteral("org.zirah.updates.addons"), [this, name] {
        if (!kName.match(name).hasMatch() || !QFileInfo(addonDir(name)).isDir()) return tr("That add-on isn’t installed.");
        for (int i = m_addonJobs.size() - 1; i >= 0; --i)
            if (m_addonJobs[i].name == name) m_addonJobs.removeAt(i);
        if (m_addonJob.name == name) {
            if (m_addonProc) m_addonProc->terminate();
            else if (addonBusy()) stopAddonPieces();
        }
        // Every version's image; the one merged now stays in use (its loop
        // device keeps it) until the restart, which no longer links it
        if (!QDir(addonDir(name)).removeRecursively()) return tr("The add-on couldn’t be removed.");
        m_addonErrors.remove(name);
        addHistory(m_current, QStringLiteral("addon-removed"), tr("Removed %1; it goes at the next restart.").arg(name));
        save();
        reconsiderHolds();
        emit Changed();
        return QString();
    });
}

void Updates::RetryAddon(const QString &name)
{
    authorize(QStringLiteral("org.zirah.updates.addons-retry"), [this, name] {
        if (!kName.match(name).hasMatch() || !QFileInfo(addonDir(name)).isDir()) return tr("That add-on isn’t installed.");
        QFile::remove(addonDir(name) + QStringLiteral("/.held"));
        QSaveFile f(addonDir(name) + QStringLiteral("/.tries"));
        if (f.open(QIODevice::WriteOnly)) {
            f.write("0\n");
            f.commit();
        }
        m_addonErrors.remove(name);
        emit Changed();
        return QString();
    });
}

void Updates::UpdateWithoutAddons(const QString &version)
{
    authorize(QStringLiteral("org.zirah.updates.restart"), [this, version] {
        const QJsonObject heldMap = m_state.value(QLatin1String("held")).toObject();
        if (!heldMap.contains(version)) return tr("Zirah %1 isn’t waiting for add-ons.").arg(version);
        // Only a security fix goes in without its add-ons (the user's decision)
        if (!m_state.value(QLatin1String("info")).toObject().value(version).toObject().value(QLatin1String("security")).toBool())
            return tr("Zirah %1 waits for its add-ons; only a security fix goes in without them.").arg(version);
        const QJsonArray names = heldMap.value(version).toObject().value(QLatin1String("addons")).toArray();
        QJsonObject without = m_state.value(QLatin1String("withoutAddons")).toObject();
        without[version] = names;
        m_state[QStringLiteral("withoutAddons")] = without;
        addHistory(version, QStringLiteral("without-addons"), tr("Went in without its add-ons, with simple graphics until they’re ready."));
        releaseHold(version);
        rescan();
        if (ready() != version) return tr("Zirah %1 couldn’t be made ready.").arg(version);
        reboot(version);
        return QString();
    });
}
