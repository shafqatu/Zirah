// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Speed: "Why is it slow?" (board DoctorMain, slow()) and the home page's
// Speed tile, in front of QML (SpeedCheck). The reading and the deciding are
// core/speedread.h's; this keeps the samples while a page shows them and puts
// names on the apps (as the menu, Lockers and Windows apps name them).
//
// Nothing runs while nothing shows it: the samples start with watch(true)
// from a page that is on the screen and stop when the last one says
// watch(false) or goes away. The check-up takes two readings of its own, a
// few seconds apart, and keeps nothing.
//
//   glance   { tone, toneText, foot, cpu: [0–100…], mem: […], cpuNow, memNow }
//   lanes    { cpu, mem, disk, heat: [numbers], times: [ms], diskIsWait, hasHeat }
//   now      { cpu, cpuText, mem, memText, disk, diskText, heat, heatText, swapping }
//   apps     the four using the most memory: [{ key, name, memText, cpuText, kind }]
//   causes   what slows it now, the most first: [{ id, title, text, tone, how, actions }]
#include "area.h"
#include "speedread.h"

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QTimer>

class SpeedCheck : public DoctorArea
{
    Q_OBJECT
    QML_NAMED_ELEMENT(SpeedCheck)
    QML_SINGLETON
    Q_PROPERTY(bool watching READ watching NOTIFY watchingChanged)
    Q_PROPERTY(QVariantMap lanes READ lanes NOTIFY sampled)
    Q_PROPERTY(QVariantMap now READ now NOTIFY sampled)
    Q_PROPERTY(QVariantList apps READ apps NOTIFY sampled)
    Q_PROPERTY(QVariantList causes READ causes NOTIFY sampled)
    Q_PROPERTY(int samples READ samples NOTIFY sampled)
    Q_PROPERTY(qint64 since READ since NOTIFY sampled)              // when the lines began (ms)
    // "How to help it cool" was asked for (a finding's button): the page shows the tips
    Q_PROPERTY(bool coolTips READ coolTips WRITE setCoolTips NOTIFY coolTipsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
public:
    explicit SpeedCheck(QObject *parent);
    static SpeedCheck *instance();
    static SpeedCheck *create(QQmlEngine *, QJSEngine *) { return instance(); }

    bool watching() const { return !m_watchers.isEmpty(); }
    QVariantMap lanes() const { return m_lanes; }
    QVariantMap now() const { return m_now; }
    QVariantList apps() const { return m_apps; }
    QVariantList causes() const { return m_causes; }
    int samples() const { return int(m_points.size()); }
    qint64 since() const { return m_points.isEmpty() ? 0 : m_points.first().at; }
    bool coolTips() const { return m_coolTips; }
    void setCoolTips(bool on);
    bool busy() const { return m_busy; }

    /** A page that shows the lines starts them (true) and stops them (false). Each page
     *  may name itself (`who`), so one going doesn't stop another's; it is forgotten when
     *  it's destroyed. Without `who`, the check-up's front door. */
    Q_INVOKABLE void watch(bool on, QObject *who = nullptr);

    void checkUp() override;
    void stopCheckUp() override;
    /** saver-off: battery saver off until the charger is in; cool-tips: the page's tips */
    void act(const QString &name) override;
    void refreshGlance() override;

signals:
    void sampled();
    void watchingChanged();
    void coolTipsChanged();
    void busyChanged();

private:
    void tick();
    void take(const doctor::speed::Sample &s);
    void glanceFrom(const doctor::speed::Sample &a, const doctor::speed::Sample &b,
                    const QList<doctor::speed::AppUse> *used = nullptr, const QList<doctor::speed::Cause> *found = nullptr);
    QString nameOf(const doctor::speed::AppUse &u);
    void loadBoxNames();
    void saverOff();

    QSet<QObject *> m_watchers;
    QTimer m_timer;
    bool m_reading = false, m_glancing = false, m_busy = false, m_coolTips = false;
    // The last half minute of samples (the causes and apps are read over it)
    QList<doctor::speed::Sample> m_window;
    QList<doctor::speed::Point> m_points;      // the lines, at most ten minutes
    QVariantMap m_lanes, m_now;
    QVariantList m_apps, m_causes;
    QHash<QString, QString> m_names, m_boxes;
    qint64 m_boxesRead = -1;
    // The check-up's two readings
    int m_checkRun = 0;
    QTimer m_checkWait;
    doctor::speed::Sample m_checkFirst;
};
