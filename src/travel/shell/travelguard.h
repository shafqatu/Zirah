#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Travel mode in the desktop (../CONTRACT.md):
//
//   - the stricter locks that are the desktop's to hold: "Locks when the lid
//     closes" also when closing it doesn't put the computer to sleep, and "Not
//     seen by others" (Nearby Share's receiving and Bluetooth off, and back as
//     they were). The rest is zirah-securityd's (USB, the finger, the two
//     minutes, VPN first, remote login);
//   - a drive that's plugged in while away: the one with this trip opens
//     "Welcome home" by itself;
//   - where the top bar's suitcase is, for its card (TravelPanel.qml).
//
// What was on before "Not seen by others" is kept in
// ~/.local/state/zirah/travel/unseen.json until it's back.
#include <QObject>
#include <QRectF>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class BtControl;
class QJSEngine;
class QQmlEngine;

class TravelGuard : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QRectF pill READ pill WRITE setPill NOTIFY pillChanged)

  public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit TravelGuard(QObject *parent);
    static TravelGuard *instance();
    static TravelGuard *create(QQmlEngine *, QJSEngine *);
    QRectF pill() const { return m_pill; }
    void setPill(const QRectF &r);

    /** The security service's Status(): what holds now. */
    void apply(const QVariantMap &status);
    /** One of the locks holds now (away, and switched on). */
    static bool holds(const QVariantMap &status, const QString &lock);

  public slots:
    /** A drive that was just plugged in is open here. */
    void driveHere(const QString &place);
    /** A little after signing in: the trip's drive may have been plugged in before the computer was on. */
    void atStart();

  signals:
    void pillChanged();
    /** Open this drive, if it's plugged in. */
    void wanted(const QString &uuid);

  private:
    void lidLook();
    void unseen(bool on);
    void switchOff(const QVariantMap &before);
    QVariantMap keptBefore() const;
    void keepBefore(const QVariantMap &before);

    QRectF m_pill;
    bool m_lid = false, m_unseen = false, m_known = false, m_working = false;
    bool m_shut = false;          // the lid, when it was last asked
    QTimer m_lidLook;             // runs only while "Locks when the lid closes" holds
    BtControl *m_bluetooth = nullptr;
};
