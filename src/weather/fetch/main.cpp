// zirah-weather-fetch: the only part of Zirah Weather that goes online.
// It asks MET Norway for each of your places' forecast, MeteoAlarm (Europe,
// by country) and the US National Weather Service (by state) for warnings,
// and keeps the answers in ~/.cache/zirah/weather (wxforecast.h, wxwarn.h),
// then ends. The shell starts it while the computer is in use (or when you
// look, as Weather's settings say), the app when it opens and on Refresh.
//
//   zirah-weather-fetch [--why use|look|refresh] [--nowcast]
//
// What is sent (docs/design.md, "Zirah Weather"): each place's coordinates
// rounded to two decimals (about 1 km) and its town's height; the country or
// the state for warnings; "Zirah-Weather/<version> https://github.com/
// shafqatu/Zirah" as the User-Agent, the same on every computer. Never an
// account, an address, or a place guessed from the internet address.
//
// Manners (api.met.no/doc/TermsOfService): never asks again before an
// answer's Expires time, asks with If-Modified-Since, one place at a time
// with a random pause between them, and on a metered network (Control Panel ›
// Network) every 3 hours for your first place only (unless you turned that
// off). 429 and 5xx answers make it wait.
//
// Behind zirah-seal's "weather" walls (src/seal: no session bus, no screen,
// the network) and AppArmor's zirah.weather-fetch (its cache and its two
// settings files only). The firewall names it "Weather" and lets it reach
// api.met.no, feeds.meteoalarm.org and api.weather.gov only.
//
// Tests: ZIRAH_WEATHER_SERVER=http://127.0.0.1:PORT (or "server=URL" in
// /etc/zirah/weather-test.conf) sends every request to a pretend server
// instead, but only from a build folder or on a test disk that has that file.
#include "seal.h"
#include "wxcore.h"
#include "wxforecast.h"
#include "wxwarn.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QSet>
#include <QThread>
#include <QTimer>
#include <QUrlQuery>

#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace
{
using namespace wx;

qint64 nowSecs() { return QDateTime::currentSecsSinceEpoch(); }

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > (32 << 20)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

bool writeJson(const QString &path, const QJsonObject &o)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    return f.commit();
}

void say(const QString &s) { std::fprintf(stderr, "zirah-weather-fetch: %s\n", qPrintable(s)); }

// An HTTP date ("Mon, 07 Dec 2026 23:40:48 GMT", RFC 9110's IMF-fixdate)
QDateTime httpDate(const QByteArray &raw)
{
    QString s = QString::fromLatin1(raw).trimmed();
    if (s.endsWith(QLatin1String(" GMT")) || s.endsWith(QLatin1String(" UTC"))) s.chop(4);
    QDateTime d = QLocale::c().toDateTime(s, QStringLiteral("ddd, dd MMM yyyy HH:mm:ss"));
    if (!d.isValid()) return QDateTime::fromString(QString::fromLatin1(raw).trimmed(), Qt::RFC2822Date);
    d.setTimeZone(QTimeZone::UTC);
    return d;
}

// ---- The network ---------------------------------------------------------------------

struct Answer
{
    int status = 0;               // 0: no answer (offline, refused, timed out)
    QByteArray body;
    QString lastModified;
    qint64 expires = 0;           // from the Expires header
    qint64 retryAfter = 0;
    QString error;
};

class Net
{
  public:
    Net()
    {
        m_nam.setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);
        m_nam.setStrictTransportSecurityEnabled(true);
        QString test = qEnvironmentVariable("ZIRAH_WEATHER_SERVER");
        // A test disk names its pretend server in the same file that allows one ("server=URL")
        if (test.isEmpty()) {
            QFile conf(QStringLiteral("/etc/zirah/weather-test.conf"));
            if (conf.open(QIODevice::ReadOnly))
                for (const QByteArray &line : conf.readAll().split('\n'))
                    if (line.startsWith("server=")) test = QString::fromUtf8(line.mid(7).trimmed());
        }
        if (!test.isEmpty()) {
            char exe[4096];
            const ssize_t n = ::readlink("/proc/self/exe", exe, sizeof exe - 1);
            const bool buildFolder = n > 0 && std::strncmp(exe, "/usr/", 5) != 0;
            if (buildFolder || QFile::exists(QStringLiteral("/etc/zirah/weather-test.conf"))) {
                m_test = QUrl(test);
                say(QStringLiteral("test: every request goes to %1").arg(test));
            }
        }
    }

    // Only the three services, by https (or the pretend server in tests)
    QUrl route(QUrl u) const
    {
        static const QSet<QString> hosts{QStringLiteral("api.met.no"), QStringLiteral("feeds.meteoalarm.org"), QStringLiteral("api.weather.gov")};
        if (u.scheme() != QLatin1String("https") || !hosts.contains(u.host())) return QUrl();
        if (m_test.isValid()) {
            QUrl t = m_test;
            t.setPath(QStringLiteral("/") + u.host() + u.path());
            t.setQuery(u.query());
            return t;
        }
        return u;
    }

    Answer get(const QUrl &url, const QString &ifModifiedSince = QString(), const QByteArray &accept = QByteArray(), qint64 maxBytes = 8 << 20)
    {
        Answer a;
        const QUrl real = route(url);
        if (!real.isValid()) { a.error = QStringLiteral("not a weather service: ") + url.host(); return a; }
        QNetworkRequest r(real);
        r.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
        // (no Accept-Encoding of our own: Qt asks for gzip itself and unpacks it only then)
        if (!accept.isEmpty()) r.setRawHeader("Accept", accept);
        if (!ifModifiedSince.isEmpty()) r.setRawHeader("If-Modified-Since", ifModifiedSince.toLatin1());
        r.setTransferTimeout(30000);
        r.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
        QNetworkReply *reply = m_nam.get(r);
        QEventLoop loop;
        QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [reply, maxBytes](qint64 got, qint64) { if (got > maxBytes) reply->abort(); });
        // Refused at once (the firewall's answer when Weather is blocked): Qt would keep
        // connecting again until the transfer timeout, so give up after a few tries
        int tries = 0;
        bool refused = false;
        QObject::connect(reply, &QNetworkReply::socketStartedConnecting, reply, [reply, &tries, &refused] {
            if (++tries > 4) { refused = true; reply->abort(); }
        });
        // …and when the firewall refuses Weather, the connection may never even start:
        // no answer at all within 12 seconds is no answer (a real one comes in 1 or 2)
        bool answered = false;
        bool silent = false;
        QObject::connect(reply, &QNetworkReply::metaDataChanged, reply, [&answered] { answered = true; });
        QTimer::singleShot(12000, reply, [reply, &answered, &silent] { if (!answered && reply->isRunning()) { silent = true; reply->abort(); } });
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();
        a.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        a.body = reply->isOpen() ? reply->readAll() : QByteArray();
        a.lastModified = QString::fromLatin1(reply->rawHeader("Last-Modified")).left(64);
        const QDateTime exp = httpDate(reply->rawHeader("Expires"));
        if (exp.isValid()) a.expires = exp.toSecsSinceEpoch();
        const QByteArray retry = reply->rawHeader("Retry-After");
        if (!retry.isEmpty()) a.retryAfter = retry.toLongLong() > 0 ? nowSecs() + qMin<qint64>(retry.toLongLong(), 6 * 3600) : 0;
        if (reply->error() != QNetworkReply::NoError && a.status == 0) {
            const QString who = url.host() == QLatin1String("api.met.no") ? QStringLiteral("MET Norway")
                              : url.host() == QLatin1String("feeds.meteoalarm.org") ? QStringLiteral("MeteoAlarm")
                                                                                     : QStringLiteral("the National Weather Service");
            a.error = refused ? QStringLiteral("Couldn't reach %1: the connection was refused").arg(who)
                      : silent ? QStringLiteral("Couldn't reach %1: no answer (offline, or Weather is blocked in Network Monitor)").arg(who)
                               : QStringLiteral("Couldn't reach %1: %2").arg(who, reply->errorString());
        }
        reply->deleteLater();
        return a;
    }

    bool sawNetwork() const { return m_answered; }
    void answered() { m_answered = true; }

  private:
    QNetworkAccessManager m_nam;
    QUrl m_test;
    bool m_answered = false;
};

void pause(int fromSecs, int toSecs)
{
    const int ms = QRandomGenerator::global()->bounded(fromSecs * 1000, toSecs * 1000 + 1);
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

bool meteredNow()
{
    if (qEnvironmentVariable("ZIRAH_WEATHER_METERED") == QLatin1String("1")) return true;
    QFile f(QStringLiteral("/run/zirah-net/network.json"));
    if (!f.open(QIODevice::ReadOnly)) return false;
    return QJsonDocument::fromJson(f.readAll()).object().value("metered").toBool();
}

// ---- One kind of answer each ---------------------------------------------------------

struct Run
{
    Net net;
    QString why = QStringLiteral("use");
    bool metered = false, askLess = true, nowcast = false;
    int asked = 0, failed = 0, offline = 0;
    QStringList errors;

    bool ok(const Answer &a, const QString &what)
    {
        ++asked;
        if (a.status == 0) { ++offline; ++failed; errors << what + QStringLiteral(": ") + (a.error.isEmpty() ? QStringLiteral("no answer") : a.error); return false; }
        net.answered();
        if (a.status == 200 || a.status == 203 || a.status == 304) {
            if (a.status == 203) say(what + QStringLiteral(": the service says this version is going away (203)"));
            return true;
        }
        ++failed;
        errors << what + QStringLiteral(": HTTP %1").arg(a.status);
        return false;
    }

    // A place's forecast (and, when looked at in the Nordics, the radar's next 90 minutes)
    void forecast(const Place &p, bool first)
    {
        const QString path = forecastPath(p);
        QJsonObject old = readJson(path);
        const qint64 now = nowSecs();
        const qint64 checked = qint64(old.value("checked").toDouble());
        const qint64 expires = qint64(old.value("expires").toDouble());
        const qint64 waitUntil = qint64(old.value("waitUntil").toDouble());
        const bool have = old.value("v").toInt() == 1;
        bool due = !have || now >= expires;
        if (have && now - checked < 10 * 60) due = false;                       // never twice in ten minutes
        if (waitUntil > now) due = false;                                       // asked to wait (429, 5xx)
        if (metered && askLess && have && now - checked < 3 * 3600) due = false;
        if (metered && askLess && !first) due = false;
        if (due) {
            QUrl u(QStringLiteral("https://api.met.no/weatherapi/locationforecast/2.0/complete"));
            QUrlQuery q;
            q.addQueryItem(QStringLiteral("lat"), QString::number(p.sendLat(), 'f', 2));
            q.addQueryItem(QStringLiteral("lon"), QString::number(p.sendLon(), 'f', 2));
            if (p.elev != INT_MIN) q.addQueryItem(QStringLiteral("altitude"), QString::number(p.elev));
            u.setQuery(q);
            const Answer a = net.get(u, have ? old.value("lastModified").toString() : QString());
            if (ok(a, QStringLiteral("forecast for %1").arg(p.name))) {
                QJsonObject o = old;
                if (a.status != 304) {
                    const QJsonObject n = normalizeForecast(QJsonDocument::fromJson(a.body).object());
                    if (n.value("series").toArray().isEmpty()) { ++failed; errors << QStringLiteral("forecast for %1: an empty answer").arg(p.name); return; }
                    o = n;
                    o.insert("fetched", double(now));
                    o.insert("lastModified", a.lastModified);
                }
                o.insert("v", 1);
                o.insert("lat", p.sendLat());
                o.insert("lon", p.sendLon());
                if (p.elev != INT_MIN) o.insert("alt", p.elev);
                o.insert("checked", double(now));
                o.insert("expires", double(a.expires ? a.expires : now + 3600));
                o.remove("waitUntil");
                writeJson(path, o);
            } else if (a.status == 429 || a.status >= 500) {
                old.insert("waitUntil", double(a.retryAfter ? a.retryAfter : now + (a.status == 429 ? 3600 : 900)));
                if (have) writeJson(path, old);
            }
        }
        if (nowcast && nordic(p.cc) && !metered) nowcastFor(p);
    }

    void nowcastFor(const Place &p)
    {
        const QString path = nowcastPath(p);
        QJsonObject old = readJson(path);
        const qint64 now = nowSecs();
        const bool have = old.value("v").toInt() == 1;
        if (have && (now < qint64(old.value("expires").toDouble()) || now - qint64(old.value("checked").toDouble()) < 4 * 60)) return;
        QUrl u(QStringLiteral("https://api.met.no/weatherapi/nowcast/2.0/complete"));
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("lat"), QString::number(p.sendLat(), 'f', 2));
        q.addQueryItem(QStringLiteral("lon"), QString::number(p.sendLon(), 'f', 2));
        u.setQuery(q);
        const Answer a = net.get(u, have ? old.value("lastModified").toString() : QString());
        if (!ok(a, QStringLiteral("radar for %1").arg(p.name))) return;
        QJsonObject o = old;
        if (a.status != 304) {
            o = normalizeNowcast(QJsonDocument::fromJson(a.body).object());
            o.insert("fetched", double(now));
            o.insert("lastModified", a.lastModified);
        }
        o.insert("checked", double(now));
        o.insert("expires", double(a.expires ? a.expires : now + 300));
        writeJson(path, o);
    }

    // A country's MeteoAlarm feed, with the issuer's own words for warnings that cover a place
    void meteoAlarm(const QString &country, const QList<Place> &places)
    {
        const QString path = warningsPath(QStringLiteral("meteoalarm"), country);
        QJsonObject old = readJson(path);
        const qint64 now = nowSecs();
        const bool have = old.value("v").toInt() == 1;
        const qint64 gap = metered && askLess ? 2 * 3600 : 30 * 60;
        if (have && (now - qint64(old.value("checked").toDouble()) < gap || now < qint64(old.value("expires").toDouble()))) return;
        if (qint64(old.value("waitUntil").toDouble()) > now) return;
        const QUrl u(QStringLiteral("https://feeds.meteoalarm.org/feeds/meteoalarm-legacy-atom-") + country);
        // (MeteoAlarm answers 406 to an Accept without */*, its feeds and the warnings' words
        // alike, for every country: seen 25 Dec 2026)
        const Answer a = net.get(u, have ? old.value("lastModified").toString() : QString(), "application/atom+xml, application/xml;q=0.9, */*;q=0.1", 24 << 20);
        if (!ok(a, QStringLiteral("warnings for %1").arg(country))) {
            if (a.status == 429 || a.status >= 500 || a.status == 404) {
                old.insert("v", 1);
                old.insert("waitUntil", double(now + (a.status == 404 ? 24 * 3600 : 3600)));
                writeJson(path, old);
            }
            return;
        }
        QJsonObject o = old;
        if (a.status != 304) {
            QList<Warning> list = parseMeteoAlarm(a.body);
            // the words already fetched for a warning stay with it
            QHash<QString, QJsonObject> before;
            for (const QJsonValue &v : old.value("list").toArray()) before.insert(v.toObject().value("id").toString(), v.toObject());
            int caps = 0;
            for (Warning &w : list) {
                const QJsonObject b = before.value(w.id);
                if (!b.value("description").toString().isEmpty()) {
                    w.description = b.value("description").toString(); w.instruction = b.value("instruction").toString();
                    w.headline = b.value("headline").toString(); w.event = b.value("event").toString(); w.issuer = b.value("issuer").toString();
                    continue;
                }
                bool mine = false;
                for (const Place &p : places) if (covers(w, p, {})) { mine = true; break; }
                if (!mine || caps >= 10 || w.cap.isEmpty() || (metered && askLess)) continue;
                const QUrl cu(w.cap);
                if (cu.host() != QLatin1String("feeds.meteoalarm.org")) continue;
                const Answer c = net.get(cu, QString(), "application/cap+xml, application/xml;q=0.9, */*;q=0.1", 1 << 20);
                ++caps;
                if (ok(c, QStringLiteral("a warning's words")) && c.status == 200) fillFromCap(w, c.body);
            }
            QJsonArray arr;
            for (const Warning &w : list) arr.append(w.toJson());
            o = QJsonObject{{"list", arr}, {"fetched", double(now)}, {"lastModified", a.lastModified}};
        }
        o.insert("v", 1);
        o.insert("checked", double(now));
        o.insert("expires", double(a.expires));
        o.remove("waitUntil");
        writeJson(path, o);
    }

    // A US state's alerts, and the outlines of the zones they name (kept 30 days)
    void nws(const QString &state, const QList<Place> &places)
    {
        const QString path = warningsPath(QStringLiteral("nws"), state);
        QJsonObject old = readJson(path);
        const qint64 now = nowSecs();
        const bool have = old.value("v").toInt() == 1;
        const qint64 gap = metered && askLess ? 2 * 3600 : 30 * 60;
        if (have && now - qint64(old.value("checked").toDouble()) < gap) return;
        if (qint64(old.value("waitUntil").toDouble()) > now) return;
        QUrl u(QStringLiteral("https://api.weather.gov/alerts/active"));
        u.setQuery(QStringLiteral("area=") + state);
        const Answer a = net.get(u, QString(), "application/geo+json", 16 << 20);
        if (!ok(a, QStringLiteral("warnings for %1").arg(state))) {
            if (a.status == 429 || a.status >= 500) { old.insert("v", 1); old.insert("waitUntil", double(now + 1800)); writeJson(path, old); }
            return;
        }
        const QList<Warning> list = parseNws(a.body);
        QJsonArray arr;
        for (const Warning &w : list) arr.append(w.toJson());
        writeJson(path, QJsonObject{{"v", 1}, {"list", arr}, {"fetched", double(now)}, {"checked", double(now)}, {"expires", 0}});

        if (metered && askLess) return;
        // Zones of warnings that might cover a place (no outline of their own, no name match)
        QJsonObject zones = readJson(zonesPath());
        for (auto it = zones.begin(); it != zones.end();)
            it = now - qint64(it.value().toObject().value("fetched").toDouble()) > 30 * 86400 ? zones.erase(it) : it + 1;
        int got = 0;
        for (const Warning &w : list) {
            if (!w.shapes.isEmpty()) continue;
            bool named = false;
            for (const Place &p : places) if (covers(w, p, {{QStringLiteral("-"), {}}})) { named = true; break; }
            if (named) continue;
            for (const QString &z : w.zones) {
                if (zones.contains(z) || got >= 30) continue;
                const QUrl zu(z);
                if (zu.host() != QLatin1String("api.weather.gov") || !zu.path().startsWith(QLatin1String("/zones/"))) continue;
                const Answer za = net.get(zu, QString(), "application/geo+json", 4 << 20);
                ++got;
                if (!ok(za, QStringLiteral("a warning zone")) || za.status != 200) continue;
                QJsonArray shapes;
                for (const auto &s : shapesOf(QJsonDocument::fromJson(za.body).object().value("geometry").toObject())) {
                    QJsonArray pts;
                    for (double v : s) pts.append(std::round(v * 1e3) / 1e3);
                    shapes.append(pts);
                }
                zones.insert(z, QJsonObject{{"fetched", double(now)}, {"shapes", shapes}});
            }
        }
        writeJson(zonesPath(), zones);
    }
};
}

int main(int argc, char *argv[])
{
    zirah::seal("weather", argc, argv);
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-weather-fetch"));
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Fetches Zirah Weather's forecasts and warnings"));
    parser.addHelpOption();
    parser.addOptions({{"why", "use (the shell's timer), look (the app or the clock panel opened) or refresh", "why", "use"},
                       {"nowcast", "Also the radar's next 90 minutes (Norway, Sweden, Finland, Denmark)"}});
    parser.process(app);

    QDir().mkpath(cacheDir());
    // One at a time: the shell and the app may both start one
    const int lock = ::open(QFile::encodeName(cacheDir() + QStringLiteral("/.lock")).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lock < 0 || ::flock(lock, LOCK_EX | LOCK_NB) != 0) {
        say(QStringLiteral("another fetch is running"));
        return 0;
    }

    const QList<Place> places = loadPlaces();
    const Settings settings = loadSettings();
    Run run;
    run.why = parser.value("why");
    run.metered = meteredNow();
    run.askLess = settings.askLess;
    run.nowcast = parser.isSet("nowcast");

    QSet<QString> keys;
    bool first = true;
    for (const Place &p : places) {
        if (keys.contains(p.key())) continue;
        keys.insert(p.key());
        const int before = run.asked;
        run.forecast(p, first);
        first = false;
        if (run.offline && !run.net.sawNetwork()) break;   // no network at all: try again later
        if (run.asked > before && &p != &places.last())
            pause(run.why == QLatin1String("use") ? 4 : 1, run.why == QLatin1String("use") ? 20 : 3);
    }
    // Warnings for the countries and states of your places (metered: the first place's only)
    if (!(run.offline && !run.net.sawNetwork())) {
        QSet<QString> asked;
        for (int i = 0; i < places.size(); ++i) {
            const Place &p = places[i];
            if (run.metered && run.askLess && i > 0) break;
            const QString country = meteoAlarmCountry(p.cc);
            if (!country.isEmpty() && !asked.contains(country)) { asked.insert(country); run.meteoAlarm(country, places); }
            if (p.cc == QLatin1String("US")) {
                const QString st = usState(p.admin1);
                if (!st.isEmpty() && !asked.contains(st)) { asked.insert(st); run.nws(st, places); }
            }
        }
    }

    const qint64 now = QDateTime::currentSecsSinceEpoch();
    QJsonObject state = readJson(cacheDir() + QStringLiteral("/state.json"));
    state.insert("ran", double(now));
    if (run.asked) {
        state.insert("asked", double(now));
        state.insert("offline", run.offline > 0 && !run.net.sawNetwork());
        state.insert("errors", QJsonArray::fromStringList(run.errors.mid(0, 8)));
        if (run.failed == 0) state.insert("ok", double(now));
    }
    state.insert("metered", run.metered);
    writeJson(cacheDir() + QStringLiteral("/state.json"), state);
    for (const QString &e : run.errors) say(e);
    say(QStringLiteral("%1 asked, %2 failed%3").arg(run.asked).arg(run.failed).arg(run.metered ? QStringLiteral(" (metered)") : QString()));
    return 0;
}
