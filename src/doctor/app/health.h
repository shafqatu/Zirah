// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Disk and battery (board DoctorAround › Disk and battery) in front of QML
// (HealthCheck). Disk health already reads the disks every 10 minutes
// (zirah-disk-health); Doctor shows its report in the same words and says what
// to do: a copy first, then a new drive. The battery is read from its own
// numbers, and Doctor keeps one sample a day while it looks, for the trend.
//
//   disks    worst first: describe()'s { key, name, label, where, tone, pill, title, text, lifeLeft,
//            stats: [{ name, value }], warmth: [°C…] (the last day), hottest, growth: [8 weeks],
//            growthOf: "bad" | "media", since }
//   battery  { here, health, capacityText, cycles, capacity, status, limitSupported, limitOn,
//            months: [{ label, health }], wear (% a month, -1 not known), yearAgo (-1 not known) }
#include "area.h"

#include <QQmlEngine>
#include <QVariantList>
#include <QVariantMap>

class HealthCheck : public DoctorArea
{
    Q_OBJECT
    QML_NAMED_ELEMENT(HealthCheck)
    QML_SINGLETON
    Q_PROPERTY(QVariantList disks READ disks NOTIFY changed)
    Q_PROPERTY(QVariantMap battery READ battery NOTIFY changed)
    Q_PROPERTY(bool reportRead READ reportRead NOTIFY changed)   // Disk health's report was there
    Q_PROPERTY(bool backupSetUp READ backupSetUp NOTIFY changed)
    Q_PROPERTY(bool read READ isRead NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
public:
    explicit HealthCheck(QObject *parent);
    static HealthCheck *instance();
    static HealthCheck *create(QQmlEngine *, QJSEngine *) { return instance(); }

    QVariantList disks() const { return m_disks; }
    QVariantMap battery() const { return m_battery; }
    bool reportRead() const { return m_reportRead; }
    bool backupSetUp() const { return m_backupSetUp; }
    bool isRead() const { return m_read; }
    bool busy() const { return m_busy; }

    void checkUp() override;
    void stopCheckUp() override;
    /** backup: Backup at once, the most important folders first */
    void act(const QString &name) override;
    void refreshGlance() override;

signals:
    void changed();

private:
    void look(bool forCheckUp);
    bool m_busy = false, m_read = false, m_forCheckUp = false, m_reportRead = false, m_backupSetUp = false;
    QVariantList m_disks, m_findings, m_fine;
    QVariantMap m_battery;
};
