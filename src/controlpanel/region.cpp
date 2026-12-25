#include "region.h"
#include "passwordwait.h"
#include "cpapp.h"
#include "clockrule.h"

#include <QCollator>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QTimeZone>
#include <cmath>

namespace {
const QString kTimedate = QStringLiteral("org.freedesktop.timedate1");
const QString kTimedatePath = QStringLiteral("/org/freedesktop/timedate1");

QJsonObject shellPrefs()
{
    QFile f(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/zirah/shell.json"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.read(256 * 1024)).object().value(QLatin1String("prefs")).toObject();
}

// 24-hour clock: the person's choice, else their formats' language's
// ("clock.hours", src/language/clockrule.h)
bool twentyFour(const QJsonObject &prefs)
{
    using namespace zirah;
    return clockrule::twentyFour(clockrule::choice(prefs.value(QLatin1String("clock.hours")).toVariant(), prefs.value(QLatin1String("clock.24h")).toVariant()),
                                 clockrule::timeLocale(prefs.value(QLatin1String("region.formats")).toString()));
}

// How each language says hello (the cards say it in their own words)
QString helloFor(const QString &lang)
{
    static const QHash<QString, QString> words{
        {"en", "Hello"}, {"de", "Hallo"}, {"fr", "Bonjour"}, {"es", "Hola"}, {"it", "Ciao"}, {"pt", "Olá"}, {"nl", "Hallo"},
        {"sv", "Hej"}, {"da", "Hej"}, {"nb", "Hei"}, {"nn", "Hei"}, {"fi", "Hei"}, {"is", "Halló"}, {"pl", "Cześć"},
        {"cs", "Ahoj"}, {"sk", "Ahoj"}, {"sl", "Živjo"}, {"hr", "Bok"}, {"sr", "Здраво"}, {"hu", "Szia"}, {"ro", "Bună"},
        {"bg", "Здравей"}, {"el", "Γεια σου"}, {"tr", "Merhaba"}, {"ru", "Привет"}, {"uk", "Привіт"}, {"be", "Прывітанне"},
        {"lt", "Labas"}, {"lv", "Sveiki"}, {"et", "Tere"}, {"ga", "Dia duit"}, {"cy", "Helo"}, {"eu", "Kaixo"}, {"ca", "Hola"},
        {"gl", "Ola"}, {"ar", "مرحبا"}, {"he", "שלום"}, {"fa", "سلام"}, {"ur", "سلام"}, {"ps", "سلام"}, {"hi", "नमस्ते"}, {"bn", "নমস্কার"},
        {"ta", "வணக்கம்"}, {"te", "నమస్కారం"}, {"mr", "नमस्कार"}, {"gu", "નમસ્તે"}, {"pa", "ਸਤ ਸ੍ਰੀ ਅਕਾਲ"}, {"th", "สวัสดี"},
        {"vi", "Xin chào"}, {"id", "Halo"}, {"ms", "Helo"}, {"tl", "Kumusta"}, {"ja", "こんにちは"}, {"ko", "안녕하세요"},
        {"zh", "你好"}, {"sw", "Habari"}, {"am", "ሰላም"}, {"af", "Hallo"}, {"zu", "Sawubona"}, {"eo", "Saluton"}};
    return words.value(lang);
}

// Zirah's own words are in it (src/language: "pt_BR", then "pt"; Chinese only as China's)
static bool zirahSpeaks(const QString &code)
{
    static const QString words = QStringLiteral("/usr/share/zirah/translations/zirah_");
    const QString lang = code.section(u'_', 0, 0);
    return QFile::exists(words + code + QStringLiteral(".qm")) || (lang != u"zh" && QFile::exists(words + lang + QStringLiteral(".qm")));
}

QString languageLabel(const QLocale &loc)
{
    QString name = loc.nativeLanguageName();
    if (!name.isEmpty()) name[0] = name[0].toUpper();
    const QString where = loc.nativeTerritoryName();
    return where.isEmpty() ? name : name + " (" + where + ")";
}

// A language whose add-on is its word list alone (SpellingOnly=yes in the
// catalog: Russian, Greek…), as TypingSettings::spellingOnlyPack says; here
// too, as Welcome and the installer have region.cpp without TypingSettings
bool spellingOnlyPack(const QString &code)
{
    const QString dir = QStringLiteral("/usr/share/zirah/addons/");
    const QString full = code.section(u'.', 0, 0).section(u'@', 0, 0);
    for (QString c : {full, full.section(u'_', 0, 0)}) {
        c = c.toLower().replace(u'_', u'-');
        const QString conf = dir + QStringLiteral("lang-") + c + QStringLiteral(".conf");
        if (!QFile::exists(conf)) continue;
        return QSettings(conf, QSettings::IniFormat).value(QStringLiteral("Addon/SpellingOnly")).toString() == QLatin1String("yes");
    }
    return false;
}

// The country of "eu_FR": a pair glibc has that Qt doesn't know (Basque in
// France) comes back from QLocale as the language's own country (Spain), so
// both Basques said "Euskara (Espainia)"
QLocale::Territory territoryOf(const QString &code)
{
    const QLocale::Territory t = QLocale::codeToTerritory(code.section(u'_', 1));
    return t != QLocale::AnyTerritory ? t : QLocale(code).territory();
}

// languageLabel(), with the real country, in English, when Qt doesn't know the pair
QString labelFor(const QString &code)
{
    const QLocale loc(code);
    const QLocale::Territory where = territoryOf(code);
    if (where == loc.territory()) return languageLabel(loc);
    QString name = loc.nativeLanguageName();
    if (!name.isEmpty()) name[0] = name[0].toUpper();
    return name + " (" + QLocale::territoryToString(where) + ")";
}

// "+4230+00131" or "+423000+0013100" → degrees
double degrees(const QString &s, int degDigits)
{
    const int sign = s.startsWith('-') ? -1 : 1;
    const QString d = s.mid(1);
    const double deg = d.left(degDigits).toDouble(), min = d.mid(degDigits, 2).toDouble(), sec = d.size() > degDigits + 2 ? d.mid(degDigits + 2, 2).toDouble() : 0;
    return sign * (deg + min / 60 + sec / 3600);
}

// The sun above the horizon there, now?
bool sunUp(double lat, double lon, const QDateTime &utc)
{
    const double day = utc.date().dayOfYear() - 1 + utc.time().msecsSinceStartOfDay() / 86400000.0;
    const double g = 2 * M_PI / 365 * day;
    const double decl = 0.006918 - 0.399912 * std::cos(g) + 0.070257 * std::sin(g) - 0.006758 * std::cos(2 * g)
                        + 0.000907 * std::sin(2 * g) - 0.002697 * std::cos(3 * g) + 0.00148 * std::sin(3 * g);
    const double eqt = 229.18 * (0.000075 + 0.001868 * std::cos(g) - 0.032077 * std::sin(g) - 0.014615 * std::cos(2 * g) - 0.040849 * std::sin(2 * g));
    const double minutes = utc.time().hour() * 60 + utc.time().minute();
    const double hourAngle = ((minutes + eqt + 4 * lon) / 4 - 180) * M_PI / 180;
    const double phi = lat * M_PI / 180;
    const double elev = std::asin(std::sin(phi) * std::sin(decl) + std::cos(phi) * std::cos(decl) * std::cos(hourAngle));
    return elev > -0.0145;   // -0.833°: the sun's top edge on the horizon
}
}   // namespace

Region::Region(QObject *parent) : QObject(parent)
{
    // The shell writes shell.json when a language or format changes
    auto *watcher = new QFileSystemWatcher(this);
    watcher->addPath(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/zirah"));
    connect(watcher, &QFileSystemWatcher::directoryChanged, this, &Region::changed);
    refresh();
}

QStringList Region::prefLanguages() const
{
    const QString langs = shellPrefs().value(QLatin1String("region.languages")).toString();
    if (!langs.isEmpty()) return langs.split(':', Qt::SkipEmptyParts);
    // Not chosen yet: the computer's own (C.UTF-8 is plain English)
    QString lang = qEnvironmentVariable("LANG").section('.', 0, 0);
    if (lang.isEmpty() || lang == "C" || lang == "POSIX") lang = QStringLiteral("en");
    return {lang};
}

QVariantList Region::languages() const
{
    QVariantList out;
    for (const QString &code : prefLanguages()) {
        const QLocale loc(code);
        // For spelling only (0.9.7: Russian, Greek…): Zirah isn't in it, its pack is the word list alone
        const bool spelling = !zirahSpeaks(code) && spellingOnlyPack(code);
        out << QVariantMap{{"code", code}, {"name", code.contains('_') ? labelFor(code) : QLocale::languageToString(loc.language())},
                           {"hello", helloFor(code.section('_', 0, 0)).isEmpty() ? loc.nativeLanguageName() : helloFor(code.section('_', 0, 0))},
                           {"spelling", spelling}};
    }
    return out;
}

QString Region::formats() const
{
    const QString f = shellPrefs().value(QLatin1String("region.formats")).toString();
    if (!f.isEmpty()) return f.section('.', 0, 0);
    const QString sys = qEnvironmentVariable("LC_TIME", qEnvironmentVariable("LANG")).section('.', 0, 0);
    return sys.isEmpty() || sys == "C" || sys == "POSIX" ? QString() : sys;
}

QString Region::formatsName() const
{
    const QString f = formats();
    return f.isEmpty() ? tr("Not chosen yet") : QLocale::territoryToString(QLocale(f).territory());
}

QVariantMap Region::samples() const
{
    const QString f = formats();
    const QLocale loc = f.isEmpty() ? QLocale::c() : QLocale(f);
    const QDate today = QDate::currentDate();
    const bool h24 = twentyFour(shellPrefs());
    QString measures;
    switch (loc.measurementSystem()) {
    case QLocale::ImperialUSSystem: measures = tr("US customary, °F"); break;
    case QLocale::ImperialUKSystem: measures = tr("Metric, with miles and pints, °C"); break;
    default: measures = tr("Metric, °C"); break;
    }
    return {{"date", loc.toString(today, QLocale::LongFormat)}, {"month", loc.standaloneMonthName(today.month()).toUpper()},
            {"day", today.day()}, {"weekday", loc.dayName(today.dayOfWeek())},
            {"shortDate", loc.toString(today, QLocale::ShortFormat)},
            {"time", loc.toString(QTime::currentTime(), zirah::clockrule::format(h24, loc))}, {"h24", h24},
            {"time12", loc.toString(QTime::currentTime(), zirah::clockrule::format(false, loc))},
            {"time24", loc.toString(QTime::currentTime(), zirah::clockrule::format(true, loc))},
            {"number", loc.toString(1234567.89, 'f', 2)}, {"money", loc.toCurrencyString(1234.56)},
            {"currency", loc.currencySymbol(QLocale::CurrencyDisplayName)},
            {"weekStart", loc.dayName(loc.firstDayOfWeek())}, {"measures", measures},
            // (The C locale groups nothing: it said "a comma" over 1234567.89)
            {"thousands", (loc.numberOptions() & QLocale::OmitGroupSeparator) ? tr("No separator for thousands")
                          : loc.groupSeparator() == "," ? tr("A comma for thousands") : loc.groupSeparator() == "." ? tr("A point for thousands")
                          : loc.groupSeparator().trimmed().isEmpty() ? tr("A space for thousands") : tr("“%1” for thousands").arg(loc.groupSeparator())}};
}

QString Region::sessionLanguage() const
{
    QString l = qEnvironmentVariable("LANGUAGE").section(u':', 0, 0);
    if (l.isEmpty()) l = qEnvironmentVariable("LANG");
    return l.section(u'.', 0, 0);
}

void Region::signOut()
{
    QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.Shell", "/org/zirah/Shell", "org.zirah.Shell", "AskPower");
    m << QStringLiteral("logout");
    QDBusConnection::sessionBus().asyncCall(m);
}

QVariantList Region::languageChoices() const
{
    // glibc's list, and Zirah's own (Urdu, Pakistan's Pashto)
    QStringList lines;
    for (const QString &name : {QStringLiteral("/usr/share/i18n/SUPPORTED"), QStringLiteral("/usr/share/zirah/SUPPORTED")}) {
        QFile f(name);
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) lines += QString::fromUtf8(f.readAll()).split(u'\n');
    }
    QVariantList out;
    QSet<QString> seen;
    static const QRegularExpression re(QStringLiteral("^([a-z]{2,3}_[A-Z]{2})\\.UTF-8 UTF-8$"));
    for (const QString &line : std::as_const(lines)) {
        const auto m = re.match(line.trimmed());
        if (!m.hasMatch() || seen.contains(m.captured(1))) continue;
        seen << m.captured(1);
        const QLocale loc(m.captured(1));
        if (loc.language() == QLocale::C) continue;
        const QString label = labelFor(m.captured(1));
        // The line below in English with the place: tells 中文 (中国) from 中文 (台湾),
        // which show as boxes until the CJK fonts are here
        const QString english = QLocale::languageToString(loc.language()) + QStringLiteral(" (") + QLocale::territoryToString(territoryOf(m.captured(1))) + u')';
        QString sub = english.compare(label, Qt::CaseInsensitive) == 0 ? QLocale::languageToString(loc.language()) : english;
        // Which Zirah speaks all through (src/language: "pt_BR", then "pt";
        // Chinese only as China's): the others get their dates and numbers,
        // and English words
        const QString code = m.captured(1);
        const bool speaks = zirahSpeaks(code);
        if (speaks) sub += QStringLiteral(" · ") + tr("Zirah speaks it");
        // (speaks, english: spell check's "Add a language" says what each brings)
        // (hello: Add a language's spelling-only rows say it, as the Languages tiles do)
        out << QVariantMap{{"value", code}, {"label", label}, {"sub", sub}, {"speaks", speaks},
                           {"english", QLocale::languageToString(loc.language())}, {"hello", helloFor(code.section(u'_', 0, 0))}};
    }
    QCollator col;
    std::sort(out.begin(), out.end(), [&](const QVariant &a, const QVariant &b) { return col.compare(a.toMap().value("label").toString(), b.toMap().value("label").toString()) < 0; });
    return out;
}

QVariantList Region::regionChoices() const
{
    QVariantList out;
    for (const QVariant &v : languageChoices()) {
        const QVariantMap m = v.toMap();
        const QLocale loc(m.value("value").toString());
        out << QVariantMap{{"value", m.value("value")}, {"label", QLocale::territoryToString(territoryOf(m.value("value").toString()))},
                           {"sub", QLocale::languageToString(loc.language()) + " · " + loc.toCurrencyString(1234.56)}};
    }
    QCollator col;
    std::sort(out.begin(), out.end(), [&](const QVariant &a, const QVariant &b) {
        const int r = col.compare(a.toMap().value("label").toString(), b.toMap().value("label").toString());
        return r != 0 ? r < 0 : a.toMap().value("sub").toString() < b.toMap().value("sub").toString();
    });
    return out;
}

bool Region::haveLocale(const QString &code)
{
    QProcess p;
    p.start(QStringLiteral("locale"), {QStringLiteral("-a")});
    if (!p.waitForFinished(5000)) return false;
    const QString want = (code + ".utf8").toLower();
    for (const QByteArray &line : p.readAllStandardOutput().split('\n'))
        if (QString::fromUtf8(line).trimmed().toLower() == want) return true;
    return false;
}

void Region::ensureLocale(const QString &code, std::function<void()> then)
{
    if (haveLocale(code)) { then(); return; }
    m_busy = true;
    m_error.clear();
    emit changed();
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, then](int code, QProcess::ExitStatus st) {
        m_busy = false;
        if (st == QProcess::NormalExit && code == 0) then();
        else {
            const QStringList lines = QString::fromUtf8(p->readAllStandardError()).trimmed().split('\n');
            m_error = code == 126 || code == 127 ? tr("Not allowed to add it.") : lines.isEmpty() || lines.last().isEmpty() ? tr("It couldn’t be added.") : lines.last();
        }
        p->deleteLater();
        emit changed();
    });
    p->start(QStringLiteral("pkexec"), {QStringLiteral("/usr/libexec/zirah/zirah-settings-helper"), QStringLiteral("locale"), code + ".UTF-8"});
}

void Region::setLanguages(const QStringList &codes)
{
    static const QRegularExpression re(QStringLiteral("^[a-z]{2,3}(_[A-Z]{2})?$"));
    QStringList ok;
    for (const QString &c : codes) if (re.match(c).hasMatch() && !ok.contains(c)) ok << c;
    if (ok.isEmpty()) return;
    // The first one is the one apps speak: it has to exist on this computer
    const QString first = ok.first().contains('_') ? ok.first() : QString();
    auto apply = [this, ok] {
        const QString why = ControlPanelApp::instance()->setPref(QStringLiteral("region.languages"), ok.join(':'));
        if (!why.isEmpty()) m_error = why;
        emit changed();
    };
    if (first.isEmpty()) apply(); else ensureLocale(first, apply);
}

void Region::setFormats(const QString &code)
{
    static const QRegularExpression re(QStringLiteral("^[a-z]{2,3}_[A-Z]{2}$"));
    if (!re.match(code).hasMatch()) return;
    ensureLocale(code, [this, code] {
        const QString why = ControlPanelApp::instance()->setPref(QStringLiteral("region.formats"), code + ".UTF-8");
        if (!why.isEmpty()) m_error = why;
        emit changed();
    });
}

// ---- time zones ---------------------------------------------------------------

void Region::loadZones() const
{
    if (!m_zones.isEmpty()) return;
    QHash<QString, QString> countries;
    QFile iso(QStringLiteral("/usr/share/zoneinfo/iso3166.tab"));
    if (iso.open(QIODevice::ReadOnly | QIODevice::Text))
        while (!iso.atEnd()) {
            const QString line = QString::fromUtf8(iso.readLine()).trimmed();
            if (line.startsWith('#') || line.isEmpty()) continue;
            countries.insert(line.section('\t', 0, 0), line.section('\t', 1));
        }
    QFile tab(QStringLiteral("/usr/share/zoneinfo/zone1970.tab"));
    if (!tab.open(QIODevice::ReadOnly | QIODevice::Text)) return;
    static const QRegularExpression coord(QStringLiteral("^([+-]\\d{4,6})([+-]\\d{5,7})$"));
    while (!tab.atEnd()) {
        const QString line = QString::fromUtf8(tab.readLine()).trimmed();
        if (line.startsWith('#') || line.isEmpty()) continue;
        const QStringList f = line.split('\t');
        if (f.size() < 3) continue;
        const auto m = coord.match(f[1]);
        if (!m.hasMatch()) continue;
        Zone z;
        z.zone = f[2];
        z.city = f[2].section('/', -1).replace('_', ' ');
        z.countryCode = f[0].section(',', 0, 0);
        z.country = countries.value(z.countryCode);
        z.lat = degrees(m.captured(1), 2);
        z.lon = degrees(m.captured(2), 3);
        m_zones << z;
    }
}

QVariantMap Region::zoneMap(const Zone &z) const
{
    const QTimeZone tz(z.zone.toUtf8());
    const QDateTime utc = QDateTime::currentDateTimeUtc();
    const QDateTime there = utc.toTimeZone(tz);
    const bool h24 = twentyFour(shellPrefs());
    const QDate here = QDate::currentDate();
    return {{"zone", z.zone}, {"city", z.city}, {"country", z.country},
            {"abbreviation", tz.isValid() ? tz.abbreviation(utc) : QString()},
            {"offset", tz.isValid() ? tz.offsetFromUtc(utc) : 0},
            {"time", there.toString(zirah::clockrule::format(h24, zirah::clockrule::timeLocale(formats())))},
            {"tomorrow", there.date() > here}, {"yesterday", there.date() < here},
            {"day", sunUp(z.lat, z.lon, utc)},
            {"x", (z.lon + 180) * 1.25}, {"y", (82 - z.lat) * 1.25}};
}

QVariantList Region::findZones(const QString &text) const
{
    loadZones();
    const QString want = text.trimmed().toLower();
    QVariantList out;
    if (want.isEmpty()) return out;
    // A word of the city, the country, or the zone's name starting so
    auto starts = [&](const QString &s) {
        for (const QString &w : s.toLower().split(QRegularExpression(QStringLiteral("[\\s/_-]+")), Qt::SkipEmptyParts))
            if (w.startsWith(want)) return true;
        return s.toLower().startsWith(want);
    };
    QList<const Zone *> hits;
    for (const Zone &z : std::as_const(m_zones)) if (starts(z.city) || starts(z.country) || starts(z.zone)) hits << &z;
    std::sort(hits.begin(), hits.end(), [&](const Zone *a, const Zone *b) {
        // Cities named so first, then countries
        const bool ca = a->city.toLower().startsWith(want), cb = b->city.toLower().startsWith(want);
        if (ca != cb) return ca;
        return a->city < b->city;
    });
    for (int i = 0; i < hits.size() && i < 8; ++i) out << zoneMap(*hits[i]);
    return out;
}

QVariantMap Region::clock() const
{
    loadZones();
    QVariantMap m{{"zone", m_zone}, {"city", m_zone.section('/', -1).replace('_', ' ')}, {"country", QString()},
                  {"ntp", m_ntp}, {"canNtp", m_canNtp}, {"x", -1}, {"y", -1}, {"abbreviation", QString()}, {"time", QString()}};
    for (const Zone &z : std::as_const(m_zones))
        if (z.zone == m_zone) { m.insert(zoneMap(z)); m.insert("ntp", m_ntp); m.insert("canNtp", m_canNtp); break; }
    if (m.value("abbreviation").toString().isEmpty()) {
        const QTimeZone tz(m_zone.toUtf8());
        if (tz.isValid()) m.insert("abbreviation", tz.abbreviation(QDateTime::currentDateTimeUtc()));
    }
    // "UTC · UTC": no abbreviation when it only repeats the name
    if (m.value("abbreviation").toString().compare(m.value("city").toString(), Qt::CaseInsensitive) == 0)
        m.insert("abbreviation", QString());
    return m;
}

void Region::refresh()
{
    QDBusInterface td(kTimedate, kTimedatePath, kTimedate, QDBusConnection::systemBus());
    if (td.isValid()) {
        m_zone = td.property("Timezone").toString();
        m_ntp = td.property("NTP").toBool();
        m_canNtp = td.property("CanNTP").toBool();
    } else {
        m_zone = QString::fromUtf8(QTimeZone::systemTimeZoneId());
    }
    emit changed();
}

void Region::setTimeZone(const QString &zone)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kTimedate, kTimedatePath, kTimedate, QStringLiteral("SetTimezone"));
    m << zone << true;
    // The password question is the shell's (polkit agent)
    m.setInteractiveAuthorizationAllowed(true);
    m_busy = true;
    emit changed();
    // timedated waits as long for the password (its drop-in, passwordwait.h)
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        m_busy = false;
        const bool ok = !w->isError();
        const QString why = ok ? QString()
                          : w->error().name().contains(QLatin1String("AccessDenied")) || w->error().name().contains(QLatin1String("InteractiveAuthorization"))
                                ? tr("The time zone stays as it was: changing it needs an administrator’s password.")
                                : tr("The time zone couldn’t be changed: %1").arg(w->error().message());
        if (!ok) m_error = why;
        w->deleteLater();
        refresh();
        emit zoneDone(ok, why);
    });
}

void Region::setNtp(bool on)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kTimedate, kTimedatePath, kTimedate, QStringLiteral("SetNTP"));
    m << on << true;
    m.setInteractiveAuthorizationAllowed(true);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        if (w->isError()) m_error = tr("Setting the time by itself couldn’t be changed: %1").arg(w->error().message());
        w->deleteLater();
        refresh();
    });
}
