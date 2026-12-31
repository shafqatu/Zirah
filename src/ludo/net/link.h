#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// This computer's link to a game on another Zirah computer: TLS to its port
// 8150, its certificate checked against the fingerprint it announced (or,
// for a typed address, the one it showed the first time, for as long as the
// game lasts). Ours goes along, so the host knows us again when the Wi-Fi
// drops us and we come back: the same seat, pieces and all.
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QTimer>

#include "wire.h"

class Identity;
class QSslSocket;

namespace ludo
{
class Link : public QObject
{
    Q_OBJECT

public:
    explicit Link(Identity *identity, QObject *parent = nullptr);
    ~Link() override;

    void connectTo(const QHostAddress &address, quint16 port, const QString &fingerprint);
    // Ask for a seat (after the room came)
    void ask(const QString &name, int seat, const QString &code, const QString &device);
    void roll() { send({{"t", "roll"}}); }
    // roll: which of the turn's rolls (Match::rolls()); -1, the first that
    // moves anything. left: how many rolls the state we show has (the host
    // refuses a move from a state older than its last move)
    void move(int piece, int roll = -1, int left = -1)
    {
        QJsonObject m{{"t", "move"}, {"piece", piece}, {"roll", roll}};
        if (left >= 0) m.insert(QStringLiteral("left"), left);
        send(m);
    }
    void say(const QString &reaction) { send({{"t", "say"}, {"r", reaction}}); }
    void takeBack() { send({{"t", "back"}}); }   // the host let the computer play for us: ours again
    void leave();

    // connecting | room | asking | in | lost | no | closed | failed
    QString status() const { return m_status; }
    QString why() const { return m_why; }
    QJsonObject room() const { return m_room; }
    QJsonObject state() const { return m_state; }
    QJsonArray says() const { return m_says; }
    int you() const { return m_you; }
    QString hostName() const { return m_hostName; }
    QString address() const;

signals:
    void changed();

private:
    void open();
    void read();
    void send(const QJsonObject &m);
    void setStatus(const QString &s, const QString &why = {});
    void gone();

    Identity *m_identity;
    QSslSocket *m_socket = nullptr;
    FrameReader m_frames;
    QHostAddress m_address;
    quint16 m_port = 0;
    QString m_fingerprint;
    QString m_status, m_why, m_hostName;
    QJsonObject m_room, m_state;
    QJsonArray m_says;
    int m_you = -1;
    QJsonObject m_hello;   // what we asked with, again after dropping off
    qint64 m_heard = 0, m_lostAt = 0;
    QTimer m_beat, m_retry;
};
} // namespace ludo
