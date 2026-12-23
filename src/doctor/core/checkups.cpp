// SPDX-License-Identifier: GPL-3.0-or-later
#include "checkups.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

namespace doctor
{
Checkups::Checkups(const QString &dir)
    : m_dir(dir.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/doctor") : dir)
{
}

QJsonArray Checkups::all() const
{
    QFile f(path());
    if (!f.open(QIODevice::ReadOnly) || f.size() > 4 * 1024 * 1024) return {};
    return QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("checkups")).toArray();
}

QJsonObject Checkups::latest() const
{
    const QJsonArray a = all();
    return a.isEmpty() ? QJsonObject() : a.first().toObject();
}

qint64 Checkups::lastMonthly() const
{
    for (const QJsonValue &v : all())
        if (v.toObject().value(QLatin1String("monthly")).toBool()) return qint64(v.toObject().value(QLatin1String("when")).toDouble());
    return 0;
}

void Checkups::write(const QJsonArray &all) const
{
    QDir().mkpath(m_dir);
    QSaveFile f(path());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(QJsonDocument(QJsonObject{{QStringLiteral("checkups"), all}}).toJson(QJsonDocument::Compact));
    f.commit();
}

void Checkups::add(const QJsonObject &record)
{
    QJsonArray out{record};
    for (const QJsonValue &v : all()) {
        if (out.size() >= kKeep) break;
        out.append(v);
    }
    write(out);
}

MonthlyPlan MonthlyPlan::read(const QString &file)
{
    MonthlyPlan p;
    QFile f(file.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/doctor.json") : file);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 64 * 1024) return p;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("monthly")).toObject();
    const QString day = o.value(QLatin1String("day")).toString();
    if (day == QLatin1String("monday") || day == QLatin1String("saturday") || day == QLatin1String("first")) p.day = day;
    const int hour = o.value(QLatin1String("hour")).toInt();
    if (hour == 9 || hour == 11 || hour == 14 || hour == 17) p.hour = hour;
    if (o.contains(QLatin1String("mainsOnly"))) p.mainsOnly = o.value(QLatin1String("mainsOnly")).toBool();
    p.since = qint64(o.value(QLatin1String("since")).toDouble());
    return p;
}

bool MonthlyPlan::write(const QString &file) const
{
    const QString path = file.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/doctor.json") : file;
    QFile in(path);
    QJsonObject all;
    if (in.open(QIODevice::ReadOnly)) all = QJsonDocument::fromJson(in.readAll()).object();
    in.close();
    QJsonObject m{{QStringLiteral("day"), day}, {QStringLiteral("hour"), hour}, {QStringLiteral("mainsOnly"), mainsOnly}};
    if (since > 0) m.insert(QStringLiteral("since"), double(since));
    all.insert(QStringLiteral("monthly"), m);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(all).toJson());
    return f.commit();
}

QDate monthlyDay(const QDate &inMonth, const QString &day)
{
    QDate d(inMonth.year(), inMonth.month(), 1);
    const int want = day == QLatin1String("saturday") ? 6 : day == QLatin1String("monday") ? 1 : 0;
    if (want == 0) return d;
    while (d.dayOfWeek() != want) d = d.addDays(1);
    return d;
}

QDateTime firstMonthly(const MonthlyPlan &plan)
{
    const QDateTime on = QDateTime::fromSecsSinceEpoch(plan.since);
    QDateTime first(monthlyDay(on.date(), plan.day), QTime(plan.hour, 0));
    if (first <= on) first = QDateTime(monthlyDay(on.date().addMonths(1), plan.day), QTime(plan.hour, 0));
    return first;
}

bool monthlyDue(const QDateTime &now, qint64 lastMonthly, const MonthlyPlan &plan)
{
    const QDate today = now.date();
    // None since it was turned on (again): not before the plan's first day after that; missed, made up later
    if (plan.since > 0 && lastMonthly < plan.since) return now >= firstMonthly(plan);
    if (lastMonthly > 0) {
        const QDate last = QDateTime::fromSecsSinceEpoch(lastMonthly).date();
        if (last.year() == today.year() && last.month() == today.month()) return false;   // done this month
        if (last.daysTo(today) < 14) return false;                                        // made up late last month
    }
    const QDate due = monthlyDay(today, plan.day);
    if (today < due) return false;
    if (today == due && now.time().hour() < plan.hour) return false;
    return true;
}

void Checkups::updateLatest(const QJsonObject &record)
{
    QJsonArray a = all();
    if (a.isEmpty()) a.append(record);
    else a.replace(0, record);
    write(a);
}
}
