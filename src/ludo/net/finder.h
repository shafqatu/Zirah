#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Finding games on the same network, without Avahi (Zirah's Avahi only
// listens, it never announces): small UDP messages to a multicast group,
// port 8150, that never leave the network (TTL 1).
//
// A host says every few seconds, while it lets people nearby in, what game
// it has: its name, the computer's name, the rules, the seats open, and its
// certificate's fingerprint, which the joiner's encrypted link then checks.
// Nothing else is in it: no code word, no addresses but the one it came
// from. Looking only listens: a joiner sends nothing.
//
// The firewall opens port 8150 for Ludo only on a network the person trusts,
// or while they opened it here for a game (securityd's isLudoDoor).
#include <QHash>
#include <QHostAddress>
#include <QJsonObject>
#include <QObject>
#include <QTimer>

#include <functional>

class QUdpSocket;

namespace ludo
{
struct FoundGame
{
    QString id, name, device, kind, fingerprint;
    int open = 0;
    bool started = false;
    QHostAddress address;
    quint16 port = 0;
    qint64 seen = 0;
};

class Finder : public QObject
{
    Q_OBJECT

public:
    explicit Finder(QObject *parent = nullptr);
    ~Finder() override;
    static QHostAddress group();

    // Hosting: announce this game (what game() gives) every few seconds until stopped
    bool host(std::function<QJsonObject()> game);
    // Looking for games: listen, keep what's heard (it sends nothing)
    bool look();
    void stop();
    bool running() const { return m_socket != nullptr; }
    // Say the game changed (seats taken), or that it's gone
    void announce();
    QList<FoundGame> games() const { return m_games.values(); }
    void setPort(quint16 port) { m_port = port; }   // tests
    // The card a host's announcements go out on (the network's, as securityd
    // says it): with no default route the kernel has nowhere to send them
    // otherwise ("Network is unreachable"). "" or one it can't use: the
    // kernel's choice, as before.
    void setInterface(const QString &name);

signals:
    void gamesChanged();

private:
    void useInterface();
    QString m_interface;
    bool open();
    void read();
    void send(const QJsonObject &o, const QHostAddress &to, quint16 port);
    void expire();

    QUdpSocket *m_socket = nullptr;
    std::function<QJsonObject()> m_game;
    QHash<QString, FoundGame> m_games;
    QTimer m_tick;
    quint16 m_port;
};
} // namespace ludo
