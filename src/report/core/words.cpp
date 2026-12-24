// SPDX-License-Identifier: GPL-3.0-or-later
#include "words.h"

#include "../../netmonitor/lookup.h"
#include "language.h"
#include "opener.h"

#include <QLocale>

#include <algorithm>

namespace weekly
{
namespace
{
qint64 num(const QJsonObject &o, const char *k, qint64 otherwise = 0)
{
    const QJsonValue v = o.value(QLatin1String(k));
    return v.isDouble() ? v.toInteger(qint64(v.toDouble())) : otherwise;
}
QString str(const QJsonObject &o, const char *k) { return o.value(QLatin1String(k)).toString(); }
QJsonObject obj(const QJsonObject &o, const char *k) { return o.value(QLatin1String(k)).toObject(); }
QJsonArray arr(const QJsonObject &o, const char *k) { return o.value(QLatin1String(k)).toArray(); }
bool has(const QJsonObject &week, const char *part) { return arr(week, "parts").contains(QLatin1String(part)); }
QVariantMap line(const QString &icon, const QString &text) { return {{"icon", icon}, {"text", text}}; }
QVariantMap tile(const QString &icon, const QString &title, const QString &text) { return {{"icon", icon}, {"title", title}, {"text", text}}; }

// Two whole sentences, one after the other
QString both(const QString &a, const QString &b) { return a.isEmpty() ? b : b.isEmpty() ? a : a + u' ' + b; }

QJsonObject lookOf(const QJsonObject &week, const char *kind)
{
    for (const QJsonValue &v : arr(week, "looks")) if (str(v.toObject(), "kind") == QLatin1String(kind)) return v.toObject();
    return {};
}
// A last day in the week's own words: "on Friday"
QDate dayOf(const Week &w, int i) { return w.monday().addDays(qBound(0, i, 6)); }
}

QString Words::number(qint64 n) { return zirah::language::digits(QLocale().toString(n)); }
QString Words::dayName(const QDate &d) { return zirah::language::date(d, QStringLiteral("dddd")); }

QString Words::size(double bytes)
{
    // As the firewall's own pages write them: one decimal below 10 (2.1 MB), or
    // up to 100 GB (14.2 GB), where it tells two weeks apart
    const double shown = bytes < 1000 ? (bytes > 0 ? 1000 : 0) : bytes;
    if (shown <= 0) return Words::tr("nothing", "how much data: none");
    const QLocale here;
    auto say = [&](double v, bool fine) { return zirah::language::digits(here.toString(v, 'f', fine && std::abs(v - std::round(v)) >= 0.05 ? 1 : 0)); };
    if (shown >= 999.5e9) return Words::tr("%1 TB").arg(say(shown / 1e12, true));
    if (shown >= 999.5e6) return Words::tr("%1 GB").arg(say(shown / 1e9, shown < 99.5e9));
    if (shown >= 999.5e3) return Words::tr("%1 MB").arg(say(shown / 1e6, shown < 9.95e6));
    return Words::tr("%1 KB").arg(say(shown / 1e3, false));
}

QString Words::minutes(qint64 secs)
{
    if (secs < 60) return Words::tr("less than a minute");
    const qint64 m = qRound64(secs / 60.0);
    if (m == 1) return Words::tr("1 minute");
    if (m < 60) return Words::tr("%1 minutes").arg(number(m));
    if (m % 60 == 0) return m == 60 ? Words::tr("1 hour") : Words::tr("%1 hours").arg(number(m / 60));
    return Words::tr("%1 h %2 min").arg(number(m / 60), number(m % 60));
}

QString Words::country(const QString &code)
{
    if (code.isEmpty()) return {};
    QString name = netmon::country(code).name;
    if (name.isEmpty()) name = code;
    if (name == QLatin1String("Britain (UK)")) name = QStringLiteral("United Kingdom");
    return name;
}

QString Words::inCountry(const QString &code)
{
    QString name = country(code);
    if (name.isEmpty()) return {};
    // (the names are English, as everywhere in Zirah; only English wants its article)
    static const QStringList the{"Netherlands", "United States", "United Kingdom", "United Arab Emirates", "Philippines", "Czech Republic", "Dominican Republic", "Bahamas", "Maldives", "Seychelles"};
    if (zirah::language::current() == QLatin1String("en") && the.contains(name)) name = QStringLiteral("the ") + name;
    return Words::tr("in %1", "in a country").arg(name);
}

QString Words::title(const Week &w) { return Words::tr("Week %1").arg(number(w.number)); }

QString Words::dates(const Week &w, bool year)
{
    using zirah::language::date;
    const QDate a = w.monday(), b = w.sunday();
    const QString from = a.month() == b.month() ? date(a, QStringLiteral("d")) : date(a, QStringLiteral("d MMMM"));
    return Words::tr("%1 to %2", "dates: 21 to 27 December").arg(from, date(b, year ? QStringLiteral("d MMMM yyyy") : QStringLiteral("d MMMM")));
}

QString Words::programName(const QString &program)
{
    const QString id = zirah::appForProgram(program);
    if (!id.isEmpty()) return zirah::appName(id);
    QString n = program;
    if (!n.isEmpty()) n[0] = n[0].toUpper();
    return n;
}

// What stopped by itself: the name its locker's diary gives it, or the program's
static QString crashName(const QJsonObject &o)
{
    const QString name = str(o, "name");
    return !name.isEmpty() ? name : Words::programName(o.contains(QLatin1String("program")) ? str(o, "program") : str(o, "app"));
}

// ---- the camera, the microphone, the screen ----------------------------------------

namespace
{
// Its uses, one for each app and day; a call uses two things but is one
QList<QJsonObject> usesOf(const QJsonObject &week, const char *what = nullptr)
{
    QList<QJsonObject> out;
    for (const QJsonValue &v : arr(obj(week, "used"), "list")) {
        const QJsonObject o = v.toObject();
        if (what && str(o, "what") != QLatin1String(what)) continue;
        if (!what && o.value(QLatin1String("call")).toBool() && str(o, "what") == QLatin1String("mic")) continue;
        out << o;
    }
    return out;
}
}

static QString useLine(const Week &w, const QJsonObject &week)
{
    const auto cam = usesOf(week, "camera"), mic = usesOf(week, "mic");
    auto who = [&](const QJsonObject &u) {
        const QString day = Words::dayName(dayOf(w, int(num(u, "day"))));
        return u.value(QLatin1String("call")).toBool() ? Words::tr("a call on %1", "what the camera was on for").arg(day) : Words::tr("%1 on %2", "an app on a day: Recorder on Wednesday").arg(str(u, "app"), day);
    };
    if (cam.size() == 1) return Words::tr("The camera was on once: %1.").arg(who(cam.first()));
    if (cam.size() > 1) {
        QSet<QString> apps;
        for (const auto &u : cam) apps.insert(str(u, "app"));
        return apps.size() == 1 ? Words::tr("The camera was on %Ln times, always in %1.", nullptr, int(cam.size())).arg(*apps.constBegin())
                                : Words::tr("The camera was on %Ln times, in %1 apps.", nullptr, int(cam.size())).arg(Words::number(apps.size()));
    }
    if (mic.size() == 1) return Words::tr("The microphone was on once: %1.").arg(who(mic.first()));
    if (mic.size() > 1) return Words::tr("The microphone was on %Ln times. The camera never was.", nullptr, int(mic.size()));
    return Words::tr("The camera and the microphone were never on.");
}

static bool updatedSelf(const QJsonObject &week, int *day = nullptr)
{
    for (const QJsonValue &v : arr(obj(week, "updates"), "events")) {
        const QString e = str(v.toObject(), "event");
        if (e != QLatin1String("updated")) continue;
        if (day) *day = int(num(v.toObject(), "day"));
        return true;
    }
    return false;
}

// ---- Monday's card ------------------------------------------------------------------

static QString otherLine(const Week &w, const QJsonObject &look, QString *icon)
{
    const QString kind = str(look, "kind");
    if (kind == QLatin1String("backup")) {
        *icon = QStringLiteral("drive");
        return Words::tr("No backup for %Ln days.", nullptr, int(num(look, "gap")));
    }
    if (kind == QLatin1String("disk")) {
        *icon = QStringLiteral("disk");
        return str(look, "health") == QLatin1String("bad") ? Words::tr("This computer’s disk may fail soon.") : Words::tr("This computer’s disk shows its age.");
    }
    if (kind == QLatin1String("full")) {
        *icon = QStringLiteral("disk");
        return Words::tr("The disk is %1% full.").arg(Words::number(qRound(100.0 * double(num(look, "used")) / double(std::max<qint64>(1, num(look, "total"))))));
    }
    if (kind == QLatin1String("crash")) {
        *icon = QStringLiteral("stopped");
        return Words::tr("%1 stopped by itself %Ln times.", nullptr, int(num(look, "n"))).arg(crashName(look));
    }
    if (kind == QLatin1String("back")) {
        *icon = QStringLiteral("refresh");
        return Words::tr("An update on %1 didn’t start, so the version before came back.").arg(Words::dayName(dayOf(w, int(num(look, "day")))));
    }
    if (kind == QLatin1String("doctor")) {
        *icon = QStringLiteral("steth");
        const int n = int(num(look, "n"));
        return n == 1 ? Words::tr("The monthly check-up found 1 thing worth a look.") : Words::tr("The monthly check-up found %Ln things worth a look.", nullptr, n);
    }
    return {};
}

// ---- lending this computer (src/lend) ------------------------------------------------------
// The week's lendings, as the client puts them in from zirah-lendd's History(): the
// heads of their notes (src/lend/CONTRACT.md), with the note's own lists or only
// how many of each. Who, for how long, whether anything of the owner's was
// reached, what the walls stopped, what was plugged in.
namespace
{
qint64 lentSecs(const QJsonObject &h)
{
    const qint64 m = num(h, "minutes");
    if (m > 0) return m * 60;
    const qint64 since = num(h, "since"), back = num(h, "back");
    return since > 0 && back > since ? back - since : 0;
}
// "53 minutes", "1 h 20 min", "8 days"
QString lentFor(const QJsonObject &h)
{
    const qint64 s = lentSecs(h);
    if (s < 24 * 3600) return Words::minutes(s);
    const qint64 d = std::max<qint64>(1, qRound64(double(s) / 86400.0));
    return d == 1 ? Words::tr("1 day") : Words::tr("%1 days").arg(Words::number(d));
}
// "Nothing of yours was reached.": only when the head (nothingReached) or the note's checks say so
QString reachedOf(const QJsonObject &h)
{
    if (const QJsonValue n = h.value(QLatin1String("nothingReached")); n.isBool())
        return n.toBool() ? Words::tr("Nothing of yours was reached.") : Words::tr("The note has something to look at.");
    if (!h.value(QLatin1String("checks")).isObject()) return {};
    const QJsonObject c = obj(h, "checks");
    const qint64 opened = num(c, "filesOpened");
    if (opened == 1) return Words::tr("1 of your files was opened. The note says which.");
    if (opened > 1) return Words::tr("%Ln of your files were opened. The note says which.", nullptr, int(opened));
    const bool fine = c.value(QLatin1String("keyring")).toBool(true) && c.value(QLatin1String("files")).toBool(true) && !c.value(QLatin1String("homeOpen")).toBool(false);
    return fine ? Words::tr("Nothing of yours was reached.") : Words::tr("The note has something to look at.");
}
// "The walls stopped 2 tries."
QString wallsOf(const QJsonObject &h)
{
    const QJsonValue v = h.value(QLatin1String("stopped"));
    const qint64 n = v.isDouble() ? num(h, "stopped") : h.value(QLatin1String("walls")).isArray() ? arr(h, "walls").size() : num(h, "walls");
    return n <= 0 ? QString() : n == 1 ? Words::tr("The walls stopped 1 try.") : Words::tr("The walls stopped %Ln tries.", nullptr, int(n));
}
// "1 stick was plugged in while it was lent", and who let it in; {} if nothing was
QVariantMap devicesOf(const QJsonObject &h)
{
    const QJsonArray all = arr(h, "devices");
    // A head counts them: devices (every kind) and sticks (storage); all sticks are said as sticks
    const qint64 devices = h.value(QLatin1String("devices")).isDouble() ? num(h, "devices") : 0, stickCount = num(h, "sticks");
    bool sticks = !all.isEmpty() || stickCount >= devices;
    const qint64 n = !all.isEmpty() ? all.size() : sticks ? stickCount : devices;
    if (n <= 0) return {};
    qint64 allowed = 0;
    if (!all.isEmpty()) {
        for (const QJsonValue &v : all) {
            const QString kind = str(v.toObject(), "kind");
            if (!kind.isEmpty() && kind != QLatin1String("storage")) sticks = false;
            if (v.toObject().value(QLatin1String("allowed")).toBool()) ++allowed;
        }
    }
    const QString title = sticks ? (n == 1 ? Words::tr("1 stick was plugged in while it was lent") : Words::tr("%Ln sticks were plugged in while it was lent", nullptr, int(n)))
                                 : (n == 1 ? Words::tr("1 device was plugged in while it was lent") : Words::tr("%Ln devices were plugged in while it was lent", nullptr, int(n)));
    // (a head's sticksAllowed, if it has one: how many the borrower let in)
    if (all.isEmpty() && h.value(QLatin1String("sticksAllowed")).isDouble() && sticks) allowed = num(h, "sticksAllowed");
    QString text;
    if (!all.isEmpty() || (h.value(QLatin1String("sticksAllowed")).isDouble() && sticks)) {
        if (allowed == n) text = Words::tr("Allowed by %1 for that lending only", "the borrower's name").arg(str(h, "name"));
        else if (allowed == 0) text = n == 1 ? Words::tr("It wasn’t let in", "a USB stick") : Words::tr("None of them were let in", "USB sticks");
        else text = Words::tr("%1 of them allowed by %2 for that lending only", "a number; the borrower's name").arg(Words::number(allowed), str(h, "name"));
    }
    return tile(QStringLiteral("usb"), title, text);
}
// Monday's line: "Lent once: to Alex, for 53 minutes. Nothing of yours was reached."
QVariantMap lentLine(const QJsonArray &lent)
{
    if (lent.size() == 1) {
        const QJsonObject h = lent.first().toObject();
        return line(QStringLiteral("key"), both(Words::tr("Lent once: to %1, for %2.", "a name; how long").arg(str(h, "name"), lentFor(h)), reachedOf(h)));
    }
    QStringList names;
    for (const QJsonValue &v : lent) if (!names.contains(str(v.toObject(), "name"))) names << str(v.toObject(), "name");
    return line(QStringLiteral("key"), Words::tr("Lent %Ln times: to %1.", "names", int(lent.size())).arg(QLocale().createSeparatedList(names)));
}
// The report's: a line for each lending, and one for what was plugged in
QVariantList lentRows(const QJsonArray &lent)
{
    QVariantList out;
    for (const QJsonValue &v : lent) {
        const QJsonObject h = v.toObject();
        const QString title = lent.size() == 1 ? Words::tr("Lent once: to %1, for %2", "a name; how long").arg(str(h, "name"), lentFor(h))
                                               : Words::tr("Lent to %1, for %2", "a name; how long").arg(str(h, "name"), lentFor(h));
        out << tile(QStringLiteral("key"), title, both(reachedOf(h), wallsOf(h)));
        const QVariantMap devices = devicesOf(h);
        if (!devices.isEmpty()) out << devices;
    }
    return out;
}
}

QVariantMap Words::card(const Week &w, const QJsonObject &week, const QJsonObject &fine, const QDateTime &now)
{
    const QJsonObject net = obj(week, "net");
    const QJsonArray open = looks(week, fine);
    QVariantList rows;
    if (has(week, "went")) {
        const qint64 online = num(net, "online");
        const QString first = online == 0 ? Words::tr("No app went online.") : online == 1 ? Words::tr("1 app went online.") : Words::tr("%Ln apps went online.", nullptr, int(online));
        int roaming = 0;
        for (const QJsonValue &v : open) roaming += str(v.toObject(), "kind") == QLatin1String("places") ? 1 : 0;
        QString second;
        if (roaming == 1) second = Words::tr("One went to new places.", "one app");
        else if (roaming > 1) second = Words::tr("%Ln went to new places.", "a number of apps", int(roaming));
        else if (online > 0 && num(net, "compared") >= 7) second = Words::tr("None went anywhere unusual.", "apps");
        rows << line(QStringLiteral("globe"), both(first, second));
    }
    if (has(week, "stopped")) {
        const qint64 n = num(net, "stopped");
        rows << line(QStringLiteral("shield"), n == 0 ? Words::tr("Nothing had to be stopped.") : n == 1 ? Words::tr("1 try to follow you was stopped.") : Words::tr("%Ln tries to follow you were stopped.", nullptr, int(n)));
    }
    if (has(week, "used")) rows << line(QStringLiteral("camera"), useLine(w, week));
    if (has(week, "updates")) {
        const qint64 apps = num(obj(week, "updates"), "apps", 0);
        const bool broke = !lookOf(week, "crash").isEmpty() || !lookOf(week, "back").isEmpty();
        QString text;
        if (updatedSelf(week)) text = both(Words::tr("Zirah updated itself."), broke ? QString() : Words::tr("Nothing broke."));
        else if (apps > 0) text = both(apps == 1 ? Words::tr("1 app was updated.") : Words::tr("%Ln apps were updated.", nullptr, int(apps)), broke ? QString() : Words::tr("Nothing broke."));
        else text = Words::tr("No updates came.");
        rows << line(QStringLiteral("refresh"), text);
    }
    if (has(week, "files") && rows.size() < 4) {
        const QJsonObject f = obj(week, "files");
        if (f.value(QLatin1String("on")).toBool()) rows << line(QStringLiteral("drive"), Words::tr("Backed up %Ln days of 7.", nullptr, int(num(f, "ok"))));
    }
    if (has(week, "computer") && rows.size() < 4) {
        const QJsonObject c = obj(week, "computer");
        if (num(c, "total") > 0) rows << line(QStringLiteral("disk"), Words::tr("The disk is %1% full.").arg(number(qRound(100.0 * double(num(c, "used")) / double(num(c, "total"))))));
    }
    // What else is worth a look takes the place of the lines that say all is well
    int at = has(week, "went") ? 1 : 0;
    for (const QJsonValue &v : open) {
        QString icon;
        const QString text = otherLine(w, v.toObject(), &icon);
        if (text.isEmpty() || at >= 4) continue;
        for (qsizetype i = rows.size() - 1; i >= 0; --i) if (rows.at(i).toMap().value(QStringLiteral("icon")) == icon) rows.removeAt(i);
        QVariantMap r = line(icon, text);
        r.insert(QStringLiteral("look"), true);
        rows.insert(std::min<qsizetype>(at++, rows.size()), r);
    }
    // This computer was lent this week: its line after what's worth a look
    if (!arr(week, "lent").isEmpty()) rows.insert(std::min<qsizetype>(at, rows.size()), lentLine(arr(week, "lent")));
    while (rows.size() > 4) rows.removeLast();

    const int hour = now.time().hour();
    const QString hello = hour < 12 ? Words::tr("Good morning.") : hour < 18 ? Words::tr("Good afternoon.") : Words::tr("Good evening.");
    static const char *counts[] = {QT_TR_NOOP("Here is last week on this computer, in one line."), QT_TR_NOOP("Here is last week on this computer, in two lines."),
                                   QT_TR_NOOP("Here is last week on this computer, in three lines."), QT_TR_NOOP("Here is last week on this computer, in four lines.")};
    const bool monday = now.date().dayOfWeek() == 1;
    return {{"key", w.key()}, {"number", w.number}, {"title", title(w)}, {"hello", hello}, {"sub", rows.isEmpty() ? QString() : Words::tr(counts[rows.size() - 1])}, {"rows", rows},
            // (a computer that was off on Monday tells on the next day it's on)
            {"foot", monday ? Words::tr("%1 · only on Mondays", "Week 52 · …").arg(title(w)) : Words::tr("%1 · once a week", "Week 52 · …").arg(title(w))}};
}

// ---- the report -----------------------------------------------------------------------

namespace
{
struct PlaceWords { QString name, text; bool odd = false; };
}

static PlaceWords placeWords(const QJsonObject &app, const QJsonObject &place)
{
    const QString cls = str(app, "cls"), key = str(app, "key");
    const QString country = place.isEmpty() ? arr(app, "countries").size() == 1 ? arr(app, "countries").first().toString() : QString() : str(place, "country");
    const QString where = Words::inCountry(country);
    if (cls == QLatin1String("browser")) return {Words::tr("Sites you opened"), Words::tr("not named here, on purpose")};
    if (cls == QLatin1String("mail")) return {Words::tr("Your mail server"), where};
    if (cls == QLatin1String("cloud")) return {Words::tr("Your cloud drive"), where};
    if (cls == QLatin1String("web")) return {Words::tr("Its own site", "a web app's"), where};
    if (cls == QLatin1String("chosen")) return {Words::tr("Places you chose"), Words::tr("not named here, on purpose")};
    if (key.endsWith(QLatin1String("eather"))) return {Words::tr("The Norwegian weather office"), where};
    if (place.isEmpty()) return {};
    if (place.value(QLatin1String("gone")).toBool()) return {Words::tr("A place no longer named"), where};
    const QString who = str(place, "who"), host = str(place, "host");
    const bool updates = key == QLatin1String("system") && (who.startsWith(QLatin1String("GitHub")) || who == QLatin1String("Flathub"));
    if (updates) return {who, Words::tr("where Zirah’s updates are")};
    if (place.value(QLatin1String("maker")).toBool()) return {who.isEmpty() ? host : who, Words::tr("its maker", "whose site an app goes to")};
    if (!who.isEmpty()) return {who, where};
    const QString name = host.isEmpty() ? Words::tr("An address without a name") : host;
    if (cls == QLatin1String("zirah")) return {name, where};
    return {name, country.isEmpty() ? Words::tr("not known", "whose a site is") : Words::tr("not known, %1", "whose a site is; %1 = in Singapore").arg(where), false};
}

// What the strip at the top of a report says about one thing worth a look
static QVariantMap strip(const Week &w, const QJsonObject &look)
{
    auto num = [&](const char *k) { return weekly::num(look, k); };
    const QString kind = str(look, "kind");
    QVariantMap s{{"id", str(look, "id")}, {"kind", kind}};
    QString title, text, button, open, icon;
    if (kind == QLatin1String("places")) {
        const QJsonObject app = obj(look, "app");
        const QString name = str(app, "name");
        const qint64 n = num("fresh"), stopped = num("stopped"), unknown = num("unknown");
        const QDate updated = QDate::fromString(str(look, "updated"), Qt::ISODate), since = QDate::fromString(str(look, "since"), Qt::ISODate);
        if (updated.isValid())
            title = n == 1 ? Words::tr("Since its update on %1, %2 goes to a new place").arg(Words::dayName(updated), name)
                           : Words::tr("Since its update on %1, %2 goes to %Ln new places", nullptr, int(n)).arg(Words::dayName(updated), name);
        else
            title = n == 1 ? Words::tr("Since %1, %2 goes to a new place").arg(Words::dayName(since), name)
                           : Words::tr("Since %1, %2 goes to %Ln new places", nullptr, int(n)).arg(Words::dayName(since), name);
        const QString first = n == 1 ? QString() : stopped == 0 ? Words::tr("None was stopped.", "places") : stopped == 1 ? Words::tr("One was stopped.", "a place") : Words::tr("%Ln were stopped.", "places", int(stopped));
        const bool sent = num("unknownUp") >= 1000;
        const QString much = Words::size(double(num("unknownUp")));
        QString second;
        if (n == 1 && unknown == 1) second = sent ? Words::tr("Nobody here knows whose it is, and it got %1.", "a place").arg(much) : Words::tr("Nobody here knows whose it is.", "a place");
        else if (unknown == 1) second = sent ? Words::tr("One of the others isn’t known, and got %1.", "a place").arg(much) : Words::tr("One of the others isn’t known.", "a place");
        else if (unknown > 1) second = sent ? Words::tr("%Ln of the others aren’t known, and got %1.", "places", int(unknown)).arg(much) : Words::tr("%Ln of the others aren’t known.", "places", int(unknown));
        text = both(first, second);
        s.insert(QStringLiteral("icon"), str(app, "icon"));
        s.insert(QStringLiteral("app"), name);
        s.insert(QStringLiteral("key"), str(app, "key"));
        button = Words::tr("Look…", "a button: look at this");
    } else if (kind == QLatin1String("used")) {
        const QString day = Words::dayName(dayOf(w, int(num("day")))), app = str(look, "used");
        title = str(look, "what") == QLatin1String("camera") ? Words::tr("%1 used the camera for the first time").arg(app) : Words::tr("%1 listened to the microphone for the first time").arg(app);
        text = Words::tr("On %1, for %2.", "a day, and how long").arg(day, Words::minutes(num("secs")));
        icon = QStringLiteral("camera");
        button = Words::tr("Open Privacy…");
        open = QStringLiteral("page:privacy");
    } else if (kind == QLatin1String("backup")) {
        title = Words::tr("No backup for %Ln days", nullptr, int(num("gap")));
        const QDate until = QDate::fromString(str(look, "until"), Qt::ISODate);
        text = until.isValid() ? Words::tr("The next one came on %1.", "a backup").arg(Words::dayName(until)) : Words::tr("There still hasn’t been one.", "a backup");
        icon = QStringLiteral("drive");
        button = Words::tr("Open Backup…");
        open = QStringLiteral("page:backup");
    } else if (kind == QLatin1String("disk")) {
        const bool bad = str(look, "health") == QLatin1String("bad");
        title = bad ? Words::tr("This computer’s disk may fail soon") : Words::tr("This computer’s disk shows its age");
        text = bad ? Words::tr("Back up what matters today. Its page says what was found.") : Words::tr("It still works. Its page says what was found.");
        icon = QStringLiteral("disk");
        button = Words::tr("Look at the disk…");
        open = QStringLiteral("page:hardware/storage");
    } else if (kind == QLatin1String("full")) {
        title = Words::tr("The disk is %1% full").arg(Words::number(qRound(100.0 * double(num("used")) / double(std::max<qint64>(1, num("total"))))));
        text = Words::tr("%1 are free.", "room on the disk").arg(Words::size(double(num("total") - num("used"))));
        icon = QStringLiteral("disk");
        button = Words::tr("Find what’s big…");
        open = QStringLiteral("app:org.zirah.DiskUsage");
    } else if (kind == QLatin1String("crash")) {
        const QString name = crashName(look), key = str(look, "program");
        title = Words::tr("%1 stopped by itself %Ln times", nullptr, int(num("n"))).arg(name);
        if (key.startsWith(QLatin1String("windows:")) && !str(look, "name").isEmpty()) {
            // Only its diary knows of it: there's no file for Console
            text = Words::tr("Its diary says when, and what else it did.", "an app's");
            s.insert(QStringLiteral("icon"), str(look, "icon"));
            s.insert(QStringLiteral("app"), name);
            s.insert(QStringLiteral("key"), key);
            button = Words::tr("See its diary", "a button; an app's");
            open = QStringLiteral("page:security/diary/%1/%2").arg(key, dayOf(w, int(num("day"))).toString(Qt::ISODate));
        } else {
            text = Words::tr("Console has what Zirah wrote down each time.");
            icon = QStringLiteral("stopped");
            button = Words::tr("Open Console…");
            open = QStringLiteral("app:org.zirah.Console --crashes");
        }
    } else if (kind == QLatin1String("back")) {
        title = Words::tr("An update to Zirah didn’t start");
        text = Words::tr("On %1 the version before came back by itself. Your files weren’t touched.").arg(Words::dayName(dayOf(w, int(num("day")))));
        icon = QStringLiteral("refresh");
        button = Words::tr("Open Updates…");
        open = QStringLiteral("page:updates");
    } else if (kind == QLatin1String("doctor")) {
        // What Zirah Doctor's monthly check-up found: its first findings, in its own words
        const int n = int(num("n"));
        title = n == 1 ? Words::tr("The monthly check-up found 1 thing worth a look") : Words::tr("The monthly check-up found %Ln things worth a look", nullptr, n);
        QStringList titles;
        for (const QJsonValue &t : arr(look, "titles")) if (!t.toString().isEmpty()) titles << t.toString();
        text = titles.isEmpty() ? Words::tr("Zirah Doctor shows them, each with one fix.")
                                : Words::tr("%1. Zirah Doctor shows each with one fix.", "the findings' titles").arg(titles.mid(0, 2).join(QStringLiteral("; ")));
        icon = QStringLiteral("steth");
        button = Words::tr("Open Zirah Doctor…");
        open = QStringLiteral("app:org.zirah.Doctor --results");
    }
    s.insert(QStringLiteral("title"), title);
    s.insert(QStringLiteral("text"), text);
    s.insert(QStringLiteral("button"), button);
    s.insert(QStringLiteral("open"), open);
    if (!icon.isEmpty()) s.insert(QStringLiteral("mark"), icon);
    return s;
}

static QString usedText(const Week &w, const QJsonObject &week)
{
    const auto list = usesOf(week);
    if (list.isEmpty()) return Words::tr("None of them was ever on.", "the camera, the microphone, the screen");
    QString text;
    for (qsizetype i = 0; i < std::min<qsizetype>(2, list.size()); ++i) {
        const QJsonObject &u = list.at(i);
        const QString day = Words::dayName(dayOf(w, int(num(u, "day")))), how = Words::minutes(num(u, "secs"));
        text = both(text, u.value(QLatin1String("call")).toBool() ? Words::tr("A call in %1 on %2, %3.", "an app, a day, how long").arg(str(u, "app"), day, how)
                                                                   : Words::tr("%1 on %2, %3.", "an app, a day, how long").arg(str(u, "app"), day, how));
    }
    const qint64 more = list.size() - 2;
    if (more > 0) text = both(text, more == 1 ? Words::tr("And one more.", "use of the camera or the microphone") : Words::tr("And %Ln more.", "uses of the camera or the microphone", int(more)));
    return text;
}

static QString filesText(const Week &w, const QJsonObject &week)
{
    const QJsonObject f = obj(week, "files");
    const QJsonArray days = arr(f, "days");
    QString text;
    if (!f.value(QLatin1String("on")).toBool()) {
        text = Words::tr("Zirah Backup isn’t set up.");
    } else {
        const qint64 ok = num(f, "ok");
        text = ok == 7 ? Words::tr("Backed up every day.") : ok == 0 ? Words::tr("Not backed up on any day.") : Words::tr("Backed up %Ln days of 7.", nullptr, int(ok));
        QList<int> away, failed, asleep, trip;
        for (int i = 0; i < days.size(); ++i) {
            const QString s = days.at(i).toString();
            if (s == QLatin1String("away")) away << i;
            else if (s == QLatin1String("failed")) failed << i;
            else if (s == QLatin1String("asleep")) asleep << i;
            else if (s == QLatin1String("travelling")) trip << i;
        }
        if (failed.size() == 1) text = both(text, Words::tr("On %1 it didn’t work.", "the backup").arg(Words::dayName(dayOf(w, failed.first()))));
        else if (failed.size() > 1) text = both(text, Words::tr("On %Ln days it didn’t work.", "the backup", int(failed.size())));
        else if (away.size() == 1) text = both(text, Words::tr("On %1 the drive wasn’t plugged in.").arg(Words::dayName(dayOf(w, away.first()))));
        else if (away.size() > 1) text = both(text, Words::tr("On %Ln days the drive wasn’t plugged in.", nullptr, int(away.size())));
        else if (trip.size() == 1) text = both(text, Words::tr("On %1 you were travelling.", "so there was no backup").arg(Words::dayName(dayOf(w, trip.first()))));
        else if (trip.size() > 1) text = both(text, Words::tr("On %Ln days you were travelling.", "so there was no backup", int(trip.size())));
        else if (ok < 7 && asleep.size() == 7 - ok) text = both(text, Words::tr("The computer was off on the others.", "days"));
    }
    const qint64 versions = num(f, "versions", -1);
    if (versions == 1) text = both(text, Words::tr("1 older version kept."));
    else if (versions > 1) text = both(text, Words::tr("%Ln older versions kept.", nullptr, int(versions)));
    return text;
}

static QVariantMap updatesTile(const Week &w, const QJsonObject &week)
{
    int day = 0;
    const bool self = updatedSelf(week, &day);
    const qint64 apps = num(obj(week, "updates"), "apps", 0);
    if (!lookOf(week, "back").isEmpty()) return tile(QStringLiteral("refresh"), Words::tr("An update went back"), Words::tr("The version before is in use"));
    if (self) return tile(QStringLiteral("refresh"), Words::tr("Updated on %1", "a day").arg(Words::dayName(dayOf(w, day))),
                          apps == 0 ? Words::tr("Zirah itself") : apps == 1 ? Words::tr("Zirah and 1 app") : Words::tr("Zirah and %Ln apps", nullptr, int(apps)));
    if (apps > 0) return tile(QStringLiteral("refresh"), apps == 1 ? Words::tr("1 app was updated", "a short title") : Words::tr("%Ln apps were updated", "a short title", int(apps)), Words::tr("Zirah had nothing to install"));
    return tile(QStringLiteral("refresh"), Words::tr("Up to date"), Words::tr("nothing to install"));
}

static QVariantMap diskTile(const QJsonObject &week)
{
    const QJsonObject c = obj(week, "computer");
    const qint64 total = num(c, "total"), used = num(c, "used");
    const QString health = str(c, "health");
    const QString well = health == QLatin1String("ok") ? Words::tr("Healthy", "a disk") : health == QLatin1String("warn") ? Words::tr("It shows its age", "a disk") : health == QLatin1String("bad") ? Words::tr("It may fail soon", "a disk") : QString();
    if (total <= 0) return tile(QStringLiteral("disk"), well.isEmpty() ? Words::tr("The disk") : well, QString());
    QString more;
    if (c.contains(QLatin1String("more"))) {
        const qint64 d = num(c, "more");
        more = qAbs(d) < 500000000 ? Words::tr("as full as last week", "a disk") : d > 0 ? Words::tr("%1 more than last week", "data on a disk").arg(Words::size(double(d))) : Words::tr("%1 less than last week", "data on a disk").arg(Words::size(double(-d)));
    }
    // "Healthy, 12 GB more than last week"
    const QString text = well.isEmpty() ? more : more.isEmpty() ? well : Words::tr("%1, %2", "two things said about one: Healthy, 12 GB more than last week").arg(well, more);
    return tile(QStringLiteral("disk"), Words::tr("Disk %1% full").arg(Words::number(qRound(100.0 * double(used) / double(total)))), text);
}

static QVariantMap crashTile(const QJsonObject &week)
{
    const QJsonObject c = obj(week, "computer");
    const QJsonArray crashes = arr(c, "crashes");
    qint64 n = 0;
    for (const QJsonValue &v : crashes) n += num(v.toObject(), "n");
    const qint64 starts = num(c, "starts", -1);
    const QString title = n == 0 ? Words::tr("Nothing stopped by itself")
                          : crashes.size() == 1 && n == 1 ? Words::tr("%1 stopped by itself once").arg(crashName(crashes.first().toObject()))
                          : crashes.size() == 1 ? Words::tr("%1 stopped by itself %Ln times", nullptr, int(n)).arg(crashName(crashes.first().toObject()))
                                                : Words::tr("%Ln apps stopped by themselves", nullptr, int(crashes.size()));
    return tile(n == 0 ? QStringLiteral("check") : QStringLiteral("stopped"), title,
                starts < 0 ? QString() : starts == 0 ? Words::tr("Never switched off") : starts == 1 ? Words::tr("Started once", "the computer") : Words::tr("Started %Ln times", "the computer", int(starts)));
}

// Six tiles that say all is well, each with its own two lines
static QVariantList quietTiles(const Week &w, const QJsonObject &week)
{
    QVariantList out;
    const QJsonObject net = obj(week, "net");
    if (has(week, "went")) {
        const qint64 n = num(net, "online");
        const bool compared = num(net, "compared") >= 7;
        out << tile(QStringLiteral("globe"), n == 0 ? Words::tr("No app went online", "a short title") : n == 1 ? Words::tr("1 app went online", "a short title") : Words::tr("%Ln apps went online", "a short title", int(n)),
                    n == 0 ? QString() : compared ? Words::tr("and went to the usual places") : Words::tr("%1 in all", "how much data").arg(Words::size(double(num(net, "bytes")))));
    }
    if (has(week, "stopped")) {
        const qint64 n = num(net, "stopped"), usual = num(net, "usualStopped", -1);
        const QString text = usual < 0 ? Words::tr("by Zirah’s lists and by you") : n > usual * 13 / 10 + 20 ? Words::tr("more than usual") : n < usual * 7 / 10 - 20 ? Words::tr("fewer than usual") : Words::tr("about as many as ever");
        out << tile(QStringLiteral("shield"), n == 0 ? Words::tr("Nothing had to be stopped", "a short title") : n == 1 ? Words::tr("1 try stopped") : Words::tr("%Ln tries stopped", nullptr, int(n)), n == 0 ? QString() : text);
    }
    if (has(week, "used")) {
        const auto list = usesOf(week);
        out << (list.isEmpty() ? tile(QStringLiteral("camera"), Words::tr("Camera and microphone"), Words::tr("not once", "they were used"))
                               : tile(QStringLiteral("camera"), Words::tr("Camera and microphone"), usedText(w, week)));
    }
    if (has(week, "updates")) out << updatesTile(w, week);
    if (has(week, "files")) {
        const QJsonObject f = obj(week, "files");
        out << (f.value(QLatin1String("on")).toBool() ? tile(QStringLiteral("drive"), Words::tr("Backed up"), Words::tr("%Ln days of 7", nullptr, int(num(f, "ok"))))
                                                      : tile(QStringLiteral("drive"), Words::tr("No backups"), Words::tr("Zirah Backup isn’t set up")));
    }
    if (has(week, "computer")) out << diskTile(week);
    return out;
}

QVariantMap Words::report(const Week &w, const QJsonObject &week, const QJsonObject &fine)
{
    const QJsonObject net = obj(week, "net");
    const QJsonArray open = looks(week, fine);
    QVariantMap r{{"key", w.key()}, {"number", w.number}, {"title", title(w)}, {"dates", dates(w)}, {"when", Words::tr("%1 · %2", "Week 52 · 21 to 27 December").arg(title(w), dates(w))},
                  {"quiet", open.isEmpty()}, {"sub", Words::tr("Counted on this computer, for you only.")}};
    r.insert(QStringLiteral("headline"), open.isEmpty() ? Words::tr("A quiet week") : open.size() == 1 ? Words::tr("A calm week, with one thing to look at") : Words::tr("A week with %Ln things to look at", nullptr, int(open.size())));
    r.insert(QStringLiteral("quietSub"), Words::tr("Nothing new, nothing odd, nothing to do."));
    r.insert(QStringLiteral("tiles"), quietTiles(w, week));

    QVariantList strips;
    for (const QJsonValue &v : open) strips << strip(w, v.toObject());
    r.insert(QStringLiteral("strips"), strips);
    QVariantList letters;
    for (int i = 0; i < 7; ++i) letters << zirah::language::date(w.monday().addDays(i), QStringLiteral("ddd"));
    r.insert(QStringLiteral("days"), letters);

    if (has(week, "went")) {
        const QJsonArray all = arr(net, "apps");
        QSet<QString> odd;
        for (const QJsonValue &v : open) if (str(v.toObject(), "kind") == QLatin1String("places")) odd.insert(str(obj(v.toObject(), "app"), "key"));
        // Six apps at most: the ones that moved most, and any that's worth a look
        QList<QJsonObject> rows, rest;
        for (const QJsonValue &v : all) {
            const QJsonObject a = v.toObject();
            if (!a.value(QLatin1String("online")).toBool() && !odd.contains(str(a, "key")) && num(a, "stopped") == 0) continue;
            (odd.contains(str(a, "key")) ? rows : rest) << a;
        }
        const int room = 6;
        for (const QJsonObject &a : std::as_const(rest)) if (rows.size() < room) rows << a;
        const qsizetype left = rest.size() + odd.size() - rows.size();
        std::stable_sort(rows.begin(), rows.end(), [](const QJsonObject &a, const QJsonObject &b) { return num(a, "bytes") > num(b, "bytes"); });
        QVariantList apps, places;
        for (int i = 0; i < rows.size(); ++i) {
            const QJsonObject &a = rows.at(i);
            const qint64 bytes = num(a, "bytes"), no = num(a, "stopped");
            apps << QVariantMap{{"name", str(a, "name")}, {"icon", str(a, "icon")}, {"key", str(a, "key")}, {"bytes", bytes}, {"size", size(double(bytes))},
                                {"stopped", no}, {"odd", odd.contains(str(a, "key"))}};
            if (bytes <= 0 && !a.value(QLatin1String("online")).toBool()) continue;
            if (!namesKept(str(a, "cls"))) {
                const PlaceWords p = placeWords(a, {});
                places << QVariantMap{{"app", i}, {"name", p.name}, {"text", p.text}, {"bytes", bytes}, {"odd", false}};
                continue;
            }
            // Its biggest place; an app worth a look shows the one nobody knows as well
            QJsonObject biggest, unknown;
            for (const QJsonValue &v : arr(a, "places")) {
                const QJsonObject p = v.toObject();
                if (num(p, "n") <= num(p, "stopped") && num(p, "bytes") == 0) continue;
                const bool strange = odd.contains(str(a, "key")) && p.value(QLatin1String("fresh")).toBool() && str(p, "who").isEmpty() && !p.value(QLatin1String("maker")).toBool();
                if (strange) { if (unknown.isEmpty()) unknown = p; }
                else if (biggest.isEmpty()) biggest = p;
            }
            for (const QJsonObject &p : {biggest, unknown}) {
                if (p.isEmpty()) continue;
                const bool strange = p == unknown;
                const PlaceWords pw = placeWords(a, p);
                places << QVariantMap{{"app", i}, {"name", pw.name}, {"text", pw.text}, {"bytes", std::max<qint64>(num(p, "bytes"), 1)}, {"odd", strange}};
            }
        }
        const qint64 countries = arr(net, "countries").size();
        const QString total = size(double(num(net, "bytes")));
        r.insert(QStringLiteral("went"), QVariantMap{
            {"total", num(net, "bytes") <= 0 ? QString() : countries == 0 ? total : countries == 1 ? Words::tr("%1, in 1 country", "data").arg(total) : Words::tr("%1, in %Ln countries", "data", int(countries)).arg(total)},
            {"apps", apps}, {"places", places},
            {"more", left <= 0 ? QString() : left == 1 ? Words::tr("and 1 more app") : Words::tr("and %Ln more apps", nullptr, int(left))}});
    }
    if (has(week, "stopped")) {
        const qint64 n = num(net, "stopped"), c = num(net, "companies");
        r.insert(QStringLiteral("stopped"), QVariantMap{{"n", n}, {"title", n == 0 ? Words::tr("Nothing stopped") : Words::tr("%1 stopped", "tries").arg(number(n))},
                                                        {"text", c == 0 ? QString() : c == 1 ? Words::tr("1 ad or tracking company") : Words::tr("%Ln ad and tracking companies", nullptr, int(c))}});
    }
    if (has(week, "used")) {
        const QJsonObject u = obj(week, "used");
        auto row = [&](const QString &name, const char *k) { return QVariantMap{{"name", name}, {"secs", arr(u, k).toVariantList()}}; };
        r.insert(QStringLiteral("used"), QVariantMap{{"rows", QVariantList{row(Words::tr("Camera"), "camera"), row(Words::tr("Microphone"), "mic"), row(Words::tr("Screen", "recorded or shared"), "screen")}}, {"text", usedText(w, week)}});
    }
    if (has(week, "files")) {
        const QJsonObject f = obj(week, "files");
        r.insert(QStringLiteral("files"), QVariantMap{{"on", f.value(QLatin1String("on")).toBool()}, {"days", arr(f, "days").toVariantList()}, {"text", filesText(w, week)}});
    }
    QVariantList computer;
    if (has(week, "updates")) computer << updatesTile(w, week);
    if (has(week, "computer")) computer << crashTile(week) << diskTile(week);
    r.insert(QStringLiteral("computer"), computer);
    // Lent this week (src/lend): [{icon, title, text}]
    if (!arr(week, "lent").isEmpty()) r.insert(QStringLiteral("lent"), lentRows(arr(week, "lent")));
    return r;
}

// ---- one app's page --------------------------------------------------------------------

QVariantMap Words::look(const Week &w, const QJsonObject &week, const QString &id)
{
    QJsonObject look;
    for (const QJsonValue &v : arr(week, "looks")) if (str(v.toObject(), "id") == id) look = v.toObject();
    if (str(look, "kind") != QLatin1String("places")) return {};
    const QJsonObject app = obj(look, "app");
    const qint64 n = num(look, "fresh"), usual = num(look, "usual");
    const QDate updated = QDate::fromString(str(look, "updated"), Qt::ISODate), since = QDate::fromString(str(look, "since"), Qt::ISODate);
    QVariantMap r{{"id", id}, {"key", str(app, "key")}, {"app", str(app, "name")}, {"icon", str(app, "icon")}, {"back", title(w)}, {"updated", updated.isValid() ? int(w.monday().daysTo(updated)) : -99}};
    r.insert(QStringLiteral("title"), n == 1 ? Words::tr("%1 goes to a new place", "an app").arg(str(app, "name")) : Words::tr("%1 goes to %Ln new places", "an app", int(n)).arg(str(app, "name")));
    r.insert(QStringLiteral("sub"), usual <= 0 ? Words::tr("It’s new since %1.", "that an app goes there").arg(dayName(since))
                                    : updated.isValid() ? (usual == 1 ? Words::tr("It went to 1, until its update on %1.", "1 place").arg(dayName(updated)) : Words::tr("It went to %Ln a day, until its update on %1.", "places", int(usual)).arg(dayName(updated)))
                                                        : (usual == 1 ? Words::tr("It went to 1, until %1.", "1 place, a day").arg(dayName(since)) : Words::tr("It went to %Ln a day, until %1.", "places, a day", int(usual)).arg(dayName(since))));
    QVariantList chart;
    for (const QJsonValue &v : arr(look, "chart")) {
        const QJsonObject o = v.toObject();
        const QDate d = QDate::fromString(str(o, "date"), Qt::ISODate);
        chart << QVariantMap{{"day", zirah::language::date(d, QStringLiteral("ddd d"))}, {"same", num(o, "same")}, {"open", num(o, "open")}, {"stopped", num(o, "stopped")}, {"before", d < w.monday()}};
    }
    r.insert(QStringLiteral("chart"), chart);

    QVariantList rows;
    QString target;
    qint64 unknown = num(look, "unknown"), up = num(look, "unknownUp");
    for (const QJsonValue &v : arr(look, "rows")) {
        const QJsonObject o = v.toObject();
        const QString host = str(o, "host"), who = str(o, "who"), where = inCountry(str(o, "country"));
        const bool through = num(o, "n") > num(o, "stopped") || num(o, "bytes") > 0, own = o.value(QLatin1String("maker")).toBool() || o.value(QLatin1String("usual")).toBool();
        const QString day = dayName(w.monday().addDays(num(o, "first")));
        QString text;
        if (o.value(QLatin1String("maker")).toBool()) text = o.value(QLatin1String("usual")).toBool() ? Words::tr("Its maker, like the ones from before") : Words::tr("Its maker");
        else if (o.value(QLatin1String("usual")).toBool()) text = Words::tr("The same company as the ones from before");
        else if (!who.isEmpty()) text = where.isEmpty() ? Words::tr("%1, since %2", "a company; a day").arg(who, day) : Words::tr("%1, %2, since %3", "a company; in a country; a day").arg(who, where, day);
        else if (o.value(QLatin1String("gone")).toBool()) text = Words::tr("Its name isn’t kept any more", "a site");
        else text = both(Words::tr("Zirah doesn’t know whose it is.", "a site"), where.isEmpty() ? Words::tr("Since %1.", "a day").arg(day) : Words::tr("%1, since %2.", "In Singapore, since Tuesday.").arg(where.left(1).toUpper() + where.mid(1), day));
        const QString name = host.isEmpty() ? (o.value(QLatin1String("gone")).toBool() ? Words::tr("A place no longer named") : Words::tr("An address without a name")) : host;
        const bool sent = num(o, "up") * 2 > num(o, "bytes") && num(o, "up") >= 100000;
        rows << QVariantMap{{"host", host}, {"name", name}, {"text", text}, {"much", through ? (sent ? Words::tr("%1 sent", "data").arg(size(double(num(o, "up")))) : size(double(num(o, "bytes")))) : Words::tr("%1 tries").arg(number(num(o, "stopped")))},
                            {"through", through}, {"odd", through && !own && who.isEmpty()}};
        if (through && !own && who.isEmpty() && target.isEmpty()) target = host;
    }
    if (const qint64 c = num(look, "companies"); c > 0)
        rows << QVariantMap{{"host", ""}, {"name", c == 1 ? Words::tr("1 ad or tracking company") : Words::tr("%Ln ad and tracking companies", nullptr, int(c))}, {"text", Words::tr("On the list that came with Zirah")},
                            {"much", num(look, "tries") == 1 ? Words::tr("1 try") : Words::tr("%1 tries").arg(number(num(look, "tries")))}, {"through", false}, {"odd", false}};
    r.insert(QStringLiteral("rows"), rows);
    r.insert(QStringLiteral("target"), target);          // the one "Block that one place" blocks
    // What the professor makes of it
    const bool much = up >= 1000000;
    QString first, second;
    if (unknown >= 1) {
        first = unknown == 1 ? Words::tr("I don’t know whose place this is. That alone isn’t proof of harm.") : Words::tr("I don’t know whose places these are. That alone isn’t proof of harm.");
        second = much ? Words::tr("But when %1 sends %2 somewhere new, it’s worth a question.", "an app; how much data").arg(str(app, "name"), size(double(up))) : Words::tr("You know better than I do what %1 is for.", "an app").arg(str(app, "name"));
    } else {
        first = Words::tr("I know these companies, and many apps go to them.");
        second = Words::tr("They’re new for %1, that’s all I can say.", "an app").arg(str(app, "name"));
    }
    r.insert(QStringLiteral("says"), both(first, second));
    r.insert(QStringLiteral("since"), since.toString(Qt::ISODate));
    return r;
}

// ---- the shelf ---------------------------------------------------------------------------

static QString weekName(const QJsonObject &week)
{
    const QJsonArray all = arr(week, "looks");
    if (all.isEmpty()) return Words::tr("A quiet week");
    const QJsonObject l = all.first().toObject();
    const QString kind = str(l, "kind");
    if (kind == QLatin1String("places")) return Words::tr("The week %1 went to new places", "an app").arg(str(obj(l, "app"), "name"));
    if (kind == QLatin1String("used"))
        return str(l, "what") == QLatin1String("camera") ? Words::tr("The week %1 first used the camera", "an app").arg(str(l, "used")) : Words::tr("The week %1 first listened to the microphone", "an app").arg(str(l, "used"));
    if (kind == QLatin1String("backup"))
        return arr(obj(week, "files"), "days").contains(QStringLiteral("away")) ? Words::tr("The week the backup drive stayed in the drawer") : Words::tr("The week without a backup");
    if (kind == QLatin1String("disk")) return Words::tr("The week the disk showed its age");
    if (kind == QLatin1String("full")) return Words::tr("The week the disk filled up");
    if (kind == QLatin1String("crash")) return Words::tr("The week %1 kept stopping", "an app").arg(crashName(l));
    if (kind == QLatin1String("back")) return Words::tr("The week an update went back");
    if (kind == QLatin1String("doctor")) return Words::tr("The week of the monthly check-up");
    return Words::tr("A quiet week");
}

QVariantMap Words::notebook(const Week &w, const QJsonObject &week)
{
    const bool otherYear = w.sunday().year() != QDate::currentDate().year();
    const qint64 bytes = num(obj(week, "net"), "bytes");
    return {{"key", w.key()}, {"number", w.number}, {"label", number(w.number)}, {"year", w.year}, {"month", w.monday().addDays(3).month()}, {"title", title(w)}, {"dates", dates(w, otherYear)}, {"name", weekName(week)},
            {"when", Words::tr("%1 · %2", "Week 52 · 21 to 27 December").arg(title(w), dates(w, otherYear))}, {"bytes", bytes}, {"size", size(double(bytes))}, {"marked", !arr(week, "looks").isEmpty()}};
}

QVariantList Words::facts(const Week &w, const QJsonObject &week)
{
    QVariantList out;
    const QJsonObject net = obj(week, "net"), files = obj(week, "files");
    for (const QJsonValue &v : arr(week, "looks")) {
        if (out.size() >= 1) break;
        const QJsonObject l = v.toObject();
        const QVariantMap s = strip(w, l);
        // (the app's name is in the headline already)
        const qint64 fresh = num(l, "fresh"), no = num(l, "stopped");
        if (str(l, "kind") == QLatin1String("places"))
            out << tile(QStringLiteral("globe"), fresh == 1 ? Words::tr("1 new place", "that an app went to") : Words::tr("%Ln new places", "that an app went to", int(fresh)),
                        no == 0 ? Words::tr("None was stopped.", "places") : no == 1 ? Words::tr("One was stopped.", "a place") : Words::tr("%Ln were stopped.", "places", int(no)));
        else
            out << tile(s.value(QStringLiteral("mark"), QStringLiteral("globe")).toString(), s.value(QStringLiteral("title")).toString(), s.value(QStringLiteral("text")).toString());
    }
    if (has(week, "stopped") && num(net, "stopped") > 0)
        out << tile(QStringLiteral("shield"), num(net, "stopped") == 1 ? Words::tr("1 try stopped") : Words::tr("%Ln tries stopped", nullptr, int(num(net, "stopped"))), num(net, "byYou") * 2 > num(net, "stopped") ? Words::tr("most of them by you") : Words::tr("by Zirah’s lists"));
    if (has(week, "used")) {
        const auto list = usesOf(week);
        if (!list.isEmpty()) {
            const QJsonObject &u = list.first();
            const QString what = str(u, "what"), time = minutes(num(u, "secs"));
            out << tile(QStringLiteral("camera"), what == QLatin1String("camera") ? Words::tr("Camera, %1", "how long it was on").arg(time) : what == QLatin1String("mic") ? Words::tr("Microphone, %1", "how long it was on").arg(time) : Words::tr("Screen, %1", "how long it was recorded").arg(time),
                        Words::tr("%1, on %2", "an app, on a day").arg(str(u, "app"), dayName(dayOf(w, int(num(u, "day"))))));
        }
    }
    if (has(week, "went") && out.size() < 3 && num(net, "bytes") > 0)
        out << tile(QStringLiteral("globe"), Words::tr("%1 went online", "how much data").arg(size(double(num(net, "bytes")))), num(net, "online") == 1 ? Words::tr("by 1 app") : Words::tr("by %Ln apps", nullptr, int(num(net, "online"))));
    if (has(week, "files") && out.size() < 3 && files.value(QLatin1String("on")).toBool()) out << tile(QStringLiteral("drive"), Words::tr("Backed up"), Words::tr("%Ln days of 7", nullptr, int(num(files, "ok"))));
    if (has(week, "updates") && out.size() < 3) out << updatesTile(w, week);
    if (has(week, "computer") && out.size() < 3) out << diskTile(week);
    while (out.size() > 3) out.removeLast();
    return out;
}

// ---- for the AI ----------------------------------------------------------------------------

// In English, whatever the desktop's language: the AI answers in the person's. The
// facts are the report's own, and the limits it's shown with (src/ai) hold them
QVariantList Words::forAi(const Week &w, const QJsonObject &week, const QJsonObject &fine)
{
    const QLocale en(QLocale::English, QLocale::UnitedKingdom);
    auto day = [&](int i) { return en.toString(w.monday().addDays(i), QStringLiteral("dddd")); };
    auto much = [&](double b) { return b >= 1e9 ? en.toString(b / 1e9, 'f', 1) + QStringLiteral(" GB") : b >= 1e6 ? en.toString(b / 1e6, 'f', b < 1e7 ? 1 : 0) + QStringLiteral(" MB") : en.toString(b / 1e3, 'f', 0) + QStringLiteral(" KB"); };
    QVariantList out;
    const QString from = QStringLiteral("Report for week %1 (%2 to %3)").arg(w.number).arg(en.toString(w.monday(), QStringLiteral("d MMMM")), en.toString(w.sunday(), QStringLiteral("d MMMM yyyy")));
    auto add = [&](const QString &text) { if (!text.isEmpty() && out.size() < 5) out << QVariantMap{{"from", from}, {"text", text.left(690)}}; };
    const QJsonObject net = obj(week, "net");
    if (has(week, "went")) {
        QStringList apps;
        for (const QJsonValue &v : arr(net, "apps")) {
            const QJsonObject a = v.toObject();
            if (!a.value(QLatin1String("online")).toBool() || apps.size() >= 6) continue;
            const QJsonArray d = arr(a, "days");
            int peak = 0;
            for (int i = 1; i < d.size(); ++i) if (d.at(i).toDouble() > d.at(peak).toDouble()) peak = i;
            QString s = QStringLiteral("%1 %2, most on %3 (%4)").arg(str(a, "name"), much(double(num(a, "bytes"))), day(peak), much(d.at(peak).toDouble()));
            if (str(a, "cls") == QLatin1String("browser")) s += QStringLiteral("; which sites isn't in the report, on purpose");
            apps << s;
        }
        add(QStringLiteral("Went online: %1 apps, %2 in %3 countries. %4.").arg(num(net, "online")).arg(much(double(num(net, "bytes")))).arg(arr(net, "countries").size()).arg(apps.join(QStringLiteral(". "))));
    }
    for (const QJsonValue &v : looks(week, fine)) {
        const QJsonObject l = v.toObject();
        if (str(l, "kind") != QLatin1String("places")) continue;
        QStringList rows;
        for (const QJsonValue &rv : arr(l, "rows")) {
            const QJsonObject o = rv.toObject();
            if (rows.size() >= 4 || str(o, "host").isEmpty()) continue;
            rows << QStringLiteral("%1 (%2%3, %4 sent, %5)").arg(str(o, "host"), o.value(QLatin1String("maker")).toBool() ? QStringLiteral("its maker") : str(o, "who").isEmpty() ? QStringLiteral("not known whose") : str(o, "who"),
                                                                 str(o, "country").isEmpty() ? QString() : QStringLiteral(", in ") + country(str(o, "country")), much(double(num(o, "up"))),
                                                                 num(o, "n") > num(o, "stopped") ? QStringLiteral("let through") : QStringLiteral("stopped"));
        }
        add(QStringLiteral("Worth a look: %1 goes to %2 new places since %3; %4 were stopped. %5.").arg(str(obj(l, "app"), "name")).arg(num(l, "fresh"))
                .arg(en.toString(QDate::fromString(str(l, "since"), Qt::ISODate), QStringLiteral("dddd"))).arg(num(l, "stopped")).arg(rows.join(QStringLiteral("; "))));
        break;
    }
    if (has(week, "stopped")) {
        QString s = QStringLiteral("Stopped: %1 tries by %2 ad and tracking companies.").arg(num(net, "stopped")).arg(num(net, "companies"));
        if (net.contains(QLatin1String("usualStopped"))) s += QStringLiteral(" In the four weeks before: about %1 a week.").arg(num(net, "usualStopped"));
        add(s);
    }
    if (has(week, "used")) {
        QStringList u;
        for (const QJsonObject &o : usesOf(week)) {
            if (u.size() >= 5) break;
            u << QStringLiteral("%1 in %2 on %3, %4 minutes").arg(o.value(QLatin1String("call")).toBool() ? QStringLiteral("a call (camera and microphone)") : str(o, "what") == QLatin1String("mic") ? QStringLiteral("microphone") : str(o, "what"),
                                                                  str(o, "app"), day(int(num(o, "day")))).arg(qRound(double(num(o, "secs")) / 60));
        }
        add(u.isEmpty() ? QStringLiteral("The camera, the microphone and the screen weren't used.") : QStringLiteral("Used: ") + u.join(QStringLiteral(". ")) + u'.');
    }
    QStringList rest;
    if (has(week, "files")) {
        const QJsonObject f = obj(week, "files");
        rest << (f.value(QLatin1String("on")).toBool() ? QStringLiteral("Backed up %1 days of 7").arg(num(f, "ok")) : QStringLiteral("Backups aren't set up"));
    }
    if (has(week, "updates")) {
        int d = 0;
        rest << (updatedSelf(week, &d) ? QStringLiteral("Zirah updated itself on %1").arg(day(d)) : QStringLiteral("No update to Zirah")) + QStringLiteral(", %1 apps were updated").arg(num(obj(week, "updates"), "apps", 0));
    }
    if (has(week, "computer")) {
        const QJsonObject c = obj(week, "computer");
        if (num(c, "total") > 0) rest << QStringLiteral("The disk is %1% full").arg(qRound(100.0 * double(num(c, "used")) / double(num(c, "total"))));
        for (const QJsonValue &v : arr(c, "crashes")) if (rest.size() < 8) rest << QStringLiteral("%1 stopped by itself %2 times").arg(crashName(v.toObject())).arg(num(v.toObject(), "n"));
    }
    if (!rest.isEmpty()) add(rest.join(QStringLiteral(". ")) + u'.');
    return out;
}
}
