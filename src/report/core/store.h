// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Where the weekly report keeps things (../CONTRACT.md), all in the person's own
// home, readable by them alone:
//
//   ~/.local/share/zirah/weekly/days/2026-12-22.json    a day's sum
//   ~/.local/share/zirah/weekly/weeks/2026-W52.json     a week's
//   ~/.local/share/zirah/weekly/counter.json            since when it counts, the starts of each day
//                                                        (written by zirah-weekly only)
//   ~/.local/share/zirah/weekly/seen.json               which weeks were read or shown, what's fine
//   ~/.config/zirah/weekly.json                         when he writes, and which parts are off
#include "weekly.h"

#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <functional>

namespace weekly
{
struct Settings
{
    QString when = QStringLiteral("every");   // every | new | never
    QStringList off;                          // of kParts
    QStringList parts() const;                // the ones on
};

class Store
{
public:
    /** ZIRAH_WEEKLY_HOME, for tests, stands in for the home folder. */
    Store();
    explicit Store(const QString &home);

    QString folder() const { return m_data; }
    QString settingsFile() const { return m_settings; }
    QString seenFile() const { return m_data + QStringLiteral("/seen.json"); }
    QString weeksFolder() const { return m_data + QStringLiteral("/weeks"); }

    Settings settings() const;
    bool saveSettings(const Settings &s) const;

    QJsonObject day(const QDate &d) const;
    bool saveDay(const QDate &d, const QJsonObject &o) const;
    QList<QDate> days() const;
    QJsonObject week(const Week &w) const;
    bool saveWeek(const Week &w, const QJsonObject &o) const;
    QList<Week> weeks() const;                // newest first
    bool removeWeek(const Week &w) const;

    QJsonObject counter() const;
    bool saveCounter(const QJsonObject &o) const;

    /** {read: {"2026-W52": "2026-12-28"}, shown: {…}, fine: {id: {since, name}}} */
    QJsonObject seen() const;
    /** Changes it, one program at a time. */
    bool changeSeen(const std::function<void(QJsonObject &)> &change) const;

    /** Names older than 30 days out, weeks older than a year and old day sums away. */
    void tidy(const QDate &today) const;
    /** Every name of a site out at once (the firewall's history was cleared). */
    void forgetNames(const QDate &today) const;

private:
    static QJsonObject read(const QString &path);
    static bool write(const QString &path, const QJsonObject &o);
    QString m_data, m_settings;
};
}
