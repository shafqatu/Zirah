// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// zirah-chatd: Zirah Chat's service (user unit zirah-chat.service, D-Bus name
// org.zirah.ChatService for its start only). It owns Delta Chat's core
// (deltachat-rpc-server behind zirah-seal's walls, spec "chat") and keeps it
// running while the window is closed, so messages come in and say so:
//
//   - the windows talk to it over $XDG_RUNTIME_DIR/zirah-chat/chat.sock (the
//     person's own folder, 0700), one JSON-RPC line each way: what they ask
//     goes on to the core and its answer back; the core's events go to every
//     window as the notice "event"; "zirah.*" is the service's own (hello,
//     focus, settings);
//   - desktop notifications for new messages (not for the chat a window shows),
//     with Open and Mark as read; contact requests and calls say what they are;
//   - the count of unread messages on the dock's icon (LauncherEntry);
//   - every hour a whole copy of each profile's database beside it, which
//     Zirah Backup takes (the live one it leaves out), and at start the copy
//     put back when Backup brought the folder back without the live one.
#include "../core/rpcline.h"

#include <QDBusMessage>
#include <QHash>
#include <QJsonObject>
#include <QLocalServer>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QSet>
#include <QTimer>

class QLocalSocket;

namespace chat {

class Service : public QObject
{
    Q_OBJECT
  public:
    explicit Service(QObject *parent = nullptr);
    ~Service() override;
    // Starts listening and the core; an empty answer when all went well
    QString start(qintptr adoptedSocket = -1);

    static QString dataDir();        // ~/.local/share/zirah/chat
    static QString accountsDir();    // …/accounts (the core's DC_ACCOUNTS_PATH)
    static QString copiesDir();      // …/backup-copy (what Backup takes)
    static QString socketPath();     // $XDG_RUNTIME_DIR/zirah-chat/chat.sock
    static QString settingsPath();   // ~/.config/zirah/chat.json
    // Is there a profile? (zirah-chatd --login starts the service only then)
    static bool hasProfile();
    // Puts back a profile's database from its copy when Backup brought the
    // folder back without it; the profiles' folders it did that for
    static QStringList restoreCopies();

  private:
    struct Client
    {
        QPointer<QLocalSocket> socket;
        RpcLine *line = nullptr;
        int account = 0;       // the chat it shows, when its window is in front
        int chat = 0;
        bool front = false;
        bool window = false;   // a Zirah Chat window (it said so in zirah.hello)
    };

    void startEngine();
    void engineGone();
    void pumpEvents();
    void onEvent(const QJsonObject &event);
    void newClient();
    void clientRequest(Client *c, const QJsonObject &request);
    void answer(Client *c, const QJsonValue &id, const QJsonValue &result, const RpcError &error = {});
    QJsonObject hello() const;
    void broadcast(const QString &method, const QJsonValue &params);

    // Notifications
    void notifyMessage(int account, int chat, int msg);
    void notifyCall(int account, int chat, int msg, bool video);
    void closeChatNotifications(int account, int chat);
    bool shownInFront(int account, int chat) const;
    Q_SLOT void onAction(uint id, const QString &key);
    Q_SLOT void onClosed(uint id, uint reason);
    void openWindow(int account, int chat);

    // The dock's count
    void countLater();
    void sendCount(int n);

    // Backup's copies
    void copyDatabases();

    QJsonObject settings() const;
    void setSettings(const QJsonObject &changes);

    QProcess *m_engine = nullptr;
    RpcLine *m_core = nullptr;
    QString m_engineState = QStringLiteral("starting");   // starting, running, missing, stopped
    QString m_engineError;
    int m_restarts = 0;
    qint64 m_lastStart = 0;
    QLocalServer m_server;
    QList<Client *> m_clients;
    QTimer m_countTimer;
    QTimer m_copyTimer;
    int m_sentCount = -1;
    struct Shown { int account; int chat; int msg; };
    QHash<uint, Shown> m_notes;          // notification id → what it is about
    QHash<QString, uint> m_chatNote;     // "account:chat" → its notification (replaced, not piled up)
};

} // namespace chat
