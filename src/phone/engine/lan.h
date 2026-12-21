#pragma once
// KDE Connect protocol 8 over the local network, written by Zirah (not
// KDE's kdeconnectd): how an Android phone with the free KDE Connect app
// and this computer find each other and talk.
//
//   Finding: each side says who it is on UDP 1716 (broadcast) when it joins a
//   network; the side that hears it connects over TCP to the port it gave
//   (1716–1764) and says who it is and whom it wants (deviceId,
//   targetDeviceId, protocol 8), unencrypted.
//   TLS: the side that connected is the TLS server, the other the client;
//   both show their certificate (self-signed, Common Name = device id). A
//   linked phone's certificate must be the one kept when it was linked;
//   an unknown one may only ask to link. Then both send their full identity
//   again inside TLS (capabilities, name, type), which must match.
//   Payloads (files, pictures) come over a second TLS connection to the
//   port the packet names; the receiver is the TLS client.
//
// Runs in the sealed engine. Rate limits: one handshake per address a
// second, 8 at once, 4 unlinked phones at most.
#include "identity.h"
#include "packet.h"

#include <QHash>
#include <QHostAddress>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QSslCertificate>
#include <QStringList>
#include <QTcpServer>
#include <QTimer>
#include <QUdpSocket>

#include <functional>

class QSslSocket;
class QFile;

namespace phone
{
struct PeerInfo
{
    QString id, name, type;   // type: phone, tablet, desktop, laptop, tv
    int protocol = 0;
    QStringList incoming, outgoing;
    QSslCertificate cert;
    QHostAddress address;
};

class Link : public QObject
{
    Q_OBJECT
  public:
    Link(QSslSocket *socket, const PeerInfo &info, QObject *parent = nullptr);
    ~Link() override;
    const PeerInfo &info() const { return m_info; }
    bool send(const Packet &p);
    void close();
    /** The payload a packet announced, into @path (written whole or removed), at most @max bytes. */
    void fetchPayload(const Packet &p, const QString &path, qint64 max, std::function<void(bool ok)> done);

  signals:
    void packet(const phone::Packet &p);
    void closed();

  private:
    void readMore();
    QSslSocket *m_socket;
    PeerInfo m_info;
    QTimer m_idle;
};

class LanProvider : public QObject
{
    Q_OBJECT
  public:
    explicit LanProvider(const Identity *me, QObject *parent = nullptr);
    ~LanProvider() override;

    /** Our identity's body for this peer (post-TLS): name, type, capabilities. */
    std::function<QJsonObject(const QString &peerId)> identityFor;
    /** The certificate kept for a linked phone; null when it isn't linked. */
    std::function<QSslCertificate(const QString &peerId)> pinned;
    /** A phone already linked now (heard again: nothing to do). */
    std::function<bool(const QString &peerId)> isLinked;
    /** Our name for the UDP and pre-TLS packets. */
    QString name;

    bool start();
    void stop();
    bool running() const { return m_server.isListening(); }
    quint16 tcpPort() const { return m_server.serverPort(); }
    /** Say who we are on every network's broadcast address (and to @extra). */
    void announce(const QList<QHostAddress> &extra = {});
    /** Connect to a phone that may be at @address (its hotspot's gateway, an address typed in). */
    void connectTo(const QHostAddress &address, quint16 port, const QString &targetId);
    /** While someone is linking a phone, unknown phones heard are connected to (to show them). */
    void setLooking(bool on) { m_looking = on; }
    bool looking() const { return m_looking; }

  signals:
    void linked(phone::Link *link);
    /** An unknown phone was heard (only while looking). */
    void heard(const QString &id, const QString &name, const QHostAddress &address);

  private:
    class Server : public QTcpServer
    {
      public:
        std::function<void(qintptr)> take;
      protected:
        void incomingConnection(qintptr fd) override { if (take) take(fd); }
    };
    void udpReady();
    void incoming(qintptr fd);
    void outgoing(QSslSocket *s, const QString &targetId);
    void tls(QSslSocket *s, bool server, const QString &expectId);
    void encrypted(QSslSocket *s, const QString &expectId);
    bool limit(const QHostAddress &a);
    void configure(QSslSocket *s);
    QJsonObject smallIdentity() const;

    const Identity *m_me;
    Server m_server;
    QUdpSocket m_udp;
    bool m_looking = false;
    int m_handshakes = 0;
    QHash<QString, qint64> m_lastTry;   // address → ms
    QSet<QString> m_busy;               // device ids being connected now
};

QByteArray identityLine(const QJsonObject &body);
}
