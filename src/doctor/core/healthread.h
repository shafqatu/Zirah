// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
/*  Disk and battery (board DoctorAround › Disk and battery): from the disks'
    own reports and the battery's own numbers. An early warning comes with time
    to act, and never with scary words.

      disks    /run/zirah/disk-health.json (zirah-disk-health, every 10 minutes), in
               the words of src/diskhealth/healthwords.h, the same as everywhere else
      history  /var/lib/zirah/disk-health/<key>.json: one sample a day, and the last
               day's warmth every 10 minutes
      battery  /sys/class/power_supply/…: energy_* (µWh) or charge_* (µAh), cycle_count,
               charge_control_end_threshold, read as Control Panel › Power reads them
      its past ~/.local/state/zirah/doctor/battery.json: Doctor's own, one sample a day
               when it looks (nothing else keeps the battery's past)

    Reading takes the files' text or a root folder, so tests feed made-up ones.
*/
#include <QDate>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace doctor::health
{
// ---- disks ------------------------------------------------------------------------------

/** Each disk the watcher reported, described (healthwords' describe()), with Doctor's own
 *  additions: "label" (its model, or the name when there's none), "where" (Inside / USB),
 *  "stats" [{name, value}] read from its report, and "rank" (worst first). */
QVariantList disks(const QJsonObject &report);
/** The warmth of the last day, in °C, oldest first ("temps": [[secs, °C]…] of its history). */
QVariantList warmth(const QJsonObject &history);
/** How a reading grew each week, the last `weeks` weeks to `today`, oldest first (as
 *  diskhealth::weekly, given the history). */
QVariantList growth(const QJsonObject &history, const QString &field, int weeks, const QDate &today);
/** When the history starts ("since" or its first day), or an invalid date. */
QDate historySince(const QJsonObject &history);

// ---- battery ----------------------------------------------------------------------------

struct Battery
{
    bool here = false;
    QString name;                 // its folder, BAT0
    bool energy = true;           // energy_* (µWh); false: charge_* (µAh)
    double now = 0, full = 0, design = 0;
    int capacity = -1;            // % charged now
    int cycles = -1;              // -1: it doesn't count them (0 is a real count only with a design)
    QString status;               // charging full not-charging discharging
    bool limitSupported = false;
    int limit = -1;               // where charging stops, %
    QString model, maker;
    /** % of its first capacity it still holds, -1 when it doesn't say */
    int health() const { return design > 0 && full > 0 ? qRound(100.0 * full / design) : -1; }
};
/** The computer's own battery under `root` ("" for the real one); a mouse's or headphones' are left out. */
Battery readBattery(const QString &root = {});
/** "54.2 of 59.6 Wh" (or "4.1 of 4.6 Ah"); "" when it doesn't say. */
QString capacityWords(const Battery &b);

/** Doctor's own past of the battery: one sample a day, {d, health, full, cycles}, at most three years. */
QJsonArray remember(QJsonArray days, const Battery &b, const QDate &today);
/** The last sample of each month, up to `months` of them, oldest first: [{month: "yyyy-MM", health}] */
QVariantList perMonth(const QJsonArray &days, int months = 12);
/** How much it loses a month, in % of new (from at least 60 days apart); -1 when not known yet. */
double wearPerMonth(const QJsonArray &days);
/** Its health this many days ago (the nearest sample on or before it), -1 when not known. */
int healthOn(const QJsonArray &days, const QDate &day);

// ---- what the check-up says ----------------------------------------------------------------

struct Look
{
    QVariantList disks;           // disks()
    bool reportRead = false;      // the watcher's report was there
    QJsonObject growthOf;         // key → [weekly growth of bad blocks or read errors], for early warnings
    bool backupSetUp = false;
    Battery battery;
    double wear = -1;             // wearPerMonth()
};
QVariantList findings(const Look &look);
QVariantList fine(const Look &look);
/** { tone, toneText, foot, rows: [{ name, value, text }] }: "Disk worn" and "Battery holds" */
QVariantMap glance(const Look &look);
}
