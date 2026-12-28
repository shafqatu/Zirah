// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Zirah Chat's window, its half of the line to zirah-chatd (../daemon/chatd.h):
// one socket in $XDG_RUNTIME_DIR/zirah-chat, over which the window asks Delta
// Chat's core what it shows and gets the core's events. In QML: the singleton
// Chat. The window is sealed (no network, no D-Bus); files the person sends
// go through the outbox the core can read, received ones are saved into the
// home folder's own folders and opened through zirah-open.
#include "../core/rpcline.h"

#include <QJSValue>
#include <QLocalSocket>
#include <QObject>
#include <QTimer>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

class ChatApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Chat)
    QML_SINGLETON
    // Is the service there: connecting, ready, gone (it can't be reached)
    Q_PROPERTY(QString link READ link NOTIFY linkChanged)
    // The core: starting, running, missing (not installed), stopped
    Q_PROPERTY(QString engine READ engine NOTIFY linkChanged)
    Q_PROPERTY(int account READ account NOTIFY accountChanged)
    // The profile has a relay (set up)
    Q_PROPERTY(bool ready READ ready NOTIFY accountChanged)
    Q_PROPERTY(QVariantMap me READ me NOTIFY meChanged)
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)

  public:
    static ChatApp *instance();
    static ChatApp *create(QQmlEngine *, QJSEngine *);
    void setOptions(const QStringList &args);
    void start();
    void handleArguments(const QStringList &args);

    QString link() const { return m_link; }
    QString engine() const { return m_engine; }
    int account() const { return m_account; }
    bool ready() const { return m_ready; }
    QVariantMap me() const { return m_me; }
    QVariantMap settings() const { return m_settings; }

    // A core method, its answer to callback(result, error) (error "" when it went well)
    Q_INVOKABLE void call(const QString &method, const QJSValue &params, const QJSValue &callback = QJSValue());
    // The chat this window shows, and whether it's in front (no notifications for it then)
    Q_INVOKABLE void focus(int chat, bool front);
    Q_INVOKABLE void setSetting(const QString &key, const QVariant &value);
    // After setting up, or a profile changed: read the profile again
    Q_INVOKABLE void refreshMe();
    Q_INVOKABLE void restartEngine();

    // Files: one to send, copied into the outbox (its path there, or "" and why in lastError)
    Q_INVOKABLE QString stage(const QString &path);
    // A new empty folder in the outbox, for the core to write into (a backup file)
    Q_INVOKABLE QString outboxFolder(const QString &kind);
    // A staged file (and its folder) gone, once it isn't needed
    Q_INVOKABLE void dropStaged(const QString &path);
    // A received file saved into Downloads (the path it got, or "")
    Q_INVOKABLE QString saveCopy(const QString &blob, const QString &name);
    Q_INVOKABLE QString saveAs(const QString &blob, const QString &folder, const QString &name);
    // Saved, then opened in its default app (zirah-open)
    Q_INVOKABLE QString openFile(const QString &blob, const QString &name);
    Q_INVOKABLE void showInFolder(const QString &path);
    Q_INVOKABLE void openLink(const QString &url);
    Q_INVOKABLE void openHelp();
    Q_INVOKABLE QVariantList places() const;
    Q_INVOKABLE QVariantList listFolder(const QString &path) const;
    Q_INVOKABLE QString fileUrl(const QString &path) const;
    Q_INVOKABLE QString humanSize(qint64 bytes) const;
    Q_INVOKABLE bool exists(const QString &path) const;
    // The person's name from the account (as at the login screen)
    Q_INVOKABLE QString realName() const;
    Q_INVOKABLE void copyText(const QString &text);
    Q_INVOKABLE QString pasteText() const;
    // "13:05", "Yesterday", "Mon", "3 Dec", "3 Dec 2025" for a core time (seconds)
    Q_INVOKABLE QString when(qint64 seconds, bool inList) const;
    Q_INVOKABLE QString dayLabel(qint64 seconds) const;
    // Why the last stage() or save didn't work
    Q_INVOKABLE QString lastError() const { return m_error; }

  signals:
    void linkChanged();
    void accountChanged();
    void meChanged();
    void settingsChanged();
    // One of the core's events for this profile: kind and its fields
    void event(const QString &kind, const QVariantMap &event);
    // Show this chat (a notification's Open, or --open)
    void openChat(int chat);

  private:
    explicit ChatApp(QObject *parent = nullptr);
    void connectNow();
    void onConnected();
    void onNotice(const QString &method, const QJsonValue &params);
    void pickAccount();
    QString socketPath() const;

    QLocalSocket *m_socket = nullptr;
    chat::RpcLine *m_line = nullptr;
    QTimer m_retry;
    QString m_link = QStringLiteral("connecting");
    QString m_engine = QStringLiteral("starting");
    int m_account = 0;
    bool m_ready = false;
    QVariantMap m_me;
    QVariantMap m_settings;
    QString m_error;
    QString m_outbox;
    int m_pendingOpen = 0;
    int m_focusChat = 0;
    bool m_focusFront = false;
};
