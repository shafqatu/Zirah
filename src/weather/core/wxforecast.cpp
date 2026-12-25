#include "wxforecast.h"
#include "../../language/clockrule.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>

namespace wx
{
namespace
{
QJsonObject readJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > (8 << 20)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

qint64 isoSecs(const QString &s)
{
    QDateTime d = QDateTime::fromString(s, Qt::ISODate);
    return d.isValid() ? d.toSecsSinceEpoch() : 0;
}

void put(QJsonObject &o, const char *key, const QJsonObject &from, const char *name)
{
    const QJsonValue v = from.value(QLatin1String(name));
    if (v.isDouble() && std::isfinite(v.toDouble())) o.insert(QLatin1String(key), std::round(v.toDouble() * 100) / 100);
}

double num(const QJsonObject &o, const char *key)
{
    const QJsonValue v = o.value(QLatin1String(key));
    return v.isDouble() ? v.toDouble() : NAN;
}

Step stepOf(const QJsonObject &o)
{
    Step s;
    s.t = qint64(o.value("t").toDouble());
    s.span = o.value("span").toInt();
    s.temp = num(o, "temp"); s.feels = num(o, "feels"); s.mm = num(o, "mm"); s.mmMax = num(o, "mmMax");
    s.pct = num(o, "pct"); s.thunder = num(o, "thunder"); s.tmax = num(o, "tmax"); s.tmin = num(o, "tmin");
    s.wind = num(o, "wind"); s.gust = num(o, "gust"); s.dir = num(o, "dir"); s.hum = num(o, "hum");
    s.dew = num(o, "dew"); s.pres = num(o, "pres"); s.uv = num(o, "uv"); s.cloud = num(o, "cloud");
    s.sym = o.value("sym").toString();
    return s;
}

QString dayVariant(const QString &sym)
{
    const QString b = sym.section(u'_', 0, 0);
    if (sym.contains(u'_')) return b + QStringLiteral("_day");
    return sym;
}

double maxOf(double a, double b) { return std::isfinite(a) ? (std::isfinite(b) ? std::max(a, b) : a) : b; }
double minOf(double a, double b) { return std::isfinite(a) ? (std::isfinite(b) ? std::min(a, b) : a) : b; }
}

QString forecastPath(const Place &p) { return cacheDir() + QStringLiteral("/forecast-") + p.key() + QStringLiteral(".json"); }
QString nowcastPath(const Place &p) { return cacheDir() + QStringLiteral("/nowcast-") + p.key() + QStringLiteral(".json"); }

QJsonObject normalizeForecast(const QJsonObject &met)
{
    const QJsonObject props = met.value("properties").toObject();
    QJsonArray series;
    for (const QJsonValue &v : props.value("timeseries").toArray()) {
        const QJsonObject ts = v.toObject();
        const qint64 t = isoSecs(ts.value("time").toString());
        if (!t) continue;
        const QJsonObject data = ts.value("data").toObject();
        const QJsonObject inst = data.value("instant").toObject().value("details").toObject();
        const QJsonObject h1 = data.value("next_1_hours").toObject();
        const QJsonObject h6 = data.value("next_6_hours").toObject();
        QJsonObject o{{"t", double(t)}};
        put(o, "temp", inst, "air_temperature");
        put(o, "feels", inst, "apparent_air_temperature");
        put(o, "wind", inst, "wind_speed");
        put(o, "gust", inst, "wind_speed_of_gust");
        put(o, "dir", inst, "wind_from_direction");
        put(o, "hum", inst, "relative_humidity");
        put(o, "dew", inst, "dew_point_temperature");
        put(o, "pres", inst, "air_pressure_at_sea_level");
        put(o, "uv", inst, "ultraviolet_index_clear_sky");
        put(o, "cloud", inst, "cloud_area_fraction");
        const QJsonObject h6d = h6.value("details").toObject();
        if (!h1.isEmpty()) {
            const QJsonObject d = h1.value("details").toObject();
            o.insert("span", 1);
            o.insert("sym", h1.value("summary").toObject().value("symbol_code").toString().left(48));
            put(o, "mm", d, "precipitation_amount");
            put(o, "mmMax", d, "precipitation_amount_max");
            put(o, "pct", d, "probability_of_precipitation");
            put(o, "thunder", d, "probability_of_thunder");
        } else if (!h6.isEmpty()) {
            o.insert("span", 6);
            o.insert("sym", h6.value("summary").toObject().value("symbol_code").toString().left(48));
            put(o, "mm", h6d, "precipitation_amount");
            put(o, "mmMax", h6d, "precipitation_amount_max");
            put(o, "pct", h6d, "probability_of_precipitation");
        } else {
            o.insert("span", 0);
        }
        put(o, "tmax", h6d, "air_temperature_max");
        put(o, "tmin", h6d, "air_temperature_min");
        series.append(o);
        if (series.size() >= 400) break;
    }
    return QJsonObject{{"v", 1}, {"updated", double(isoSecs(props.value("meta").toObject().value("updated_at").toString()))}, {"series", series}};
}

QJsonObject normalizeNowcast(const QJsonObject &met)
{
    const QJsonObject props = met.value("properties").toObject();
    const QString cov = props.value("meta").toObject().value("radar_coverage").toString();
    QJsonArray steps;
    for (const QJsonValue &v : props.value("timeseries").toArray()) {
        const QJsonObject ts = v.toObject();
        const qint64 t = isoSecs(ts.value("time").toString());
        const QJsonValue rate = ts.value("data").toObject().value("instant").toObject().value("details").toObject().value("precipitation_rate");
        if (!t || !rate.isDouble()) continue;
        steps.append(QJsonObject{{"t", double(t)}, {"rate", std::round(rate.toDouble() * 100) / 100}});
        if (steps.size() >= 60) break;
    }
    return QJsonObject{{"v", 1}, {"coverage", cov == QLatin1String("ok") ? QStringLiteral("ok") : cov.contains(QLatin1String("no")) ? QStringLiteral("none") : QStringLiteral("unavailable")},
                       {"steps", steps}};
}

// ---- Reading --------------------------------------------------------------------

bool Forecast::load(const Place &p)
{
    m_place = p;
    m_steps.clear();
    m_now.clear();
    const QJsonObject o = readJson(forecastPath(p));
    if (o.value("v").toInt() != 1) return false;
    m_fetched = qint64(o.value("checked").toDouble(o.value("fetched").toDouble()));
    m_expires = qint64(o.value("expires").toDouble());
    m_updated = qint64(o.value("updated").toDouble());
    for (const QJsonValue &v : o.value("series").toArray()) {
        const Step s = stepOf(v.toObject());
        if (s.t) m_steps.append(s);
    }
    std::sort(m_steps.begin(), m_steps.end(), [](const Step &a, const Step &b) { return a.t < b.t; });
    const QJsonObject n = readJson(nowcastPath(p));
    if (n.value("v").toInt() == 1) {
        m_coverage = n.value("coverage").toString();
        m_nowFetched = qint64(n.value("checked").toDouble(n.value("fetched").toDouble()));
        for (const QJsonValue &v : n.value("steps").toArray()) {
            const QJsonObject s = v.toObject();
            m_now.append({qint64(s.value("t").toDouble()), s.value("rate").toDouble()});
        }
    }
    return loaded();
}

bool Forecast::stale(qint64 now) const
{
    return !loaded() || now - m_fetched > 6 * 3600 || (m_expires && now - m_expires > 3600);
}

Step Forecast::at(qint64 t) const
{
    const Step *six = nullptr;
    const Step *before = nullptr;
    for (const Step &s : m_steps) {
        if (s.span == 1 && t >= s.t && t < s.t + 3600) return s;
        if (s.span == 6 && t >= s.t && t < s.t + 6 * 3600) six = &s;
        if (s.t <= t) before = &s;
    }
    if (six) return *six;
    if (before) return *before;
    return m_steps.isEmpty() ? Step() : m_steps.first();
}

QList<Step> Forecast::hours(qint64 from, int n) const
{
    QList<Step> out;
    const qint64 start = from - from % 3600;
    for (int h = 0; h < n; ++h) {
        const qint64 t = start + qint64(h) * 3600;
        const Step *hit = nullptr;
        int idx = -1;
        for (int i = 0; i < m_steps.size(); ++i) {
            const Step &s = m_steps[i];
            if (s.span == 1 && s.t == t) { hit = &s; break; }
            if (s.span == 6 && t >= s.t && t < s.t + 6 * 3600) { hit = &s; idx = i; }
        }
        if (!hit) {
            if (h == 0) { const Step a = at(t); if (a.t) { Step c = a; c.t = t; out.append(c); continue; } }
            break;
        }
        Step c = *hit;
        if (c.span == 6) {
            // spread the six hours: temperature between this step and the next
            const double f = double(t - hit->t) / (6 * 3600);
            if (idx + 1 < m_steps.size() && std::isfinite(m_steps[idx + 1].temp) && std::isfinite(hit->temp))
                c.temp = hit->temp + (m_steps[idx + 1].temp - hit->temp) * f;
            if (std::isfinite(c.mm)) c.mm = c.mm / 6;
            c.t = t;
            c.span = 1;
        }
        out.append(c);
    }
    return out;
}

QList<Day> Forecast::days(qint64 from, int n) const
{
    const QTimeZone tz = m_place.zone();
    const QDate first = QDateTime::fromSecsSinceEpoch(from, tz).date();
    QList<Day> out;
    for (int i = 0; i < n; ++i) { Day d; d.date = first.addDays(i); out.append(d); }
    struct Cover { QHash<QString, int> hours; };
    QList<Cover> day(n), daytime(n);
    const qint64 fromHour = from - from % 3600;
    for (const Step &s : m_steps) {
        if (s.span == 0 || s.t + s.span * 3600 <= fromHour) continue;
        const QDateTime local = QDateTime::fromSecsSinceEpoch(s.t, tz);
        const int i = int(first.daysTo(local.date()));
        if (i < 0 || i >= n) continue;
        Day &d = out[i];
        d.hi = maxOf(d.hi, s.temp);
        d.lo = minOf(d.lo, s.temp);
        if (s.span == 6) { d.hi = maxOf(d.hi, s.tmax); d.lo = minOf(d.lo, s.tmin); }
        if (std::isfinite(s.mm)) d.mm += s.mm;
        d.pct = maxOf(d.pct, s.pct);
        d.wind = maxOf(d.wind, s.wind);
        d.gust = maxOf(d.gust, s.gust);
        d.uv = maxOf(d.uv, s.uv);
        if (!s.sym.isEmpty()) {
            const QString sym = dayVariant(s.sym);
            day[i].hours[sym] += s.span;
            const int hr = local.time().hour();
            if (hr + s.span > 6 && hr < 21) daytime[i].hours[sym] += s.span;
        }
    }
    for (int i = 0; i < n; ++i) {
        const QHash<QString, int> &h = daytime[i].hours.isEmpty() ? day[i].hours : daytime[i].hours;
        QString best, most;
        int bestW = -1, mostH = 0;
        for (auto it = h.constBegin(); it != h.constEnd(); ++it) {
            if (it.value() >= 3 && weightOf(it.key()) > bestW) { bestW = weightOf(it.key()); best = it.key(); }
            if (it.value() > mostH) { mostH = it.value(); most = it.key(); }
        }
        out[i].sym = best.isEmpty() ? most : best;
    }
    // only days the forecast reaches
    while (!out.isEmpty() && !std::isfinite(out.last().hi)) out.removeLast();
    return out;
}

QString clockText(qint64 t, const QTimeZone &tz, bool h24)
{
    const QTime time = QDateTime::fromSecsSinceEpoch(t, tz).time();
    if (h24) return time.toString(QStringLiteral("HH:mm"));
    const int h = time.hour() % 12 == 0 ? 12 : time.hour() % 12;
    const QString ap = time.hour() < 12 ? QStringLiteral("am") : QStringLiteral("pm");
    return time.minute() ? QStringLiteral("%1:%2 %3").arg(h).arg(time.minute(), 2, 10, QLatin1Char('0')).arg(ap) : QStringLiteral("%1 %2").arg(h).arg(ap);
}

bool timeTwentyFour()
{
    const QString base = qEnvironmentVariableIsSet("XDG_CONFIG_HOME") ? qEnvironmentVariable("XDG_CONFIG_HOME") : QDir::homePath() + QStringLiteral("/.config");
    const QJsonObject prefs = readJson(base + QStringLiteral("/zirah/shell.json")).value("prefs").toObject();
    // The person's choice, else their formats' language's (Control Panel ›
    // Language & Region): "2 pm" in American English, "14:00" in German
    return zirah::clockrule::twentyFour(zirah::clockrule::choice(prefs.value("clock.hours").toVariant(), prefs.value("clock.24h").toVariant()),
                                        zirah::clockrule::timeLocale(prefs.value("region.formats").toString()));
}

QString Forecast::rainSentence(qint64 from, bool h24) const
{
    const QList<Step> hs = hours(from, 24);
    if (hs.isEmpty()) return QString();
    const QTimeZone tz = m_place.zone();
    auto wet = [](const Step &s) { return std::isfinite(s.mm) && s.mm >= 0.1; };
    // what falls: rain, snow or sleet, by the wet hours' pictures
    QHash<QString, int> kinds;
    for (const Step &s : hs)
        if (wet(s)) { const QString k = kindOf(s.sym); kinds[k == QLatin1String("snow") || k == QLatin1String("sleet") ? k : QStringLiteral("rain")]++; }
    if (kinds.isEmpty()) return QObject::tr("Dry for the next 24 hours.");
    QString what = QStringLiteral("rain");
    int most = 0;
    for (auto it = kinds.constBegin(); it != kinds.constEnd(); ++it) if (it.value() > most) { most = it.value(); what = it.key(); }
    const QString What = what == QLatin1String("snow") ? QObject::tr("Snow") : what == QLatin1String("sleet") ? QObject::tr("Sleet") : QObject::tr("Rain");
    const QString lower = What.toLower();
    // the wet runs
    struct Run { int a, b; double mm; };
    QList<Run> runs;
    for (int i = 0; i < hs.size(); ++i) {
        if (!wet(hs[i])) continue;
        Run r{i, i, 0};
        while (r.b + 1 < hs.size() && wet(hs[r.b + 1])) ++r.b;
        for (int k = r.a; k <= r.b; ++k) r.mm += hs[k].mm;
        runs.append(r);
        i = r.b;
    }
    // runs only an hour apart are one
    for (int i = 1; i < runs.size(); ++i)
        if (runs[i].a - runs[i - 1].b <= 2) { runs[i - 1].b = runs[i].b; runs[i - 1].mm += runs[i].mm; runs.removeAt(i--); }
    auto at = [&](int i) { return clockText(hs.value(qMin(i, int(hs.size()) - 1)).t + (i >= hs.size() ? 3600 : 0), tz, h24); };
    auto amount = [&](double mm) {
        if (mm < 0.5) return QObject::tr("a little");
        return QObject::tr("about %1 mm").arg(mm < 2 ? QString::number(mm, 'f', 1) : QString::number(std::round(mm)));
    };
    const Run &r0 = runs.first();
    if (r0.a == 0) {
        if (r0.b >= hs.size() - 1) return QObject::tr("%1 for the next 24 hours, %2.").arg(What, amount(r0.mm));
        QString s = QObject::tr("%1 until about %2").arg(What, at(r0.b + 1));
        if (runs.size() == 1) return s + QObject::tr(", then dry.");
        const Run &r1 = runs[1];
        return s + QObject::tr(", dry until %1, then %2 again (%3 by %4).").arg(at(r1.a), lower, amount(r1.mm), at(r1.b + 1));
    }
    QString s = QObject::tr("Dry until about %1, then %2 (%3 by %4)").arg(at(r0.a), lower, amount(r0.mm), at(r0.b + 1));
    if (runs.size() > 1) s += QObject::tr("; more from %1").arg(at(runs[1].a));
    return s + u'.';
}

QString Forecast::pressureTrend(qint64 from) const
{
    const Step a = at(from), b = at(from + 3 * 3600);
    if (!std::isfinite(a.pres) || !std::isfinite(b.pres)) return QString();
    const double d = b.pres - a.pres;
    return d <= -1 ? QStringLiteral("falling") : d >= 1 ? QStringLiteral("rising") : QStringLiteral("steady");
}

bool Forecast::nowcastOk(qint64 now) const
{
    return m_coverage == QLatin1String("ok") && !m_now.isEmpty() && now - m_nowFetched < 30 * 60 && m_now.last().first > now;
}

QString Forecast::nowcastSentence(qint64 now, bool h24) const
{
    if (!nowcastOk(now)) return QString();
    const QTimeZone tz = m_place.zone();
    bool wetNow = false;
    qint64 change = 0;
    bool first = true;
    for (const auto &[t, rate] : m_now) {
        if (t + 300 < now) continue;
        const bool wet = rate >= 0.1;
        if (first) { wetNow = wet; first = false; continue; }
        if (wet != wetNow) { change = t; break; }
    }
    if (first) return QString();
    const int mins = change ? int((change - now + 150) / 300) * 5 : 0;   // to five minutes
    if (wetNow) return change ? QObject::tr("Rain for about %1 minutes, then dry").arg(qMax(5, mins)) : QObject::tr("Rain for the next 90 minutes");
    return change ? QObject::tr("Dry for about %1 minutes, then rain from %2").arg(qMax(5, mins)).arg(clockText(change, tz, h24)) : QObject::tr("No rain in the next 90 minutes");
}
}
