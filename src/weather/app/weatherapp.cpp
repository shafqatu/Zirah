#include "weatherapp.h"
#include "language.h"

#include "places.h"

#include <QCoreApplication>
#include <QJSEngine>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QLocale>
#include <QUrl>

#include <cmath>

using namespace wx;

namespace
{
qint64 nowSecs() { return QDateTime::currentSecsSinceEpoch(); }

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > (4 << 20)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

QString shellJson()
{
    const QString base = qEnvironmentVariableIsSet("XDG_CONFIG_HOME") ? qEnvironmentVariable("XDG_CONFIG_HOME") : QDir::homePath() + QStringLiteral("/.config");
    return base + QStringLiteral("/zirah/shell.json");
}

QString minus(QString s) { return s.replace(u'-', QChar(0x2212)); }

QString durationText(qint64 secs)
{
    const qint64 h = secs / 3600, m = (secs % 3600) / 60;
    if (h <= 0) return QObject::tr("%1 min").arg(m);
    return m ? QObject::tr("%1 h %2 min").arg(h).arg(m) : QObject::tr("%1 h").arg(h);
}

QString levelName(const QString &level)
{
    return level == QLatin1String("red") ? QObject::tr("Red") : level == QLatin1String("orange") ? QObject::tr("Orange") : QObject::tr("Yellow");
}

QString fetchProgram()
{
    const QString env = qEnvironmentVariable("ZIRAH_WEATHER_FETCH");
    if (!env.isEmpty()) return env;
    const QString beside = QCoreApplication::applicationDirPath() + QStringLiteral("/zirah-weather-fetch");
    if (!QCoreApplication::applicationDirPath().startsWith(QLatin1String("/usr/")) && QFileInfo::exists(beside)) return beside;
    return QStringLiteral("/usr/libexec/zirah-weather-fetch");
}
}

// Before the members go: a helper still running is killed as its QProcess is
// destroyed, and its "finished" would run our handler on members already freed
// (the fault that stopped Notes on quit, there through a socket; 25 Dec 2026)
WeatherApp::~WeatherApp()
{
    m_fetch.disconnect();
    if (m_fetch.state() != QProcess::NotRunning) {
        m_fetch.kill();
        m_fetch.waitForFinished(1000);
    }
}

WeatherApp::WeatherApp(QObject *parent) : QObject(parent)
{
    m_reloadSoon.setSingleShot(true);
    m_reloadSoon.setInterval(250);
    connect(&m_reloadSoon, &QTimer::timeout, this, &WeatherApp::reload);
    // The clock moves on: "now" and the hours follow
    m_tick.setInterval(60 * 1000);
    connect(&m_tick, &QTimer::timeout, this, &WeatherApp::rebuild);
    m_tick.start();
    // While the window is open: ask the fetcher every five minutes (it asks
    // MET Norway again only once an answer has expired)
    m_lookTimer.setInterval(5 * 60 * 1000);
    connect(&m_lookTimer, &QTimer::timeout, this, [this] { runFetch(QStringLiteral("look")); });
    m_lookTimer.start();

    QDir().mkpath(cacheDir());
    QDir().mkpath(configDir());
    m_watch.addPath(cacheDir());
    m_watch.addPath(configDir());
    if (QFileInfo::exists(shellJson())) m_watch.addPath(shellJson());
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, [this] { m_reloadSoon.start(); });
    connect(&m_watch, &QFileSystemWatcher::fileChanged, this, [this](const QString &path) {
        if (!m_watch.files().contains(path) && QFileInfo::exists(path)) m_watch.addPath(path);
        m_reloadSoon.start();
    });
    connect(&m_fetch, &QProcess::finished, this, [this] {
        emit fetchingChanged();
        reload();
        if (!m_pendingWhy.isEmpty()) { const QString why = m_pendingWhy; m_pendingWhy.clear(); runFetch(why); }
    });
    connect(&m_fetch, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) { emit fetchingChanged(); emit message(tr("Weather’s fetcher isn’t installed, so nothing new can come.")); }
    });
    m_fetch.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    reload();
    QTimer::singleShot(400, this, [this] { runFetch(QStringLiteral("look")); });
}

WeatherApp *WeatherApp::instance()
{
    static WeatherApp *app = new WeatherApp(nullptr);
    return app;
}

WeatherApp *WeatherApp::create(QQmlEngine *, QJSEngine *)
{
    WeatherApp *app = instance();
    QJSEngine::setObjectOwnership(app, QJSEngine::CppOwnership);
    return app;
}

void WeatherApp::runFetch(const QString &why)
{
    if (m_list.isEmpty()) return;
    if (m_fetch.state() != QProcess::NotRunning) { m_pendingWhy = why; return; }
    m_fetch.start(fetchProgram(), {QStringLiteral("--why"), why, QStringLiteral("--nowcast")});
    emit fetchingChanged();
}

void WeatherApp::refresh() { runFetch(QStringLiteral("refresh")); }

void WeatherApp::reload()
{
    m_list = loadPlaces();
    m_settings = loadSettings();
    m_h24 = timeTwentyFour();
    if (m_current >= m_list.size()) m_current = qMax(0, int(m_list.size()) - 1);
    rebuild();
}

QVariantMap WeatherApp::place() const
{
    if (m_current < 0 || m_current >= m_list.size()) return {};
    QVariantMap m = m_list[m_current].toMap();
    m.insert("index", m_current);
    return m;
}

void WeatherApp::select(int index)
{
    if (index < 0 || index >= m_list.size() || index == m_current) return;
    m_current = index;
    rebuild();
}

// ---- Units ------------------------------------------------------------------------

double WeatherApp::tempValue(double c) const
{
    if (!std::isfinite(c)) return c;
    return unitsFor(m_settings).temp == QLatin1String("F") ? c * 9 / 5 + 32 : c;
}

QString WeatherApp::temp(double c) const
{
    if (!std::isfinite(c)) return QStringLiteral("–");
    const long v = std::lround(tempValue(c));
    return minus(QString::number(v == 0 ? 0 : v)) + u'°';
}

QString WeatherApp::wind(double ms) const
{
    if (!std::isfinite(ms)) return QStringLiteral("–");
    const QString u = unitsFor(m_settings).wind;
    if (u == QLatin1String("kmh")) return QString::number(std::lround(ms * 3.6));
    if (u == QLatin1String("mph")) return QString::number(std::lround(ms * 2.23694));
    if (u == QLatin1String("bft")) return QString::number(beaufort(ms));
    return QString::number(std::lround(ms));
}

QString WeatherApp::windUnit() const
{
    const QString u = unitsFor(m_settings).wind;
    return u == QLatin1String("kmh") ? tr("km/h") : u == QLatin1String("mph") ? tr("mph") : u == QLatin1String("bft") ? tr("Beaufort") : tr("m/s");
}

QString WeatherApp::rain(double mm) const
{
    if (!std::isfinite(mm)) return QStringLiteral("–");
    if (unitsFor(m_settings).rain == QLatin1String("in")) return QString::number(mm / 25.4, 'f', mm / 25.4 < 1 ? 2 : 1);
    return mm < 10 ? QString::number(mm, 'f', 1) : QString::number(std::lround(mm));
}

QString WeatherApp::rainUnit() const { return unitsFor(m_settings).rain == QLatin1String("in") ? tr("in") : tr("mm"); }

QString WeatherApp::clock(double ms) const
{
    const QTimeZone tz = m_current < m_list.size() ? m_list[m_current].zone() : QTimeZone::systemTimeZone();
    return clockText(qint64(ms / 1000), tz, m_h24);
}

QString WeatherApp::dateText(double ms) const
{
    const QTimeZone tz = m_current < m_list.size() ? m_list[m_current].zone() : QTimeZone::systemTimeZone();
    const QDateTime d = QDateTime::fromSecsSinceEpoch(qint64(ms / 1000), tz);
    return zirah::language::date(d.date(), QStringLiteral("dddd d MMMM")) + u' ' + clockText(d.toSecsSinceEpoch(), tz, m_h24);
}

QVariantMap WeatherApp::units() const
{
    const Units u = unitsFor(m_settings);
    const QLocale region(regionLocale().isEmpty() ? QLocale::system().name() : regionLocale());
    return {{"temp", u.temp}, {"wind", u.wind}, {"rain", u.rain}, {"windUnit", windUnit()}, {"rainUnit", rainUnit()},
            {"region", region.territory() == QLocale::AnyTerritory ? QString() : QLocale::territoryToString(region.territory())}};
}

QVariantMap WeatherApp::settings() const
{
    return {{"when", m_settings.when}, {"askLess", m_settings.askLess}, {"temp", m_settings.temp}, {"wind", m_settings.wind}, {"rain", m_settings.rain}};
}

bool WeatherApp::topBar() const
{
    return readJson(shellJson()).value("prefs").toObject().value("bar.weather").toBool(true);
}

bool WeatherApp::placesAvailable() const { return zirah::Places::shared()->available(); }
QString WeatherApp::placesDate() const { return zirah::Places::shared()->dataDate(); }

// ---- What the window shows -------------------------------------------------------------

void WeatherApp::rebuild()
{
    const qint64 now = nowSecs();
    // The sidebar: each place's weather now
    m_sidebar.clear();
    for (int i = 0; i < m_list.size(); ++i) {
        const Place &p = m_list[i];
        Forecast f;
        f.load(p);
        QVariantMap e{{"index", i}, {"name", p.name}, {"here", p.here}, {"loaded", f.loaded()}};
        const QString time = clockText(now, p.zone(), m_h24);
        if (f.loaded()) {
            const Step s = f.at(now);
            const QList<Day> d = f.days(now, 1);
            e.insert("kind", kindOf(s.sym));
            e.insert("temp", temp(s.temp));
            static const QHash<QString, QString> shortWords{{"sun", tr("sunny")}, {"partly", tr("partly cloudy")}, {"cloud", tr("cloudy")}, {"rain", tr("rain")},
                                                            {"snow", tr("snow")}, {"sleet", tr("sleet")}, {"fog", tr("fog")}, {"thunder", tr("thunder")},
                                                            {"night", tr("clear")}, {"nightCloud", tr("some cloud")}};
            e.insert("line", (p.here ? tr("Here · ") : QString()) + time + QStringLiteral(" · ") + shortWords.value(kindOf(s.sym), wordsOf(s.sym).toLower()));
            if (!d.isEmpty()) e.insert("hilo", tr("H %1  L %2").arg(temp(d[0].hi), temp(d[0].lo)));
        } else {
            e.insert("kind", QString());
            e.insert("temp", QString());
            e.insert("line", (p.here ? tr("Here · ") : QString()) + time + QStringLiteral(" · ") + tr("no forecast yet"));
        }
        const QList<Warning> w = warningsFor(p, now);
        e.insert("warn", w.isEmpty() ? QString() : w.first().level);
        m_sidebar.append(e);
    }

    m_now.clear(); m_hours.clear(); m_days.clear(); m_wind48.clear(); m_sun.clear(); m_nowcast.clear(); m_warnings.clear();
    m_summary.clear();
    m_status.clear();
    const QJsonObject state = readJson(cacheDir() + QStringLiteral("/state.json"));
    m_status.insert("hasPlaces", !m_list.isEmpty());
    m_status.insert("metered", state.value("metered").toBool());
    if (m_list.isEmpty()) { emit changed(); return; }

    const Place &p = m_list[m_current];
    const QTimeZone tz = p.zone();
    m_forecast.load(p);
    const bool have = m_forecast.loaded();
    const qint64 fetched = m_forecast.fetched();
    const bool offline = have && state.value("offline").toBool() && qint64(state.value("asked").toDouble()) >= fetched && now > m_forecast.expires();
    m_status.insert("loaded", have);
    m_status.insert("offline", offline);
    m_status.insert("stale", have && m_forecast.stale(now));
    if (have) {
        m_status.insert("fetched", double(fetched) * 1000);
        m_status.insert("fetchedText", clockText(fetched, QTimeZone::systemTimeZone(), m_h24));
        m_status.insert("expiresText", clockText(qMax(m_forecast.expires(), fetched + 600), QTimeZone::systemTimeZone(), m_h24));
        m_status.insert("ageText", durationText(qMax<qint64>(0, now - fetched)));
    }
    const QJsonArray errors = state.value("errors").toArray();
    m_status.insert("error", errors.isEmpty() ? QString() : errors.first().toString());
    if (!have) { emit changed(); return; }

    // Now
    const Step s = m_forecast.at(now);
    const QList<Day> days = m_forecast.days(now, 9);
    const double feels = std::isfinite(s.feels) ? s.feels : feelsLike(s.temp, s.wind, s.hum);
    m_now = QVariantMap{
        {"temp", temp(s.temp)}, {"feels", temp(feels)}, {"kind", kindOf(s.sym)}, {"words", wordsOf(s.sym)}, {"sym", s.sym},
        {"wind", wind(s.wind)}, {"gust", wind(s.gust)}, {"dir", std::isfinite(s.dir) ? s.dir : 0.0}, {"hasDir", std::isfinite(s.dir)},
        {"from", compassWords(s.dir)}, {"hum", std::isfinite(s.hum) ? QString::number(std::lround(s.hum)) : QStringLiteral("–")},
        {"humFrac", std::isfinite(s.hum) ? s.hum / 100 : 0.0}, {"dew", temp(s.dew)},
        {"pres", std::isfinite(s.pres) ? QString::number(std::lround(s.pres)) : QStringLiteral("–")}, {"trend", m_forecast.pressureTrend(now)},
        {"uv", std::isfinite(s.uv) ? QString::number(std::lround(s.uv)) : QStringLiteral("–")},
        {"uvMax", days.isEmpty() || !std::isfinite(days[0].uv) ? 0.0 : days[0].uv},
        {"hi", days.isEmpty() ? QString() : temp(days[0].hi)}, {"lo", days.isEmpty() ? QString() : temp(days[0].lo)},
        {"time", clockText(offline ? fetched : now, tz, m_h24)}, {"where", p.country.isEmpty() ? p.name : p.name + QStringLiteral(", ") + p.country}};
    // Pressure over the next 18 hours, every 3
    QVariantList pres;
    for (int k = 0; k <= 6; ++k) { const Step ps = m_forecast.at(now + k * 3 * 3600); pres << (std::isfinite(ps.pres) ? ps.pres : s.pres); }
    m_now.insert("presLine", pres);

    // The next 24 hours (offline: from the forecast's own time, the hours gone shown as past)
    const qint64 from = offline ? qMin(now, fetched) : now;
    const QList<Step> hs = m_forecast.hours(from, 24);
    for (int i = 0; i < hs.size(); ++i) {
        const Step &h = hs[i];
        const QDateTime local = QDateTime::fromSecsSinceEpoch(h.t, tz);
        m_hours.append(QVariantMap{
            {"t", double(h.t) * 1000}, {"label", i == 0 && !offline ? tr("Now") : local.toString(QStringLiteral("HH"))},
            {"temp", tempValue(h.temp)}, {"tempText", temp(h.temp)}, {"kind", kindOf(h.sym)}, {"words", wordsOf(h.sym)},
            {"mm", std::isfinite(h.mm) ? h.mm : 0.0}, {"mmText", rain(h.mm)}, {"pct", std::isfinite(h.pct) ? h.pct : -1.0},
            {"wind", std::isfinite(h.wind) ? h.wind : 0.0}, {"gust", std::isfinite(h.gust) ? h.gust : (std::isfinite(h.wind) ? h.wind : 0.0)},
            {"windText", wind(h.wind)}, {"gustText", wind(h.gust)}, {"dir", std::isfinite(h.dir) ? h.dir : -1.0},
            {"night", !sunUp(p.lat, p.lon, QDateTime::fromSecsSinceEpoch(h.t + 1800, QTimeZone::UTC))},
            {"past", h.t + 3600 <= now}});
    }
    m_summary = m_forecast.rainSentence(from, m_h24);

    // 48 hours of wind for the warning's chart
    for (const Step &h : m_forecast.hours(now, 48)) {
        if (!std::isfinite(h.gust) && !m_wind48.isEmpty()) break;   // gusts are forecast hour by hour only
        m_wind48.append(QVariantMap{{"t", double(h.t) * 1000}, {"wind", std::isfinite(h.wind) ? h.wind : 0.0},
                                    {"gust", std::isfinite(h.gust) ? h.gust : (std::isfinite(h.wind) ? h.wind : 0.0)}});
    }

    // Warnings
    const QList<Warning> ws = warningsFor(p, now);
    for (const Warning &w : ws) {
        QVariantMap m = w.toMap();
        m.insert("levelName", levelName(w.level));
        m.insert("from", w.onset ? dateText(double(w.onset) * 1000) : QString());
        m.insert("to", w.expires ? dateText(double(w.expires) * 1000) : QString());
        m.insert("short", tr("%1 warning: %2 – %3").arg(w.event.isEmpty() ? levelName(w.level) : w.event,
                                                         zirah::language::date(QDateTime::fromSecsSinceEpoch(w.onset, tz), QStringLiteral("ddd HH:mm")),
                                                         zirah::language::date(QDateTime::fromSecsSinceEpoch(w.expires, tz), QStringLiteral("ddd HH:mm"))));
        m.insert("sentText", w.sent ? tr("%1 at %2").arg(zirah::language::date(QDateTime::fromSecsSinceEpoch(w.sent, tz), QStringLiteral("dddd")), zirah::language::date(QDateTime::fromSecsSinceEpoch(w.sent, tz), QStringLiteral("HH:mm"))) : QString());
        m.insert("sourceName", w.source == QLatin1String("nws") ? tr("US National Weather Service") : tr("EUMETNET – MeteoAlarm"));
        m.insert("linkText", w.source == QLatin1String("nws") ? QStringLiteral("weather.gov") : QStringLiteral("meteoalarm.org"));
        m_warnings.append(m);
    }

    // The nine days
    for (int i = 0; i < days.size(); ++i) {
        const Day &d = days[i];
        bool warn = false;
        QString warnText;
        const qint64 a = QDateTime(d.date, QTime(0, 0), tz).toSecsSinceEpoch(), b = a + 86400;
        for (const Warning &w : ws) if (w.onset < b && (w.expires == 0 || w.expires > a)) { warn = true; warnText = tr("%1 warning").arg(w.event.isEmpty() ? levelName(w.level) : w.event); break; }
        m_days.append(QVariantMap{
            {"label", i == 0 ? tr("Today") : zirah::language::date(d.date, QStringLiteral("ddd d"))},
            {"date", d.date.toString(Qt::ISODate)}, {"kind", kindOf(d.sym)}, {"words", wordsOf(d.sym)},
            {"hi", tempValue(d.hi)}, {"lo", tempValue(d.lo)}, {"hiText", temp(d.hi)}, {"loText", temp(d.lo)},
            {"mm", d.mm}, {"mmText", rain(d.mm)}, {"pct", std::isfinite(d.pct) ? d.pct : 0.0}, {"wind", wind(d.wind)},
            {"windRaw", std::isfinite(d.wind) ? d.wind : 0.0}, {"warn", warn}, {"warnText", warnText}});
    }

    // The sun, worked out here
    const QDate today = QDateTime::fromSecsSinceEpoch(now, tz).date();
    const SunDay sd = sunOn(p.lat, p.lon, today, tz);
    m_sun = QVariantMap{{"polarDay", sd.polarDay}, {"polarNight", sd.polarNight}};
    if (sd.rise.isValid() && sd.set.isValid()) {
        m_sun.insert("riseText", clockText(sd.rise.toSecsSinceEpoch(), tz, m_h24));
        m_sun.insert("setText", clockText(sd.set.toSecsSinceEpoch(), tz, m_h24));
        m_sun.insert("daylight", durationText(sd.daylightSecs));
        m_sun.insert("frac", sd.daylightSecs > 0 ? double(now - sd.rise.toSecsSinceEpoch()) / double(sd.daylightSecs) : 0.0);
    } else {
        m_sun.insert("daylight", sd.polarDay ? tr("Sun all day") : tr("No sunrise today"));
        m_sun.insert("frac", sd.polarDay ? 0.5 : -1.0);
    }

    // The radar's next 90 minutes (Norway, Sweden, Finland, Denmark)
    const bool nc = nordic(p.cc) && m_forecast.nowcastOk(now);
    m_nowcast.insert("covered", nordic(p.cc));
    m_nowcast.insert("ok", nc);
    if (nc) {
        QVariantList bars;
        double most = 0;
        for (const auto &[t, rate] : m_forecast.nowcast()) {
            if (t + 300 < now) continue;
            bars << rate;
            most = std::max(most, rate);
            if (bars.size() >= 18) break;
        }
        m_nowcast.insert("bars", bars);
        m_nowcast.insert("most", most);
        m_nowcast.insert("sentence", m_forecast.nowcastSentence(now, m_h24));
    }
    emit changed();
}

// ---- Places ------------------------------------------------------------------------------

QVariantList WeatherApp::search(const QString &text) const
{
    QVariantList out;
    const qint64 now = nowSecs();
    const QVariantMap typedPlace = typed(text);
    if (!typedPlace.isEmpty()) out << typedPlace;
    for (const QVariant &v : zirah::Places::shared()->search(text, typedPlace.isEmpty() ? 6 : 5)) {   // as many as the sheet shows
        QVariantMap m = v.toMap();
        const QTimeZone tz(m.value("tz").toString().toUtf8());
        m.insert("there", tz.isValid() ? tr("%1 there now").arg(clockText(now, tz, m_h24)) : QString());
        bool mine = false;
        for (const Place &p : m_list) if (p.id && p.id == m.value("id").toInt()) mine = true;
        m.insert("added", mine);
        out << m;
    }
    return out;
}

QVariantMap WeatherApp::typed(const QString &text) const
{
    QVariantMap m = zirah::Places::shared()->typed(text);
    if (m.isEmpty()) {
        // Without the list the coordinates still work: plain numbers, the computer's time zone
        static const QRegularExpression pair(QStringLiteral("^\\s*([+-]?\\d{1,2}(?:\\.\\d+)?)\\s*[,;\\s]\\s*([+-]?\\d{1,3}(?:\\.\\d+)?)\\s*$"));
        const auto r = pair.match(text);
        if (!r.hasMatch() || zirah::Places::shared()->available()) return {};
        m = zirah::Places::shared()->atCoordinates(r.captured(1).toDouble(), r.captured(2).toDouble());
        if (m.isEmpty()) return {};
        m.insert("tz", QString::fromUtf8(QTimeZone::systemTimeZoneId()));
    }
    m.insert("there", m.value("near").toString().isEmpty() ? QString() : tr("near %1").arg(m.value("near").toString()));
    return m;
}

QVariantMap WeatherApp::willSend(const QVariantMap &m) const
{
    const Place p = Place::fromMap(m);
    QVariantMap out{{"lat", minus(QString::number(p.sendLat(), 'f', 2))}, {"lon", minus(QString::number(p.sendLon(), 'f', 2))}};
    out.insert("elev", m.contains("elev") ? tr("%1 m").arg(m.value("elev").toInt()) : QString());
    out.insert("ua", QString::fromLatin1(userAgent()).section(u' ', 0, 0));
    return out;
}

QString WeatherApp::addPlace(const QVariantMap &m)
{
    Place p = Place::fromMap(m);
    if (!p.valid()) return tr("That isn’t a place Weather can ask about.");
    if (p.tz.isEmpty()) p.tz = QString::fromUtf8(QTimeZone::systemTimeZoneId());
    for (int i = 0; i < m_list.size(); ++i)
        if ((p.id && m_list[i].id == p.id) || (!p.id && m_list[i].key() == p.key())) { select(i); return tr("%1 is already in your places.").arg(p.name); }
    if (m_list.size() >= 24) return tr("Weather keeps up to 24 places.");
    p.here = m_list.isEmpty();   // the first place you add is "Here"
    m_list.append(p);
    savePlaces(m_list);
    m_current = int(m_list.size()) - 1;
    rebuild();
    runFetch(QStringLiteral("refresh"));
    return QString();
}

void WeatherApp::removePlace(int index)
{
    if (index < 0 || index >= m_list.size()) return;
    const bool wasHere = m_list[index].here;
    const Place gone = m_list.takeAt(index);
    if (wasHere && !m_list.isEmpty()) m_list.first().here = true;
    savePlaces(m_list);
    // Its forecast goes from the cache too, unless another place shares it
    bool shared = false;
    for (const Place &p : m_list) if (p.key() == gone.key()) shared = true;
    if (!shared) { QFile::remove(forecastPath(gone)); QFile::remove(nowcastPath(gone)); }
    if (m_current >= m_list.size()) m_current = qMax(0, int(m_list.size()) - 1);
    rebuild();
}

void WeatherApp::movePlace(int from, int to)
{
    if (from < 0 || from >= m_list.size() || to < 0 || to >= m_list.size() || from == to) return;
    const Place cur = m_list.value(m_current);
    m_list.move(from, to);
    savePlaces(m_list);
    for (int i = 0; i < m_list.size(); ++i) if (m_list[i].key() == cur.key() && m_list[i].name == cur.name) m_current = i;
    rebuild();
}

void WeatherApp::setHere(int index)
{
    if (index < 0 || index >= m_list.size()) return;
    for (int i = 0; i < m_list.size(); ++i) m_list[i].here = i == index;
    // "Here" goes first: it's the one the top bar shows
    m_list.move(index, 0);
    m_current = 0;
    savePlaces(m_list);
    rebuild();
}

void WeatherApp::setSetting(const QString &key, const QVariant &value)
{
    if (key == QLatin1String("when")) m_settings.when = value.toString() == QLatin1String("look") ? QStringLiteral("look") : QStringLiteral("use");
    else if (key == QLatin1String("askLess")) m_settings.askLess = value.toBool();
    else if (key == QLatin1String("temp")) m_settings.temp = QStringList{"C", "F"}.contains(value.toString()) ? value.toString() : QString();
    else if (key == QLatin1String("wind")) m_settings.wind = QStringList{"ms", "kmh", "mph", "bft"}.contains(value.toString()) ? value.toString() : QString();
    else if (key == QLatin1String("rain")) m_settings.rain = QStringList{"mm", "in"}.contains(value.toString()) ? value.toString() : QString();
    else return;
    saveSettings(m_settings);
    rebuild();
}

void WeatherApp::setTopBar(bool on)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.interface()->isServiceRegistered(QStringLiteral("org.zirah.Shell"))) {
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"), QStringLiteral("org.zirah.Shell"), QStringLiteral("SetPref"));
        m.setArguments({QStringLiteral("bar.weather"), on ? QStringLiteral("true") : QStringLiteral("false")});
        bus.call(m, QDBus::Block, 3000);
    }
    QTimer::singleShot(300, this, [this] { emit changed(); });
}

void WeatherApp::openLink(const QString &url)
{
    const QUrl u(url);
    if (u.scheme() != QLatin1String("https") && u.scheme() != QLatin1String("http")) return;
    QProcess::startDetached(QStringLiteral("xdg-open"), {u.toString()});
}
