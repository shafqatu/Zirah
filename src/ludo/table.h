#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Ludo's window and its game: the QML singleton "Ludo".
//
// This computer either hosts (it keeps the one true game, engine/match.h,
// and opens its door, net/host.h, for people nearby), plays at this computer
// only, or joins someone else's game (net/link.h) and only shows what that
// host sends. The window draws every one of them from state, the same JSON
// the host sends everyone.
#include "engine/match.h"
#include "identity.h"

#include <QHostAddress>
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

namespace ludo
{
class Finder;
class Host;
class Link;
}

class Table : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Ludo)
    QML_SINGLETON
    // "" (nothing yet) | setup (New game) | host | local (here only) | guest
    Q_PROPERTY(QString role READ role NOTIFY changed)
    Q_PROPERTY(QVariantMap state READ state NOTIFY changed)
    Q_PROPERTY(QVariantList you READ you NOTIFY changed)        // colours played at this computer
    Q_PROPERTY(bool myTurn READ myTurn NOTIFY changed)          // one of them has the turn, and isn't the computer's now
    Q_PROPERTY(QString myName READ myName WRITE setMyName NOTIFY nameChanged)
    Q_PROPERTY(QString device READ device CONSTANT)             // this computer's name
    Q_PROPERTY(QVariantMap door READ door NOTIFY doorChanged)
    Q_PROPERTY(QVariantList visitors READ visitors NOTIFY visitorsChanged)
    Q_PROPERTY(QVariantList games READ games NOTIFY gamesChanged)
    Q_PROPERTY(bool looking READ looking NOTIFY gamesChanged)
    Q_PROPERTY(QVariantMap join READ join NOTIFY joinChanged)
    Q_PROPERTY(QVariantList scores READ scores NOTIFY scoresChanged)
    Q_PROPERTY(QVariantList says READ says NOTIFY changed)
    Q_PROPERTY(bool sound READ sound WRITE setSound NOTIFY soundChanged)
    Q_PROPERTY(bool wooden READ wooden WRITE setWooden NOTIFY soundChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
    Q_PROPERTY(QVariantList dropped READ dropped NOTIFY changed)   // seats whose player dropped off, not yet seen to

public:
    explicit Table(QObject *parent = nullptr);
    ~Table() override;

    QString role() const { return m_role; }
    QVariantMap state() const;
    QVariantList you() const;
    bool myTurn() const;
    QString myName() const { return m_name; }
    void setMyName(const QString &name);
    QString device() const { return m_device; }
    QVariantMap door() const;
    QVariantList visitors() const;
    QVariantList games() const;
    bool looking() const;
    QVariantMap join() const;
    QVariantList scores() const;
    QVariantList says() const;
    bool sound() const { return m_sound; }
    void setSound(bool on);
    bool wooden() const { return m_wooden; }
    void setWooden(bool on);
    QString problem() const { return m_problem; }
    QVariantList dropped() const;

    // A new game: the seats and rules as they were last time
    Q_INVOKABLE void newGame();
    // A seat: kind you | here | nearby | computer | empty; level 0–2 for the computer
    Q_INVOKABLE void setSeat(int colour, const QString &kind, int level = 1, const QString &name = {});
    Q_INVOKABLE void setRules(const QVariantMap &rules);
    Q_INVOKABLE QVariantMap rules() const;
    // Play at this computer only, no door
    Q_INVOKABLE void playHereOnly();
    // The waiting room: the door opens (letNearby: games nearby show it too)
    Q_INVOKABLE void openRoom(bool letNearby);
    // On a network that isn't trusted: open Ludo's door here, for this game
    Q_INVOKABLE void openHere();
    Q_INVOKABLE void letIn(int visitor, bool yes);
    Q_INVOKABLE void startGame();
    Q_INVOKABLE void stopLetting();
    Q_INVOKABLE void endGame();
    Q_INVOKABLE void again();
    Q_INVOKABLE void leave();   // back to the start (a guest leaves the game)

    // The seat at this computer whose turn it is
    Q_INVOKABLE void roll();
    Q_INVOKABLE void move(int piece, int roll = -1);   // roll: which of the turn's rolls (state's rolls)
    Q_INVOKABLE void say(const QString &reaction);
    // Someone dropped off: wait for them, or go on with the computer
    Q_INVOKABLE void waitFor(int colour);
    // "Let the computer play for NAME" (the host), or taking the seat back
    Q_INVOKABLE void handOver(int colour, bool on);
    Q_INVOKABLE void keepGoing(int colour);

    // Joining
    Q_INVOKABLE void look(bool on);
    Q_INVOKABLE void joinGame(const QString &id);
    // An address (192.168.1.20 or with :8150) or a code word of a game nearby
    Q_INVOKABLE QString joinTyped(const QString &text);
    Q_INVOKABLE void askSeat(const QString &name, int colour, const QString &code);
    Q_INVOKABLE void cancelJoin();

    Q_INVOKABLE void forgetScores();
    // A made-up game for pictures (--demo): new | room | rules | join | play | drop | won.
    // Nothing opens on the network.
    Q_INVOKABLE void demo(const QString &view);
    // Words for the computer's level and a log line (also the phone page's)
    Q_INVOKABLE QString shortFingerprint() const;
    // A line of Last moves as a sentence (engine/lines.h): who acted and,
    // for "sent", whose piece went home, each 0 by name, 1 the one reading
    // it, 2 a computer player; their names (for "away", other is the colour)
    Q_INVOKABLE QString lineText(const QString &kind, int who, int other, const QString &whoName, const QString &otherName) const;

signals:
    void changed();
    void nameChanged();
    void doorChanged();
    void visitorsChanged();
    void gamesChanged();
    void joinChanged();
    void scoresChanged();
    void soundChanged();
    void problemChanged();
    // For the window: a sound, a reaction to show, someone asking
    void happened(const QVariantMap &line);
    void reacted(int colour, const QString &reaction);
    void asked(const QString &name, int colour);

private Q_SLOTS:
    // (a slot: securityd's Changed reaches it over D-Bus)
    void followNetwork();

private:
    void applyDoor();
    QHostAddress lanAddress() const;
    void hostChanged();
    void saveSetup();
    void loadSetup();
    void recordScores(int winner);
    void loadScores();
    void setProblem(const QString &p);
    void closeAll();
    void shutDoor();
    bool localSeat(int colour) const;
    void makeLink(const QHostAddress &address, quint16 port, const QString &fingerprint);
    void linkChanged();
    int localTurn() const;
    QJsonObject phoneWords() const;

    QString m_role;
    QString m_name, m_device;
    Identity m_identity;
    bool m_identityLoaded = false;
    ludo::Match *m_match = nullptr;
    ludo::Host *m_host = nullptr;
    ludo::Finder *m_finder = nullptr;
    ludo::Link *m_link = nullptr;
    bool m_letNearby = true;
    // The network now (securityd's): id iface/gateway, name, trusted; opened here for this game
    QString m_netId, m_netName, m_hereNet;
    bool m_trusted = false, m_securityd = false;
    QHostAddress m_address;
    QVariantList m_scores;
    QSet<int> m_seenDrops;
    bool m_sound = true, m_wooden = false;
    QString m_problem;
    QJsonObject m_lastState;   // a guest's last state (or the host's after the end)
    qint64 m_lastLog = 0;
    int m_lastSay = 0;
    qint64 m_recorded = 0;   // the game (its start) a guest's scores were kept for
    QString m_joinCode;      // typed code word, for the host to check
    QTimer m_netPoll;
    QString m_demo;
    QVariantMap m_demoDoor, m_demoJoin;
    QVariantList m_demoVisitors, m_demoGames;
};
