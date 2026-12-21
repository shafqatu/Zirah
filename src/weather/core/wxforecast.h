#pragma once
// A place's forecast as the fetcher keeps it (~/.cache/zirah/weather/
// forecast-<key>.json, nowcast-<key>.json), and what the app and the shell
// make of it: now, the next hours, the nine days, a sentence about rain.
//
// forecast-<key>.json: {v: 1, lat, lon, alt, fetched, checked, expires,
//   lastModified, updated (MET's model time), series: [{t, span (1 or 6
//   hours; 0 for the last instant-only steps), temp, feels, sym, mm, mmMax,
//   pct, thunder, tmax, tmin, wind, gust, dir, hum, dew, pres, uv, cloud}]}
//   (times in seconds since 1970, UTC; missing numbers left out)
// nowcast-<key>.json: {v: 1, fetched, expires, lastModified, coverage ("ok",
//   "none", "unavailable"), steps: [{t, rate (mm/h)}]}
#include "wxcore.h"

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <cmath>

namespace wx
{
struct Step
{
    qint64 t = 0;
    int span = 0;
    double temp = NAN, feels = NAN, mm = NAN, mmMax = NAN, pct = NAN, thunder = NAN, tmax = NAN, tmin = NAN;
    double wind = NAN, gust = NAN, dir = NAN, hum = NAN, dew = NAN, pres = NAN, uv = NAN, cloud = NAN;
    QString sym;
};

struct Day
{
    QDate date;
    double hi = NAN, lo = NAN, mm = 0, pct = NAN, wind = NAN, gust = NAN, uv = NAN;
    QString sym;
};

/** MET Norway's Locationforecast 2.0 "complete" answer, kept small. */
QJsonObject normalizeForecast(const QJsonObject &met);
/** MET Norway's Nowcast 2.0 "complete" answer, kept small. */
QJsonObject normalizeNowcast(const QJsonObject &met);

QString forecastPath(const Place &p);
QString nowcastPath(const Place &p);

class Forecast
{
  public:
    bool load(const Place &p);
    bool loaded() const { return !m_steps.isEmpty(); }
    const Place &place() const { return m_place; }

    qint64 fetched() const { return m_fetched; }   // last answer (200 or 304), seconds since 1970
    qint64 expires() const { return m_expires; }
    qint64 updated() const { return m_updated; }
    /** Older than its Expires time by more than an hour, or older than 6 hours. */
    bool stale(qint64 now) const;

    /** The step that covers this moment (hourly first). */
    Step at(qint64 t) const;
    /** Hour by hour from the hour that has begun, N of them; 6-hour steps
     *  are spread over their hours where hourly ones end. */
    QList<Step> hours(qint64 from, int n) const;
    /** Day by day in the place's time zone, from the day of FROM. */
    QList<Day> days(qint64 from, int n) const;
    /** "Rain until about 14:00, then dry; rain again from 21:00 (about 4 mm by 03:00)." */
    QString rainSentence(qint64 from, bool h24) const;
    /** Air pressure 3 hours on: "rising", "falling" or "steady". */
    QString pressureTrend(qint64 from) const;

    // Nowcast (Norway, Sweden, Finland, Denmark): the next 90 minutes from radar
    bool nowcastOk(qint64 now) const;
    QList<QPair<qint64, double>> nowcast() const { return m_now; }
    QString nowcastSentence(qint64 now, bool h24) const;

  private:
    Place m_place;
    QList<Step> m_steps;
    qint64 m_fetched = 0, m_expires = 0, m_updated = 0;
    QList<QPair<qint64, double>> m_now;
    qint64 m_nowFetched = 0;
    QString m_coverage;
};

/** "14:00" or "2 pm" in the place's time zone. */
QString clockText(qint64 t, const QTimeZone &tz, bool h24);
bool timeTwentyFour();
}
