#pragma once
// The firewall's door while casting: one port of ours, for one screen's
// address, through the security service (src/securityd CastDoor). The
// firewall lets nothing in by default; securityd puts "screen . port" in its
// cast_peers set only for Zirah's own Cast, only for a port it listens on,
// and takes it out when Cast stops listening or closes the door.
#include <QHostAddress>
#include <QObject>

class Door : public QObject
{
    Q_OBJECT

  public:
    explicit Door(QObject *parent = nullptr);
    ~Door() override;
    /** Asks for it without waiting; the answer only goes to the log. */
    void open(quint16 port, const QHostAddress &peer);
    void close();

  private:
    quint16 m_port = 0;
    QHostAddress m_peer;
};
