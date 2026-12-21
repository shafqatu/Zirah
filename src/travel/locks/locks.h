#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Travel mode's stricter locks, as zirah-securityd keeps them (../CONTRACT.md).
// They lie over what's chosen in Security Center and nothing of that is changed:
// a lock is on while its person travels and its switch is on, so when they're
// home everything is as it was, whatever was changed meanwhile. (The PIN at
// start is the one that isn't here: the disk's key has it.)
#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace travel
{
class Locks
{
  public:
    // usb: every new device asks. finger: passwords only. idle: locks after 2 minutes, and with the lid.
    // vpn: first on open Wi-Fi. hidden: remote access, Nearby Share and Bluetooth off.
    static const QStringList &names();

    struct Person
    {
        bool away = false;
        QHash<QString, bool> off;        // the switches that were turned off (all are on from the start)
        bool wants(const QString &lock) const { return !off.value(lock); }
        bool has(const QString &lock) const { return away && wants(lock); }
    };

    void load(const QJsonObject &saved);
    QJsonObject saved() const;

    Person of(uint uid) const { return m_people.value(uid); }
    bool has(uint uid, const QString &lock) const { return m_people.value(uid).has(lock); }
    /** Anybody's: what holds for the whole computer (remote access, the VPN, the idle time). */
    bool anyone(const QString &lock) const;

    /** Away or home. True if that changed. */
    bool setAway(uint uid, bool away);
    /** One switch. True if that changed. */
    bool setWanted(uint uid, const QString &lock, bool on);
    /** Turning it off now would make the computer less strict: the person's password is asked. */
    bool loosens(uint uid, const QString &lock, bool on) const { return !on && has(uid, lock); }

    /** {away, usb, finger, idle, vpn, hidden}: the switches, whether or not they hold now. */
    QJsonObject toJson(uint uid) const;

  private:
    QHash<uint, Person> m_people;
};
}
