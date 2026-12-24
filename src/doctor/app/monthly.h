// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The monthly check-up (Monthly in QML, board DoctorAround › Monthly): off
// until it's turned on (pick P1). A timer of the person's own
// (zirah-doctor-monthly.timer, off in the user preset) wakes `zirah-doctor
// --monthly` a few times a day; it looks only when it's due, on mains power
// if asked, and stops when it's done. It tells through the weekly report's
// "Worth a look" (pick P2), never a notification of its own.
#include "checkups.h"

#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

class Monthly : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Monthly)
    QML_SINGLETON
    Q_PROPERTY(bool on READ on NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString day READ day NOTIFY changed)
    Q_PROPERTY(int hour READ hour NOTIFY changed)
    Q_PROPERTY(bool mainsOnly READ mainsOnly NOTIFY changed)
    Q_PROPERTY(QString next READ next NOTIFY changed)        // "Monday 4 Jan, 11:00"
    Q_PROPERTY(QVariantList days READ days CONSTANT)         // [{ value, label }]
    Q_PROPERTY(QVariantList hours READ hours CONSTANT)
public:
    explicit Monthly(QObject *parent);
    static Monthly *instance();
    static Monthly *create(QQmlEngine *, QJSEngine *) { return instance(); }

    bool on() const { return m_on; }
    bool busy() const { return m_busy; }
    QString day() const { return m_plan.day; }
    int hour() const { return m_plan.hour; }
    bool mainsOnly() const { return m_plan.mainsOnly; }
    QString next() const;
    QVariantList days() const;
    QVariantList hours() const;

    Q_INVOKABLE void setOn(bool on);
    Q_INVOKABLE void setDay(const QString &day);
    Q_INVOKABLE void setHour(int hour);
    Q_INVOKABLE void setMainsOnly(bool on);

    /** zirah-doctor --monthly: is it time to look? `why` says why not */
    static bool dueNow(QString *why = nullptr);

signals:
    void changed();

private:
    static bool timerOn();
    doctor::MonthlyPlan m_plan;
    bool m_on = false, m_busy = false;
};
