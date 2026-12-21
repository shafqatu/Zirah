#include "wxcore.h"

#include <algorithm>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

#include <cmath>

#ifndef WX_VERSION
#define WX_VERSION "0"
#endif

namespace wx
{
namespace
{
constexpr double kPi = 3.14159265358979323846;
double rad(double d) { return d * kPi / 180; }
double deg(double r) { return r * 180 / kPi; }

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > (4 << 20)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

bool writeJson(const QString &path, const QJsonObject &o)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    return f.commit();
}

QString home() { return QDir::homePath(); }
}

QString configDir()
{
    const QString base = qEnvironmentVariableIsSet("XDG_CONFIG_HOME") ? qEnvironmentVariable("XDG_CONFIG_HOME") : home() + QStringLiteral("/.config");
    return base + QStringLiteral("/zirah/weather");
}

QString cacheDir()
{
    const QString base = qEnvironmentVariableIsSet("XDG_CACHE_HOME") ? qEnvironmentVariable("XDG_CACHE_HOME") : home() + QStringLiteral("/.cache");
    return base + QStringLiteral("/zirah/weather");
}

QString placesPath() { return configDir() + QStringLiteral("/places.json"); }
QString settingsPath() { return configDir() + QStringLiteral("/settings.json"); }

// ---- Places -------------------------------------------------------------------

double Place::sendLat() const { return std::round(lat * 100) / 100; }
double Place::sendLon() const { return std::round(lon * 100) / 100; }

QString Place::key() const
{
    return QString::number(sendLat(), 'f', 2) + u'_' + QString::number(sendLon(), 'f', 2);
}

QTimeZone Place::zone() const
{
    QTimeZone z(tz.toUtf8());
    return z.isValid() ? z : QTimeZone::systemTimeZone();
}

QJsonObject Place::toJson() const
{
    QJsonObject o{{"id", id}, {"name", name}, {"admin1", admin1}, {"cc", cc}, {"country", country},
                  {"lat", std::round(lat * 1e4) / 1e4}, {"lon", std::round(lon * 1e4) / 1e4}, {"tz", tz}};
    if (elev != INT_MIN) o.insert("elev", elev);
    if (here) o.insert("here", true);
    return o;
}

Place Place::fromJson(const QJsonObject &o)
{
    Place p;
    p.id = o.value("id").toInt();
    p.name = o.value("name").toString().left(120);
    p.admin1 = o.value("admin1").toString().left(120);
    p.cc = o.value("cc").toString().left(2).toUpper();
    p.country = o.value("country").toString().left(120);
    p.tz = o.value("tz").toString().left(64);
    p.lat = o.value("lat").toDouble();
    p.lon = o.value("lon").toDouble();
    if (o.contains("elev") && o.value("elev").isDouble()) p.elev = qBound(-500, o.value("elev").toInt(), 9000);
    p.here = o.value("here").toBool();
    return p;
}

QList<Place> loadPlaces()
{
    QList<Place> out;
    for (const QJsonValue &v : readJson(placesPath()).value("places").toArray()) {
        const Place p = Place::fromJson(v.toObject());
        if (p.valid()) out.append(p);
        if (out.size() >= 24) break;
    }
    return out;
}

bool savePlaces(const QList<Place> &places)
{
    QJsonArray a;
    for (const Place &p : places) a.append(p.toJson());
    return writeJson(placesPath(), QJsonObject{{"places", a}});
}

// ---- Settings -------------------------------------------------------------------

Settings loadSettings()
{
    const QJsonObject o = readJson(settingsPath());
    Settings s;
    if (o.value("when").toString() == QLatin1String("look")) s.when = QStringLiteral("look");
    if (o.contains("askLess")) s.askLess = o.value("askLess").toBool(true);
    auto pick = [&](const char *key, const QStringList &allowed) {
        const QString v = o.value(QLatin1String(key)).toString();
        return allowed.contains(v) ? v : QString();
    };
    s.temp = pick("temp", {"C", "F"});
    s.wind = pick("wind", {"ms", "kmh", "mph", "bft"});
    s.rain = pick("rain", {"mm", "in"});
    return s;
}

bool saveSettings(const Settings &s)
{
    return writeJson(settingsPath(), QJsonObject{{"when", s.when}, {"askLess", s.askLess}, {"temp", s.temp}, {"wind", s.wind}, {"rain", s.rain}});
}

QString regionLocale()
{
    const QString base = qEnvironmentVariableIsSet("XDG_CONFIG_HOME") ? qEnvironmentVariable("XDG_CONFIG_HOME") : home() + QStringLiteral("/.config");
    QString formats = readJson(base + QStringLiteral("/zirah/shell.json")).value("prefs").toObject().value("region.formats").toString();
    if (formats.isEmpty()) formats = qEnvironmentVariable("LC_MEASUREMENT", qEnvironmentVariable("LANG"));
    return formats.section(u'.', 0, 0);
}

Units unitsFor(const Settings &s)
{
    Units u;
    const QString name = regionLocale();
    const QLocale loc(name.isEmpty() ? QLocale::system().name() : name);
    const QString country = name.section(u'_', 1, 1);
    switch (loc.measurementSystem()) {
    case QLocale::ImperialUSSystem:
        u.temp = QStringLiteral("F"); u.wind = QStringLiteral("mph"); u.rain = QStringLiteral("in");
        break;
    case QLocale::ImperialUKSystem:
        u.wind = QStringLiteral("mph");
        break;
    default:
        // The Nordic countries and a few others speak of wind in metres a second
        u.wind = QStringList{"NO", "SE", "FI", "DK", "IS", "RU", "EE", "LV", "LT", "PL", "CZ"}.contains(country) ? QStringLiteral("ms") : QStringLiteral("kmh");
    }
    if (!s.temp.isEmpty()) u.temp = s.temp;
    if (!s.wind.isEmpty()) u.wind = s.wind;
    if (!s.rain.isEmpty()) u.rain = s.rain;
    return u;
}

// ---- Words ------------------------------------------------------------------------

namespace
{
QString baseOf(const QString &symbol)
{
    QString b = symbol.section(u'_', 0, 0);
    // MET Norway's own spelling slips ("lightssleetshowersandthunder")
    if (b.startsWith(QLatin1String("lights"))) b = QStringLiteral("light") + b.mid(6);
    return b;
}
}

bool isNightSymbol(const QString &symbol) { return symbol.endsWith(QLatin1String("_night")); }

QString kindOf(const QString &symbol)
{
    const QString b = baseOf(symbol);
    const bool night = isNightSymbol(symbol);
    if (b.contains(QLatin1String("thunder"))) return QStringLiteral("thunder");
    if (b.contains(QLatin1String("sleet"))) return QStringLiteral("sleet");
    if (b.contains(QLatin1String("snow"))) return QStringLiteral("snow");
    if (b.contains(QLatin1String("rain"))) return QStringLiteral("rain");
    if (b == QLatin1String("fog")) return QStringLiteral("fog");
    if (b == QLatin1String("cloudy")) return QStringLiteral("cloud");
    if (b == QLatin1String("partlycloudy") || b == QLatin1String("fair")) return night ? QStringLiteral("nightCloud") : QStringLiteral("partly");
    if (b == QLatin1String("clearsky")) return night ? QStringLiteral("night") : QStringLiteral("sun");
    return QStringLiteral("cloud");
}

QString wordsOf(const QString &symbol)
{
    const QString b = baseOf(symbol);
    const bool night = isNightSymbol(symbol);
    if (b.isEmpty()) return QString();
    if (b == QLatin1String("clearsky")) return night ? QObject::tr("Clear") : QObject::tr("Sunny");
    if (b == QLatin1String("fair")) return night ? QObject::tr("Mostly clear") : QObject::tr("Mostly sunny");
    if (b == QLatin1String("partlycloudy")) return night ? QObject::tr("Some cloud") : QObject::tr("Partly cloudy");
    if (b == QLatin1String("cloudy")) return QObject::tr("Cloudy");
    if (b == QLatin1String("fog")) return QObject::tr("Fog");
    // Whole phrases, not "light" + a word: in Pashto the word decides the
    // adjective's ending (لږ باران, لږه واوره)
    QString rest = b, strength;
    if (rest.startsWith(QLatin1String("light"))) { strength = QStringLiteral("light"); rest = rest.mid(5); }
    else if (rest.startsWith(QLatin1String("heavy"))) { strength = QStringLiteral("heavy"); rest = rest.mid(5); }
    if (rest.startsWith(QLatin1String("ss"))) rest = rest.mid(1);   // met.no writes "lightssleet", "lightssnow"
    const bool thunder = rest.endsWith(QLatin1String("andthunder"));
    if (thunder) rest.chop(10);
    const QString k = strength + rest;
    const QString what =
        k == u"rain" ? QObject::tr("Rain") : k == u"lightrain" ? QObject::tr("Light rain") : k == u"heavyrain" ? QObject::tr("Heavy rain")
      : k == u"rainshowers" ? QObject::tr("Rain showers") : k == u"lightrainshowers" ? QObject::tr("Light rain showers") : k == u"heavyrainshowers" ? QObject::tr("Heavy rain showers")
      : k == u"sleet" ? QObject::tr("Sleet") : k == u"lightsleet" ? QObject::tr("Light sleet") : k == u"heavysleet" ? QObject::tr("Heavy sleet")
      : k == u"sleetshowers" ? QObject::tr("Sleet showers") : k == u"lightsleetshowers" ? QObject::tr("Light sleet showers") : k == u"heavysleetshowers" ? QObject::tr("Heavy sleet showers")
      : k == u"snow" ? QObject::tr("Snow") : k == u"lightsnow" ? QObject::tr("Light snow") : k == u"heavysnow" ? QObject::tr("Heavy snow")
      : k == u"snowshowers" ? QObject::tr("Snow showers") : k == u"lightsnowshowers" ? QObject::tr("Light snow showers") : k == u"heavysnowshowers" ? QObject::tr("Heavy snow showers")
      : rest;
    QString out = thunder ? QObject::tr("%1 and thunder").arg(what) : what;
    if (!out.isEmpty()) out[0] = out[0].toUpper();
    return out;
}

int weightOf(const QString &symbol)
{
    const QString b = baseOf(symbol);
    if (b.contains(QLatin1String("thunder"))) return b.startsWith(QLatin1String("heavy")) ? 9 : 8;
    if (b.contains(QLatin1String("rain")) || b.contains(QLatin1String("sleet")) || b.contains(QLatin1String("snow"))) {
        if (b.startsWith(QLatin1String("heavy"))) return 7;
        if (b.startsWith(QLatin1String("light"))) return 5;
        return 6;
    }
    if (b == QLatin1String("fog")) return 4;
    if (b == QLatin1String("cloudy")) return 3;
    if (b == QLatin1String("partlycloudy")) return 2;
    if (b == QLatin1String("fair")) return 1;
    return 0;
}

QString compassWords(double d)
{
    if (!std::isfinite(d)) return QString();
    static const char *const names[] = {QT_TRANSLATE_NOOP("wx", "north"), QT_TRANSLATE_NOOP("wx", "north-east"), QT_TRANSLATE_NOOP("wx", "east"),
                                        QT_TRANSLATE_NOOP("wx", "south-east"), QT_TRANSLATE_NOOP("wx", "south"), QT_TRANSLATE_NOOP("wx", "south-west"),
                                        QT_TRANSLATE_NOOP("wx", "west"), QT_TRANSLATE_NOOP("wx", "north-west")};
    // fmod keeps the sign: a direction below -382.5° (a bad reply) would give a
    // negative index, so bring it into 0…360 first
    double a = std::fmod(d + 22.5, 360.0);
    if (a < 0) a += 360.0;
    const int i = std::clamp(int(a / 45), 0, 7);
    return QObject::tr(names[i]);
}

int beaufort(double ms)
{
    static const double limits[] = {0.5, 1.6, 3.4, 5.5, 8.0, 10.8, 13.9, 17.2, 20.8, 24.5, 28.5, 32.7};
    int b = 0;
    while (b < 12 && ms >= limits[b]) ++b;
    return b;
}

double feelsLike(double t, double w, double h)
{
    if (!std::isfinite(t)) return t;
    const double kmh = std::isfinite(w) ? w * 3.6 : 0;
    if (t <= 10 && kmh > 4.8) {
        const double v = std::pow(kmh, 0.16);
        return 13.12 + 0.6215 * t - 11.37 * v + 0.3965 * t * v;
    }
    if (t >= 27 && std::isfinite(h)) {
        const double f = t * 9 / 5 + 32;
        const double hi = -42.379 + 2.04901523 * f + 10.14333127 * h - 0.22475541 * f * h - 0.00683783 * f * f - 0.05481717 * h * h
                          + 0.00122874 * f * f * h + 0.00085282 * f * h * h - 0.00000199 * f * f * h * h;
        return (hi - 32) * 5 / 9;
    }
    return t;
}

// ---- The sun (NOAA's general solar position formulas) --------------------------------

namespace
{
struct SolarDay { double eqtime, decl; };
SolarDay solar(int dayOfYear, double hourUtc, int daysInYear)
{
    const double g = 2 * kPi / daysInYear * (dayOfYear - 1 + (hourUtc - 12) / 24);
    SolarDay s;
    s.eqtime = 229.18 * (0.000075 + 0.001868 * std::cos(g) - 0.032077 * std::sin(g) - 0.014615 * std::cos(2 * g) - 0.040849 * std::sin(2 * g));
    s.decl = 0.006918 - 0.399912 * std::cos(g) + 0.070257 * std::sin(g) - 0.006758 * std::cos(2 * g) + 0.000907 * std::sin(2 * g)
             - 0.002697 * std::cos(3 * g) + 0.00148 * std::sin(3 * g);
    return s;
}
}

SunDay sunOn(double lat, double lon, const QDate &localDate, const QTimeZone &tz)
{
    SunDay d;
    // the sun's position at the place's own noon that day
    const double noonUtc = 12 - lon / 15;
    const SolarDay s = solar(localDate.dayOfYear(), noonUtc, localDate.daysInYear());
    const double x = std::cos(rad(90.833)) / (std::cos(rad(lat)) * std::cos(s.decl)) - std::tan(rad(lat)) * std::tan(s.decl);
    if (x > 1) { d.polarNight = true; return d; }
    if (x < -1) { d.polarDay = true; d.daylightSecs = 86400; return d; }
    const double ha = deg(std::acos(x));
    const double riseMin = 720 - 4 * (lon + ha) - s.eqtime;
    const double setMin = 720 - 4 * (lon - ha) - s.eqtime;
    const QDateTime midnight(localDate, QTime(0, 0), QTimeZone::UTC);
    d.rise = midnight.addSecs(qint64(std::round(riseMin * 60)));
    d.set = midnight.addSecs(qint64(std::round(setMin * 60)));
    // A place far from Greenwich: keep both on the local date
    const QDate onRise = d.rise.toTimeZone(tz).date();
    if (onRise < localDate) { d.rise = d.rise.addDays(1); d.set = d.set.addDays(1); }
    else if (onRise > localDate) { d.rise = d.rise.addDays(-1); d.set = d.set.addDays(-1); }
    d.daylightSecs = d.rise.secsTo(d.set);
    return d;
}

bool sunUp(double lat, double lon, const QDateTime &when)
{
    const QDateTime u = when.toUTC();
    const double hour = u.time().hour() + u.time().minute() / 60.0 + u.time().second() / 3600.0;
    const SolarDay s = solar(u.date().dayOfYear(), hour, u.date().daysInYear());
    const double tst = hour * 60 + s.eqtime + 4 * lon;
    const double ha = rad(tst / 4 - 180);
    const double cz = std::sin(rad(lat)) * std::sin(s.decl) + std::cos(rad(lat)) * std::cos(s.decl) * std::cos(ha);
    return deg(std::acos(qBound(-1.0, cz, 1.0))) < 90.833;
}

// ---- What is sent ------------------------------------------------------------------

QByteArray userAgent()
{
    static QByteArray ua;
    if (!ua.isEmpty()) return ua;
    QString version;
    QFile f(QStringLiteral("/usr/lib/os-release"));
    if (f.open(QIODevice::ReadOnly)) {
        for (const QByteArray &line : f.readAll().split('\n')) {
            const int eq = line.indexOf('=');
            if (eq <= 0) continue;
            const QByteArray key = line.left(eq);
            const QString value = QString::fromUtf8(line.mid(eq + 1)).remove(u'"').trimmed();
            // Zirah's own version (mkosi's ImageVersion), never Debian's VERSION_ID
            if (key == "IMAGE_VERSION" && !value.isEmpty()) { version = value; break; }
        }
    }
    static const QRegularExpression plain(QStringLiteral("^[0-9A-Za-z.~+-]{1,24}$"));
    if (!plain.match(version).hasMatch()) version = QStringLiteral(WX_VERSION);
    ua = "Zirah-Weather/" + version.toLatin1() + " https://github.com/shafqatu/Zirah";
    return ua;
}

bool nordic(const QString &cc)
{
    return cc == QLatin1String("NO") || cc == QLatin1String("SE") || cc == QLatin1String("FI") || cc == QLatin1String("DK");
}
}
