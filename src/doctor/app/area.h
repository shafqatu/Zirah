// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// One part of Zirah Doctor (Speed, Space, Safety…), as the check-up and the
// home page see it. Each part's engine is one of these (a QML singleton of its
// own: SpeedCheck, SpaceCheck…) and names itself by its key:
//   speed startup space copies temps health repair safety virus net
//
// checkUp()      looks the part over, reading only, and ends with checkedUp(findings, fine)
//                (core/findings.h); checkUpProgress(words, 0–1 or -1) on the way
// stopCheckUp()  ends a check-up early: checkedUp with what was found so far
// act(name)      a finding's "do:KEY:NAME"; when that fixes a finding, fixed(its id)
// refreshGlance() the cheap things for the home page's tile, into `glance`:
//                { tone: ok|warn|bad|none, toneText, foot, … the part's own (CONTRACT.md) }
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>
#include <QVariantMap>

class DoctorArea : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(QString key READ key CONSTANT)
    Q_PROPERTY(QVariantMap glance READ glance NOTIFY glanceChanged)
    Q_PROPERTY(bool checking READ checking NOTIFY checkingChanged)
public:
    DoctorArea(const QString &key, QObject *parent);
    QString key() const { return m_key; }
    QVariantMap glance() const { return m_glance; }
    bool checking() const { return m_checking; }

    Q_INVOKABLE virtual void checkUp();
    Q_INVOKABLE virtual void stopCheckUp();
    Q_INVOKABLE virtual void act(const QString &name);
    Q_INVOKABLE virtual void refreshGlance();

signals:
    void glanceChanged();
    void checkingChanged();
    void checkUpProgress(const QString &words, double fraction);
    void checkedUp(const QVariantList &findings, const QVariantList &fine);
    void fixed(const QString &findingId);

protected:
    void setGlance(const QVariantMap &glance);
    void setChecking(bool on);
    /** Ends a check-up: checking goes false, then checkedUp */
    void finishCheckUp(const QVariantList &findings, const QVariantList &fine);

private:
    QString m_key;
    QVariantMap m_glance;
    bool m_checking = false;
};
