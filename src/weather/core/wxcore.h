#pragma once
// Zirah Weather's shared basics (the app, the fetcher and the shell):
// where things are kept, your places, the settings, units, MET Norway's
// symbols in plain words, and the sun.
//
//   ~/.config/zirah/weather/places.json   your places, in order (the first is
//       the one in the top bar): {"places": [{id, name, admin1, cc, country,
//       lat, lon, elev?, tz, here?}]} (id 0: typed coordinates)
//   ~/.config/zirah/weather/settings.json {when: "use"|"look", askLess: bool,
//       temp: ""|"C"|"F", wind: ""|"ms"|"kmh"|"mph"|"bft", rain: ""|"mm"|"in"}
//       ("" follows Language & Region)
//   ~/.cache/zirah/weather/               what the fetcher brought (wxcache.h)
//
// Nothing here goes online: only zirah-weather-fetch does, behind its walls.
#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QTimeZone>
#include <QVariantMap>

#include <climits>
#include <cmath>

namespace wx
{
QString configDir();
QString cacheDir();

// ---- Places -----------------------------------------------------------------

struct Place
{
    int id = 0;                  // GeoNames id; 0 for typed coordinates
    QString name, admin1, cc, country, tz;
    double lat = 0, lon = 0;
    int elev = INT_MIN;          // metres; INT_MIN: not known (MET uses its own map)
    bool here = false;           // "Here": the person's own place

    bool valid() const { return !name.isEmpty() && std::abs(lat) <= 90 && std::abs(lon) <= 180 && (lat != 0 || lon != 0); }
    /** What is sent: the coordinates rounded to two decimals (about 1 km). */
    double sendLat() const;
    double sendLon() const;
    /** The cache's name for this place's forecast ("59.91_10.75"). */
    QString key() const;
    QTimeZone zone() const;
    QJsonObject toJson() const;
    QVariantMap toMap() const { return toJson().toVariantMap(); }
    static Place fromJson(const QJsonObject &o);
    static Place fromMap(const QVariantMap &m) { return fromJson(QJsonObject::fromVariantMap(m)); }
};

QList<Place> loadPlaces();
bool savePlaces(const QList<Place> &places);
QString placesPath();

// ---- Settings ---------------------------------------------------------------

struct Settings
{
    QString when = QStringLiteral("use");   // "use": while the computer is in use; "look": only when you look
    bool askLess = true;                     // on metered networks: every 3 hours, first place only
    QString temp, wind, rain;                // "" follows Language & Region
};
Settings loadSettings();
bool saveSettings(const Settings &s);
QString settingsPath();

/** The units in force: from the settings, or from Language & Region (shell.json's
 *  region.formats, then LANG): °F, mph and inches in the US and a few others. */
struct Units
{
    QString temp = QStringLiteral("C"), wind = QStringLiteral("ms"), rain = QStringLiteral("mm");
};
Units unitsFor(const Settings &s);
QString regionLocale();

// ---- Words and numbers ------------------------------------------------------

/** MET Norway's symbol ("lightrainshowers_day") as a picture kind: sun, partly,
 *  cloud, rain, snow, sleet, fog, thunder, night, nightCloud. */
QString kindOf(const QString &symbol);
/** … and in plain words ("Light rain showers"). */
QString wordsOf(const QString &symbol);
/** How bad the weather of a symbol is, for picking a day's picture (0 fair … 9 thunder). */
int weightOf(const QString &symbol);
bool isNightSymbol(const QString &symbol);

QString compassWords(double degrees);   // "south-west": where the wind comes from
int beaufort(double ms);
/** "Feels like": wind chill below 10 °C with wind, heat index above 27 °C. */
double feelsLike(double tempC, double windMs, double humidity);

// ---- The sun -----------------------------------------------------------------

struct SunDay
{
    QDateTime rise, set;      // in UTC; invalid when the sun doesn't rise or set that day
    bool polarDay = false, polarNight = false;
    qint64 daylightSecs = 0;
};
/** Sunrise and sunset at a place on a local date (NOAA's formulas, worked out here). */
SunDay sunOn(double lat, double lon, const QDate &localDate, const QTimeZone &tz);
/** Is the sun up at this moment? */
bool sunUp(double lat, double lon, const QDateTime &when);

// ---- What is sent -----------------------------------------------------------

/** "Zirah-Weather/0.21.1 https://github.com/shafqatu/Zirah": the app's name and
 *  version, the same on every computer, never anything about the person. */
QByteArray userAgent();
/** Norway, Sweden, Finland, Denmark: hourly forecasts and radar (Nowcast). */
bool nordic(const QString &cc);
}
