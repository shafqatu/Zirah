// SPDX-License-Identifier: GPL-3.0-or-later
#include "monthly.h"
#include "doctorapp.h"
#include "powerstate.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QProcess>
#include <QStandardPaths>

static Monthly *g_monthly = nullptr;
static const char kTimer[] = "zirah-doctor-monthly.timer";

Monthly::Monthly(QObject *parent) : QObject(parent), m_plan(doctor::MonthlyPlan::read()), m_on(timerOn()) {}

Monthly *Monthly::instance()
{
    if (!g_monthly) g_monthly = new Monthly(qApp);
    QJSEngine::setObjectOwnership(g_monthly, QJSEngine::CppOwnership);
    return g_monthly;
}

// Switched on is the timer's link in the person's own systemd folder
bool Monthly::timerOn()
{
    const QString wants = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/systemd/user/timers.target.wants/");
    return QFileInfo::exists(wants + QLatin1String(kTimer));
}

void Monthly::setOn(bool on)
{
    if (m_busy || on == m_on) return;
    m_busy = true;
    emit changed();
    auto *p = new QProcess(this);
    p->setProgram(QStringLiteral("systemctl"));
    p->setArguments({QStringLiteral("--user"), on ? QStringLiteral("enable") : QStringLiteral("disable"), QStringLiteral("--now"), QLatin1String(kTimer)});
    connect(p, &QProcess::finished, this, [this, p, on](int code, QProcess::ExitStatus st) {
        p->deleteLater();
        m_busy = false;
        m_on = timerOn();
        emit changed();
        if (st != QProcess::NormalExit || code != 0)
            DoctorApp::instance()->say(on ? tr("The monthly check-up couldn’t be turned on.") : tr("The monthly check-up couldn’t be turned off."));
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        m_busy = false;
        emit changed();
    });
    p->start();
}

void Monthly::setDay(const QString &day)
{
    if (day == m_plan.day) return;
    m_plan.day = day;
    m_plan.write();
    emit changed();
}

void Monthly::setHour(int hour)
{
    if (hour == m_plan.hour) return;
    m_plan.hour = hour;
    m_plan.write();
    emit changed();
}

void Monthly::setMainsOnly(bool on)
{
    if (on == m_plan.mainsOnly) return;
    m_plan.mainsOnly = on;
    m_plan.write();
    emit changed();
}

QVariantList Monthly::days() const
{
    return {QVariantMap{{"value", "monday"}, {"label", tr("The first Monday")}},
            QVariantMap{{"value", "saturday"}, {"label", tr("The first Saturday")}},
            QVariantMap{{"value", "first"}, {"label", tr("The 1st of the month")}}};
}

QVariantList Monthly::hours() const
{
    QVariantList out;
    for (int h : {9, 11, 14, 17})
        out << QVariantMap{{"value", h}, {"label", QLocale().toString(QTime(h, 0), QLocale::ShortFormat)}};
    return out;
}

QString Monthly::next() const
{
    const QDateTime now = QDateTime::currentDateTime();
    QDate d = doctor::monthlyDay(now.date(), m_plan.day);
    const qint64 last = doctor::Checkups().lastMonthly();
    const QDate lastDay = last > 0 ? QDateTime::fromSecsSinceEpoch(last).date() : QDate();
    const bool doneThisMonth = lastDay.isValid() && lastDay.year() == now.date().year() && lastDay.month() == now.date().month();
    if (doneThisMonth || QDateTime(d, QTime(m_plan.hour, 0)) < now) d = doctor::monthlyDay(now.date().addMonths(1), m_plan.day);
    return QLocale().toString(d, QStringLiteral("dddd d MMM")) + QStringLiteral(", ") + QLocale().toString(QTime(m_plan.hour, 0), QLocale::ShortFormat);
}

bool Monthly::dueNow(QString *why)
{
    const doctor::MonthlyPlan plan = doctor::MonthlyPlan::read();
    if (!doctor::monthlyDue(QDateTime::currentDateTime(), doctor::Checkups().lastMonthly(), plan)) {
        if (why) *why = QStringLiteral("not due");
        return false;
    }
    if (plan.mainsOnly && zirah::power::read().onBattery) {
        if (why) *why = QStringLiteral("on battery: waits for the charger");
        return false;
    }
    return true;
}
