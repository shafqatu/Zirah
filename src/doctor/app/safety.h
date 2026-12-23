// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Safety (board DoctorAround › Safety) in front of QML (SafetyCheck): each
// setting that keeps this computer safe, read from the real thing on a worker
// thread (files, Zirah's security service, USBGuard, resolved). Doctor only
// reads them; Security Center changes them, so each row's button opens it.
//
//   rows    [{ key, name, tone, state, detail, action, button }]   (core/safetyread.h)
//   on, of  "6 of 7 on"
//   glance  { tone, toneText, foot, items: [{ name, tone }] }
#include "area.h"

#include <QQmlEngine>
#include <QVariantList>

class SafetyCheck : public DoctorArea
{
    Q_OBJECT
    QML_NAMED_ELEMENT(SafetyCheck)
    QML_SINGLETON
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    Q_PROPERTY(int on READ on NOTIFY changed)
    Q_PROPERTY(int of READ of NOTIFY changed)
    Q_PROPERTY(bool read READ isRead NOTIFY changed)       // an answer has come back
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
public:
    explicit SafetyCheck(QObject *parent);
    static SafetyCheck *instance();
    static SafetyCheck *create(QQmlEngine *, QJSEngine *) { return instance(); }

    QVariantList rows() const { return m_rows; }
    int on() const { return m_on; }
    int of() const { return m_of; }
    bool isRead() const { return m_read; }
    bool busy() const { return m_busy; }

    void checkUp() override;
    void stopCheckUp() override;
    /** open: Security Center */
    void act(const QString &name) override;
    void refreshGlance() override;

signals:
    void changed();

private:
    void look(bool forCheckUp);
    bool m_busy = false, m_read = false, m_forCheckUp = false;
    QVariantList m_rows, m_findings, m_fine;
    int m_on = 0, m_of = 0;
};
