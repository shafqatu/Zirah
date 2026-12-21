#include "sample.h"

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QThread>

namespace
{
struct App
{
    const char *key, *name, *kind, *system, *version, *icon;
    int since;                      // days ago
    const char *week[7];            // f files, n internet, m microphone, c camera, k password
    int files, sites;
};
const App kApps[] = {
    {"windows:tinytasks-1a2b", "Tiny Tasks", "windows", "", "2.4", "org.zirah.Notes", 11, {"f", "fn", "", "f", "f", "fn", "fnmk"}, 9, 1},
    {"box:debian-apps:zirah-box-debian-apps-orbit", "Orbit Browser", "box", "debian", "126.1", "web-browser", 40, {"fn", "n", "n", "n", "fn", "n", "n"}, 4, 61},
    {"flatpak:org.example.Lumen", "Lumen Photo", "flatpak", "", "5.2", "org.zirah.Pictures", 90, {"f", "", "f", "", "", "f", ""}, 238, 0},
    {"flatpak:org.example.Huddle", "Huddle Meet", "flatpak", "", "3.1", "org.zirah.Camera", 60, {"ncm", "ncm", "", "", "", "ncm", "ncm"}, 0, 3},
    {"box:fedora-apps:zirah-box-fedora-apps-forge", "Forge Code", "box", "fedora", "1.9", "org.zirah.Terminal", 33, {"fn", "fn", "", "", "f", "fn", "fnk"}, 120, 5},
    {"flatpak:org.example.Stellar", "Stellar Chat", "flatpak", "", "8.0", "org.zirah.Mail", 120, {"n", "nm", "n", "n", "n", "nf", "n"}, 1, 2},
};
const int kMinutes[7] = {22, 12, 0, 35, 18, 64, 128};

QString letter(const App &a) { return QString::fromLatin1(a.system).left(1).toUpper(); }
QString date(int ago) { return QDate::currentDate().addDays(-ago).toString(Qt::ISODate); }
int at(int h, int m) { return (h * 60 + m) * 60; }
QJsonArray pair(int a, int b) { return {a, b}; }
qint64 moment(int ago, int h, int m) { return QDateTime(QDate::currentDate().addDays(-ago), QTime(h, m)).toSecsSinceEpoch(); }

QJsonObject week()
{
    QJsonArray days, apps;
    for (int i = 6; i >= 0; --i) days.append(date(i));
    for (const App &a : kApps) {
        QJsonArray d;
        int minutes = 0;
        for (int i = 0; i < 7; ++i) {
            const QString s = QString::fromLatin1(a.week[i]);
            const bool lumen = QLatin1String(a.name) == QLatin1String("Lumen Photo") && i == 5;
            const int m = s.isEmpty() ? 0 : kMinutes[i] ? kMinutes[i] : 9;
            minutes += m;
            d.append(QJsonObject{{"day", date(6 - i)}, {"minutes", m}, {"files", s.contains(u'f') ? (lumen ? 214 : 2) : 0}, {"sites", s.contains(u'n') ? 1 : 0}, {"stopped", 0},
                                 {"bytes", 49152}, {"mic", s.contains(u'm') ? 40 : 0}, {"camera", s.contains(u'c') ? 1950 : 0}, {"passwords", s.contains(u'k') ? 1 : 0}, {"crashes", 0}, {"hot", lumen}});
        }
        const bool huddle = QLatin1String(a.name) == QLatin1String("Huddle Meet");
        apps.append(QJsonObject{{"key", a.key}, {"name", a.name}, {"icon", a.icon}, {"kind", a.kind}, {"system", a.system}, {"letter", letter(a)}, {"hue", *a.system == 'd' ? "#BE123C" : "#2563EB"}, {"version", a.version}, {"since", date(a.since)}, {"here", true}, {"ways", true},
                                {"total", QJsonObject{{"minutes", minutes}, {"files", a.files}, {"sites", a.sites}, {"stopped", 0}, {"bytes", 98304}, {"mic", huddle ? 7800 : 0}, {"camera", huddle ? 7800 : 0}, {"passwords", 0}, {"crashes", 0}}},
                                {"days", d}});
    }
    return {{"today", date(0)}, {"days", days}, {"apps", apps},
            {"unusual", QJsonArray{QJsonObject{{"kind", "files"}, {"key", kApps[2].key}, {"name", kApps[2].name}, {"day", date(1)}, {"n", 214}, {"usual", 12}, {"online", false}},
                                   QJsonObject{{"kind", "crashes"}, {"key", kApps[1].key}, {"name", kApps[1].name}, {"day", date(0)}, {"n", 3}, {"since", "update"}, {"update", date(1)}}}}};
}

QJsonObject day(const App &a, int ago)
{
    const QString home = QDir::homePath();
    QJsonObject o{{"key", a.key}, {"name", a.name}, {"icon", a.icon}, {"kind", a.kind}, {"system", a.system}, {"letter", letter(a)}, {"hue", *a.system == 'd' ? "#BE123C" : "#2563EB"}, {"version", a.version}, {"since", date(a.since)}, {"here", true}, {"day", date(ago)},
                  {"minutes", kMinutes[6 - ago]}, {"moreFiles", 0}, {"crashes", QJsonArray()}, {"updates", QJsonArray()}, {"putBack", QJsonArray()}, {"mic", QJsonArray()}, {"camera", QJsonArray()},
                  {"passwords", QJsonArray()}, {"files", QJsonArray()}, {"sites", QJsonArray()}, {"open", QJsonArray()}, {"now", ago == 0}};
    if (kMinutes[6 - ago] == 0) return o;
    o[QLatin1String("open")] = QJsonArray{pair(at(9, 12), at(10, 5)), pair(at(13, 55), at(14, 35)), pair(at(18, 55), at(19, 30))};
    o[QLatin1String("files")] = QJsonArray{QJsonObject{{"path", home + "/Documents/Budget 2027.ods"}, {"first", at(9, 14)}, {"last", at(9, 48)}, {"n", 3}, {"changed", true}},
                                           QJsonObject{{"path", home + "/Documents/Weekend list.txt"}, {"first", at(18, 58)}, {"last", at(18, 58)}, {"n", 1}, {"changed", false}}};
    o[QLatin1String("sites")] = QJsonArray{QJsonObject{{"host", "tinytasks.example"}, {"bytes", 49152}, {"up", 12288}, {"n", 3}, {"stopped", 0}, {"why", ""}, {"at", QJsonArray{at(9, 13)}}},
                                           QJsonObject{{"host", "stats.example"}, {"bytes", 0}, {"up", 0}, {"n", 1}, {"stopped", 1}, {"why", "you"}, {"at", QJsonArray{at(14, 8)}}}};
    if (ago == 0) {
        o[QLatin1String("mic")] = QJsonArray{pair(at(14, 2), at(14, 2) + 40)};
        o[QLatin1String("passwords")] = QJsonArray{QJsonObject{{"at", at(14, 31)}, {"what", "org.zirah.startup.add"}, {"words", "Tiny Tasks wants to start by itself at sign-in"}, {"said", false}}};
    }
    return o;
}

QJsonObject way(const QString &id, int ago, int h, int m, const QString &why, const QString &version, const QString &before, int apart, qint64 bytes)
{
    return {{"id", id}, {"at", moment(ago, h, m)}, {"day", date(ago)}, {"why", why}, {"version", version}, {"before", before}, {"apart", apart}, {"changed", apart}, {"bytes", bytes}};
}

QJsonObject ways(const App &a)
{
    return {{"key", a.key}, {"name", a.name}, {"icon", a.icon}, {"system", a.system}, {"letter", letter(a)}, {"hue", *a.system == 'd' ? "#BE123C" : "#2563EB"}, {"version", a.version}, {"bytes", 96000000}, {"canSkip", true}, {"shared", QJsonArray()}, {"busy", false},
            {"ways", QJsonArray{way("w6", 6, 21, 40, "day", "2.3", "", 41, 60000000), way("w5", 5, 20, 12, "day", "2.3", "", 33, 4000000), way("w3", 3, 22, 5, "day", "2.3", "", 25, 9000000),
                                way("w2", 2, 19, 30, "day", "2.3", "", 19, 7000000), way("w1", 1, 9, 4, "update", "2.3", "2.4", 14, 16000000)}}};
}
}

int sampleAnswer(const QString &what, const QStringList &args, const QString &dayAsked, const std::function<void(const QJsonObject &)> &say)
{
    const App *a = &kApps[0];
    for (const App &x : kApps)
        if (args.value(0) == QLatin1String(x.key)) a = &x;
    if (what == QLatin1String("week")) say(week());
    else if (what == QLatin1String("show")) say(day(*a, dayAsked.isEmpty() ? 0 : qBound(0, int(QDate::fromString(dayAsked, Qt::ISODate).daysTo(QDate::currentDate())), 6)));
    else if (what == QLatin1String("ways")) say(ways(*a));
    else if (what == QLatin1String("since"))
        say({{"documents", QJsonArray{QJsonObject{{"path", QDir::homePath() + "/Documents/Budget 2027.ods"}, {"last", moment(0, 9, 48)}}}},
             {"sites", QJsonArray{QJsonObject{{"host", "tinytasks.example"}, {"up", 98304}}}}, {"up", 98304}});
    else if (what == QLatin1String("settings"))
        say({{"files", true}, {"sites", true}, {"devices", true}, {"passwords", true}, {"days", 30}, {"wayDays", 7}, {"leftOut", QJsonArray{"flatpak:org.example.Fable"}},
             {"leftOutNames", QJsonArray{QJsonObject{{"key", "flatpak:org.example.Fable"}, {"name", "Fable Reader"}, {"icon", "org.zirah.Reader"}}}},
             {"room", QJsonArray{QJsonObject{{"key", kApps[1].key}, {"name", "Orbit Browser"}, {"bytes", 610000000}}, QJsonObject{{"key", kApps[4].key}, {"name", "Forge Code"}, {"bytes", 420000000}},
                                 QJsonObject{{"key", kApps[0].key}, {"name", "Tiny Tasks"}, {"bytes", 96000000}}, QJsonObject{{"key", kApps[2].key}, {"name", "Lumen Photo"}, {"bytes", 74000000}},
                                 QJsonObject{{"key", kApps[3].key}, {"name", "Huddle Meet"}, {"bytes", 60000000}}, QJsonObject{{"key", kApps[5].key}, {"name", "Stellar Chat"}, {"bytes", 40000000}}}},
             {"roomUsed", qint64(1300000000)}, {"roomMost", qint64(10000000000)}});
    else if (what == QLatin1String("apps")) {
        QJsonArray all;
        for (const App &x : kApps) all.append(QJsonObject{{"key", x.key}, {"name", x.name}, {"icon", x.icon}, {"kind", x.kind}, {"system", x.system}, {"shared", QJsonArray()}});
        say({{"apps", all}});
    } else if (what == QLatin1String("put-back") || what == QLatin1String("undo")) {
        const bool stay = qEnvironmentVariable("ZIRAH_DIARY_SAMPLE_OPEN") == QLatin1String("going");
        for (const char *step : {"closing", "aside", "opening", "program", "checking"}) {
            say({{"step", step}, {"part", 0.5}});
            if (stay && QLatin1String(step) == QLatin1String("opening")) QThread::sleep(3600);
            QThread::msleep(qEnvironmentVariable("ZIRAH_DIARY_SAMPLE_OPEN") == QLatin1String("done") ? 50 : 900);
        }
        say({{"done", true}, {"undo", "u1"}, {"day", date(1)}, {"at", moment(1, 9, 4)}, {"version", "2.3"}});
    } else if (what == QLatin1String("set") || what == QLatin1String("clear") || what == QLatin1String("skip")) say({{"done", true}});
    else return -1;
    return 0;
}
