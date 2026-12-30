#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// The host's door: port 8150, open only while this computer hosts a game.
//
// Zirah computers come in over TLS (the host's certificate is the one Finder
// announced; theirs tells who comes back after dropping off). Phones and any
// other browser get a page over plain HTTP, and the code word keeps
// passers-by out; the page says plainly that others on the Wi-Fi could read
// what goes over it. Either way the host's person lets each one in, and only
// names, moves and reactions travel.
//
// Limits, as for every door that anything on the network can reach: so many
// connections at once and from one address, small requests read as they
// come, so many requests a minute, and an address that keeps guessing the
// code word is shut out.
#include "wire.h"

#include <QHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTcpServer>
#include <QTimer>

class Identity;
class QSslSocket;

namespace ludo
{
class Match;

struct Visitor
{
    quint64 id = 0;
    QString via;            // zirah | phone
    QString name, device, address;
    int wants = -1;         // the seat asked for
    int colour = -1;        // the seat they have
    QString status;         // asking | in | no
    QString why;            // no: host | taken | started | closed
    QByteArray key;         // zirah: its certificate's fingerprint; phone: its token
    QPointer<QSslSocket> socket;   // zirah: the link
    qint64 seen = 0;        // phone: its last request (ms)
    qint64 lastSay = 0;
};

class Host : public QObject
{
    Q_OBJECT

public:
    struct Limits {
        int connections = 48;   // at once
        int perAddress = 12;    // at once, from one address
        int perMinute = 300;    // requests from one address
        int misses = 20;        // wrong code words or paths before an address is shut out
        int visitors = 12;      // asking or playing
        int pollMs = 25000;     // how long a phone's "anything new?" waits
        int pollers = 16;
        int awayMs = 12000;     // a phone not heard from this long has dropped off
        int idleMs = 20000;
    };

    Host(Match *match, Identity *identity, QObject *parent = nullptr);
    ~Host() override;
    void setLimits(const Limits &l) { m_limits = l; }

    // Listens on address:port (the address the QR code shows). "" or why not.
    QString open(const QHostAddress &address, quint16 port = kPort);
    void shut();    // the port closes; those in keep their links
    void close();   // all of it ends
    bool listening() const;
    void setLetting(bool on);   // new people may ask
    bool letting() const { return m_letting; }
    void setInfo(const QString &hostName, const QString &device) { m_hostName = hostName; m_device = device; }
    // The phone page's words, in this computer's language ({"English": "…"})
    void setWords(const QJsonObject &words) { m_words = words; }

    QString code() const { return m_code; }
    QString address() const;     // 192.168.1.20:8150
    QString pageUrl() const;     // what the QR code says: the page, the code word after #
    QString fingerprint() const;
    QString gameId() const { return m_gameId; }
    QJsonObject game() const;    // what Finder announces
    QJsonObject room() const;    // what someone about to join sees

    QList<Visitor> visitors() const;
    void answer(quint64 id, bool yes);
    // A reaction, from the host's own seat or anyone's
    void say(int colour, const QString &reaction);
    QJsonArray says() const { return m_says; }
    int phonesIn() const;

signals:
    void visitorsChanged();
    void asked(const QString &name, int colour);
    void said(int colour, const QString &reaction);

private:
    class Listener;
    struct Conn;
    void accept();
    void sniff(Conn *c);
    void startTls(Conn *c);
    void readTls(Conn *c);
    void readHttp(Conn *c);
    void route(Conn *c);
    void reply(Conn *c, int status, const QByteArray &type, const QByteArray &body);
    void replyJson(Conn *c, int status, const QJsonObject &o);
    void drop(Conn *c);
    void miss(const QHostAddress &peer);
    bool tooMany(const QHostAddress &peer);
    void handle(Conn *c, const QJsonObject &m);   // from a Zirah link
    QString hello(Visitor *v, const QJsonObject &m, const QHostAddress &peer, bool *reclaimed);
    // roll: which of the turn's rolls a move uses (-1: the first that moves
    // anything); left: how many rolls the device saw (-1: it doesn't say)
    void act(Visitor *v, const QString &a, int piece, const QString &reaction, int roll = -1, int left = -1);
    QJsonObject phoneView(const Visitor *v) const;
    void pushSoon();
    void push();
    void answerPolls(bool all);
    void checkPhones();
    void linkGone(Conn *c);
    Visitor *byKey(const QByteArray &key, const QString &via);
    QString seatState(int colour) const;
    bool pickable(int colour) const;
    QByteArray file(const QString &name) const;

    Match *m_match;
    Identity *m_identity;
    Limits m_limits;
    int m_ticks = 0;
    Listener *m_server = nullptr;
    QHostAddress m_address;
    quint16 m_port = 0;
    QByteArray m_host;   // "address:port", as a browser's Host header must say
    QString m_code, m_gameId, m_hostName, m_device;
    QJsonObject m_words;
    bool m_letting = true;
    QHash<quint64, Visitor> m_visitors;
    quint64 m_nextVisitor = 1, m_nextConn = 1;
    QHash<quint64, Conn *> m_conns;
    QHash<QHostAddress, QList<qint64>> m_recent;
    QHash<QHostAddress, int> m_misses;
    QSet<QHostAddress> m_shut;
    QJsonArray m_says;
    int m_saySerial = 0;
    qint64 m_version = 1;
    QTimer m_push, m_phones;
};
} // namespace ludo
