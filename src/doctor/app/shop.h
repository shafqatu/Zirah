// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The repair shop's Doctor (Lend it safely, the Repair shop preset; boards
// LendDesktop step 5 and LendBack step 4). While this computer is lent to a
// repair shop (Others › Repair shop), the shop's own account sees Check-up,
// Hardware, Drivers, Firmware and the Doctor's log, with the owner's note at
// the foot of the sidebar. The owner never sees these pages.
//
//   Hardware   Lend.status.switches.tests     the Doctor's hardware tests
//   Drivers    Lend.status.switches.addons    Zirah-signed driver add-ons (zirah-lendd installs them)
//   Firmware   Lend.status.switches.firmware  the makers' firmware through fwupd
//
// Every result goes into the Doctor's log and into repair-checkup.json
// (core/repaircheckup.h), which zirah-lendd copies into the owner's note.
#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>

class RepairShop : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Shop)
    QML_SINGLETON
    // This program runs as a repair shop's borrower with one of its tools switched on: the shop's sidebar
    Q_PROPERTY(bool on READ on NOTIFY changed)
    Q_PROPERTY(bool tests READ tests NOTIFY changed)        // the Hardware page
    Q_PROPERTY(bool addons READ addons NOTIFY changed)      // the Drivers page
    Q_PROPERTY(bool firmware READ firmware NOTIFY changed)  // the Firmware page
    Q_PROPERTY(QString note READ note NOTIFY changed)       // what the owner wrote about the fault
    Q_PROPERTY(QString ownerFirst READ ownerFirst NOTIFY changed)   // "Sam"
    Q_PROPERTY(QString name READ name NOTIFY changed)       // the shop's name: "FixIt Repairs"
public:
    explicit RepairShop(QObject *parent);
    static RepairShop *instance();
    static RepairShop *create(QQmlEngine *, QJSEngine *) { return instance(); }

    bool on() const { return m_repair && (m_tests || m_addons || m_firmware); }
    bool tests() const { return m_repair && m_tests; }
    bool addons() const { return m_repair && m_addons; }
    bool firmware() const { return m_repair && m_firmware; }
    QString note() const { return m_note; }
    QString ownerFirst() const { return m_owner; }
    QString name() const { return m_name; }

    /** May the window show this page? The shop's pages only for the shop; the owner's pages always. */
    Q_INVOKABLE bool allows(const QString &page) const;
    /** The page the shop's Doctor opens on */
    QString firstPage() const;

    /** A test's result: into the Doctor's log ("Keyboard: 3 keys stick", the text under it) and the check-up file */
    void recordTest(const QString &test, const QString &name, QJsonObject result);
    /** An add-on the shop installed, or a firmware update (ok or not), the same way */
    void recordAddon(const QString &addon, const QString &title);
    void recordFirmware(const QString &device, const QString &id, const QString &from, const QString &to, const QString &error);
    /** The latest result of each test, as kept */
    QJsonObject results() const;

signals:
    void changed();

private:
    void read();
    void log(const QString &title, const QString &text);
    void save(const QJsonObject &all);
    bool m_repair = false, m_tests = false, m_addons = false, m_firmware = false;
    QString m_note, m_owner, m_name, m_lending;
};
