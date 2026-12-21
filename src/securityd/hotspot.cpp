// SPDX-License-Identifier: GPL-3.0-or-later
#include "hotspot.h"

#include <algorithm>
#include "netfilter.h"
#include "tools.h"

#include <QDir>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QThread>

namespace {
const QString kIwd = QStringLiteral("net.connman.iwd");
const QString kApDir = QStringLiteral("/var/lib/iwd/ap");
const QString kNetwork = QStringLiteral("/run/systemd/network/70-zirah-hotspot.network");
const QString kForward = QStringLiteral("/proc/sys/net/ipv4/ip_forward");
const QString kSubnet = QStringLiteral("10.42.0.");

// Words for passwords that are easy to read out: four of them and a number
// (about 41 bits; the hotspot turns itself off when nobody uses it)
const char *const kWords[] = {
    "acorn", "amber", "anchor", "apple", "arrow", "aspen", "atlas", "autumn", "badge", "bagel", "bamboo", "banjo", "barley", "basil",
    "beach", "beacon", "berry", "birch", "biscuit", "blossom", "bonnet", "branch", "brick", "bridge", "brook", "bubble", "bucket",
    "button", "cabin", "cactus", "camel", "candle", "canoe", "canvas", "carrot", "castle", "cedar", "cello", "cherry", "chess",
    "cider", "cinema", "circus", "clover", "cobalt", "cocoa", "comet", "copper", "coral", "cotton", "cougar", "crane", "crayon",
    "cricket", "crystal", "cupcake", "daisy", "delta", "denim", "desert", "diamond", "dolphin", "dragon", "drum", "dune", "eagle",
    "easel", "ember", "emerald", "falcon", "feather", "fern", "fiddle", "fig", "flannel", "flint", "forest", "fossil", "fox",
    "garden", "garnet", "ginger", "glacier", "globe", "granite", "grape", "gravel", "guitar", "hammock", "harbor", "harp", "hazel",
    "heron", "hickory", "honey", "horizon", "iris", "island", "ivory", "jacket", "jade", "jasmine", "jelly", "jigsaw", "juniper",
    "kayak", "kettle", "kiwi", "koala", "ladder", "lagoon", "lantern", "lemon", "lentil", "lilac", "linen", "lizard", "llama",
    "lotus", "magnet", "mango", "maple", "marble", "meadow", "melon", "meteor", "mint", "mitten", "monsoon", "moose", "mosaic",
    "muffin", "nectar", "nickel", "nutmeg", "oasis", "ocean", "olive", "onion", "opal", "orbit", "orchid", "otter", "owl",
    "paddle", "panda", "papaya", "parrot", "pastel", "peach", "pebble", "pepper", "piano", "pickle", "pigeon", "pine", "pixel",
    "planet", "plum", "pocket", "polar", "pony", "poppy", "prairie", "pretzel", "puffin", "pumpkin", "quartz", "quill", "rabbit",
    "radar", "radish", "raven", "reef", "ribbon", "river", "robin", "rocket", "rose", "ruby", "saddle", "saffron", "salmon",
    "sapphire", "satin", "scarf", "sesame", "shadow", "shell", "sierra", "silver", "sketch", "sled", "sonnet", "sparrow", "spruce",
    "squash", "stone", "straw", "sugar", "summit", "sunset", "swan", "tango", "teapot", "thistle", "thunder", "tidal", "tiger",
    "timber", "toffee", "topaz", "tulip", "tundra", "turnip", "velvet", "violet", "volcano", "wafer", "walnut", "walrus", "willow",
    "window", "winter", "wren", "yarrow", "yogurt", "zebra", "zephyr", "basin", "bluff", "cove", "creek", "fjord", "grove", "knoll",
    "marsh", "mesa", "pond", "ridge", "shore", "valley", "lagoon", "atoll", "canyon", "gully", "plateau", "steppe", "tarn"};

QJsonObject busJson(const QStringList &args, int ms = 5000)
{
    const tools::Ran r = tools::run(QStringLiteral("busctl"), QStringList{QStringLiteral("--system"), QStringLiteral("--json=short")} + args, {}, ms);
    return r.ok ? QJsonDocument::fromJson(r.out).object() : QJsonObject();
}

QJsonValue prop(const QJsonObject &iface, const char *name) { return iface.value(QLatin1String(name)).toObject().value(QLatin1String("data")); }

QString defaultIface()
{
    const QByteArray route = tools::readFile(QStringLiteral("/proc/net/route"));
    for (const QByteArray &line : route.split('\n').mid(1)) {
        const QList<QByteArray> w = line.simplified().split(' ');
        if (w.size() > 2 && w[1] == "00000000") return QString::fromLatin1(w[0]);
    }
    return {};
}

QString driverOf(const QString &iface)
{
    return QFileInfo(QFile::symLinkTarget(QStringLiteral("/sys/class/net/%1/device/driver").arg(iface))).fileName();
}

bool usbTether(const QString &iface)
{
    static const QStringList drivers = {QStringLiteral("rndis_host"), QStringLiteral("cdc_ether"), QStringLiteral("cdc_ncm"),
                                        QStringLiteral("ipheth"), QStringLiteral("cdc_mbim"), QStringLiteral("qmi_wwan")};
    return drivers.contains(driverOf(iface));
}

// MAC as text, from networkd's JSON (a list of bytes, padded to 16; the
// first `length` count) or text already
QString macText(const QJsonValue &v, int length = -1)
{
    if (v.isString()) return v.toString().toLower();
    QStringList parts;
    for (const QJsonValue &b : v.toArray()) {
        if (length >= 0 && parts.size() >= length) break;
        parts << QStringLiteral("%1").arg(b.toInt(), 2, 16, QLatin1Char('0'));
    }
    return parts.join(u':');
}

QString ipText(const QJsonValue &v)
{
    if (v.isString()) return v.toString();
    QStringList parts;
    for (const QJsonValue &b : v.toArray()) parts << QString::number(b.toInt());
    return parts.join(u'.');
}
}   // namespace

Hotspot::Hotspot(QObject *parent) : QObject(parent) {}

void Hotspot::load(const QJsonObject &s)
{
    m_ssid = s.value(QLatin1String("ssid")).toString();
    m_password = s.value(QLatin1String("password")).toString();
    m_band = s.value(QLatin1String("band")).toString(QStringLiteral("2.4"));
    m_reach = s.value(QLatin1String("reach")).toString(QStringLiteral("internet"));
    m_meteredHint = s.value(QLatin1String("meteredHint")).toString(QStringLiteral("auto"));
    m_idleMinutes = s.value(QLatin1String("idleMinutes")).toInt(10);
    m_battery = s.value(QLatin1String("batteryPercent")).toInt(30);
    m_noteOnJoin = s.value(QLatin1String("noteOnJoin")).toBool(false);
    m_blocked.clear();
    for (const QJsonValue &v : s.value(QLatin1String("blocked")).toArray()) m_blocked << v.toString();
    for (const QJsonValue &v : s.value(QLatin1String("seen")).toArray()) m_seenEver.insert(v.toString());
    if (m_ssid.isEmpty()) {
        // A name from the computer's: "Alex's laptop" stays the person's to choose
        QString host = tools::readLine(QStringLiteral("/etc/hostname"));
        m_ssid = host.isEmpty() ? QStringLiteral("Zirah hotspot") : host.left(28);
    }
    if (m_password.size() < 8) m_password = newPassword();
}

QJsonObject Hotspot::saved() const
{
    QJsonArray seen;
    for (const QString &m : m_seenEver) seen << m;
    return QJsonObject{{"ssid", m_ssid}, {"password", m_password}, {"band", m_band}, {"reach", m_reach}, {"meteredHint", m_meteredHint},
                       {"idleMinutes", m_idleMinutes}, {"batteryPercent", m_battery}, {"noteOnJoin", m_noteOnJoin},
                       {"blocked", QJsonArray::fromStringList(m_blocked)}, {"seen", seen}};
}

void Hotspot::start()
{
    // A hotspot doesn't outlive the security service (or a restart)
    if (QFile::exists(kNetwork)) {
        QFile::remove(kNetwork);
        tools::run(QStringLiteral("/usr/bin/networkctl"), {QStringLiteral("reload")});
    }
    for (const Card &c : cards())
        if (!c.station && !c.device.isEmpty())
            tools::run(QStringLiteral("busctl"), {QStringLiteral("--system"), QStringLiteral("set-property"), kIwd, c.device,
                                                  QStringLiteral("net.connman.iwd.Device"), QStringLiteral("Mode"), QStringLiteral("s"), QStringLiteral("station")});
    setSets();
}

void Hotspot::stop()
{
    if (m_on) turnOff(QStringLiteral("stopping"));
}

QString Hotspot::newPassword() const
{
    const int n = int(sizeof(kWords) / sizeof(kWords[0]));
    auto *g = QRandomGenerator::system();
    return QStringLiteral("%1-%2-%3-%4").arg(QString::fromLatin1(kWords[g->bounded(n)]), QString::fromLatin1(kWords[g->bounded(n)]))
        .arg(g->bounded(10, 100)).arg(QString::fromLatin1(kWords[g->bounded(n)]));
}

QList<Hotspot::Card> Hotspot::cards() const
{
    QList<Card> out;
    const QJsonObject objects = busJson({QStringLiteral("call"), kIwd, QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                                         QStringLiteral("GetManagedObjects")}).value(QLatin1String("data")).toArray().first().toObject();
    QHash<QString, QPair<QString, bool>> adapters;   // path → name, can be a hotspot
    for (auto it = objects.begin(); it != objects.end(); ++it) {
        const QJsonObject a = it.value().toObject().value(QLatin1String("net.connman.iwd.Adapter")).toObject();
        if (a.isEmpty()) continue;
        QStringList modes;
        for (const QJsonValue &m : prop(a, "SupportedModes").toArray()) modes << m.toString();
        QString model = prop(a, "Model").toString();
        const QString vendor = prop(a, "Vendor").toString();
        if (!vendor.isEmpty() && !model.contains(vendor.section(u' ', 0, 0))) model = vendor.section(u' ', 0, 1) + u' ' + model;
        adapters.insert(it.key(), {model.trimmed(), modes.contains(QLatin1String("ap"))});
    }
    for (auto it = objects.begin(); it != objects.end(); ++it) {
        const QJsonObject ifaces = it.value().toObject();
        const QJsonObject d = ifaces.value(QLatin1String("net.connman.iwd.Device")).toObject();
        if (d.isEmpty()) continue;
        Card c;
        c.device = it.key();
        c.iface = prop(d, "Name").toString();
        c.adapter = prop(d, "Adapter").toString();
        c.model = adapters.value(c.adapter).first;
        c.ap = adapters.value(c.adapter).second;
        c.station = prop(d, "Mode").toString() == QLatin1String("station");
        out << c;
    }
    return out;
}

QJsonObject Hotspot::uplink() const
{
    const QString iface = defaultIface();
    if (iface.isEmpty() || (m_on && iface == m_iface)) return QJsonObject{{"iface", ""}, {"kind", "none"}};
    const bool wifi = QFileInfo::exists(QStringLiteral("/sys/class/net/%1/wireless").arg(iface));
    const QString kind = usbTether(iface) ? QStringLiteral("usb") : wifi ? QStringLiteral("wifi") : QStringLiteral("wired");
    const int speed = tools::readLine(QStringLiteral("/sys/class/net/%1/speed").arg(iface)).toInt();
    return QJsonObject{{"iface", iface}, {"kind", kind}, {"speed", speed > 0 ? speed : 0},
                       {"name", kind == QLatin1String("usb") ? tr("A phone on a USB cable") : kind == QLatin1String("wifi") ? tr("Wi-Fi") : tr("Wired")}};
}

QJsonObject Hotspot::status() const
{
    const QList<Card> all = cards();
    const QJsonObject up = uplink();
    // The card for the hotspot: one that can be a hotspot and isn't the way online
    const Card *card = nullptr;
    for (const Card &c : all)
        if (c.ap && c.iface != up.value(QLatin1String("iface")).toString()) { card = &c; break; }
    const Card *anyAp = nullptr;
    for (const Card &c : all) if (c.ap) { anyAp = &c; break; }
    QString why;
    if (all.isEmpty()) why = QStringLiteral("no-wifi");
    else if (!anyAp) why = QStringLiteral("no-ap");
    else if (up.value(QLatin1String("kind")).toString() == QLatin1String("none")) why = QStringLiteral("offline");
    else if (!card) why = QStringLiteral("only-wifi");
    QJsonArray devices;
    for (const Device &d : m_devices) {
        devices << QJsonObject{{"mac", d.mac}, {"ip", d.ip}, {"name", d.name}, {"since", d.since}, {"bytes", m_ipBytes.value(d.ip)},
                               {"blocked", m_blocked.contains(d.mac)}};
    }
    const QString regdom = tools::readLine(QStringLiteral("/sys/module/cfg80211/parameters/ieee80211_regdom"));
    return QJsonObject{{"on", m_on}, {"ssid", m_ssid}, {"password", m_password}, {"band", m_band}, {"reach", m_reach},
                       {"meteredHint", m_meteredHint}, {"metered", m_on && m_metered}, {"idleMinutes", m_idleMinutes}, {"batteryPercent", m_battery},
                       {"noteOnJoin", m_noteOnJoin}, {"since", m_since}, {"aloneSince", m_alone}, {"channel", m_channel}, {"fellBack", m_fellBack},
                       {"iface", m_on ? m_iface : (card ? card->iface : QString())}, {"card", card ? card->model : (anyAp ? anyAp->model : (all.isEmpty() ? QString() : all.first().model))},
                       {"canStart", m_on || why.isEmpty()}, {"why", why}, {"uplink", up}, {"country", regdom == QLatin1String("00") ? QString() : regdom},
                       {"devices", devices}, {"blocked", QJsonArray::fromStringList(m_blocked)},
                       {"shared", m_on ? qMax<qint64>(0, tools::ifaceBytes(m_iface).first + tools::ifaceBytes(m_iface).second - m_bytesAtStart) : 0},
                       {"hist", m_hist}, {"error", m_error}};
}

void Hotspot::writeNetwork(bool metered)
{
    QByteArray n = "# Zirah hotspot (zirah-securityd)\n[Match]\nName=" + m_iface.toLatin1() + "\nWLANInterfaceType=ap\n\n"
                   "[Link]\nRequiredForOnline=no\n\n[Network]\nAddress=10.42.0.1/24\nDHCPServer=yes\nIPMasquerade=ipv4\nIPv4Forwarding=yes\n"
                   "IPv6AcceptRA=no\nLinkLocalAddressing=no\nConfigureWithoutCarrier=yes\n\n[DHCPServer]\nPoolOffset=10\nPoolSize=200\nEmitDNS=yes\n";
    if (metered) n += "SendOption=43:string:ANDROID_METERED\n";
    tools::writeFile(kNetwork, n, 0644);
    tools::run(QStringLiteral("/usr/bin/networkctl"), {QStringLiteral("reload")});
}

void Hotspot::setSets()
{
    QByteArray script = "flush set inet zirah hotspot_if\nflush set inet zirah hotspot_open_if\nflush set inet zirah hotspot_blocked\n";
    if (m_on) {
        script += "add element inet zirah hotspot_if { \"" + m_iface.toLatin1() + "\" }\n";
        if (m_reach == QLatin1String("all")) script += "add element inet zirah hotspot_open_if { \"" + m_iface.toLatin1() + "\" }\n";
    }
    if (!m_blocked.isEmpty()) script += "add element inet zirah hotspot_blocked { " + m_blocked.join(QStringLiteral(", ")).toLatin1() + " }\n";
    const tools::Ran r = tools::run(QStringLiteral("/usr/sbin/nft"), {QStringLiteral("-f"), QStringLiteral("-")}, script);
    if (!r.ok) qWarning("zirah-securityd: hotspot firewall: %s", r.err.constData());
}

QString Hotspot::turnOn()
{
    if (m_on) return {};
    const QJsonObject st = status();
    const QString why = st.value(QLatin1String("why")).toString();
    if (why == QLatin1String("no-wifi")) return tr("This computer has no Wi-Fi card.");
    if (why == QLatin1String("no-ap")) return tr("This Wi-Fi card (%1) can’t be a hotspot.").arg(st.value(QLatin1String("card")).toString());
    if (why == QLatin1String("offline")) return tr("This computer isn’t online, so there’s nothing to share.");
    if (why == QLatin1String("only-wifi")) return tr("This computer is online only through its Wi-Fi card, which can’t be a hotspot at the same time.");
    const QString iface = st.value(QLatin1String("iface")).toString();
    const Card *card = nullptr;
    const QList<Card> all = cards();
    for (const Card &c : all) if (c.iface == iface) { card = &c; break; }
    if (!card) return tr("The Wi-Fi card went away.");
    m_iface = iface;
    m_device = card->device;
    m_uplinkIface = st.value(QLatin1String("uplink")).toObject().value(QLatin1String("iface")).toString();
    m_error.clear();
    m_fellBack = false;
    // Addresses and sharing first, so the card is ready the moment it's a hotspot
    m_on = true;
    // (forwarding as it was before networkd's sharing turns it on)
    m_forwardWas = tools::readLine(kForward) == QLatin1String("1");
    writeNetwork(m_meteredHint == QLatin1String("on") || (m_meteredHint == QLatin1String("auto") && m_metered));
    setSets();
    tools::writeFile(kForward, "1\n", 0644);
    tools::run(QStringLiteral("busctl"), {QStringLiteral("--system"), QStringLiteral("set-property"), kIwd, m_device,
                                          QStringLiteral("net.connman.iwd.Device"), QStringLiteral("Mode"), QStringLiteral("s"), QStringLiteral("ap")});
    // The profile: name, password, channel (iwd reads /var/lib/iwd/ap/NAME.ap)
    QDir().mkpath(kApDir);
    auto startOn = [this](int channel) {
        QByteArray profile = "[General]\n";
        if (channel > 0) profile += "Channel=" + QByteArray::number(channel) + "\n";
        profile += "\n[Security]\nPassphrase=" + m_password.toUtf8() + "\n";
        tools::writeFile(kApDir + u'/' + m_ssid + QStringLiteral(".ap"), profile, 0600);
        tools::Ran r;
        for (int i = 0; i < 10; ++i) {   // the AccessPoint interface appears once the mode has changed
            r = tools::run(QStringLiteral("busctl"), {QStringLiteral("--system"), QStringLiteral("--timeout=20"), QStringLiteral("call"), kIwd, m_device,
                                                      QStringLiteral("net.connman.iwd.AccessPoint"), QStringLiteral("StartProfile"), QStringLiteral("s"), m_ssid}, {}, 25000);
            if (r.ok || !r.err.contains("Unknown")) break;
            QThread::msleep(300);
        }
        return r;
    };
    m_channel = m_band == QLatin1String("5") ? 36 : 6;
    tools::Ran r = startOn(m_channel);
    if (!r.ok && m_band == QLatin1String("5")) {
        // 5 GHz not allowed here (country, card): 2.4 GHz, and say so
        m_fellBack = true;
        m_channel = 6;
        r = startOn(m_channel);
    }
    QFile::remove(kApDir + u'/' + m_ssid + QStringLiteral(".ap"));   // the password isn't left lying there
    if (!r.ok) {
        const QString err = QString::fromUtf8(r.err).trimmed();
        turnOff(QStringLiteral("failed"));
        m_error = tr("The hotspot didn’t start: %1").arg(err.isEmpty() ? tr("iwd said no") : err);
        emit changed();
        return m_error;
    }
    m_since = m_alone = tools::now();
    m_devices.clear();
    m_ipBytes.clear();
    m_flowBytes.clear();
    m_hist = QJsonArray();
    m_histAt = 0;
    m_histBytes = -1;
    const auto b = tools::ifaceBytes(m_iface);
    m_bytesAtStart = b.first + b.second;
    emit logged(QStringLiteral("hotspot"), tr("Hotspot on: %1, sharing %2").arg(m_ssid, st.value(QLatin1String("uplink")).toObject().value(QLatin1String("name")).toString()));
    emit changed();
    return {};
}

void Hotspot::turnOff(const QString &why)
{
    if (!m_on) return;
    tools::run(QStringLiteral("busctl"), {QStringLiteral("--system"), QStringLiteral("call"), kIwd, m_device, QStringLiteral("net.connman.iwd.AccessPoint"), QStringLiteral("Stop")});
    tools::run(QStringLiteral("busctl"), {QStringLiteral("--system"), QStringLiteral("set-property"), kIwd, m_device,
                                          QStringLiteral("net.connman.iwd.Device"), QStringLiteral("Mode"), QStringLiteral("s"), QStringLiteral("station")});
    QFile::remove(kNetwork);
    tools::run(QStringLiteral("/usr/bin/networkctl"), {QStringLiteral("reload")});
    if (!m_forwardWas) tools::writeFile(kForward, "0\n", 0644);
    m_on = false;
    m_devices.clear();
    setSets();
    if (why == QLatin1String("idle")) emit note(QStringLiteral("off-idle"), QJsonObject{{"minutes", m_idleMinutes}});
    else if (why == QLatin1String("battery")) emit note(QStringLiteral("off-battery"), QJsonObject{{"percent", m_battery}});
    else if (why == QLatin1String("uplink")) emit note(QStringLiteral("off-uplink"), QJsonObject());
    if (why != QLatin1String("failed")) emit logged(QStringLiteral("hotspot"), tr("Hotspot off"));
    emit changed();
}

QString Hotspot::set(const QJsonObject &o)
{
    bool restart = false;
    if (o.contains(QLatin1String("ssid"))) {
        const QString s = o.value(QLatin1String("ssid")).toString().trimmed();
        const bool control = std::any_of(s.cbegin(), s.cend(), [](QChar c) { return c.category() == QChar::Other_Control; });
        if (s.isEmpty() || s.toUtf8().size() > 32 || s.contains(u'/') || s.startsWith(u'.') || control) return tr("A hotspot’s name is 1 to 32 letters, without “/”.");
        restart |= s != m_ssid;
        m_ssid = s;
    }
    if (o.contains(QLatin1String("password"))) {
        const QString p = o.value(QLatin1String("password")).toString();
        // WPA's rule: 8 to 63 printable ASCII characters (a line break would also
        // be another line in iwd's file)
        const bool printable = std::all_of(p.cbegin(), p.cend(), [](QChar c) { return c.unicode() >= 0x20 && c.unicode() < 0x7f; });
        if (p.size() < 8 || p.size() > 63 || !printable) return tr("The password needs 8 to 63 characters (letters, digits and signs, without accents).");
        restart |= p != m_password;
        m_password = p;
    }
    if (o.contains(QLatin1String("band"))) {
        const QString b = o.value(QLatin1String("band")).toString();
        if (b == QLatin1String("2.4") || b == QLatin1String("5")) { restart |= b != m_band; m_band = b; }
    }
    if (o.contains(QLatin1String("reach"))) {
        const QString r = o.value(QLatin1String("reach")).toString();
        if (r == QLatin1String("internet") || r == QLatin1String("all")) m_reach = r;
    }
    if (o.contains(QLatin1String("meteredHint"))) m_meteredHint = o.value(QLatin1String("meteredHint")).toString();
    if (o.contains(QLatin1String("idleMinutes"))) m_idleMinutes = qBound(0, o.value(QLatin1String("idleMinutes")).toInt(), 240);
    if (o.contains(QLatin1String("batteryPercent"))) m_battery = qBound(0, o.value(QLatin1String("batteryPercent")).toInt(), 90);
    if (o.contains(QLatin1String("noteOnJoin"))) m_noteOnJoin = o.value(QLatin1String("noteOnJoin")).toBool();
    emit saveMe();
    if (m_on) {
        setSets();
        if (restart) { turnOff(QStringLiteral("settings")); return turnOn(); }
        writeNetwork(m_meteredHint == QLatin1String("on") || (m_meteredHint == QLatin1String("auto") && m_metered));
    }
    emit changed();
    return {};
}

QString Hotspot::block(const QString &mac, bool on)
{
    static const QRegularExpression re(QStringLiteral("^[0-9a-f]{2}(:[0-9a-f]{2}){5}$"));
    const QString m = mac.toLower();
    if (!re.match(m).hasMatch()) return tr("That isn’t a device’s hardware address.");
    if (on && !m_blocked.contains(m)) m_blocked << m;
    if (!on) m_blocked.removeAll(m);
    setSets();
    emit saveMe();
    emit changed();
    return {};
}

void Hotspot::readDevices()
{
    // Who is joined (iwd), and the names and addresses they were given (networkd)
    const QJsonArray diag = busJson({QStringLiteral("call"), kIwd, m_device, QStringLiteral("net.connman.iwd.AccessPointDiagnostic"),
                                     QStringLiteral("GetDiagnostics")}).value(QLatin1String("data")).toArray().first().toArray();
    QSet<QString> now;
    for (const QJsonValue &v : diag) {
        const QString mac = prop(v.toObject(), "Address").toString().toLower();
        if (!mac.isEmpty()) now.insert(mac);
    }
    const tools::Ran r = tools::run(QStringLiteral("/usr/bin/networkctl"), {QStringLiteral("status"), m_iface, QStringLiteral("--json=short")}, {}, 4000);
    QHash<QString, QPair<QString, QString>> leases;   // mac → ip, name
    const QJsonObject st = QJsonDocument::fromJson(r.out).object();
    for (const QJsonValue &v : st.value(QLatin1String("DHCPServer")).toObject().value(QLatin1String("Leases")).toArray()) {
        const QJsonObject l = v.toObject();
        QString mac = macText(l.value(QLatin1String("HardwareAddress")), l.value(QLatin1String("HardwareAddressLength")).toInt(6));
        if (mac.isEmpty()) {
            // ClientId 01:<mac>
            const QString id = macText(l.value(QLatin1String("ClientId")));
            if (id.startsWith(QLatin1String("01:"))) mac = id.mid(3);
        }
        leases.insert(mac, {ipText(l.value(QLatin1String("Address"))), l.value(QLatin1String("Hostname")).toString()});
    }
    bool changedAny = false;
    for (auto it = m_devices.begin(); it != m_devices.end();) {
        if (!now.contains(it.key())) { it = m_devices.erase(it); changedAny = true; }
        else ++it;
    }
    for (const QString &mac : now) {
        Device &d = m_devices[mac];
        if (d.mac.isEmpty()) {
            d.mac = mac;
            d.since = tools::now();
            changedAny = true;
            if (m_noteOnJoin && !m_seenEver.contains(mac)) emit note(QStringLiteral("joined"), QJsonObject{{"mac", mac}});
            m_seenEver.insert(mac);
            emit saveMe();
        }
        const auto lease = leases.value(mac);
        if (!lease.first.isEmpty() && (d.ip != lease.first || d.name != lease.second)) { d.ip = lease.first; d.name = lease.second; changedAny = true; }
    }
    if (m_devices.isEmpty()) { if (m_alone == 0) m_alone = tools::now(); }
    else m_alone = 0;
    if (changedAny) emit changed();
}

void Hotspot::countBytes()
{
    // Each device's bytes, from the kernel's connection table (src=10.42.0.x)
    QSet<QString> present;
    for (const QByteArray &line : netfilter::conntrack()) {
        if (!line.contains("src=10.42.0.")) continue;
        const QList<QByteArray> w = line.simplified().split(' ');
        QString src, tuple;
        qint64 total = 0;
        int seen = 0;
        for (const QByteArray &f : w) {
            if (f.startsWith("src=") && src.isEmpty()) src = QString::fromLatin1(f.mid(4));
            if (seen < 5 && (f.startsWith("src=") || f.startsWith("dst=") || f.startsWith("sport=") || f.startsWith("dport="))) { tuple += QString::fromLatin1(f) + u' '; ++seen; }
            if (f.startsWith("bytes=")) total += f.mid(6).toLongLong();
        }
        if (!src.startsWith(kSubnet)) continue;
        tuple += QString::fromLatin1(w.value(2));
        present.insert(tuple);
        const qint64 before = m_flowBytes.value(tuple);
        if (total > before) m_ipBytes[src] += total - before;
        m_flowBytes.insert(tuple, total);
    }
    for (auto it = m_flowBytes.begin(); it != m_flowBytes.end();) it = present.contains(it.key()) ? std::next(it) : m_flowBytes.erase(it);
}

void Hotspot::tick(bool metered)
{
    ++m_ticks;
    if (metered != m_metered) {
        m_metered = metered;
        if (m_on && m_meteredHint == QLatin1String("auto")) writeNetwork(metered);
    }
    if (!m_on) return;
    if (m_ticks % 2 == 0) { readDevices(); countBytes(); }
    // The connection being shared went away (the cable pulled)
    const QString up = defaultIface();
    if (up.isEmpty() && tools::now() - m_since > 20) { turnOff(QStringLiteral("uplink")); return; }
    // Nobody for a while
    if (m_idleMinutes > 0 && m_alone > 0 && tools::now() - m_alone >= m_idleMinutes * 60) { turnOff(QStringLiteral("idle")); return; }
    // A low battery
    if (m_battery > 0 && m_ticks % 15 == 0) {
        bool discharging = false, mains = false;
        int sum = 0, count = 0;
        const QDir dir(QStringLiteral("/sys/class/power_supply"));
        for (const QString &n : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString base = dir.filePath(n) + u'/';
            const QString type = tools::readLine(base + QStringLiteral("type"));
            if (type == QLatin1String("Battery") && tools::readLine(base + QStringLiteral("scope")) != QLatin1String("Device")) {
                sum += tools::readLine(base + QStringLiteral("capacity")).toInt();
                ++count;
                if (tools::readLine(base + QStringLiteral("status")) == QLatin1String("Discharging")) discharging = true;
            } else if ((type == QLatin1String("Mains") || type.startsWith(QLatin1String("USB"))) && tools::readLine(base + QStringLiteral("online")) == QLatin1String("1")) {
                mains = true;
            }
        }
        if (count && discharging && !mains && sum / count < m_battery) { turnOff(QStringLiteral("battery")); return; }
    }
    // A minute of sharing at a time, the last twenty
    const auto b = tools::ifaceBytes(m_iface);
    if (tools::now() - m_histAt >= 60) {
        if (m_histBytes >= 0) {
            m_hist.append(qMax<qint64>(0, b.first + b.second - m_histBytes));
            while (m_hist.size() > 20) m_hist.removeFirst();
        }
        m_histBytes = b.first + b.second;
        m_histAt = tools::now();
        emit changed();
    }
}
