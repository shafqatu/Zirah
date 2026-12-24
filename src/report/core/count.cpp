// SPDX-License-Identifier: GPL-3.0-or-later
#include "count.h"

#include <QSet>

#include <algorithm>

namespace weekly
{
static QDate dateOf(const QJsonValue &v) { return QDate::fromString(v.toString(), Qt::ISODate); }

Round count(const Store &store, Gather &gather)
{
    Round r;
    const QDateTime now = gather.now();
    const QDate today = now.date();
    QJsonObject counter = store.counter();
    const QDate lastRun = dateOf(counter.value(QLatin1String("last")));
    // A computer whose battery is flat starts in some other year until it has asked the
    // internet: nothing is counted, and above all nothing thrown away, until the clock is right
    if (!gather.clockChecked() && (today.year() < 2026 || (lastRun.isValid() && (today < lastRun || lastRun.daysTo(today) > 60)))) {
        r.why = QStringLiteral("clock");
        return r;
    }

    const Settings settings = store.settings();
    const QStringList parts = settings.parts();
    if (settings.when == QLatin1String("never") || parts.isEmpty()) {
        // Not written, so not counted either; what's there still gets older
        counter.remove(QStringLiteral("since"));
        store.saveCounter(counter);
        store.tidy(today);
        r.why = QStringLiteral("off");
        return r;
    }

    // Counted since: only whole weeks from then on get a report
    QDate since = dateOf(counter.value(QLatin1String("since")));
    if (!since.isValid() || since > today) {
        since = today;
        counter.insert(QStringLiteral("since"), since.toString(Qt::ISODate));
    }
    counter.insert(QStringLiteral("last"), today.toString(Qt::ISODate));

    // The starts of each day, by the kernel's name for them
    QJsonObject starts = counter.value(QLatin1String("starts")).toObject();
    if (const QString boot = gather.boot(); !boot.isEmpty()) {
        bool had = false;
        for (const QJsonValue &v : std::as_const(starts)) had |= v.toArray().contains(boot);
        const QString key = today.toString(Qt::ISODate);
        QJsonArray list = starts.value(key).toArray();
        if (!had) list.append(boot);
        starts.insert(key, list);
        for (const QString &k : starts.keys()) if (dateOf(k).daysTo(today) > 14 || dateOf(k) > today) starts.remove(k);
        counter.insert(QStringLiteral("starts"), starts);
    }

    QSet<QString> gone;                       // weeks the person deleted: not made again
    for (const QJsonValue &v : store.seen().value(QLatin1String("gone")).toArray()) gone.insert(v.toString());

    QHash<QDate, QJsonObject> days;
    for (const QDate &d : store.days()) days.insert(d, store.day(d));

    // What's only read once for the whole round
    QDateTime written;
    const QJsonArray uses = gather.uses(&written), history = parts.contains(QLatin1String("updates")) ? gather.updates() : QJsonArray();
    const QJsonObject backup = gather.backup();
    const int versions = parts.contains(QLatin1String("files")) ? gather.versions() : -1;
    QJsonObject ever = counter.value(QLatin1String("used")).toObject();

    // The days that are over first, the oldest first, then today so far. The firewall
    // keeps thirty days, so as many are looked back at: the ones before the first
    // round are only for comparing with
    QSet<QDate> recounted;
    for (QDate d = today.addDays(-kNameDays + 1); d <= today; d = d.addDays(1)) {
        const QJsonObject before = days.value(d);
        if (before.value(QLatin1String("whole")).toBool() || gone.contains(Week::of(d).key())) continue;
        DaySources s;
        s.day = d;
        s.now = now;
        s.over = d < today;
        s.parts = parts;
        if (parts.contains(QLatin1String("went")) || parts.contains(QLatin1String("stopped"))) s.net = gather.net(d);
        s.lookup = lookUp;
        s.categories = categoriesOf;
        s.changedOn = &Gather::changedOn;
        s.uses = uses;
        s.usesUntil = written;
        s.history = history;
        s.appsUpdated = parts.contains(QLatin1String("updates")) ? gather.appsUpdated(d) : -1;
        s.backup = backup;
        s.versions = versions;
        if (d == today && parts.contains(QLatin1String("computer"))) {
            gather.disk(&s.diskUsed, &s.diskTotal);
            s.health = gather.health();
        }
        if (parts.contains(QLatin1String("computer"))) {
            s.crashes = gather.crashes(d);
            s.diary = gather.diaryHas(d);
            s.diaryLate = gather.diaryLate();
            s.doctor = gather.doctor(d);
        }
        const QString key = d.toString(Qt::ISODate);
        s.starts = starts.contains(key) ? int(starts.value(key).toArray().size()) : d >= since ? 0 : -1;
        QJsonObject sum = sumDay(s, before);
        if (parts.contains(QLatin1String("went"))) markNew(sum, days);
        days.insert(d, sum);
        store.saveDay(d, sum);
        recounted.insert(d);
        ++r.days;
        for (const QJsonValue &v : sum.value(QLatin1String("used")).toArray()) {
            const QString k = v.toObject().value(QLatin1String("what")).toString() + u'|' + v.toObject().value(QLatin1String("app")).toString();
            if (!ever.contains(k) || ever.value(k).toString() > key) ever.insert(k, key);
        }
    }
    counter.insert(QStringLiteral("used"), ever);
    // An app that was left out of the locker diary since isn't counted, whatever it said before
    for (auto it = days.begin(); it != days.end(); ++it)
        if (dropCrashes(*it, [&gather](const QString &key) { return gather.leftOut(key); })) store.saveDay(it.key(), *it);

    // The weeks that are over: the first whole one after counting began, and on
    for (Week w = Week::of(since); w.sunday() < today; w = w.after()) {
        if (w.monday() < since || gone.contains(w.key()) || weekTooOld(w, today)) continue;
        bool again = store.week(w).isEmpty(), any = false;
        for (int i = 0; i < 7; ++i) {
            again |= recounted.contains(w.monday().addDays(i));
            any |= days.contains(w.monday().addDays(i));
        }
        if (!again || !any) continue;
        // How many companies in the whole week: from the firewall's own days, whose
        // names of sites aren't kept here
        int companies = -1;
        if (parts.contains(QLatin1String("stopped"))) {
            QSet<QString> sites;
            for (int i = 0; i < 7 && companies != -2; ++i) {
                if (w.monday().addDays(i).daysTo(today) >= kNameDays) { companies = -2; break; }
                const QJsonObject net = gather.net(w.monday().addDays(i));
                for (const QJsonValue &a : net.value(QLatin1String("apps")).toArray())
                    for (const QJsonValue &v : a.toObject().value(QLatin1String("sites")).toArray()) {
                        const QJsonObject o = v.toObject();
                        if (o.value(QLatin1String("denied")).toInt() > 0 && o.value(QLatin1String("why")).toString().startsWith(QLatin1String("list:")))
                            sites.insert(siteOf(o.value(QLatin1String("host")).toString().isEmpty() ? o.value(QLatin1String("ip")).toString() : o.value(QLatin1String("host")).toString()));
                    }
            }
            companies = companies == -2 ? -1 : int(sites.size());
        }
        QSet<QString> known;
        const QString monday = w.monday().toString(Qt::ISODate);
        for (auto it = ever.constBegin(); it != ever.constEnd(); ++it) if (it.value().toString() < monday) known.insert(it.key());
        if (store.saveWeek(w, sumWeek(w, days, companies, known))) ++r.weeks;
    }
    store.saveCounter(counter);
    store.tidy(today);
    return r;
}
}
