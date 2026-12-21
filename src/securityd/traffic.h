// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "identity.h"

#include <QDate>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QString>

// What each app sent and received, and where: from OpenSnitch's connection
// events (which app, which site) and the kernel's byte counts for each
// connection (/proc/net/nf_conntrack). Kept per day for 30 days, on this
// computer only, readable only by root (/var/lib/zirah-security/traffic).
class Traffic
{
public:
    struct Connection {
        QString proto, srcIp, dstIp, host;
        quint16 srcPort = 0, dstPort = 0;
    };
    // A connection OpenSnitch saw; action allow|deny, why builtin|you|system|list:<id>|quiet|noanswer
    void seen(const Identity &who, const Connection &c, const QString &action, const QString &why, qint64 when);
    // An app tried and was blocked without a question (quiet mode, no answer)
    void tried(const Identity &who, const Connection &c, const QString &why, qint64 when);
    // Every couple of seconds: add up the bytes of the connections seen
    void poll();
    // Network Monitor's view for one person (system services too): range now|today|month
    QJsonObject view(const QString &range, uint caller, const QSet<QString> &waiting) const;
    // One day's sums for the professor's weekly report (src/report): the
    // caller's own apps and the system's, nobody else's; root gets only the
    // system's
    QJsonObject day(const QDate &day, uint caller) const;
    // An app of the caller's as its traffic names it (key, name, icon, kind), or an invalid one
    Identity known(const QString &key, uint caller) const;
    // For the locker diary (src/diary): one person's apps in lockers on that day,
    // each site with its moments, a quarter of an hour apart (seconds since midnight)
    QJsonArray diary(const QDate &day, uint uid) const;
    void load();
    void save();
    // Bytes each app moved since the last call: app key → {name, bytes}
    // (data used on metered networks, per app)
    QHash<QString, QPair<QString, qint64>> takeMoved() { auto m = m_moved; m_moved.clear(); return m; }
    void clear(uint uid);

private:
    struct Site {
        QString host, ip, proto, action, why;
        quint16 port = 0;
        qint64 bytes = 0, up = 0, last = 0;   // up: the part of bytes sent
        int count = 0, denied = 0;            // connections, and how many of them were stopped
        QList<int> at;   // when it was reached, a quarter of an hour apart (the diary's lanes)
    };
    struct App {
        QString key, name, icon, kind;
        uint uid = 0;
        qint64 bytes = 0, last = 0;
        int tries = 0;
        QHash<QString, Site> sites;
    };
    struct Flow {
        QString app, site;   // keys into the day's apps and that app's sites
        qint64 up = 0, down = 0, seen = 0;
    };
    App &appFor(const Identity &who, const QDate &day);
    void writeDay(const QDate &day) const;
    static QString appKey(const Identity &who) { return who.key + u'#' + QString::number(who.uid); }
    static QString siteKey(const Connection &c) { return (c.host.isEmpty() ? c.dstIp : c.host) + u'|' + QString::number(c.dstPort) + u'|' + c.proto; }
    static QString tuple(const QString &proto, const QString &src, quint16 sport, const QString &dst, quint16 dport);

    QHash<QDate, QHash<QString, App>> m_days;
    QHash<QString, Flow> m_flows;
    QHash<QString, QPair<double, double>> m_rates;   // app key → down, up (bytes a second)
    QHash<QString, qint64> m_active;                 // app key → last time it moved data
    QHash<QString, QPair<QString, qint64>> m_moved;  // app key → name, bytes since takeMoved()
    qint64 m_lastPoll = 0;
    bool m_dirty = false;
};
