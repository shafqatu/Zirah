// SPDX-License-Identifier: GPL-3.0-or-later
#include "netuse.h"
#include "tools.h"

#include <QDate>
#include <QDir>
#include <QHostAddress>
#include <QNetworkInterface>
#include <QRegularExpression>

#include <sys/stat.h>

namespace {
const QString kState = QStringLiteral("/var/lib/zirah-security/netuse.json");
const QString kPublic = QStringLiteral("/run/zirah-net");
constexpr int kKeepDays = 400;

QString driverOf(const QString &iface)
{
    return QFileInfo(QFile::symLinkTarget(QStringLiteral("/sys/class/net/%1/device/driver").arg(iface))).fileName();
}

QString whyWords(const QString &guess)
{
    if (guess == QLatin1String("usb")) return QObject::tr("a phone sharing its connection over a USB cable");
    if (guess == QLatin1String("mobile")) return QObject::tr("a mobile (SIM) connection");
    if (guess == QLatin1String("phone-hint")) return QObject::tr("the phone said so when it gave this computer an address");
    if (guess == QLatin1String("phone-address")) return QObject::tr("its addresses are the ones phone hotspots use");
    if (guess == QLatin1String("phone-name")) return QObject::tr("its name says it’s a phone");
    return {};
}
}   // namespace

NetUse::NetUse(QObject *parent) : QObject(parent) {}

void NetUse::load()
{
    const QJsonObject s = tools::readJson(kState);
    m_known = s.value(QLatin1String("known")).toObject();
    m_days = s.value(QLatin1String("days")).toObject();
    m_apps = s.value(QLatin1String("apps")).toObject();
    const QJsonObject w = s.value(QLatin1String("waits")).toObject();
    for (const char *k : {"downloads", "backup", "ask"})
        if (w.contains(QLatin1String(k))) m_waits.insert(QLatin1String(k), w.value(QLatin1String(k)).toBool());
    QDir().mkpath(kPublic);
    ::chmod(QFile::encodeName(kPublic).constData(), 0755);
    publish();
}

void NetUse::save() const
{
    tools::writeFile(kState, QJsonDocument(QJsonObject{{"known", m_known}, {"days", m_days}, {"apps", m_apps}, {"waits", m_waits}})
                                 .toJson(QJsonDocument::Compact));
}

QString NetUse::guessFor(const QString &iface, const QString &name, QString *kind) const
{
    static const QStringList tether = {QStringLiteral("rndis_host"), QStringLiteral("cdc_ether"), QStringLiteral("cdc_ncm"), QStringLiteral("ipheth")};
    static const QStringList modem = {QStringLiteral("cdc_mbim"), QStringLiteral("qmi_wwan"), QStringLiteral("option")};
    const QString driver = driverOf(iface);
    const bool wifi = QFileInfo::exists(QStringLiteral("/sys/class/net/%1/wireless").arg(iface));
    if (tether.contains(driver)) { *kind = QStringLiteral("usb"); return QStringLiteral("usb"); }
    if (modem.contains(driver) || tools::readFile(QStringLiteral("/sys/class/net/%1/uevent").arg(iface)).contains("DEVTYPE=wwan")) {
        *kind = QStringLiteral("mobile");
        return QStringLiteral("mobile");
    }
    *kind = wifi ? QStringLiteral("wifi") : QStringLiteral("wired");
    // Android's hint, kept with the lease (networkd writes it as hex)
    const QString ifindex = tools::readLine(QStringLiteral("/sys/class/net/%1/ifindex").arg(iface));
    const QByteArray lease = tools::readFile(QStringLiteral("/run/systemd/netif/leases/") + ifindex);
    if (lease.contains("ANDROID_METERED") || lease.toUpper().contains(QByteArray("ANDROID_METERED").toHex().toUpper())) return QStringLiteral("phone-hint");
    // The addresses phone hotspots hand out (172.20.10.0/28)
    for (const QNetworkAddressEntry &e : QNetworkInterface::interfaceFromName(iface).addressEntries())
        if (e.ip().isInSubnet(QHostAddress(QStringLiteral("172.20.10.0")), 28)) return QStringLiteral("phone-address");
    static const QRegularExpression phone(QStringLiteral("\\b(phone|iphone|android|galaxy|pixel|redmi|oneplus|huawei|xiaomi|moto|nokia|hotspot)\\b|’s phone|'s phone"),
                                          QRegularExpression::CaseInsensitiveOption);
    if (wifi && phone.match(name).hasMatch()) return QStringLiteral("phone-name");
    return {};
}

void NetUse::tick(const QString &id, const QString &name, Traffic &traffic)
{
    ++m_ticks;
    // Right after joining, the router's hardware address may not be known
    // yet (the id ends in its IP address instead): give it a few seconds,
    // so one network isn't remembered as two
    if (id != m_id && id != QLatin1String("none") && !QHostAddress(id.section(u'/', 1)).isNull()) {
        if (id != m_pendingId) { m_pendingId = id; m_pendingTicks = 0; }
        if (++m_pendingTicks < 5) return;
    }
    QString iface;
    if (id != QLatin1String("none")) iface = id.section(u'/', 0, 0);
    if (id != m_id || (m_ticks % 15 == 0 && !iface.isEmpty())) {
        // A new network, or another look at it (the lease may come later)
        QString kind;
        const QString guess = iface.isEmpty() ? QString() : guessFor(iface, name, &kind);
        bool fresh = id != m_id;
        // The same network, now that its router's hardware address is known:
        // carry its entry and counts over instead of starting another
        if (fresh && !m_id.isEmpty() && m_id.section(u'/', 0, 0) == iface && !QHostAddress(m_id.section(u'/', 1)).isNull()
            && QHostAddress(id.section(u'/', 1)).isNull() && m_known.contains(m_id)) {
            QJsonObject k = m_known.value(m_id).toObject();
            const QJsonObject had = m_known.value(id).toObject();
            for (auto it = had.begin(); it != had.end(); ++it) if (!k.contains(it.key()) || it.key() == QLatin1String("choice")) k.insert(it.key(), it.value());
            if (had.value(QLatin1String("choice")).toString(QStringLiteral("auto")) == QLatin1String("auto"))
                k.insert(QStringLiteral("choice"), m_known.value(m_id).toObject().value(QLatin1String("choice")).toString(QStringLiteral("auto")));
            m_known.insert(id, k);
            m_known.remove(m_id);
            for (const QString &day : m_days.keys()) {
                QJsonObject d = m_days.value(day).toObject();
                if (!d.contains(m_id)) continue;
                d.insert(id, d.value(id).toInteger() + d.value(m_id).toInteger());
                d.remove(m_id);
                m_days.insert(day, d);
            }
            m_id = id;
            m_dirty = true;
            fresh = false;
            publish();
            emit changed();
        }
        if (fresh || guess != m_guess || kind != m_kind) {
            m_id = id;
            m_name = name;
            m_iface = iface;
            m_kind = iface.isEmpty() ? QStringLiteral("none") : kind;
            m_guess = guess;
            if (fresh) m_since = tools::now();
            if (!iface.isEmpty()) {
                QJsonObject k = m_known.value(id).toObject();
                k.insert(QStringLiteral("name"), name);
                k.insert(QStringLiteral("kind"), m_kind);
                k.insert(QStringLiteral("guess"), guess);
                k.insert(QStringLiteral("lastSeen"), tools::now());
                if (!k.contains(QLatin1String("choice"))) k.insert(QStringLiteral("choice"), QStringLiteral("auto"));
                m_known.insert(id, k);
                m_dirty = true;
            }
            const bool was = m_metered;
            decide();
            if (m_metered && (!was || fresh)) emit note(QStringLiteral("metered"), QJsonObject{{"id", m_id}, {"name", m_name}, {"why", whyWords(m_guess)},
                                                                                              {"choice", m_known.value(m_id).toObject().value(QLatin1String("choice"))}});
            emit changed();
        } else if (m_name != name && !name.isEmpty()) {
            m_name = name;
        }
    }
    if (m_ticks % 5 == 0) count(traffic);
    if (m_dirty && m_ticks % 30 == 0) { save(); m_dirty = false; }
}

void NetUse::decide()
{
    const QString choice = m_known.value(m_id).toObject().value(QLatin1String("choice")).toString(QStringLiteral("auto"));
    const bool metered = m_id != QLatin1String("none") && (choice == QLatin1String("yes") || (choice == QLatin1String("auto") && !m_guess.isEmpty()));
    if (metered != m_metered) {
        m_metered = metered;
        emit logged(QStringLiteral("metered"), metered ? tr("%1 is metered: updates, downloads and backups wait").arg(m_name)
                                                       : tr("%1 isn’t metered").arg(m_name));
    }
    publish();
}

void NetUse::publish() const
{
    const QString choice = m_known.value(m_id).toObject().value(QLatin1String("choice")).toString(QStringLiteral("auto"));
    const QJsonObject o{{"id", m_id}, {"name", m_name}, {"kind", m_kind}, {"metered", m_metered},
                        {"why", choice == QLatin1String("yes") ? QStringLiteral("you") : m_metered ? m_guess : QString()},
                        {"since", m_since}, {"waits", m_waits}};
    tools::writeFile(kPublic + QStringLiteral("/network.json"), QJsonDocument(o).toJson(QJsonDocument::Indented), 0644);
}

void NetUse::count(Traffic &traffic)
{
    // The network's bytes since the last look, on the interface it's on
    if (!m_iface.isEmpty()) {
        const auto b = tools::ifaceBytes(m_iface);
        const qint64 total = b.first + b.second;
        if (m_iface == m_countIface && m_lastBytes >= 0) {
            const qint64 delta = total >= m_lastBytes ? total - m_lastBytes : total;
            if (delta > 0) {
                const QString day = QDate::currentDate().toString(Qt::ISODate);
                QJsonObject d = m_days.value(day).toObject();
                d.insert(m_id, d.value(m_id).toInteger() + delta);
                m_days.insert(day, d);
                m_dirty = true;
                // A plan's note, once a period
                QJsonObject k = m_known.value(m_id).toObject();
                const QJsonObject plan = k.value(QLatin1String("plan")).toObject();
                const double gb = plan.value(QLatin1String("gb")).toDouble();
                if (gb > 0) {
                    const QDate start = periodStart(plan.value(QLatin1String("startDay")).toInt(1));
                    const qint64 used = usedSince(m_id, start);
                    const int pct = plan.value(QLatin1String("warnPercent")).toInt(80);
                    if (used >= gb * 1e9 * pct / 100 && k.value(QLatin1String("warned")).toString() != start.toString(Qt::ISODate)) {
                        k.insert(QStringLiteral("warned"), start.toString(Qt::ISODate));
                        m_known.insert(m_id, k);
                        emit note(QStringLiteral("plan"), QJsonObject{{"id", m_id}, {"name", m_name}, {"used", used}, {"gb", gb},
                                                                     {"resets", periodStart(plan.value(QLatin1String("startDay")).toInt(1)).addMonths(1).toString(Qt::ISODate)}});
                    }
                }
            }
        }
        m_countIface = m_iface;
        m_lastBytes = total;
    } else {
        m_countIface.clear();
        m_lastBytes = -1;
    }
    // Per app, on metered networks
    const auto moved = traffic.takeMoved();
    if (m_metered && !moved.isEmpty()) {
        const QString month = QDate::currentDate().toString(QStringLiteral("yyyy-MM"));
        QJsonObject apps = m_apps.value(month).toObject();
        for (auto it = moved.constBegin(); it != moved.constEnd(); ++it) {
            const QString name = it->first.isEmpty() ? tr("Other programs") : it->first;
            apps.insert(name, apps.value(name).toInteger() + it->second);
        }
        m_apps.insert(month, apps);
        m_dirty = true;
    }
    // Keep about 13 months
    if (m_ticks % 1800 == 0) {
        const QString oldest = QDate::currentDate().addDays(-kKeepDays).toString(Qt::ISODate);
        for (const QString &day : m_days.keys()) if (day < oldest) m_days.remove(day);
        for (const QString &month : m_apps.keys()) if (month < oldest.left(7)) m_apps.remove(month);
    }
}

QDate NetUse::periodStart(int startDay) const
{
    const QDate today = QDate::currentDate();
    startDay = qBound(1, startDay, 28);
    QDate d(today.year(), today.month(), startDay);
    return d > today ? d.addMonths(-1) : d;
}

qint64 NetUse::usedSince(const QString &id, const QDate &from) const
{
    qint64 sum = 0;
    const QString first = from.toString(Qt::ISODate);
    for (auto it = m_days.constBegin(); it != m_days.constEnd(); ++it)
        if (it.key() >= first) sum += it.value().toObject().value(id).toInteger();
    return sum;
}

QJsonObject NetUse::status() const
{
    const QDate today = QDate::currentDate();
    const QString from30 = today.addDays(-29).toString(Qt::ISODate);
    QJsonArray known;
    for (auto it = m_known.constBegin(); it != m_known.constEnd(); ++it) {
        QJsonObject k = it.value().toObject();
        const QString choice = k.value(QLatin1String("choice")).toString(QStringLiteral("auto"));
        k.insert(QStringLiteral("id"), it.key());
        k.insert(QStringLiteral("metered"), choice == QLatin1String("yes") || (choice == QLatin1String("auto") && !k.value(QLatin1String("guess")).toString().isEmpty()));
        k.insert(QStringLiteral("why"), whyWords(k.value(QLatin1String("guess")).toString()));
        k.insert(QStringLiteral("used30"), usedSince(it.key(), today.addDays(-29)));
        const QJsonObject plan = k.value(QLatin1String("plan")).toObject();
        if (plan.value(QLatin1String("gb")).toDouble() > 0) {
            const QDate start = periodStart(plan.value(QLatin1String("startDay")).toInt(1));
            k.insert(QStringLiteral("periodStart"), start.toString(Qt::ISODate));
            k.insert(QStringLiteral("periodEnd"), start.addMonths(1).addDays(-1).toString(Qt::ISODate));
            k.insert(QStringLiteral("used"), usedSince(it.key(), start));
        }
        k.remove(QStringLiteral("warned"));
        known << k;
    }
    Q_UNUSED(from30)
    const QJsonObject here = m_known.value(m_id).toObject();
    QJsonObject o{{"id", m_id}, {"name", m_name}, {"kind", m_kind}, {"metered", m_metered}, {"guess", m_guess}, {"why", whyWords(m_guess)},
                  {"choice", here.value(QLatin1String("choice")).toString(QStringLiteral("auto"))}, {"since", m_since}, {"waits", m_waits}, {"known", known}};
    for (const QJsonValue &v : known)
        if (v.toObject().value(QLatin1String("id")).toString() == m_id) o.insert(QStringLiteral("here"), v.toObject());
    return o;
}

QJsonObject NetUse::data() const
{
    const QDate today = QDate::currentDate();
    QJsonArray days;
    for (int i = 59; i >= 0; --i) {
        const QString d = today.addDays(-i).toString(Qt::ISODate);
        days << QJsonObject{{"date", d}, {"nets", m_days.value(d).toObject()}};
    }
    QJsonArray months;
    for (int i = 12; i >= 0; --i) {
        const QString m = today.addMonths(-i).toString(QStringLiteral("yyyy-MM"));
        QJsonObject nets;
        for (auto it = m_days.constBegin(); it != m_days.constEnd(); ++it) {
            if (!it.key().startsWith(m)) continue;
            const QJsonObject d = it.value().toObject();
            for (auto n = d.constBegin(); n != d.constEnd(); ++n) nets.insert(n.key(), nets.value(n.key()).toInteger() + n.value().toInteger());
        }
        months << QJsonObject{{"month", m}, {"nets", nets}};
    }
    QJsonArray apps;
    const QJsonObject month = m_apps.value(today.toString(QStringLiteral("yyyy-MM"))).toObject();
    for (auto it = month.constBegin(); it != month.constEnd(); ++it) apps << QJsonObject{{"name", it.key()}, {"bytes", it.value().toInteger()}};
    QJsonObject names;
    for (auto it = m_known.constBegin(); it != m_known.constEnd(); ++it) {
        const QJsonObject k = it.value().toObject();
        names.insert(it.key(), QJsonObject{{"name", k.value(QLatin1String("name"))}, {"kind", k.value(QLatin1String("kind"))}});
    }
    return QJsonObject{{"days", days}, {"months", months}, {"apps", apps}, {"names", names}};
}

QString NetUse::setChoice(const QString &id, const QString &choice)
{
    if (choice != QLatin1String("auto") && choice != QLatin1String("yes") && choice != QLatin1String("no")) return tr("That isn’t a choice.");
    if (!m_known.contains(id)) return tr("Zirah doesn’t know that network.");
    QJsonObject k = m_known.value(id).toObject();
    k.insert(QStringLiteral("choice"), choice);
    m_known.insert(id, k);
    save();
    if (id == m_id) decide();
    emit changed();
    return {};
}

QString NetUse::setPlan(const QString &id, const QJsonObject &plan)
{
    if (!m_known.contains(id)) return tr("Zirah doesn’t know that network.");
    QJsonObject k = m_known.value(id).toObject();
    const double gb = plan.value(QLatin1String("gb")).toDouble();
    if (gb <= 0) k.remove(QStringLiteral("plan"));
    else k.insert(QStringLiteral("plan"), QJsonObject{{"gb", gb}, {"startDay", qBound(1, plan.value(QLatin1String("startDay")).toInt(1), 28)},
                                                      {"warnPercent", qBound(10, plan.value(QLatin1String("warnPercent")).toInt(80), 100)}});
    k.remove(QStringLiteral("warned"));
    m_known.insert(id, k);
    save();
    emit changed();
    return {};
}

QString NetUse::setWaits(const QJsonObject &waits)
{
    for (const char *k : {"downloads", "backup", "ask"})
        if (waits.contains(QLatin1String(k))) m_waits.insert(QLatin1String(k), waits.value(QLatin1String(k)).toBool());
    save();
    publish();
    emit changed();
    return {};
}
