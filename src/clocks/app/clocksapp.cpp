#include "clocksapp.h"
#include "language.h"

#include "clockscore.h"
#include "clockswire.h"
#include "places.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QTimeZone>
#include <QLocale>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>

namespace
{
ClocksLink *s_link = nullptr;
ClocksApp *s_app = nullptr;

// The sample's moment: Sunday 6 December 2026, 21:35 (pictures run with TZ=Europe/Oslo)
const QDateTime kSampleNow(QDate(2026, 12, 6), QTime(21, 35, 0), QTimeZone::LocalTime);

// /usr/share/zoneinfo/zone1970.tab: "NO\t+5955+01045\tEurope/Oslo" → the zone's city
QVariantMap zoneCity(const QString &tz)
{
    QFile f(QStringLiteral("/usr/share/zoneinfo/zone1970.tab"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    for (const QByteArray &raw : f.readAll().split('\n')) {
        if (raw.startsWith('#')) continue;
        const QList<QByteArray> cols = raw.split('\t');
        if (cols.size() < 3 || QString::fromLatin1(cols[2]) != tz) continue;
        // ±DDMM±DDDMM or ±DDMMSS±DDDMMSS
        const QString c = QString::fromLatin1(cols[1]);
        const int split = c.indexOf(QRegularExpression(QStringLiteral("[+-]"), QRegularExpression::NoPatternOption), 1);
        auto deg = [](const QString &s, int degDigits) {
            const double sign = s.startsWith('-') ? -1 : 1;
            const QString d = s.mid(1);
            double v = d.left(degDigits).toDouble() + d.mid(degDigits, 2).toDouble() / 60.0;
            if (d.size() > degDigits + 2) v += d.mid(degDigits + 2, 2).toDouble() / 3600.0;
            return sign * v;
        };
        if (split < 0) return {};
        QString name = tz.section(QLatin1Char('/'), -1);
        name.replace(QLatin1Char('_'), QLatin1Char(' '));
        return {{"name", name}, {"lat", deg(c.left(split), 2)}, {"lon", deg(c.mid(split), 3)}, {"tz", tz}};
    }
    return {};
}
}   // namespace

// ============================================================================

ClocksLink *ClocksLink::instance()
{
    if (!s_link) {
        s_link = new ClocksLink(qApp);
        if (ClocksApp::instance()->sample()) s_link->useSample(ClocksApp::instance()->sampleState());
    }
    return s_link;
}

ClocksLink *ClocksLink::create(QQmlEngine *, QJSEngine *)
{
    ClocksLink *l = instance();
    QJSEngine::setObjectOwnership(l, QJSEngine::CppOwnership);
    return l;
}

// ============================================================================

ClocksApp::ClocksApp(QObject *parent) : QObject(parent)
{
    s_app = this;
    m_sample = !qEnvironmentVariableIsEmpty("ZIRAH_CLOCKS_SAMPLE");
    // The last "Test waking" (the root helper keeps it; the agent passes it on)
    if (m_sample)
        m_lastTest = {{"started", double(QDateTime(QDate(2026, 12, 3), QTime(22, 14, 0)).toSecsSinceEpoch())}, {"slept", 61}, {"didSleep", true}, {"onTime", true},
                      {"woke", double(QDateTime(QDate(2026, 12, 3), QTime(22, 15, 1)).toSecsSinceEpoch())}, {"by", "rtc_cmos"}, {"sleepKind", "s2idle"}};
    // A time zone changed in Control Panel: the clocks follow
    auto *t = new QTimer(this);
    t->setInterval(60 * 1000);
    connect(t, &QTimer::timeout, this, [this, last = zone()]() mutable { if (zone() != last) { last = zone(); emit zoneChanged(); } });
    t->start();
}

ClocksApp *ClocksApp::instance() { return s_app ? s_app : new ClocksApp(qApp); }
ClocksApp *ClocksApp::create(QQmlEngine *, QJSEngine *)
{
    ClocksApp *a = instance();
    QJSEngine::setObjectOwnership(a, QJSEngine::CppOwnership);
    return a;
}

double ClocksApp::sampleNow() const { return m_sample ? double(kSampleNow.toMSecsSinceEpoch()) : 0; }
QString ClocksApp::zone() const { return QString::fromUtf8(QTimeZone::systemTimeZoneId()); }
bool ClocksApp::placesAvailable() const { return zirah::Places::shared()->available(); }

bool ClocksApp::hasBattery() const
{
    if (m_sample) return true;
    const QDir d(QStringLiteral("/sys/class/power_supply"));
    for (const QString &e : d.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        QFile f(d.filePath(e) + QStringLiteral("/type"));
        if (f.open(QIODevice::ReadOnly) && f.readAll().trimmed() == "Battery") return true;
    }
    return false;
}

QVariantMap ClocksApp::here() const
{
    // Weather's place marked "here" first (the person chose it), then the time zone's own city
    for (const QVariant &v : weatherPlaces()) {
        const QVariantMap p = v.toMap();
        if (p.value("here").toBool() && p.value("tz").toString() == zone()) return p;
    }
    if (m_sample) return {{"name", "Oslo"}, {"lat", 59.91}, {"lon", 10.75}, {"tz", "Europe/Oslo"}, {"cc", "NO"}};
    const QVariantMap c = zoneCity(zone());
    if (!c.isEmpty()) {
        // The list's own entry, when the city is in it (its name as the list spells it)
        const QVariantMap near = zirah::Places::shared()->nearest(c.value("lat").toDouble(), c.value("lon").toDouble());
        if (!near.isEmpty() && near.value("tz") == c.value("tz")) {
            QVariantMap n = near;
            n.insert("name", c.value("name"));
            return n;
        }
    }
    return c;
}

QVariantMap ClocksApp::zoneAt(const QString &tz, double ms) const
{
    const QTimeZone z(tz.toUtf8());
    const QDateTime at = QDateTime::fromMSecsSinceEpoch(qint64(ms));
    const QDateTime there = z.isValid() ? at.toTimeZone(z) : at.toLocalTime();
    const QDateTime local = at.toLocalTime();
    const int offset = there.offsetFromUtc();
    const qint64 dayDiff = local.date().daysTo(there.date());
    return {{"hour", there.time().hour()}, {"minute", there.time().minute()}, {"second", there.time().second()},
            {"hm", zirah::language::date(there, zirah::language::clockFormat())}, {"offset", offset}, {"rel", offset - local.offsetFromUtc()},
            {"dayDiff", int(dayDiff)}, {"weekday", there.date().dayOfWeek()}, {"abbrev", z.isValid() ? z.abbreviation(at) : QString()},
            {"dateText", QLocale().toString(there.date(), QStringLiteral("ddd d MMM"))}, {"valid", z.isValid()}};
}

QVariantList ClocksApp::hoursIn(const QString &tz, double dayMs) const
{
    const QTimeZone z(tz.toUtf8());
    const QDate day = QDateTime::fromMSecsSinceEpoch(qint64(dayMs)).toLocalTime().date();
    QDateTime h(day, QTime(0, 0), QTimeZone::LocalTime);
    QVariantList out;
    for (int i = 0; i < 24; ++i) {
        const QDateTime there = z.isValid() ? h.addSecs(i * 3600).toTimeZone(z) : h.addSecs(i * 3600);
        out << QVariantMap{{"hour", there.time().hour()}, {"minute", there.time().minute()}, {"dayDiff", int(day.daysTo(there.date()))}};
    }
    return out;
}

QVariantList ClocksApp::searchPlaces(const QString &text, int limit) const
{
    const QString t = text.trimmed();
    if (t.isEmpty()) return {};
    zirah::Places *p = zirah::Places::shared();
    const QVariantMap typed = p->typed(t);
    if (!typed.isEmpty()) return {typed};
    return p->search(t, limit);
}

QVariantList ClocksApp::weatherPlaces() const
{
    // Zirah Weather's own list, read only (~/.config/zirah/weather/places.json)
    QFile f(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/weather/places.json"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    QVariantList out;
    for (const QJsonValue &v : QJsonDocument::fromJson(f.read(1024 * 1024)).object().value("places").toArray())
        if (!v.toObject().value("tz").toString().isEmpty()) out << v.toObject().toVariantMap();
    return out;
}

QVariantList ClocksApp::songs() const
{
    const QString music = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    QVariantList out;
    if (music.isEmpty() || !QFileInfo(music).isDir()) return out;
    QDirIterator it(music, {"*.ogg", "*.oga", "*.opus", "*.flac", "*.wav", "*.mp3"}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext() && out.size() < 300) {
        const QString path = it.next();
        out << QVariantMap{{"path", path}, {"name", QFileInfo(path).completeBaseName()}, {"folder", QDir(music).relativeFilePath(QFileInfo(path).absolutePath())}};
    }
    std::sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("name").toString().localeAwareCompare(b.toMap().value("name").toString()) < 0;
    });
    return out;
}

void ClocksApp::copy(const QString &text) const
{
    if (QClipboard *c = QGuiApplication::clipboard()) c->setText(text);
}

void ClocksApp::testWaking()
{
    if (m_testing) return;
    if (m_sample) return;
    m_testing = true;
    emit testingChanged();
    // The helper puts the computer to sleep, wakes it a minute later and answers after
    auto *s = new QLocalSocket(this);
    auto *buf = new QByteArray;
    auto finish = [this, s, buf](const QJsonObject &answer) {
        if (!m_testing) return;
        m_testing = false;
        QVariantMap r = answer.value("test").toObject().toVariantMap();
        if (answer.contains("error")) r.insert("error", answer.value("error").toString());
        if (!r.contains("error")) m_lastTest = r;
        emit testingChanged();
        emit tested(r);
        s->deleteLater();
        delete buf;
        ClocksLink::instance()->send("wake");
    };
    connect(s, &QLocalSocket::connected, s, [s] { s->write(R"({"op":"test"})" "\n"); });
    connect(s, &QLocalSocket::readyRead, this, [s, buf, finish] {
        *buf += s->readAll();
        const int nl = buf->indexOf('\n');
        if (nl >= 0) finish(QJsonDocument::fromJson(buf->left(nl)).object());
    });
    connect(s, &QLocalSocket::errorOccurred, this, [finish](QLocalSocket::LocalSocketError e) {
        if (e != QLocalSocket::PeerClosedError) finish({{"error", tr("Zirah’s wake helper isn’t there.")}});
    });
    QTimer::singleShot(6 * 60 * 1000, this, [finish] { finish({{"error", tr("The test took too long.")}}); });
    s->connectToServer(clocks::wakeSocketPath());
}

void ClocksApp::openCalendar(double ms) const
{
    const QDate d = QDateTime::fromMSecsSinceEpoch(qint64(ms)).toLocalTime().date();
    QProcess::startDetached(QStringLiteral("zirah-calendar"), {QStringLiteral("--date"), d.toString(Qt::ISODate), QStringLiteral("--new")});
}

void ClocksApp::openJobs() const
{
    QProcess::startDetached(QStringLiteral("zirah-jobs"), {QStringLiteral("--job"), QStringLiteral("own:s:zirah-wake")});
}

// ---- the sample (pictures) ---------------------------------------------------

QVariantMap ClocksApp::sampleState() const
{
    const qint64 now = kSampleNow.toMSecsSinceEpoch();
    auto alarm = [now](const char *id, int h, int m, QList<int> days, const char *name, const char *sound, bool on, int ringMin) {
        clocks::Alarm a;
        a.id = QString::fromLatin1(id); a.hour = h; a.minute = m; a.days = days; a.name = QString::fromUtf8(name); a.sound = QString::fromLatin1(sound);
        a.on = on; a.ringMin = ringMin;
        QJsonObject o = a.toJson();
        const QDateTime at = clocks::nextRing(a, QDateTime::fromMSecsSinceEpoch(now));
        o.insert("next", at.isValid() ? double(at.toMSecsSinceEpoch()) : 0.0);
        o.insert("soundName", clocks::soundName(a.sound));
        o.insert("daysWords", clocks::daysWords(a.days));
        return o;
    };
    const QJsonArray alarms{alarm("work", 7, 0, {1, 2, 3, 4, 5}, "Work", "harbour-bell", true, 10), alarm("gym", 6, 15, {2, 4}, "Gym", "steel-chime", true, 10),
                            alarm("medicine", 21, 0, {1, 2, 3, 4, 5, 6, 7}, "Medicine", "soft-rise", true, 1), alarm("lie-in", 9, 30, {7}, "Sunday lie-in", "beacon", false, 10)};
    auto timer = [](const char *id, const char *name, int secs) { return QJsonObject{{"id", id}, {"name", name}, {"seconds", secs}, {"state", "idle"}}; };
    QJsonObject pasta = timer("pasta", "Pasta", 600);
    pasta.insert("state", "running");
    pasta.insert("endsAt", double(now + 402 * 1000));
    pasta.insert("startedAt", double(now - 198 * 1000));
    const QJsonArray timers{pasta, timer("tea", "Tea", 240), timer("eggs", "Eggs", 420), timer("laundry", "Laundry", 2700), timer("bread", "Bread rising", 5400)};
    QJsonArray laps;
    double total = 0;
    for (double lap : {92.4, 95.1, 93.8, 97.6, 91.2, 94.8, 96.3, 88.1}) { total += lap * 1000; laps << total; }
    const QJsonObject stopwatch{{"state", "running"}, {"runFrom", double(now - 768300)}, {"base", 0}, {"laps", laps}, {"firstStart", double(now - 768300)}};
    auto place = [](int id, const char *name, const char *cc, double lat, double lon, const char *tz, bool panel) {
        return QJsonObject{{"id", id}, {"name", name}, {"cc", cc}, {"lat", lat}, {"lon", lon}, {"tz", tz}, {"panel", panel}};
    };
    const QJsonArray world{place(2267057, "Lisbon", "PT", 38.72, -9.14, "Europe/Lisbon", true), place(5128581, "New York", "US", 40.71, -74.01, "America/New_York", true),
                           place(1850147, "Tokyo", "JP", 35.69, 139.69, "Asia/Tokyo", true), place(2147714, "Sydney", "AU", -33.87, 151.21, "Australia/Sydney", false)};
    QJsonArray sounds;
    for (const QString &id : clocks::zirahSounds()) sounds << QJsonObject{{"id", id}, {"name", clocks::soundName(id)}};
    sounds << QJsonObject{{"id", "freedesktop"}, {"name", clocks::soundName("freedesktop")}};
    const QDateTime work = QDateTime(QDate(2026, 12, 7), QTime(7, 0), QTimeZone::LocalTime);
    const QJsonObject wake{{"ok", true}, {"wakeAt", double(work.toSecsSinceEpoch() - 60)}, {"canWake", true}, {"sleepKind", "s2idle"}};
    return QJsonObject{{"now", double(now)}, {"alarms", alarms}, {"timers", timers}, {"stopwatch", stopwatch}, {"world", world},
                       {"ringing", QJsonArray()}, {"snoozed", QJsonArray()}, {"missed", QJsonArray()}, {"sounds", sounds}, {"wake", wake},
                       {"next", QJsonObject{{"id", "work"}, {"name", "Work"}, {"at", double(work.toMSecsSinceEpoch())}, {"wake", true}}}}.toVariantMap();
}
