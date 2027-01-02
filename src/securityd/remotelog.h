// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Zirah Remote's log to a company's log server (CONTRACT.md "Rules": "Send
// the log to"): what happened in sessions, the kind and size of what went
// across, never what it was. Syslog over TLS (RFC 5425), each line RFC 5424's,
// APP-NAME zirah-remote, MSGID the kind (in, out, files, print…).
//
// This service never has an internet socket (its unit lets it have none).
// zirah-remote-logsend sends, walled in on its own (DynamicUser, no files, no
// D-Bus, only TCP to the addresses given, in the kernel and in the app
// firewall): src/remotedesktop/logsend/. Its feed is a SOCK_SEQPACKET socket
// systemd listens on (zirah-remote-logsend.socket): root's, 0600, so only
// root can connect, and the sender takes a connection only from this service
// (SO_PEERCRED uid 0 and the peer's cgroup, zirah-securityd.service's); the
// feed is the connection itself, so nobody else can read, add or drop lines.
// Packets, each "kind JSON":
//   here → sender  to {host, port, addresses}   where to send (the addresses this
//                                               service looked up; the sender never
//                                               looks up a name), the host for TLS
//                  line {n, msg}                one RFC 5424 line, sent in order
//   sender → here  up {address}                 connected, the certificate right for host
//                  sent {n}                     lines to n handed to TLS
//                  down {why}                   cut off: refused, unreachable,
//                                               certificate (not one for host by a
//                                               CA the system trusts), time, closed
// Lines wait here, at most 1000 (the oldest go first, and how many went is
// said, once it's up again); those not yet "sent" go again after a down.
#include <QDateTime>
#include <QHostAddress>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QSocketNotifier>
#include <QString>
#include <QStringList>

class RemoteLog : public QObject
{
    Q_OBJECT
public:
    explicit RemoteLog(QObject *parent = nullptr);
    ~RemoteLog() override;

    static constexpr int kMost = 1000;
    // The sender's packets read each time it wakes the service (review L3)
    static constexpr int kMostPerWake = 64;
    static constexpr int kLookEvery = 600, kLookAgain = 60;
    // RFC 5424's: the facility authpriv (10); notice, warning
    static constexpr int kNotice = 10 * 8 + 5, kWarning = 10 * 8 + 4;

    // Where to ("" off): the rules' logTo made plain (remoterules::logToWhy)
    void setTo(const QString &host, int port);
    QString host() const { return m_host; }
    int port() const { return m_port; }
    // A Zirah Remote line: kind (MSGID: letters and hyphens), the words
    // `from`: the program the line is from, in its STRUCTURED-DATA
    // (RFC 5424's [origin software="…"]): zirah-shell for the door's,
    // zirah-securityd for this service's own
    void add(const QString &kind, const QString &text, int pri = kNotice, const QString &from = QString());
    // The addresses the firewall lets the sender reach now (none while off)
    QStringList ips() const;
    // {state: off|looking|connecting|up|down|none (the name has no address), why, held, dropped, address}
    QJsonObject status() const;
    // Every 2 seconds: looks again, starts the feed again
    void tick();
    // The answer to lookUp(ask, host)
    void lookedUp(quint64 ask, const QList<QHostAddress> &found, const QString &error);

    // One line as RFC 5424 writes it (no framing: the sender adds RFC 5425's length)
    static QByteArray line(int pri, const QDateTime &when, const QString &hostName, const QString &kind, const QString &text, const QString &from = QString());
    // This computer's name as syslog takes it: printable ASCII, at most 255
    static QString hostName();

    QString feedPath = QStringLiteral("/run/zirah-remote-logsend.sock");

signals:
    void lookUp(quint64 ask, const QString &host);
    // status() changed (lines waiting are counted only while it isn't up)
    void changed();
    // Where it goes changed: host, port or ips() (the firewall's rules)
    void addressesChanged();
    // A line for Security Center (the log's own: cut off, lines dropped)
    void logged(const QString &kind, const QString &text);

private:
    struct Line { quint64 n = 0; QByteArray msg; };
    void openFeed();
    void closeFeed(const QString &why);
    void readFeed();
    bool sendPacket(const char *kind, const QJsonObject &body);
    void sendTo();
    void pump();
    void setState(const QString &state, const QString &why = {});

    QString m_host;
    int m_port = 0;
    QList<QHostAddress> m_ips;
    QString m_found;               // "" not yet, yes, no, failed
    quint64 m_ask = 0, m_asks = 0;
    qint64 m_askedAt = 0, m_nextLook = 0;

    int m_fd = -1;
    QSocketNotifier *m_read = nullptr;
    qint64 m_nextFeed = 0;
    int m_feedTries = 0;
    QString m_state = QStringLiteral("off"), m_why, m_address;
    bool m_up = false;

    QList<Line> m_lines;           // waiting, oldest first
    quint64 m_next = 1;            // the next line's number
    int m_given = 0;               // the first this many of m_lines are with the sender, not yet sent
    qint64 m_dropped = 0;          // dropped since the last "lines were dropped" line
    qint64 m_droppedAll = 0;
    qint64 m_toldDown = 0;         // when Security Center last heard it was cut off
};
