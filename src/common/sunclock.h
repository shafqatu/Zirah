#pragma once
// Where the computer is, roughly, and when the sun sets and rises there:
// for night light's "sunset to sunrise". The place is the time zone's own
// city from tzdata's zone1970.tab (Europe/London → London), so nothing is
// looked up online and nothing more exact than the time zone is known.

#include <QDate>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QString>
#include <QTimeZone>
#include <cmath>

namespace zirah::sunclock {

struct Place {
    bool known = false;
    double latitude = 0, longitude = 0;
    QString zone, city;
};

// "+5130-00008" (±DDMM±DDDMM) or "+513030-0000731" (with seconds)
inline bool parseCoordinates(const QString &s, double &lat, double &lon)
{
    static const QRegularExpression re("^([+-])(\\d{2})(\\d{2})(\\d{2})?([+-])(\\d{3})(\\d{2})(\\d{2})?$");
    const auto m = re.match(s);
    if (!m.hasMatch()) return false;
    lat = m.captured(2).toDouble() + m.captured(3).toDouble() / 60 + m.captured(4).toDouble() / 3600;
    lon = m.captured(6).toDouble() + m.captured(7).toDouble() / 60 + m.captured(8).toDouble() / 3600;
    if (m.captured(1) == "-") lat = -lat;
    if (m.captured(5) == "-") lon = -lon;
    return true;
}

inline Place place()
{
    Place p;
    // /etc/localtime → /usr/share/zoneinfo/Europe/London
    QString zone = QFileInfo("/etc/localtime").symLinkTarget();
    const int at = zone.indexOf("zoneinfo/");
    zone = at >= 0 ? zone.mid(at + 9) : QString::fromUtf8(QTimeZone::systemTimeZoneId());
    p.zone = zone;
    for (const char *table : {"/usr/share/zoneinfo/zone1970.tab", "/usr/share/zoneinfo/zone.tab"}) {
        QFile f(table);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
        while (!f.atEnd()) {
            const QString line = QString::fromUtf8(f.readLine()).trimmed();
            if (line.startsWith('#')) continue;
            const QStringList cols = line.split('\t');
            if (cols.size() < 3 || cols[2] != zone) continue;
            if (parseCoordinates(cols[1], p.latitude, p.longitude)) {
                p.known = true;
                p.city = zone.section('/', -1).replace('_', ' ');
                return p;
            }
        }
    }
    return p;
}

// Sunrise and sunset, in hours of the local day (e.g. 7.75 = 07:45), for a
// date; false in polar day or night. The usual NOAA approximation (a few
// minutes off at most, plenty for warming the screen).
inline bool sunTimes(const Place &p, const QDate &date, double &rise, double &set)
{
    if (!p.known) return false;
    const double rad = M_PI / 180;
    const int n = date.dayOfYear();
    const double g = 2 * M_PI / 365 * (n - 1);
    const double eqTime = 229.18 * (0.000075 + 0.001868 * std::cos(g) - 0.032077 * std::sin(g) - 0.014615 * std::cos(2 * g) - 0.040849 * std::sin(2 * g));
    const double decl = 0.006918 - 0.399912 * std::cos(g) + 0.070257 * std::sin(g) - 0.006758 * std::cos(2 * g) + 0.000907 * std::sin(2 * g)
                        - 0.002697 * std::cos(3 * g) + 0.00148 * std::sin(3 * g);
    const double cosH = (std::cos(90.833 * rad) - std::sin(p.latitude * rad) * std::sin(decl)) / (std::cos(p.latitude * rad) * std::cos(decl));
    if (cosH < -1 || cosH > 1) return false;
    const double ha = std::acos(cosH) / rad;
    const QTimeZone tz(p.zone.toUtf8());
    const double offset = (tz.isValid() ? tz.offsetFromUtc(QDateTime(date, QTime(12, 0), tz)) : 0) / 60.0;   // minutes
    rise = (720 - 4 * (p.longitude + ha) - eqTime + offset) / 60;
    set = (720 - 4 * (p.longitude - ha) - eqTime + offset) / 60;
    rise = std::fmod(rise + 24, 24);
    set = std::fmod(set + 24, 24);
    return true;
}

} // namespace zirah::sunclock
