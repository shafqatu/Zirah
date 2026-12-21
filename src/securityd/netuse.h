// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Metered networks and data used (Control Panel › Network, the canvas board
// "Metered networks").
//
// - Each network (the same id as trusted networks: the interface and the
//   router's hardware address) is metered, not metered, or guessed:
//   a phone on a USB cable or a mobile modem; an Android phone's hint in the
//   address it handed out (ANDROID_METERED, kept with networkd's lease);
//   the 172.20.10.x addresses other phones' hotspots give; a Wi-Fi name that
//   says phone. Your answer always beats a guess.
// - /run/zirah-net/network.json says what the network now is, and what
//   waits on it, for everyone: Updates (zirah-updated), Downloads, Backup,
//   and Lockers (asks before pulling images). They read the keys `metered`,
//   `name` and `waits` ({downloads, backup, ask}): keep those as they are.
// - Data used: the network's bytes per day, per network (13 months), and on
//   metered networks per app (from the traffic counts Network Monitor uses).
//   A plan (size, first day, a note at some percent) per network.
#include "traffic.h"

#include <QJsonObject>
#include <QObject>

class NetUse : public QObject
{
    Q_OBJECT
public:
    explicit NetUse(QObject *parent = nullptr);
    void load();
    void save() const;
    // Every tick: the network this computer is on now (id, name)
    void tick(const QString &id, const QString &name, Traffic &traffic);
    bool metered() const { return m_metered; }
    QJsonObject status() const;
    QJsonObject data() const;
    QString setChoice(const QString &id, const QString &choice);   // auto | yes | no
    QString setPlan(const QString &id, const QJsonObject &plan);   // {gb, startDay, warnPercent} or {} for none
    QString setWaits(const QJsonObject &waits);                    // {downloads, backup, ask}

signals:
    void changed();
    void logged(const QString &kind, const QString &text);
    // For the shell: metered (joined a metered network), plan (the plan's note)
    void note(const QString &kind, const QJsonObject &what);

private:
    QString guessFor(const QString &iface, const QString &name, QString *kind) const;
    void decide();
    void publish() const;
    void count(Traffic &traffic);
    qint64 usedSince(const QString &id, const QDate &from) const;
    QDate periodStart(int startDay) const;

    QString m_id = QStringLiteral("none"), m_name, m_iface, m_kind, m_guess;
    bool m_metered = false;
    qint64 m_since = 0;
    QJsonObject m_known;      // id → {name, kind, choice, guess, lastSeen, plan, warned}
    QJsonObject m_days;       // "yyyy-MM-dd" → {id: bytes}
    QJsonObject m_apps;       // "yyyy-MM" → {app name: bytes} on metered networks
    QJsonObject m_waits{{"downloads", true}, {"backup", true}, {"ask", true}};
    QString m_pendingId;      // a new network whose router's hardware address isn't known yet
    int m_pendingTicks = 0;
    QString m_countIface;
    qint64 m_lastBytes = -1;
    int m_ticks = 0;
    bool m_dirty = false;
};
