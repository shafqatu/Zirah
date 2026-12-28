#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Finding games on the same network, without Avahi (Zirah's Avahi only
// listens, it never announces): small UDP messages to a multicast group,
// port 8150, that never leave the network (TTL 1).
//
// A host answers "who's playing?" and says every few seconds, while it lets
// people in, what game it has: its name, the computer's name, the rules,
// the seats open, and its certificate's fingerprint, which the joiner's
// encrypted link then checks. Nothing else is in it: no code word, no
// addresses but the one it came from.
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

    // Hosting: answer and announce this game (what game() gives) until stopped
    bool host(std::function<QJsonObject()> game);
    // Looking for games: ask now and then, keep what's heard
    bool look();
    void stop();
    bool running() const { return m_socket != nullptr; }
    // Say the game changed (seats taken), or that it's gone
    void announce();
    QList<FoundGame> games() const { return m_games.values(); }
    void setPort(quint16 port) { m_port = port; }   // tests

signals:
    void gamesChanged();

private:
    bool open();
    void read();
    void send(const QJsonObject &o, const QHostAddress &to, quint16 port);
    void expire();

    QUdpSocket *m_socket = nullptr;
    std::function<QJsonObject()> m_game;
    QHash<QString, FoundGame> m_games;
    QTimer m_tick;
    QByteArray m_asker;   // our own asks, not answered by ourselves
    quint16 m_port;
    QList<qint64> m_answered;   // when we answered (at most 20 a second)
};
} // namespace ludo
