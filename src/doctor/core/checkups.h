// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The check-ups Doctor has done, kept in ~/.local/state/zirah/doctor/checkups.json
// (newest first, the last 24): what each found, what was fine, whether it was
// the monthly one. The weekly report reads the same file (src/report/core/
// gather.cpp, "doctor"): a monthly check-up's findings go into its "Worth a look".
//
//   { "checkups": [ { "when": 1766700000, "monthly": true, "stopped": false,
//                     "findings": [ {id, area, tone, title, text, weight, actions} ],
//                     "fine": [ {area, text} ], "later": ["space.full"], "fixed": ["backup.old"] } ] }
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace doctor
{
class Checkups
{
public:
    static constexpr int kKeep = 24;
    explicit Checkups(const QString &dir = {});
    QString path() const { return m_dir + QStringLiteral("/checkups.json"); }
    QJsonArray all() const;
    QJsonObject latest() const;
    /** The newest monthly one's time, 0 when none */
    qint64 lastMonthly() const;
    void add(const QJsonObject &record);
    /** Changes the newest record (a finding put off with Later, or fixed). */
    void updateLatest(const QJsonObject &record);

private:
    void write(const QJsonArray &all) const;
    QString m_dir;
};

/** The monthly check-up's own settings (~/.config/zirah/doctor.json). */
struct MonthlyPlan
{
    QString day = QStringLiteral("monday");   // monday: the first Monday; saturday: the first Saturday; first: the 1st
    int hour = 11;                            // 9, 11, 14 or 17 (the timer's hours)
    bool mainsOnly = true;
    qint64 since = 0;                         // when it was turned on: the first is the plan's first day after
    static MonthlyPlan read(const QString &file = {});
    bool write(const QString &file = {}) const;
};

/** This month's day for the plan: the first Monday, the first Saturday or the 1st. */
QDate monthlyDay(const QDate &inMonth, const QString &day);
/** The first after it was turned on (plan.since): the plan's next day and hour, never one gone by. */
QDateTime firstMonthly(const MonthlyPlan &plan);
/** Is the monthly check-up due now? Not twice in one month; not before its day and
    hour; a month missed (asleep, away) is made up the next time the timer runs. */
bool monthlyDue(const QDateTime &now, qint64 lastMonthly, const MonthlyPlan &plan);
}
