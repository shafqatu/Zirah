// SPDX-License-Identifier: GPL-3.0-or-later
#include "traffic.h"
#include "netfilter.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

#include <algorithm>

namespace {
const QString kDir = QStringLiteral("/var/lib/zirah-security/traffic");
constexpr int kKeepDays = 30;

QString norm(const QString &ip)
{
    const QHostAddress a(ip);
    return a.isNull() ? ip : a.toString();
}
}   // namespace

QString Traffic::tuple(const QString &proto, const QString &src, quint16 sport, const QString &dst, quint16 dport)
{
    return proto + u'|' + norm(src) + u'|' + QString::number(sport) + u'|' + norm(dst) + u'|' + QString::number(dport);
}

Traffic::App &Traffic::appFor(const Identity &who, const QDate &day)
{
    App &a = m_days[day][appKey(who)];
    if (a.key.isEmpty()) {
        a.key = who.key;
        a.uid = who.uid;
        a.kind = who.kind;
    }
    a.name = who.name;
    if (!who.icon.isEmpty()) a.icon = who.icon;
    return a;
}

void Traffic::seen(const Identity &who, const Connection &c, const QString &action, const QString &why, qint64 when)
{
    if (!who.valid()) return;
    App &a = appFor(who, QDateTime::fromSecsSinceEpoch(when).date());
    const QString sk = siteKey(c);
    Site &s = a.sites[sk];
    s.host = c.host;
    s.ip = norm(c.dstIp);
    s.port = c.dstPort;
    s.proto = c.proto;
    s.action = action;
    s.why = why;
    s.count += 1;
    if (action == QLatin1String("deny")) s.denied += 1;
    s.last = when;
    const int moment = QDateTime::fromSecsSinceEpoch(when).time().msecsSinceStartOfDay() / 1000;
    if (s.at.isEmpty() || moment >= s.at.last() + 900) s.at.append(moment);
    a.last = when;
    if (action == QLatin1String("deny")) a.tries += 1;
    if (action == QLatin1String("allow"))
        m_flows.insert(tuple(c.proto, c.srcIp, c.srcPort, c.dstIp, c.dstPort), Flow{appKey(who), sk, 0, 0, when});
    m_dirty = true;
}

void Traffic::tried(const Identity &who, const Connection &c, const QString &why, qint64 when)
{
    seen(who, c, QStringLiteral("deny"), why, when);
}

void Traffic::poll()
{
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const double span = m_lastPoll ? double(qMax<qint64>(1, now - m_lastPoll)) : 2.0;
    m_lastPoll = now;
    QHash<QString, QPair<qint64, qint64>> moved;   // app key → down, up
    QSet<QString> present;
    for (const QByteArray &line : netfilter::conntrack()) {
        // ipv4 2 tcp 6 431999 ESTABLISHED src=… dst=… sport=… dport=… packets=… bytes=… src=… dst=… sport=… dport=… packets=… bytes=…
        const QList<QByteArray> w = line.simplified().split(' ');
        if (w.size() < 8) continue;
        const QString proto = QString::fromLatin1(w[2]);
        QString src, dst;
        quint16 sport = 0, dport = 0;
        qint64 bytes[2] = {-1, -1};
        int dir = 0;
        for (const QByteArray &f : w) {
            if (dir == 0 && f.startsWith("src=") && src.isEmpty()) src = QString::fromLatin1(f.mid(4));
            else if (dir == 0 && f.startsWith("dst=") && dst.isEmpty()) dst = QString::fromLatin1(f.mid(4));
            else if (dir == 0 && f.startsWith("sport=") && !sport) sport = f.mid(6).toUShort();
            else if (dir == 0 && f.startsWith("dport=") && !dport) dport = f.mid(6).toUShort();
            else if (f.startsWith("bytes=") && dir < 2) bytes[dir++] = f.mid(6).toLongLong();
        }
        if (src.isEmpty() || bytes[0] < 0) continue;
        const QString t = tuple(proto, src, sport, dst, dport);
        auto it = m_flows.find(t);
        if (it == m_flows.end()) continue;
        present.insert(t);
        const qint64 up = qMax<qint64>(0, bytes[0] - it->up), down = qMax<qint64>(0, (bytes[1] < 0 ? 0 : bytes[1]) - it->down);
        it->up = bytes[0];
        it->down = qMax<qint64>(0, bytes[1]);
        it->seen = now;
        if (!up && !down) continue;
        auto &m = moved[it->app];
        m.first += down;
        m.second += up;
        // Add to today's totals for the app and the site
        App &a = m_days[QDate::currentDate()][it->app];
        if (a.key.isEmpty()) {   // the connection started yesterday: carry the app over
            QDate from;
            for (auto d = m_days.constBegin(); d != m_days.constEnd(); ++d)
                if (d->contains(it->app) && !d->value(it->app).key.isEmpty() && (!from.isValid() || d.key() > from)) from = d.key();
            if (from.isValid()) {
                App was = m_days.value(from).value(it->app);
                was.bytes = 0;
                was.tries = 0;
                for (Site &s : was.sites) { s.bytes = 0; s.up = 0; s.count = 0; s.denied = 0; s.at.clear(); }
                a = was;
            }
        }
        a.bytes += up + down;
        a.last = now;
        auto &mv = m_moved[it->app];
        mv.first = a.name;
        mv.second += up + down;
        if (auto s = a.sites.find(it->site); s != a.sites.end()) { s->bytes += up + down; s->up += up; }
        m_active[it->app] = now;
        m_dirty = true;
    }
    // Connections gone from the kernel's table for a while are finished
    for (auto it = m_flows.begin(); it != m_flows.end();) {
        if (!present.contains(it.key()) && now - it->seen > 120) it = m_flows.erase(it);
        else ++it;
    }
    m_rates.clear();
    for (auto it = moved.constBegin(); it != moved.constEnd(); ++it)
        m_rates.insert(it.key(), {it->first / span, it->second / span});
}

QJsonObject Traffic::view(const QString &range, uint caller, const QSet<QString> &waiting) const
{
    const QDate today = QDate::currentDate();
    QList<QDate> days;
    if (range == QLatin1String("month")) {
        for (auto it = m_days.constBegin(); it != m_days.constEnd(); ++it)
            if (it.key().year() == today.year() && it.key().month() == today.month()) days << it.key();
    } else {
        days << today;
    }
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    // Merge the days, per app
    QHash<QString, App> apps;
    for (const QDate &d : days) {
        for (const App &a : m_days.value(d)) {
            if (caller != 0 && a.uid != caller && a.uid >= 1000) continue;   // other people's apps stay private
            App &m = apps[a.key + u'#' + QString::number(a.uid)];
            if (m.key.isEmpty()) { m.key = a.key; m.uid = a.uid; m.kind = a.kind; }
            m.name = a.name;
            if (!a.icon.isEmpty()) m.icon = a.icon;
            m.bytes += a.bytes;
            m.tries += a.tries;
            m.last = qMax(m.last, a.last);
            for (auto s = a.sites.constBegin(); s != a.sites.constEnd(); ++s) {
                Site &ms = m.sites[s.key()];
                const qint64 bytes = ms.bytes + s->bytes;
                const qint64 up = ms.up + s->up;
                const int count = ms.count + s->count, denied = ms.denied + s->denied;
                if (s->last >= ms.last) ms = *s;
                ms.bytes = bytes;
                ms.up = up;
                ms.count = count;
                ms.denied = denied;
            }
        }
    }
    double down = 0, up = 0;
    qint64 total = 0;
    int sites = 0, blocked = 0;
    QList<App> list = apps.values();
    std::sort(list.begin(), list.end(), [&](const App &a, const App &b) {
        const auto ra = m_rates.value(a.key + u'#' + QString::number(a.uid)), rb = m_rates.value(b.key + u'#' + QString::number(b.uid));
        if (ra.first + ra.second != rb.first + rb.second) return ra.first + ra.second > rb.first + rb.second;
        return a.bytes > b.bytes;
    });
    QJsonArray out;
    for (const App &a : list) {
        const QString k = a.key + u'#' + QString::number(a.uid);
        const auto rate = m_rates.value(k);
        down += rate.first;
        up += rate.second;
        total += a.bytes;
        QJsonArray siteList;
        bool anyAllowed = false;
        QList<Site> ss = a.sites.values();
        std::sort(ss.begin(), ss.end(), [](const Site &x, const Site &y) { return x.bytes != y.bytes ? x.bytes > y.bytes : x.last > y.last; });
        for (const Site &s : ss) {
            ++sites;
            if (s.action == QLatin1String("deny")) ++blocked;
            else anyAllowed = true;
            siteList.append(QJsonObject{{"host", s.host}, {"ip", s.ip}, {"port", s.port}, {"proto", s.proto}, {"bytes", s.bytes},
                                        {"count", s.count}, {"last", s.last}, {"action", s.action}, {"why", s.why}});
        }
        QString state = QStringLiteral("idle");
        if (waiting.contains(a.key)) state = QStringLiteral("waiting");
        else if (!anyAllowed && a.tries > 0) state = QStringLiteral("blocked");
        else if (now - m_active.value(k) < 10) state = QStringLiteral("active");
        out.append(QJsonObject{{"key", a.key}, {"name", a.name}, {"icon", a.icon}, {"kind", a.kind}, {"uid", qint64(a.uid)},
                               {"down", qRound64(rate.first)}, {"up", qRound64(rate.second)}, {"bytes", a.bytes},
                               {"state", state}, {"tries", a.tries}, {"sites", siteList}});
    }
    return QJsonObject{{"time", now}, {"range", range},
                       {"totals", QJsonObject{{"down", qRound64(down)}, {"up", qRound64(up)}, {"bytes", total}, {"sites", sites}, {"blocked", blocked}}},
                       {"apps", out}};
}

QJsonObject Traffic::day(const QDate &day, uint caller) const
{
    // A site copied over from the day before for a connection still open then,
    // which did nothing since, isn't one of this day's
    const qint64 begins = day.startOfDay().toSecsSinceEpoch();
    QJsonArray apps;
    const auto d = m_days.constFind(day);
    if (d == m_days.constEnd()) return QJsonObject{{"date", day.toString(Qt::ISODate)}, {"known", false}, {"apps", apps}};
    for (const App &a : *d) {
        if (a.key.isEmpty()) continue;
        // The system's accounts are all kept as 0 (Identity); people's begin at 1000
        const bool system = a.uid < 1000 || a.uid >= 60000;
        if (!system && (caller == 0 || a.uid != caller)) continue;
        QJsonArray sites;
        for (const Site &s : a.sites) {
            if (s.bytes == 0 && (s.count == 0 || s.last < begins)) continue;
            sites.append(QJsonObject{{"host", s.host}, {"ip", s.ip}, {"port", s.port}, {"proto", s.proto}, {"bytes", s.bytes}, {"up", s.up},
                                     {"count", s.count}, {"denied", s.denied}, {"why", s.why}});
        }
        if (a.bytes == 0 && sites.isEmpty()) continue;
        apps.append(QJsonObject{{"key", a.key}, {"name", a.name}, {"icon", a.icon}, {"kind", a.kind}, {"system", system},
                                {"bytes", a.bytes}, {"sites", sites}});
    }
    return QJsonObject{{"date", day.toString(Qt::ISODate)}, {"known", true}, {"apps", apps}};
}

QJsonArray Traffic::diary(const QDate &day, uint uid) const
{
    QJsonArray apps;
    for (const App &a : m_days.value(day)) {
        if (a.uid != uid || !(a.key.startsWith(QLatin1String("windows:")) || a.key.startsWith(QLatin1String("flatpak:")) || a.key.startsWith(QLatin1String("container:")))) continue;
        QJsonArray sites;
        for (const Site &s : a.sites) {
            if (s.at.isEmpty() && s.bytes == 0) continue;
            QJsonArray at;
            for (int t : s.at) at.append(t);
            sites.append(QJsonObject{{"host", s.host.isEmpty() ? s.ip : s.host}, {"bytes", s.bytes}, {"up", s.up}, {"count", s.count}, {"denied", s.denied}, {"why", s.why}, {"last", s.last}, {"at", at}});
        }
        if (!sites.isEmpty()) apps.append(QJsonObject{{"key", a.key}, {"name", a.name}, {"icon", a.icon}, {"sites", sites}});
    }
    return apps;
}

Identity Traffic::known(const QString &key, uint caller) const
{
    Identity who;
    QDate at;
    for (auto d = m_days.constBegin(); d != m_days.constEnd(); ++d) {
        const auto a = d->constFind(key + u'#' + QString::number(caller));
        if (a == d->constEnd() || a->key != key || (at.isValid() && d.key() < at)) continue;
        at = d.key();
        who.key = a->key;
        who.uid = a->uid;
        who.name = a->name;
        who.icon = a->icon;
        who.kind = a->kind;
    }
    return who;
}

void Traffic::load()
{
    QDir dir(kDir);
    const QDate today = QDate::currentDate();
    for (const QString &name : dir.entryList({QStringLiteral("*.json")}, QDir::Files)) {
        const QDate d = QDate::fromString(name.chopped(5), Qt::ISODate);
        if (!d.isValid() || d.daysTo(today) > kKeepDays) { dir.remove(name); continue; }
        QFile f(dir.filePath(name));
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QJsonArray apps = QJsonDocument::fromJson(f.readAll()).array();
        auto &day = m_days[d];
        for (const QJsonValue &v : apps) {
            const QJsonObject o = v.toObject();
            App a;
            a.key = o.value(QLatin1String("key")).toString();
            a.name = o.value(QLatin1String("name")).toString();
            a.icon = o.value(QLatin1String("icon")).toString();
            a.kind = o.value(QLatin1String("kind")).toString();
            a.uid = uint(o.value(QLatin1String("uid")).toInteger());
            a.bytes = o.value(QLatin1String("bytes")).toInteger();
            a.tries = o.value(QLatin1String("tries")).toInt();
            a.last = o.value(QLatin1String("last")).toInteger();
            for (const QJsonValue &sv : o.value(QLatin1String("sites")).toArray()) {
                const QJsonObject so = sv.toObject();
                Site s;
                s.host = so.value(QLatin1String("host")).toString();
                s.ip = so.value(QLatin1String("ip")).toString();
                s.proto = so.value(QLatin1String("proto")).toString();
                s.port = quint16(so.value(QLatin1String("port")).toInt());
                s.action = so.value(QLatin1String("action")).toString();
                s.why = so.value(QLatin1String("why")).toString();
                s.bytes = so.value(QLatin1String("bytes")).toInteger();
                s.up = so.value(QLatin1String("up")).toInteger();
                s.count = so.value(QLatin1String("count")).toInt();
                // (files from before 18 Dec 2026 have only the last answer)
                s.denied = so.contains(QLatin1String("denied")) ? so.value(QLatin1String("denied")).toInt() : s.action == QLatin1String("deny") ? s.count : 0;
                s.last = so.value(QLatin1String("last")).toInteger();
                for (const QJsonValue &t : so.value(QLatin1String("at")).toArray()) s.at.append(t.toInt());
                a.sites.insert((s.host.isEmpty() ? s.ip : s.host) + u'|' + QString::number(s.port) + u'|' + s.proto, s);
            }
            day.insert(a.key + u'#' + QString::number(a.uid), a);
        }
    }
}

void Traffic::writeDay(const QDate &day) const
{
    QJsonArray apps;
    for (const App &a : m_days.value(day)) {
        QJsonArray sites;
        for (const Site &s : a.sites) {
            QJsonArray at;
            for (int t : s.at) at.append(t);
            sites.append(QJsonObject{{"host", s.host}, {"ip", s.ip}, {"proto", s.proto}, {"port", s.port}, {"action", s.action},
                                     {"why", s.why}, {"bytes", s.bytes}, {"up", s.up}, {"count", s.count}, {"denied", s.denied}, {"last", s.last}, {"at", at}});
        }
        apps.append(QJsonObject{{"key", a.key}, {"name", a.name}, {"icon", a.icon}, {"kind", a.kind}, {"uid", qint64(a.uid)},
                                {"bytes", a.bytes}, {"tries", a.tries}, {"last", a.last}, {"sites", sites}});
    }
    QSaveFile f(kDir + u'/' + day.toString(Qt::ISODate) + QStringLiteral(".json"));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(apps).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

void Traffic::save()
{
    if (!m_dirty) return;
    m_dirty = false;
    QDir().mkpath(kDir);
    const QDate today = QDate::currentDate();
    for (auto d = m_days.begin(); d != m_days.end();) {
        if (d.key().daysTo(today) > kKeepDays) {
            QFile::remove(kDir + u'/' + d.key().toString(Qt::ISODate) + QStringLiteral(".json"));
            d = m_days.erase(d);
            continue;
        }
        if (d.key().daysTo(today) <= 1) writeDay(d.key());   // older days don't change
        ++d;
    }
}

void Traffic::clear(uint uid)
{
    for (auto &day : m_days)
        for (auto it = day.begin(); it != day.end();)
            it = (uid == 0 || it->uid == uid) ? day.erase(it) : std::next(it);
    m_flows.clear();
    m_rates.clear();
    QDir dir(kDir);
    for (const QString &name : dir.entryList({QStringLiteral("*.json")}, QDir::Files)) dir.remove(name);
    QDir().mkpath(kDir);
    for (auto d = m_days.constBegin(); d != m_days.constEnd(); ++d) writeDay(d.key());
    m_dirty = false;
}
