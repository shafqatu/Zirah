#include "weather.h"

#include "opener.h"
#include "notifications.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSaveFile>
#include <QStandardPaths>

#include <cmath>
#include <unistd.h>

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

QString toldPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/weather-told.json");
}

QString tempText(double c, const Units &u)
{
    if (!std::isfinite(c)) return QString();
    const long v = std::lround(u.temp == QLatin1String("F") ? c * 9 / 5 + 32 : c);
    return QString::number(v == 0 ? 0 : v).replace(u'-', QChar(0x2212)) + u'°';
}

QString fetchProgram()
{
    const QString env = qEnvironmentVariable("ZIRAH_WEATHER_FETCH");
    return env.isEmpty() ? QStringLiteral("/usr/libexec/zirah-weather-fetch") : env;
}

QString levelWord(const QString &level)
{
    return level == QLatin1String("red") ? QObject::tr("Red") : level == QLatin1String("orange") ? QObject::tr("Orange") : QObject::tr("Yellow");
}
}

// Before the members go: a helper still running is killed as its QProcess is
// destroyed, and its "finished" would run our handler on members already freed
// (the fault that stopped Notes on quit, there through a socket; 25 Dec 2026)
ShellWeather::~ShellWeather()
{
    m_fetch.disconnect();
    if (m_fetch.state() != QProcess::NotRunning) {
        m_fetch.kill();
        m_fetch.waitForFinished(1000);
    }
}

ShellWeather::ShellWeather(QObject *parent) : QObject(parent)
{
    for (const QJsonValue &v : readJson(toldPath()).value("told").toArray()) m_seen.insert(v.toString());
    QDir().mkpath(cacheDir());
    QDir().mkpath(configDir());
    m_watch.addPath(cacheDir());
    m_watch.addPath(configDir());
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, [this] { m_soon.start(); });
    m_soon.setSingleShot(true);
    m_soon.setInterval(400);
    connect(&m_soon, &QTimer::timeout, this, &ShellWeather::rebuild);
    m_minute.setInterval(60 * 1000);
    connect(&m_minute, &QTimer::timeout, this, &ShellWeather::tick);
    m_minute.start();
    m_fetch.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    connect(&m_fetch, &QProcess::finished, this, [this] { m_soon.start(); });
    if (NotificationServer *n = NotificationServer::instance())
        connect(n, &NotificationServer::actionInvoked, this, [this](uint id, const QString &) { if (m_ours.contains(id)) openApp(QStringLiteral("warning")); });
    rebuild();
    // A little after login: the first look, if Weather asks while the computer is in use
    QTimer::singleShot(20 * 1000, this, [this] { if (loadSettings().when == QLatin1String("use")) runFetch(QStringLiteral("use")); });
}

ShellWeather *ShellWeather::instance()
{
    static ShellWeather *w = new ShellWeather;
    return w;
}

ShellWeather *ShellWeather::create(QQmlEngine *, QJSEngine *) { return instance(); }

bool ShellWeather::screenLocked() const
{
    const QDir proc(QStringLiteral("/proc"));
    const uint me = ::getuid();
    for (const QString &pid : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!pid.front().isDigit() || QFileInfo(proc.filePath(pid)).ownerId() != me) continue;
        QFile comm(proc.filePath(pid) + QStringLiteral("/comm"));
        if (!comm.open(QIODevice::ReadOnly)) continue;
        const QByteArray name = comm.readAll().trimmed();
        if (name == "swaylock" || name == "zirah-lock") return true;
    }
    return false;
}

void ShellWeather::runFetch(const QString &why)
{
    if (m_fetch.state() != QProcess::NotRunning || loadPlaces().isEmpty()) return;
    m_lastFetch = nowSecs();
    m_fetch.start(fetchProgram(), {QStringLiteral("--why"), why});
}

void ShellWeather::looked()
{
    if (nowSecs() - m_lastFetch >= 60) runFetch(QStringLiteral("look"));
}

void ShellWeather::openApp(const QString &page)
{
    QStringList args{QStringLiteral("zirah-weather")};
    if (!page.isEmpty()) args << QStringLiteral("--page") << page;
    zirah::launchDetached(args, QStringLiteral("org.zirah.Weather"));
}

void ShellWeather::tick()
{
    rebuild();
    // While the computer is in use: not after an hour behind the lock screen
    const qint64 now = nowSecs();
    if (screenLocked()) { if (!m_lockedSince) m_lockedSince = now; }
    else m_lockedSince = 0;
    if (loadSettings().when != QLatin1String("use")) return;
    if (m_lockedSince && now - m_lockedSince > 3600) return;
    if (now - m_lastFetch >= 10 * 60) runFetch(QStringLiteral("use"));
}

void ShellWeather::rebuild()
{
    const QList<Place> places = loadPlaces();
    const qint64 now = nowSecs();
    QVariantMap bar{{"show", false}}, panel{{"has", !places.isEmpty()}};
    if (places.isEmpty()) {
        m_bar = bar; m_panel = panel;
        emit changed();
        return;
    }
    const Units u = unitsFor(loadSettings());
    const bool h24 = timeTwentyFour();
    const Place &p = places.first();
    Forecast f;
    f.load(p);
    panel.insert("name", p.name);
    panel.insert("loaded", f.loaded());
    const QList<Warning> ws = warningsFor(p, now);
    if (f.loaded()) {
        const Step s = f.at(now);
        const QList<Day> d = f.days(now, 1);
        const QString temp = tempText(s.temp, u);
        bar.insert("show", true);
        bar.insert("kind", kindOf(s.sym));
        bar.insert("temp", temp);
        bar.insert("warn", ws.isEmpty() ? QString() : ws.first().level);
        bar.insert("tip", tr("%1: %2, %3.").arg(p.name, temp, wordsOf(s.sym).toLower())
                              + (ws.isEmpty() ? QString() : u' ' + tr("A %1 warning.").arg(ws.first().event.isEmpty() ? levelWord(ws.first().level).toLower() : ws.first().event.toLower()))
                              + u' ' + tr("(click for the clock’s panel)"));
        panel.insert("temp", temp);
        panel.insert("kind", kindOf(s.sym));
        panel.insert("words", wordsOf(s.sym));
        panel.insert("hi", d.isEmpty() ? QString() : tempText(d.first().hi, u));
        panel.insert("lo", d.isEmpty() ? QString() : tempText(d.first().lo, u));
        panel.insert("sentence", f.rainSentence(now, h24));
        QVariantList hours;
        const QList<Step> hs = f.hours(now, 12);
        for (int i = 0; i < hs.size(); ++i)
            hours << QVariantMap{{"label", i == 0 ? tr("Now") : QDateTime::fromSecsSinceEpoch(hs[i].t, p.zone()).toString(QStringLiteral("HH"))},
                                 {"temp", u.temp == QLatin1String("F") ? hs[i].temp * 9 / 5 + 32 : hs[i].temp},
                                 {"mm", std::isfinite(hs[i].mm) ? hs[i].mm : 0.0}, {"kind", kindOf(hs[i].sym)}};
        panel.insert("hours", hours);
        const QJsonObject state = readJson(cacheDir() + QStringLiteral("/state.json"));
        const bool offline = state.value("offline").toBool() && now > f.expires();
        panel.insert("offline", offline);
        panel.insert("stale", f.stale(now));
        panel.insert("age", f.stale(now) || offline ? tr("from %1").arg(clockText(f.fetched(), QTimeZone::systemTimeZone(), h24)) : QString());
    }
    if (!ws.isEmpty()) {
        const Warning &w = ws.first();
        const QTimeZone tz = p.zone();
        const QLocale en(QLocale::English);
        panel.insert("warning", QVariantMap{{"level", w.level},
                                            {"short", tr("%1 warning, %2: %3 – %4").arg(levelWord(w.level), w.event.isEmpty() ? p.name : w.event.toLower(),
                                                                                         en.toString(QDateTime::fromSecsSinceEpoch(w.onset, tz), QStringLiteral("ddd HH:mm")),
                                                                                         en.toString(QDateTime::fromSecsSinceEpoch(w.expires, tz), QStringLiteral("ddd HH:mm")))}});
    }
    m_bar = bar;
    m_panel = panel;
    emit changed();
    notifyWarnings(places, now);
}

// Each warning once: yellow into the list without a banner, orange as a banner
// even in Do Not Disturb (gone after half a minute), red as a banner that stays
void ShellWeather::notifyWarnings(const QList<Place> &places, qint64 now)
{
    NotificationServer *n = NotificationServer::instance();
    if (!n) return;
    bool told = false;
    for (const Place &p : places) {
        for (const Warning &w : warningsFor(p, now)) {
            const QString key = w.id + u'|' + p.key();
            if (m_seen.contains(key)) continue;
            m_seen.insert(key);
            told = true;
            const QTimeZone tz = p.zone();
            const QLocale en(QLocale::English);
            const QString when = tr("%1 to %2").arg(en.toString(QDateTime::fromSecsSinceEpoch(w.onset, tz), QStringLiteral("dddd HH:mm")),
                                                    w.expires ? en.toString(QDateTime::fromSecsSinceEpoch(w.expires, tz), QStringLiteral("dddd HH:mm")) : tr("until further notice"));
            const QString summary = tr("%1 warning: %2, %3").arg(levelWord(w.level), w.event.isEmpty() ? tr("weather") : w.event.toLower(), p.name);
            QString body = when + QStringLiteral(". ");
            if (!w.description.isEmpty()) body += w.description.left(240) + u' ';
            body += w.source == QLatin1String("nws") ? tr("From the US National Weather Service.")
                    : w.issuer.isEmpty() || w.issuer.startsWith(QLatin1String("EUMETNET")) ? tr("From EUMETNET – MeteoAlarm.")
                                                                                          : tr("From %1 via MeteoAlarm.").arg(w.issuer);
            const int urgency = w.level == QLatin1String("yellow") ? 0 : 2;
            const uint id = n->notify(tr("Zirah Weather"), 0, QStringLiteral("org.zirah.Weather"), summary, body,
                                      {QStringLiteral("default"), tr("Open Weather")},
                                      {{"desktop-entry", QStringLiteral("org.zirah.Weather")}, {"urgency", urgency}, {"suppress-sound", true}}, -1);
            m_ours.insert(id);
            if (w.level == QLatin1String("yellow")) n->hideBanner(id);   // the list only
            else if (w.level == QLatin1String("orange")) QTimer::singleShot(30 * 1000, n, [n, id] { n->hideBanner(id); });
        }
    }
    if (!told) return;
    QJsonArray a;
    for (const QString &k : std::as_const(m_seen)) a.append(k);
    while (a.size() > 300) a.removeFirst();
    QDir().mkpath(QFileInfo(toldPath()).absolutePath());
    QSaveFile f(toldPath());
    if (f.open(QIODevice::WriteOnly)) { f.write(QJsonDocument(QJsonObject{{"told", a}}).toJson(QJsonDocument::Compact)); f.commit(); }
}
