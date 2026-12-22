// SPDX-License-Identifier: GPL-3.0-or-later
#include "area.h"
#include "doctorapp.h"

DoctorArea::DoctorArea(const QString &key, QObject *parent) : QObject(parent), m_key(key)
{
    DoctorApp::instance()->addArea(key, this);
}

void DoctorArea::checkUp() { finishCheckUp({}, {}); }
void DoctorArea::stopCheckUp() {}
void DoctorArea::act(const QString &) {}
void DoctorArea::refreshGlance() {}

void DoctorArea::setGlance(const QVariantMap &glance)
{
    if (glance == m_glance) return;
    m_glance = glance;
    emit glanceChanged();
}

void DoctorArea::setChecking(bool on)
{
    if (on == m_checking) return;
    m_checking = on;
    emit checkingChanged();
}

void DoctorArea::finishCheckUp(const QVariantList &findings, const QVariantList &fine)
{
    setChecking(false);
    emit checkedUp(findings, fine);
}
