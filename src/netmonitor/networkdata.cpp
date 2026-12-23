#include "networkdata.h"
#include "lendinfo.h"
#include "lookup.h"
#include "rowsmodel.h"
#include "themeicon.h"

#include <QCoreApplication>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QSet>
#include <QtConcurrent>

#include <algorithm>
#include <limits>

namespace
{
const QString kService = QStringLiteral("org.zirah.Security");
const QString kPath = QStringLiteral("/org/zirah/Security");
const QString kInterface = QStringLiteral("org.zirah.Security1");
constexpr int kPollMs = 2000;          // while the window is visible (1 s is too often)
constexpr int kRetryMs = 5000;         // while the service is missing
constexpr int kAskTimeoutMs = 10000;
constexpr int kActTimeoutMs = 300000;  // an action may wait for the administrator's password

QString tr(const char *text)
{
    return QCoreApplication::translate("NetworkMonitor", text);
}

// Colours for apps, in the order they first appear (the design's: Firefox
// orange, then pink, sky, green…). Zirah itself is always violet; red and
// amber are kept for blocked and waiting. {dot and line, tile top, tile bottom}
struct Hue { const char *base, *light, *dark; };
const Hue kPalette[] = {
    {"#F97316", "#FB923C", "#C2410C"}, {"#EC4899", "#F472B6", "#BE185D"}, {"#0EA5E9", "#38BDF8", "#0369A1"},
    {"#22C55E", "#4ADE80", "#15803D"}, {"#EAB308", "#FACC15", "#CA8A04"}, {"#64748B", "#94A3B8", "#475569"},
    {"#14B8A6", "#2DD4BF", "#0F766E"}, {"#6366F1", "#818CF8", "#4338CA"}, {"#84CC16", "#A3E635", "#4D7C0F"},
    {"#06B6D4", "#22D3EE", "#0E7490"}, {"#A855F7", "#C084FC", "#7E22CE"},
};
const Hue kZirahHue{"#8B5CF6", "#A78BFA", "#6D28D9"};
constexpr int kPaletteSize = int(sizeof(kPalette) / sizeof(kPalette[0]));

// ---- digesting an answer (on the worker) ------------------------------------------

struct Input
{
    QByteArray monitor, later;
    QString range;
    QHash<QString, QString> countries;   // the sample's own
    qint64 shift = 0;                    // the sample's times, moved to today
    QString lendOwner, lendChild;        // lent (src/lend): "Sam", "Mia"; read on the main thread
};

QString letterOf(const QString &name)
{
    if (name.isEmpty()) return QStringLiteral("?");
    return name.at(0).isHighSurrogate() && name.size() > 1 ? name.left(2) : name.left(1);
}

QString clockText(qint64 seconds)
{
    const QDateTime t = QDateTime::fromSecsSinceEpoch(seconds);
    if (t.date() == QDate::currentDate()) return QLocale().toString(t.time(), QLocale::ShortFormat);
    return QLocale().toString(t.date(), QStringLiteral("d MMM"));
}

// Lent to a child (src/lend): only the sites the owner ticked, the rest blocked
// (securityd's rules 001-zirah-lend-sites and 002-zirah-lend-rest, why "lend")
QString lendSites(bool pill, const Input &in)
{
    if (in.lendChild.isEmpty()) return pill ? tr("Blocked · only the sites ticked while it was lent") : tr("Only the sites ticked while it was lent.");
    return (pill ? QCoreApplication::translate("NetworkMonitor", "Blocked · only the sites %1 ticked for %2", "a lending to a child: the owner; the child")
                 : QCoreApplication::translate("NetworkMonitor", "Only the sites %1 ticked for %2.", "a lending to a child: the owner; the child"))
        .arg(in.lendOwner, in.lendChild);
}

QString answerText(const QString &action, const QString &why, const Input &in)
{
    if (action == "wait") return tr("Waiting · decide later");
    if (action == "deny") {
        if (why == "you") return tr("Blocked · by you");
        if (why == "list:malware") return tr("Blocked · on the malware list");
        if (why == "list:phishing") return tr("Blocked · on the phishing list");
        if (why == "list:trackers") return tr("Blocked · on the trackers list");
        if (why.startsWith("list:")) return tr("Blocked · on a blocklist");
        if (why == "quiet") return tr("Blocked · in Quiet mode");
        if (why == "noanswer") return tr("Blocked · no answer");
        if (why == "builtin") return tr("Blocked · came with Zirah");
        if (why == "clouds") return tr("Blocked · not one of its drives’ servers");
        if (why == "lend") return lendSites(true, in);
        return tr("Blocked");
    }
    if (why == "builtin") return tr("Allowed · came with Zirah");
    if (why == "clouds") return tr("Allowed · one of its drives’ servers");
    if (why == "you") return tr("Allowed · by you");
    return tr("Allowed");
}

// Why a site is blocked, in a sentence for "What is this?"
QString reasonText(const QString &action, const QString &why, const Input &in)
{
    if (action == "wait") return tr("It waits in Decide later until you answer.");
    if (action != "deny") return {};
    if (why == "you") return tr("You blocked it.");
    if (why == "list:malware" || why == "list:phishing") return tr("It’s on the list of malware and phishing sites, so it’s blocked for every app.");
    if (why == "list:trackers") return tr("It’s on the list of trackers and ads, so it’s blocked for every app.");
    if (why.startsWith("list:")) return tr("It’s on a blocklist, so it’s blocked for every app.");
    if (why == "quiet") return tr("It was blocked while Quiet mode was on.");
    if (why == "noanswer") return tr("It was blocked because nobody answered the question in time.");
    if (why == "clouds") return tr("Cloud drives may reach only the servers of the drives you added (Control Panel › Accounts), so everything else is blocked.");
    if (why == "lend") return lendSites(false, in);
    return tr("It’s blocked.");
}

netmon::Digest digest(const Input &in)
{
    netmon::Digest d;
    const auto codeOf = [&in](const QString &ip) {
        const auto it = in.countries.constFind(ip);
        return it != in.countries.cend() ? it.value() : netmon::countryOf(ip);
    };

    if (!in.monitor.isEmpty()) {
        const QJsonDocument doc = QJsonDocument::fromJson(in.monitor);
        if (!doc.isObject()) {
            d.monitorProblem = tr("The security service sent something Network Monitor can’t read.");
        } else {
            d.monitorOk = true;
            const QJsonObject m = doc.object();
            const QJsonObject quiet = m.value("quiet").toObject();
            d.quiet = quiet.value("on").toBool();
            const qint64 until = qint64(quiet.value("until").toDouble());
            d.quietUntil = until > 0 ? until + in.shift : 0;

            // The answers in force now (securityd's rules): "key|host" → {verdict, why};
            // key "*" is every app, host "" any site
            QHash<QString, QPair<QString, QString>> ruled;
            for (const QJsonValue &rv : m.value("rules").toArray()) {
                const QJsonObject r = rv.toObject();
                ruled.insert(r.value("key").toString() + "|" + r.value("host").toString(), {r.value("verdict").toString(), r.value("why").toString()});
            }
            // What the engine does now with this app's connections to a site: a
            // block anywhere wins, as in the engine; then an allow for the site
            // or the app. Empty: nothing decides it (it would ask).
            struct InForce { QString verdict, why; bool everyApp = false; };
            auto inForce = [&ruled](const QString &app, const QString &host, const QString &ip) -> InForce {
                const QStringList sites = host.isEmpty() ? QStringList{ip} : QStringList{host, ip};
                for (const QString &k : {QStringLiteral("*"), app})
                    for (const QString &site : sites) {
                        const auto r = ruled.value(k + "|" + site);
                        if (r.first == "deny") return {r.first, r.second, k == "*"};
                    }
                const auto any = ruled.value(app + "|");
                if (any.first == "deny") return {any.first, any.second};
                for (const QString &site : sites) {
                    const auto r = ruled.value(app + "|" + site);
                    if (r.first == "allow") return {r.first, r.second};
                }
                return any.first == "allow" ? InForce{any.first, any.second} : InForce{};
            };

            const bool month = in.range == "month";
            const QString when = month ? tr("this month") : tr("today");
            struct Sorted { QVariantMap row; int rank; double weight; };
            QList<Sorted> apps;
            for (const QJsonValue &av : m.value("apps").toArray()) {
                const QJsonObject a = av.toObject();
                QVariantMap row;
                const QString key = a.value("key").toString();
                if (key.isEmpty()) continue;
                const QString name = a.value("name").toString(key);
                const QString state = a.value("state").toString("idle");
                const double down = a.value("down").toDouble(), up = a.value("up").toDouble(), bytes = a.value("bytes").toDouble();
                const int tries = a.value("tries").toInt();
                row.insert("key", key);
                row.insert("name", name);
                row.insert("letter", letterOf(name));
                row.insert("icon", a.value("icon").toString());
                row.insert("kind", a.value("kind").toString("program"));
                row.insert("state", state);
                row.insert("tries", tries);

                QVariantList sites;
                QSet<QString> services, seen;
                bool unknownService = false, anyPlaced = false, byYou = false, byList = false;
                // One row per named site and answer: a site reached at several
                // addresses (big services answer from many) adds up into one
                QList<QJsonObject> merged;
                QHash<QString, qsizetype> rowOf;
                for (const QJsonValue &sv : a.value("sites").toArray()) {
                    const QJsonObject s = sv.toObject();
                    const QString name = s.value("host").toString();
                    if (name.isEmpty()) { merged.append(s); continue; }
                    const QString mergeKey = name + "|" + QString::number(s.value("port").toInt()) + "/" + s.value("proto").toString("tcp") + "|"
                                             + s.value("action").toString("allow") + "|" + s.value("why").toString();
                    const auto at = rowOf.constFind(mergeKey);
                    if (at == rowOf.cend()) { rowOf.insert(mergeKey, merged.size()); merged.append(s); continue; }
                    QJsonObject &m = merged[*at];
                    m.insert("bytes", m.value("bytes").toDouble() + s.value("bytes").toDouble());
                    m.insert("count", m.value("count").toInt() + s.value("count").toInt());
                    m.insert("last", qMax(m.value("last").toDouble(), s.value("last").toDouble()));
                }
                for (const QJsonObject &s : std::as_const(merged)) {
                    const QString host = s.value("host").toString(), ip = s.value("ip").toString();
                    const int port = s.value("port").toInt();
                    const QString proto = s.value("proto").toString("tcp");
                    QString action = s.value("action").toString("allow"), why = s.value("why").toString();
                    // Blocked (or let through) by you since: show the answer in force,
                    // not how the last connection went. A blocklist's or Quiet mode's
                    // blocks stay as they were: those still apply.
                    const InForce now = inForce(key, host, ip);
                    if (action != "wait" && !now.verdict.isEmpty() && now.verdict != action && (now.verdict == "deny" || why == "you")) {
                        action = now.verdict;
                        why = now.why.isEmpty() ? QStringLiteral("you") : now.why;
                    }
                    // Blocked for every app: allowing it again is for every app too
                    const bool everyApp = action == "deny" && now.verdict == "deny" && now.everyApp;
                    const QString label = host.isEmpty() ? ip : host;
                    QString siteKey = host + "|" + ip + "|" + QString::number(port) + "/" + proto;
                    if (seen.contains(siteKey)) continue;
                    seen.insert(siteKey);

                    const QString cc = codeOf(ip);
                    netmon::Place place;
                    QString countryName;
                    if (cc == netmon::kThisNetwork) countryName = tr("This network");
                    else if (cc.isEmpty()) countryName = tr("Unknown");
                    else {
                        place = netmon::country(cc);
                        countryName = place.name.isEmpty() ? cc : place.name;
                    }
                    const netmon::Service service = host.isEmpty() ? netmon::Service{} : netmon::serviceOf(host);
                    if (service.known) services.insert(service.service);
                    else unknownService = true;
                    if (why == "you") byYou = true;
                    if (why.startsWith("list:")) byList = true;

                    QVariantMap site;
                    const double siteBytes = s.value("bytes").toDouble();
                    site.insert("key", siteKey);
                    site.insert("host", host);
                    site.insert("ip", ip);
                    site.insert("label", label);
                    site.insert("port", port);
                    site.insert("proto", proto);
                    site.insert("known", service.known);
                    site.insert("company", service.known ? service.company : tr("Unknown"));
                    site.insert("service", service.service);
                    site.insert("what", service.what);
                    site.insert("use", service.use);
                    site.insert("cc", cc);
                    site.insert("country", countryName);
                    site.insert("placed", place.known);
                    site.insert("x", place.at.x());
                    site.insert("y", place.at.y());
                    site.insert("kind", netmon::portKind(port));
                    site.insert("secure", netmon::portSecure(port));
                    site.insert("bytes", siteBytes);
                    site.insert("data", netmon::size(siteBytes));
                    site.insert("count", s.value("count").toInt());
                    const qint64 last = qint64(s.value("last").toDouble());
                    site.insert("last", last > 0 ? clockText(last + in.shift) : QString());
                    site.insert("action", action);
                    site.insert("why", why);
                    site.insert("answer", everyApp ? tr("Blocked · by you, for every app") : answerText(action, why, in));
                    site.insert("everyApp", everyApp);
                    site.insert("tone", action == "deny" ? "bad" : (action == "wait" ? "wait" : "ok"));
                    site.insert("reason", reasonText(action, why, in));
                    if (place.known && action == "allow") anyPlaced = true;
                    sites.append(site);
                }
                std::stable_sort(sites.begin(), sites.end(), [](const QVariant &x, const QVariant &y) {
                    const QVariantMap a = x.toMap(), b = y.toMap();
                    if (a.value("bytes").toDouble() != b.value("bytes").toDouble())
                        return a.value("bytes").toDouble() > b.value("bytes").toDouble();
                    if (a.value("count").toInt() != b.value("count").toInt()) return a.value("count").toInt() > b.value("count").toInt();
                    return a.value("label").toString() < b.value("label").toString();
                });

                // The line under the name, and the rate on the right
                QString sub, rateText;
                const QString tryText = tries == 1 ? tr("1 try") : tr("%1 tries").arg(QLocale().toString(tries));
                if (state == "blocked") {
                    sub = byYou ? tr("Blocked by you") : (byList ? tr("Blocked by a blocklist") : tr("Blocked"));
                    if (tries > 0) sub += " · " + tryText;
                    rateText = tr("blocked");
                } else if (state == "waiting") {
                    sub = tr("Waiting · decide later");
                    rateText = tr("waiting");
                } else {
                    if (sites.isEmpty() && bytes <= 0) sub = tr("Not running");
                    else if (!unknownService && services.size() == 1) sub = *services.cbegin() + " · " + netmon::size(bytes);
                    else {
                        // Sites it talked to (or was blocked from); not those still waiting for an answer
                        const qsizetype talked = std::count_if(sites.cbegin(), sites.cend(), [](const QVariant &x) {
                            return x.toMap().value("action").toString() != "wait";
                        });
                        sub = (talked == 1 ? tr("1 site") : tr("%1 sites").arg(talked)) + " · " + netmon::size(bytes) + " " + when;
                    }
                    if (state == "active" && (down > 0 || up > 0)) rateText = down >= up ? "↓ " + netmon::rate(down) : "↑ " + netmon::rate(up);
                    else rateText = tr("idle");
                }
                row.insert("sub", sub);
                row.insert("rate", rateText);
                row.insert("dot", state == "blocked" ? "blocked" : (state == "waiting" ? "waiting" : (anyPlaced ? "app" : "muted")));
                row.insert("siteCount", sites.size());
                row.insert("sites", sites);
                // Busy apps first, then idle, blocked and waiting ones (most tries first), then what didn't run
                const bool ran = !sites.isEmpty() || bytes > 0;
                const int rank = state == "active" ? 0 : state == "blocked" ? 2 : state == "waiting" ? 3 : (ran ? 1 : 4);
                apps.append({row, rank, rank == 0 ? down + up : (rank == 2 || rank == 3 ? double(tries) : bytes)});
            }
            std::stable_sort(apps.begin(), apps.end(), [](const Sorted &a, const Sorted &b) {
                if (a.rank != b.rank) return a.rank < b.rank;
                if (a.weight != b.weight) return a.weight > b.weight;
                return a.row.value("name").toString().localeAwareCompare(b.row.value("name").toString()) < 0;
            });

            // Lines for the map: one per app, country and answer, in the apps' order
            QSet<QString> lineKeys;
            for (const Sorted &a : apps) {
                d.apps.append(a.row);
                for (const QVariant &sv : a.row.value("sites").toList()) {
                    const QVariantMap s = sv.toMap();
                    if (!s.value("placed").toBool()) continue;
                    const QString action = s.value("action").toString();
                    const QString state = action == "deny" ? "blocked" : (action == "wait" ? "waiting" : "ok");
                    const QString lineKey = a.row.value("key").toString() + "|" + s.value("cc").toString() + "|" + state;
                    if (lineKeys.contains(lineKey)) continue;
                    lineKeys.insert(lineKey);
                    d.links.append(QVariantMap{{"key", a.row.value("key")}, {"cc", s.value("cc")}, {"country", s.value("country")},
                                               {"x", s.value("x")}, {"y", s.value("y")}, {"state", state}});
                }
            }

            const QJsonObject t = m.value("totals").toObject();
            const QString down = netmon::rate(t.value("down").toDouble()), up = netmon::rate(t.value("up").toDouble());
            const QString bytes = netmon::size(t.value("bytes").toDouble());
            const int siteCount = t.value("sites").toInt(), blocked = t.value("blocked").toInt();
            const QString counts = (siteCount == 1 ? tr("1 site") : tr("%1 sites").arg(QLocale().toString(siteCount)))
                                   + ", " + tr("%1 blocked").arg(QLocale().toString(blocked));
            QString line;
            if (in.range == "month") line = tr("This month %1 · %2 · now ↓ %3 ↑ %4").arg(bytes, counts, down, up);
            else if (in.range == "today") line = tr("Today %1 · %2 · now ↓ %3 ↑ %4").arg(bytes, counts, down, up);
            else line = tr("Now ↓ %1 ↑ %2 · today %3 · %4").arg(down, up, bytes, counts);
            d.totals.insert("line", line);
        }
    }

    // Decide later
    const QJsonArray later = QJsonDocument::fromJson(in.later).array();
    for (const QJsonValue &v : later) {
        const QJsonObject o = v.toObject();
        const QString id = o.value("id").toString();
        if (id.isEmpty()) continue;
        const QString name = o.value("name").toString(o.value("key").toString());
        const QString host = o.value("host").toString(), ip = o.value("ip").toString();
        const QString cc = codeOf(ip);
        QString where;
        if (cc == netmon::kThisNetwork) where = tr("This network");
        else if (!cc.isEmpty()) where = netmon::country(cc).name;
        const int tries = o.value("tries").toInt();
        const qint64 first = qint64(o.value("first").toDouble());
        QString when;
        if (tries > 1) when = first > 0 ? tr("tried %1 times since %2").arg(tries).arg(clockText(first + in.shift)) : tr("tried %1 times").arg(tries);
        else if (first > 0) when = tr("tried at %1").arg(clockText(first + in.shift));
        const QString note = o.value("note").toString();
        QStringList sub;
        if (!where.isEmpty()) sub << where;
        if (!note.isEmpty()) sub << note;
        else if (!when.isEmpty()) sub << when;
        const int port = o.value("port").toInt();
        d.later.append(QVariantMap{{"key", id}, {"id", id}, {"appKey", o.value("key").toString()}, {"name", name},
                                   {"letter", letterOf(name)}, {"icon", o.value("icon").toString()},
                                   {"host", host}, {"ip", ip}, {"label", host.isEmpty() ? ip : host},
                                   {"port", port}, {"kind", netmon::portKind(port)}, {"sub", sub.join(" · ")}});
    }
    return d;
}
}

// ---- the source -------------------------------------------------------------------

static NetworkData *s_instance = nullptr;

NetworkData *NetworkData::instance()
{
    if (!s_instance) s_instance = new NetworkData;
    return s_instance;
}

NetworkData *NetworkData::create(QQmlEngine *, QJSEngine *)
{
    NetworkData *d = instance();
    QJSEngine::setObjectOwnership(d, QJSEngine::CppOwnership);
    return d;
}

NetworkData::NetworkData(QObject *parent)
    : QObject(parent), m_bus(QDBusConnection::systemBus())
{
    const QStringList appRoles{"key", "name", "letter", "icon", "hasIcon", "kind", "state", "rate", "sub", "dot",
                               "color", "light", "dark", "siteCount", "tries"};
    m_apps = new zirah::RowsModel(appRoles, this);
    m_sites = new zirah::RowsModel({"key", "host", "ip", "label", "port", "proto", "known", "company", "service", "what",
                                     "use", "cc", "country", "kind", "secure", "data", "count", "last", "action", "why",
                                     "answer", "tone", "reason", "everyApp"}, this);
    m_later = new zirah::RowsModel({"key", "id", "appKey", "name", "letter", "icon", "hasIcon", "host", "ip", "label",
                                     "port", "kind", "sub", "color", "light", "dark"}, this);

    const netmon::Place here = netmon::home();
    m_home = {{"known", here.known}, {"x", here.at.x()}, {"y", here.at.y()}, {"zone", here.name}};

    m_samplePath = qEnvironmentVariable("ZIRAH_NETMON_SAMPLE");
    m_timer.setInterval(kPollMs);
    connect(&m_timer, &QTimer::timeout, this, &NetworkData::tick);
    m_changed.setSingleShot(true);
    m_changed.setInterval(150);   // several changes at once: read once
    connect(&m_changed, &QTimer::timeout, this, &NetworkData::refresh);
    connect(&m_digest, &QFutureWatcher<netmon::Digest>::finished, this, [this] {
        m_digestBusy = false;
        apply(m_digest.result());
        if (m_digestAgain) { m_digestAgain = false; digestLater(); }
    });

    if (sample()) return;
    if (m_bus.isConnected()) {
        m_bus.connect(kService, kPath, kInterface, QStringLiteral("Changed"), this, SLOT(onChanged()));
        m_watcher = new QDBusServiceWatcher(kService, m_bus,
                                            QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration, this);
        connect(m_watcher, &QDBusServiceWatcher::serviceRegistered, this, &NetworkData::refresh);
        connect(m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] {
            setStatus("missing", tr("The security service isn’t running, so there’s nothing to show."));
        });
    }
}

QAbstractItemModel *NetworkData::apps() const { return m_apps; }
QAbstractItemModel *NetworkData::sites() const { return m_sites; }
QAbstractItemModel *NetworkData::later() const { return m_later; }
int NetworkData::appCount() const { return m_apps->count(); }
int NetworkData::laterCount() const { return m_later->count(); }

void NetworkData::setRange(const QString &range)
{
    const QString r = (range == "today" || range == "month") ? range : QStringLiteral("now");
    if (r == m_range) return;
    m_range = r;
    emit rangeChanged();
    if (sample()) readSample();
    else fetchMonitor();
}

void NetworkData::setWatching(bool on)
{
    if (on == m_watching) return;
    m_watching = on;
    emit watchingChanged();
    if (on) {
        refresh();
        m_timer.start();
    } else {
        m_timer.stop();
    }
}

void NetworkData::setSelected(const QString &key)
{
    if (key == m_selected) return;
    m_selected = key;
    updateSites();
    emit selectedChanged();
    emit updated();
}

void NetworkData::requestShow(const QString &appKey)
{
    if (!appKey.isEmpty()) setSelected(appKey);
    emit showRequested(appKey);
}

void NetworkData::refresh()
{
    if (sample()) {
        readSample();
        return;
    }
    fetchMonitor();
    fetchLater();
    fetchBlocklists();
}

void NetworkData::tick()
{
    if (sample()) {
        readSample();   // edits to the file show up
        return;
    }
    m_timer.setInterval(m_status == "missing" ? kRetryMs : kPollMs);
    fetchMonitor();
    if (m_quiet || m_later->count() > 0) fetchLater();
}

void NetworkData::onChanged()
{
    m_changed.start();
}

void NetworkData::call(const QString &method, const QVariantList &args, int timeout, Reply ok,
                       std::function<void(const QDBusError &)> fail)
{
    if (!m_bus.isConnected()) {
        fail(QDBusError(QDBusError::Disconnected, QStringLiteral("No system bus")));
        return;
    }
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, method);
    m.setArguments(args);
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(m, timeout), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [ok, fail](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage reply = w->reply();
        if (reply.type() == QDBusMessage::ErrorMessage) fail(QDBusError(reply));
        else ok(reply);
    });
}

static bool isMissing(const QDBusError &e)
{
    return e.type() == QDBusError::ServiceUnknown || e.type() == QDBusError::Disconnected
           || e.name() == QLatin1String("org.freedesktop.DBus.Error.NameHasNoOwner");
}

static bool isDenied(const QDBusError &e)
{
    return e.type() == QDBusError::AccessDenied || e.name() == QLatin1String("org.freedesktop.PolicyKit1.Error.NotAuthorized")
           || e.name().endsWith(QLatin1String(".NotAuthorized"));
}

static bool isOtherVersion(const QDBusError &e)
{
    return e.type() == QDBusError::UnknownMethod || e.type() == QDBusError::UnknownInterface || e.type() == QDBusError::UnknownObject
           || e.type() == QDBusError::InvalidArgs || e.type() == QDBusError::InvalidSignature;
}

static bool isSlow(const QDBusError &e)
{
    return e.type() == QDBusError::NoReply || e.type() == QDBusError::Timeout || e.type() == QDBusError::TimedOut;
}

QString NetworkData::describe(const QDBusError &e) const
{
    if (isMissing(e)) return tr("The security service isn’t running, so there’s nothing to show.");
    if (isDenied(e)) return tr("You aren’t allowed to see what apps do on the network.");
    if (isSlow(e)) return tr("The security service isn’t answering. Network Monitor keeps trying.");
    if (isOtherVersion(e)) return tr("The security service is a different version, so there’s nothing to show.");
    // The service's own errors are written as plain sentences
    if (e.name().startsWith(QLatin1String("org.zirah.")) && !e.message().isEmpty()) return e.message();
    return tr("The security service ran into a problem. Network Monitor keeps trying.");
}

void NetworkData::setStatus(const QString &status, const QString &problem)
{
    if (status == m_status && problem == m_problem) return;
    m_status = status;
    m_problem = problem;
    emit statusChanged();
}

void NetworkData::fetchMonitor()
{
    if (sample() || m_monitorBusy) return;
    m_monitorBusy = true;
    const QString range = m_range;
    call(QStringLiteral("Monitor"), {range}, kAskTimeoutMs,
         [this, range](const QDBusMessage &reply) {
             m_monitorBusy = false;
             if (range != m_range) { fetchMonitor(); return; }   // asked about another range meanwhile
             const QVariant v = reply.arguments().value(0);
             if (v.typeId() != QMetaType::QString) {
                 setStatus("error", tr("The security service is a different version, so there’s nothing to show."));
                 return;
             }
             m_rawMonitor = v.toString().toUtf8();
             m_rawRange = range;
             digestLater();
         },
         [this](const QDBusError &e) {
             m_monitorBusy = false;
             setStatus(isMissing(e) ? "missing" : "error", describe(e));
         });
}

void NetworkData::fetchLater()
{
    if (sample() || m_laterBusy) return;
    m_laterBusy = true;
    call(QStringLiteral("Later"), {}, kAskTimeoutMs,
         [this](const QDBusMessage &reply) {
             m_laterBusy = false;
             const QByteArray raw = reply.arguments().value(0).toString().toUtf8();
             if (raw == m_rawLater) return;
             m_rawLater = raw;
             digestLater();
         },
         [this](const QDBusError &) { m_laterBusy = false; });   // Monitor() reports the service's state
}

void NetworkData::fetchBlocklists()
{
    if (sample() || m_listsBusy) return;
    m_listsBusy = true;
    call(QStringLiteral("Blocklists"), {}, kAskTimeoutMs,
         [this](const QDBusMessage &reply) {
             m_listsBusy = false;
             applyBlocklists(reply.arguments().value(0).toString().toUtf8());
         },
         [this](const QDBusError &) { m_listsBusy = false; });
}

void NetworkData::readSample()
{
    const QFileInfo info(m_samplePath);
    if (info.lastModified() == m_sampleRead && m_rawRange == m_range && !m_rawMonitor.isEmpty()) return;
    QFile f(m_samplePath);
    if (!f.open(QIODevice::ReadOnly)) {
        setStatus("error", tr("The sample file %1 can’t be read.").arg(m_samplePath));
        return;
    }
    m_sampleRead = info.lastModified();
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    QJsonObject monitor = o.value("monitor").toObject();
    if (monitor.value(m_range).isObject()) monitor = monitor.value(m_range).toObject();   // one reading per range
    m_sampleCountries.clear();
    const QJsonObject countries = o.value("countries").toObject();
    for (auto it = countries.begin(); it != countries.end(); ++it) m_sampleCountries.insert(it.key(), it.value().toString());
    m_rawMonitor = QJsonDocument(monitor).toJson(QJsonDocument::Compact);
    m_rawLater = QJsonDocument(o.value("later").toArray()).toJson(QJsonDocument::Compact);
    m_rawRange = m_range;
    applyBlocklists(QJsonDocument(o.value("blocklists").toArray()).toJson(QJsonDocument::Compact));
    digestLater();
}

void NetworkData::digestLater()
{
    if (m_digestBusy) {
        m_digestAgain = true;
        return;
    }
    m_digestBusy = true;
    Input in{m_rawMonitor, m_rawLater, m_rawRange, {}, 0, {}, {}};
    if (const LendInfo *l = LendInfo::create(nullptr, nullptr); l->active()) {
        in.lendOwner = l->ownerFirst();
        in.lendChild = l->name();
    }
    if (sample()) {
        in.countries = m_sampleCountries;
        // The sample's day becomes today, at the same times of day
        const qint64 then = qint64(QJsonDocument::fromJson(m_rawMonitor).object().value("time").toDouble());
        if (then > 0) in.shift = qint64(QDateTime::fromSecsSinceEpoch(then).date().daysTo(QDate::currentDate())) * 86400;
    }
    m_digest.setFuture(QtConcurrent::run([in] { return digest(in); }));
}

void NetworkData::colour(QVariantMap &row)
{
    const QString key = row.value("appKey", row.value("key")).toString();
    const Hue *hue = &kZirahHue;
    if (key != "system") {
        auto it = m_colourOf.constFind(key);
        if (it == m_colourOf.cend()) it = m_colourOf.insert(key, int(m_colourOf.size()));
        hue = &kPalette[*it % kPaletteSize];
    }
    row.insert("color", QString::fromLatin1(hue->base));
    row.insert("light", QString::fromLatin1(hue->light));
    row.insert("dark", QString::fromLatin1(hue->dark));
    const QString icon = row.value("icon").toString();
    if (!icon.isEmpty() && !m_hasIcon.contains(icon)) {
        const QMutexLocker locked(&zirah::iconThemes());   // (its pictures are looked up in another thread)
        m_hasIcon.insert(icon, icon.startsWith('/') ? QFileInfo(icon).isFile() : QIcon::hasThemeIcon(icon));
    }
    row.insert("hasIcon", !icon.isEmpty() && m_hasIcon.value(icon));
}

void NetworkData::apply(const netmon::Digest &d)
{
    if (!m_rawMonitor.isEmpty()) {
        if (!d.monitorOk) {
            setStatus("error", d.monitorProblem);
            return;
        }
        // Rows, coloured in the order apps first appear (kept for the session)
        QVariantList rows, modelRows;
        QHash<QString, QString> colourByKey;
        for (const QVariant &v : d.apps) {
            QVariantMap row = v.toMap();
            colour(row);
            colourByKey.insert(row.value("key").toString(), row.value("color").toString());
            rows.append(row);
            row.remove("sites");
            modelRows.append(row);
        }
        m_appRows = rows;
        m_apps->setRows(modelRows);
        m_links.clear();
        m_anyWaiting = false;
        for (const QVariant &v : d.links) {
            QVariantMap link = v.toMap();
            link.insert("color", colourByKey.value(link.value("key").toString()));
            if (link.value("state") == "waiting") m_anyWaiting = true;
            m_links.append(link);
        }
        m_quiet = d.quiet;
        m_totalsLine = d.totals.value("line").toString();
        // Quiet until 16:00 · 3 to decide later
        QVariantList laterRows;
        for (const QVariant &v : d.later) {
            QVariantMap row = v.toMap();
            colour(row);
            laterRows.append(row);
        }
        m_later->setRows(laterRows);
        if (m_quiet) {
            m_quietLine = d.quietUntil > 0 ? tr("Quiet until %1").arg(clockText(d.quietUntil)) : tr("Quiet until you turn it off");
            if (m_later->count() > 0) m_quietLine += " · " + tr("%1 to decide later").arg(m_later->count());
        } else {
            m_quietLine.clear();
        }
        updateSites();
        setStatus("ok", {});
    }
    emit updated();
}

void NetworkData::updateSites()
{
    QVariantMap app;
    for (const QVariant &v : std::as_const(m_appRows))
        if (v.toMap().value("key").toString() == m_selected) { app = v.toMap(); break; }
    if (app.isEmpty() && !m_selected.isEmpty() && !m_appRows.isEmpty()) {
        // The app isn't in this range's list: back to all apps
        m_selected.clear();
        emit selectedChanged();
    }
    const QVariantList sites = app.value("sites").toList();
    m_sites->setRows(sites);
    // The Answer column is as wide as its longest answer needs
    QString longest;
    for (const QVariant &v : sites) {
        const QString answer = v.toMap().value("answer").toString();
        if (answer.size() > longest.size()) longest = answer;
    }
    app.remove("sites");
    if (!app.isEmpty()) app.insert("longestAnswer", longest);
    m_selectedApp = app;
}

void NetworkData::applyBlocklists(const QByteArray &json)
{
    QVariantList lists;
    QLocale locale;
    locale.setNumberOptions(locale.numberOptions() & ~QLocale::OmitGroupSeparator);   // 412,000
    for (const QJsonValue &v : QJsonDocument::fromJson(json).array()) {
        const QJsonObject o = v.toObject();
        const QString id = o.value("id").toString();
        const bool on = o.value("on").toBool(), installed = o.value("installed").toBool(true);
        const QString count = locale.toString(qint64(o.value("sites").toDouble()));
        const QString what = id == "malware" ? tr("%1 malware and phishing sites").arg(count)
                           : id == "trackers" ? tr("%1 tracking and advertising sites").arg(count)
                                              : tr("%1 sites").arg(count);
        QString sub;
        if (!installed) sub = tr("Not installed yet");
        else if (on) sub = tr("On for everyone · updated with Zirah · %1 sites").arg(count);
        else sub = tr("Off · blocks %1 in every app").arg(what);
        lists.append(QVariantMap{{"id", id}, {"name", o.value("name").toString(id)}, {"on", on}, {"installed", installed}, {"sub", sub}});
    }
    if (lists == m_blocklists) return;
    m_blocklists = lists;
    emit blocklistsChanged();
}

// ---- actions ------------------------------------------------------------------------

void NetworkData::act(const QString &method, const QVariantList &args, const QString &failure, const QString &success)
{
    if (sample()) {
        qInfo().noquote() << "zirah-network-monitor (sample, nothing sent):" << method << args;
        return;
    }
    call(method, args, kActTimeoutMs,
         [this, success](const QDBusMessage &) {
             if (!success.isEmpty()) emit notice(success);
             refresh();
         },
         [this, failure](const QDBusError &e) {
             if (e.name().endsWith(QLatin1String(".Cancelled"))) return;   // the person said no to the password
             QString why;
             if (isMissing(e)) why = tr("The security service isn’t running.");
             else if (isDenied(e)) why = tr("You weren’t allowed to.");
             else if (isSlow(e)) why = tr("The security service didn’t answer.");
             else if (isOtherVersion(e)) why = tr("The security service is a different version.");
             else if (e.name().startsWith(QLatin1String("org.zirah.")) && !e.message().isEmpty()) why = e.message();
             else why = tr("The security service ran into a problem.");
             emit notice(failure + " " + why);
         });
}

void NetworkData::decideLater(const QString &id, const QString &verdict)
{
    act(QStringLiteral("DecideLater"), {id, verdict == "allow" ? QStringLiteral("allow") : QStringLiteral("deny")},
        tr("Your answer wasn’t saved."));
}

void NetworkData::setQuiet(double minutes)
{
    const uint m = minutes <= 0 ? 0u : (minutes >= double(std::numeric_limits<uint>::max()) ? std::numeric_limits<uint>::max() : uint(minutes));
    act(QStringLiteral("SetQuiet"), {QVariant::fromValue(m)},
        m == 0 ? tr("Quiet mode is still on.") : tr("Quiet mode didn’t start."));
}

void NetworkData::setBlocklist(const QString &id, bool on)
{
    act(QStringLiteral("SetBlocklist"), {id, on}, tr("The blocklist didn’t change."));
}

void NetworkData::setSiteRule(const QString &appKey, const QString &appName, const QString &host, const QString &verdict)
{
    const bool allow = verdict == "allow";
    QString done;
    if (appKey == "*") done = allow ? tr("%1 is allowed for every app.").arg(host) : tr("%1 is blocked for every app.").arg(host);
    else done = allow ? tr("%1 is allowed for %2.").arg(host, appName) : tr("%1 is blocked for %2.").arg(host, appName);
    act(QStringLiteral("SetSiteRule"), {appKey, host, allow ? QStringLiteral("allow") : QStringLiteral("deny")},
        allow ? tr("%1 wasn’t allowed.").arg(host) : tr("%1 wasn’t blocked.").arg(host), done);
}

void NetworkData::clearHistory()
{
    act(QStringLiteral("ClearHistory"), {}, tr("The history wasn’t cleared."), tr("The history is cleared."));
    // The professor's weekly reports let go of the names of sites as well (src/report)
    if (!sample()) QProcess::startDetached(QStringLiteral("/usr/libexec/zirah/zirah-weekly"), {QStringLiteral("forget")});
}
