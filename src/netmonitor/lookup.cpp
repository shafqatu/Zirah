#include "lookup.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QLocale>
#include <QTimeZone>

#include <algorithm>
#include <arpa/inet.h>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

namespace netmon
{
namespace
{
const QString kZoneInfo = QStringLiteral("/usr/share/zoneinfo");

// tzdata's country tables; Zirah's image carries copies next to the country
// lists (it has no time zones of its own yet)
QString zoneTable(const QString &name)
{
    const QString system = kZoneInfo + u'/' + name;
    return QFile::exists(system) ? system : QStringLiteral("/usr/share/zirah/geoip/") + name;
}

double miller(double lat)
{
    return 1.25 * std::log(std::tan(M_PI / 4 + 0.4 * lat * M_PI / 180));
}

QList<QByteArray> readLines(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll().split('\n');
}

// ---- countries and time zones -------------------------------------------------

// ISO 6709 as the zone tables write it: +4230+00131 or +404251-0740023
bool parseCoordinates(const QByteArray &s, double *lat, double *lon)
{
    int split = -1;
    for (int i = 1; i < s.size(); ++i)
        if (s[i] == '+' || s[i] == '-') { split = i; break; }
    if (split < 0) return false;
    auto part = [](const QByteArray &p, int degreeDigits, double *out) {
        const QByteArray d = p.mid(1);
        if (d.size() != degreeDigits + 2 && d.size() != degreeDigits + 4) return false;
        bool ok1 = false, ok2 = false, ok3 = true;
        const double deg = d.left(degreeDigits).toInt(&ok1);
        const double min = d.mid(degreeDigits, 2).toInt(&ok2);
        const double sec = d.size() == degreeDigits + 4 ? d.mid(degreeDigits + 2, 2).toInt(&ok3) : 0;
        if (!ok1 || !ok2 || !ok3) return false;
        *out = (p[0] == '-' ? -1 : 1) * (deg + min / 60 + sec / 3600);
        return true;
    };
    return part(s.left(split), 2, lat) && part(s.mid(split), 3, lon);
}

struct Zones
{
    QHash<QString, QPointF> zoneAt;    // zone → (lat, lon)
    QHash<QString, Place> countries;   // code → name and place
};

const Zones &zones()
{
    static Zones z;
    static std::once_flag once;
    std::call_once(once, [] {
        QHash<QString, QString> names;
        for (const QByteArray &line : readLines(zoneTable(QStringLiteral("iso3166.tab")))) {
            if (line.isEmpty() || line.startsWith('#')) continue;
            const int tab = line.indexOf('\t');
            if (tab == 2) names.insert(QString::fromLatin1(line.left(2)), QString::fromUtf8(line.mid(3)).trimmed());
        }
        // A country's place: the average of its zones (zone.tab has one country per line).
        // Longitudes are averaged as directions, so countries across the date line
        // (Kiribati, Fiji) don't land on the other side of the world.
        struct Sum { double lat = 0, x = 0, y = 0; int n = 0; };
        QHash<QString, Sum> sums;
        for (const QByteArray &line : readLines(zoneTable(QStringLiteral("zone.tab")))) {
            if (line.isEmpty() || line.startsWith('#')) continue;
            const QList<QByteArray> cols = line.split('\t');
            double lat, lon;
            if (cols.size() < 3 || !parseCoordinates(cols[1], &lat, &lon)) continue;
            const QString code = QString::fromLatin1(cols[0]);
            Sum &s = sums[code];
            s.lat += lat;
            s.x += std::cos(lon * M_PI / 180);
            s.y += std::sin(lon * M_PI / 180);
            ++s.n;
            z.zoneAt.insert(QString::fromLatin1(cols[2]), QPointF(lat, lon));
        }
        // zone1970.tab knows the same zones and a few more ways of naming them
        for (const QByteArray &line : readLines(zoneTable(QStringLiteral("zone1970.tab")))) {
            if (line.isEmpty() || line.startsWith('#')) continue;
            const QList<QByteArray> cols = line.split('\t');
            double lat, lon;
            if (cols.size() < 3 || !parseCoordinates(cols[1], &lat, &lon)) continue;
            const QString zone = QString::fromLatin1(cols[2]);
            if (!z.zoneAt.contains(zone)) z.zoneAt.insert(zone, QPointF(lat, lon));
        }
        for (auto it = sums.cbegin(); it != sums.cend(); ++it) {
            const Sum &s = it.value();
            const double lat = s.lat / s.n, lon = std::atan2(s.y, s.x) * 180 / M_PI;
            Place p;
            p.known = true;
            p.code = it.key();
            p.name = names.value(it.key(), it.key());
            p.at = project(lat, lon);
            z.countries.insert(it.key(), p);
        }
        // Codes with a name but no zone (rare): named, not placed
        for (auto it = names.cbegin(); it != names.cend(); ++it)
            if (!z.countries.contains(it.key())) z.countries.insert(it.key(), Place{false, it.key(), it.value(), {}});
    });
    return z;
}

// ---- addresses → countries -------------------------------------------------------

struct Range4 { quint32 lo, hi; char cc[2]; };
struct Range6 { quint64 loHi, loLo, hiHi, hiLo; char cc[2]; };

QString geoFile(const QString &name)
{
    // ZIRAH_NETMON_GEOIP is for development: a folder with test lists
    QStringList dirs{QStringLiteral("/usr/share/zirah/geoip"), QStringLiteral("/usr/share/tor")};
    const QString dev = qEnvironmentVariable("ZIRAH_NETMON_GEOIP");
    if (!dev.isEmpty()) dirs.prepend(dev);
    for (const QString &dir : dirs)
        if (QFileInfo::exists(dir + "/" + name)) return dir + "/" + name;
    return {};
}

void words(const in6_addr &a, quint64 *hi, quint64 *lo)
{
    *hi = 0; *lo = 0;
    for (int i = 0; i < 8; ++i) *hi = (*hi << 8) | a.s6_addr[i];
    for (int i = 8; i < 16; ++i) *lo = (*lo << 8) | a.s6_addr[i];
}

const std::vector<Range4> &ranges4()
{
    static std::vector<Range4> r;
    static std::once_flag once;
    std::call_once(once, [] {
        // "INTLOW,INTHIGH,CC", comments start with #
        for (const QByteArray &line : readLines(geoFile("geoip"))) {
            if (line.isEmpty() || line.startsWith('#')) continue;
            const QList<QByteArray> cols = line.split(',');
            if (cols.size() < 3 || cols[2].trimmed().size() != 2) continue;
            bool ok1, ok2;
            const quint32 lo = cols[0].toUInt(&ok1), hi = cols[1].toUInt(&ok2);
            if (!ok1 || !ok2 || hi < lo) continue;
            Range4 x{lo, hi, {cols[2].trimmed()[0], cols[2].trimmed()[1]}};
            r.push_back(x);
        }
        std::sort(r.begin(), r.end(), [](const Range4 &a, const Range4 &b) { return a.lo < b.lo; });
    });
    return r;
}

const std::vector<Range6> &ranges6()
{
    static std::vector<Range6> r;
    static std::once_flag once;
    std::call_once(once, [] {
        // "IPV6LOW,IPV6HIGH,CC"
        for (const QByteArray &line : readLines(geoFile("geoip6"))) {
            if (line.isEmpty() || line.startsWith('#')) continue;
            const QList<QByteArray> cols = line.split(',');
            if (cols.size() < 3 || cols[2].trimmed().size() != 2) continue;
            in6_addr lo, hi;
            if (inet_pton(AF_INET6, cols[0].trimmed().constData(), &lo) != 1
                || inet_pton(AF_INET6, cols[1].trimmed().constData(), &hi) != 1) continue;
            Range6 x;
            words(lo, &x.loHi, &x.loLo);
            words(hi, &x.hiHi, &x.hiLo);
            x.cc[0] = cols[2].trimmed()[0];
            x.cc[1] = cols[2].trimmed()[1];
            r.push_back(x);
        }
        std::sort(r.begin(), r.end(), [](const Range6 &a, const Range6 &b) {
            return a.loHi != b.loHi ? a.loHi < b.loHi : a.loLo < b.loLo;
        });
    });
    return r;
}

QString code(const char cc[2])
{
    if (cc[0] == '?' || cc[1] == '?') return {};
    return QString::fromLatin1(cc, 2).toUpper();
}

QString lookup4(quint32 a)
{
    const auto in = [a](quint32 net, int bits) { return (a >> (32 - bits)) == (net >> (32 - bits)); };
    if (in(0x00000000, 8) || in(0x0A000000, 8) || in(0x64400000, 10) || in(0x7F000000, 8) || in(0xA9FE0000, 16)
        || in(0xAC100000, 12) || in(0xC0A80000, 16) || in(0xE0000000, 4) || a == 0xFFFFFFFF)
        return kThisNetwork;
    const auto &r = ranges4();
    auto it = std::upper_bound(r.begin(), r.end(), a, [](quint32 v, const Range4 &x) { return v < x.lo; });
    if (it == r.begin()) return {};
    --it;
    return a <= it->hi ? code(it->cc) : QString();
}

QString lookup6(const in6_addr &addr)
{
    const quint8 *b = addr.s6_addr;
    static const quint8 zero[16] = {};
    if (IN6_IS_ADDR_LOOPBACK(&addr) || std::memcmp(b, zero, 16) == 0) return kThisNetwork;
    if (b[0] == 0xFE && (b[1] & 0xC0) == 0x80) return kThisNetwork;   // fe80::/10 link-local
    if ((b[0] & 0xFE) == 0xFC) return kThisNetwork;                   // fc00::/7 unique local
    if (b[0] == 0xFF) return kThisNetwork;                            // multicast
    quint64 hi, lo;
    words(addr, &hi, &lo);
    const auto &r = ranges6();
    auto it = std::upper_bound(r.begin(), r.end(), std::make_pair(hi, lo), [](const std::pair<quint64, quint64> &v, const Range6 &x) {
        return v.first != x.loHi ? v.first < x.loHi : v.second < x.loLo;
    });
    if (it == r.begin()) return {};
    --it;
    const bool below = hi != it->hiHi ? hi < it->hiHi : lo <= it->hiLo;
    return below ? code(it->cc) : QString();
}

// ---- services ---------------------------------------------------------------------

struct Services
{
    QList<Service> list;
    QHash<QString, int> byDomain;
};

const Services &services()
{
    static Services s;
    static std::once_flag once;
    std::call_once(once, [] {
        QFile f(QStringLiteral(":/netmonitor/services.json"));
        if (!f.open(QIODevice::ReadOnly)) return;
        const QJsonArray entries = QJsonDocument::fromJson(f.readAll()).object().value("services").toArray();
        for (const QJsonValue &v : entries) {
            const QJsonObject o = v.toObject();
            Service x{true, o.value("company").toString(), o.value("service").toString(), o.value("what").toString(),
                      o.value("use").toString()};
            const int index = int(s.list.size());
            s.list.append(x);
            for (const QJsonValue &d : o.value("domains").toArray()) s.byDomain.insert(d.toString().toLower(), index);
        }
    });
    return s;
}
}

QPointF project(double lat, double lon)
{
    lat = std::clamp(lat, -56.0, 78.0);   // the map's edges
    static const double top = miller(78), bottom = miller(-56);
    return {(lon + 180) / 360 * kMapWidth, (top - miller(lat)) / (top - bottom) * kMapHeight};
}

QString countryOf(const QString &ip)
{
    QByteArray a = ip.trimmed().toLatin1();
    if (a.startsWith('[') && a.endsWith(']')) a = a.mid(1, a.size() - 2);
    if (const int zone = a.indexOf('%'); zone >= 0) a.truncate(zone);   // fe80::1%eth0
    in_addr v4;
    in6_addr v6;
    if (inet_pton(AF_INET, a.constData(), &v4) == 1) return lookup4(ntohl(v4.s_addr));
    if (inet_pton(AF_INET6, a.constData(), &v6) == 1) {
        if (IN6_IS_ADDR_V4MAPPED(&v6)) {
            quint32 x;
            std::memcpy(&x, v6.s6_addr + 12, 4);
            return lookup4(ntohl(x));
        }
        return lookup6(v6);
    }
    return {};
}

Place country(const QString &code)
{
    return zones().countries.value(code.toUpper());
}

Place home()
{
    static Place p;
    static std::once_flag once;
    std::call_once(once, [] {
        const Zones &z = zones();
        QString zone = QString::fromUtf8(QTimeZone::systemTimeZoneId());
        if (!z.zoneAt.contains(zone)) {
            // Another name for a zone (Europe/Belfast, US/Eastern) is a link to it
            const QString base = QFileInfo(kZoneInfo).canonicalFilePath() + "/";
            QString real = QFileInfo(kZoneInfo + "/" + zone).canonicalFilePath();
            if (real.startsWith(base)) {
                real = real.mid(base.size());
                if (real.startsWith("posix/")) real = real.mid(6);
                zone = real;
            }
        }
        const auto at = z.zoneAt.constFind(zone);
        if (at == z.zoneAt.cend()) return;   // UTC and other zones of no place
        p.known = true;
        p.name = zone;
        p.at = project(at->x(), at->y());
    });
    return p;
}

Service serviceOf(const QString &rawHost)
{
    QString host = rawHost.trimmed().toLower();
    if (host.endsWith('.')) host.chop(1);
    const Services &s = services();
    // The longest match first: the name itself, then each parent domain
    while (!host.isEmpty()) {
        const auto it = s.byDomain.constFind(host);
        if (it != s.byDomain.cend()) return s.list.at(*it);
        const int dot = host.indexOf('.');
        if (dot < 0) break;
        host = host.mid(dot + 1);
    }
    return {};
}

QString portKind(int port)
{
    const char *context = "NetworkMonitor";
    switch (port) {
    case 443: case 8443: return QCoreApplication::translate(context, "secure web");
    case 80: case 8080: return QCoreApplication::translate(context, "web");
    case 53: return QCoreApplication::translate(context, "names (DNS)");
    case 853: return QCoreApplication::translate(context, "secure names");
    case 123: return QCoreApplication::translate(context, "time");
    case 993: case 995: case 465: case 587: return QCoreApplication::translate(context, "secure mail");
    case 22: return QCoreApplication::translate(context, "remote login");
    case 3478: case 19302: return QCoreApplication::translate(context, "calls");
    default: return QCoreApplication::translate(context, "port %1").arg(port);
    }
}

bool portSecure(int port)
{
    // TLS (web, mail, names, chat), SSH and QUIC on 443
    static const QList<int> secure{443, 8443, 853, 993, 995, 465, 587, 22, 636, 989, 990, 992, 994, 5061, 5223, 6697};
    return secure.contains(port);
}

QString size(double bytes)
{
    if (bytes <= 0) return QStringLiteral("0");
    static const char *units[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    int u = 0;
    while (bytes >= 999.5 && u < 5) { bytes /= 1000; ++u; }
    if (u == 0) return QLocale().toString(qRound(bytes)) + " B";
    // One decimal below 10 (2.1 MB), none above (18 MB); 2.0 is written 2
    const bool decimal = bytes < 9.95 && std::abs(bytes - std::round(bytes)) >= 0.05;
    return QLocale().toString(bytes, 'f', decimal ? 1 : 0) + " " + units[u];
}

QString rate(double bytesPerSecond)
{
    return size(bytesPerSecond) + "/s";
}
}
