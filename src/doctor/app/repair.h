// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Updates and repair (board DoctorAround › Repair) in front of QML
// (RepairCheck). Zirah's system is sealed, so "repair" means going back to
// the version that worked (Updates' GoBack, one restart), a current backup,
// knowing which apps crashed, and taking away shortcuts that lead nowhere.
//
//   updates    { here, current, previous, available, ready, security, lastCheck, state, wentBack,
//                copies: [{ letter, version, state, running, from, to }] }
//   sealed     the system checks out against its signature
//   backup     { setUp, enabled, last, error, kind }
//   crashes    this week's, by app: [{ program, app, appId, times, last, words, pid, canReport }]
//   shortcuts  [{ name, path, program, onDesktop }]
//   reports    problem reports have somewhere to go (reports.zirah.org)
//
// Going back and removing shortcuts wait for the person's yes on the page
// (confirmDialog); removed shortcuts are held in Doctor's log for 30 days.
#include "area.h"

#include <QQmlEngine>
#include <QVariantList>
#include <QVariantMap>

class RepairCheck : public DoctorArea
{
    Q_OBJECT
    QML_NAMED_ELEMENT(RepairCheck)
    QML_SINGLETON
    Q_PROPERTY(QVariantMap updates READ updates NOTIFY changed)
    Q_PROPERTY(bool sealed READ sealed NOTIFY changed)
    Q_PROPERTY(QVariantMap backup READ backup NOTIFY changed)
    Q_PROPERTY(QVariantList crashes READ crashes NOTIFY changed)
    Q_PROPERTY(bool crashesRead READ crashesRead NOTIFY changed)
    Q_PROPERTY(QVariantList shortcuts READ shortcuts NOTIFY changed)
    Q_PROPERTY(bool reports READ reports NOTIFY changed)
    Q_PROPERTY(bool read READ isRead NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool goingBack READ goingBack NOTIFY changed)
public:
    explicit RepairCheck(QObject *parent);
    static RepairCheck *instance();
    static RepairCheck *create(QQmlEngine *, QJSEngine *) { return instance(); }

    QVariantMap updates() const { return m_updates; }
    bool sealed() const { return m_sealed; }
    QVariantMap backup() const { return m_backup; }
    QVariantList crashes() const { return m_crashes; }
    bool crashesRead() const { return m_crashesRead; }
    QVariantList shortcuts() const { return m_shortcuts; }
    bool reports() const { return m_reports; }
    bool isRead() const { return m_read; }
    bool busy() const { return m_busy; }
    bool goingBack() const { return m_goingBack; }

    /** Updates' GoBack: an administrator's password, then the computer restarts into the kept version. */
    Q_INVOKABLE void goBack();
    /** The shortcuts that lead nowhere, held in Doctor's log (Undo there for 30 days). */
    Q_INVOKABLE void removeShortcuts();
    Q_INVOKABLE void reload() { look(false); }

    void checkUp() override;
    void stopCheckUp() override;
    /** backup: Backup at once (its page shows how far); report:PID: a crash's report; updates: Control Panel › Updates */
    void act(const QString &name) override;
    void refreshGlance() override;

signals:
    void changed();

private:
    void look(bool forCheckUp);
    bool m_busy = false, m_read = false, m_forCheckUp = false, m_goingBack = false, m_removing = false;
    bool m_sealed = false, m_crashesRead = false, m_reports = false;
    QVariantMap m_updates, m_backup;
    QVariantList m_crashes, m_shortcuts, m_findings, m_fine;
};
