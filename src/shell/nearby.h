#pragma once
// The desktop's side of Nearby Share (src/nearby): its cards, top right with
// the security questions (SecurityPrompts.qml), and the Quick settings tile.
//
//   ask        a device wants to send: who (its key known or not), what, how big;
//              programs called out; Decline / Accept, "Always accept from …"
//   receiving  what is coming in, with Stop
//   message    a text or link sent from a phone: Copy, Open (links are never opened by themselves)
//   done       what came in, with Show in Files
//
// Cards are shown only for the real Nearby Share: the owner of
// org.zirah.Nearby must run /usr/bin/zirah-nearby, unsteered (as
// src/capture/trust.hpp checks), so another app can't draw a card that
// looks like one. Answers go back to it, and it takes them only from the
// shell.
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class NearbyAgent : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Nearby)
    QML_SINGLETON
    Q_PROPERTY(QVariantList cards READ cards NOTIFY cardsChanged)
    // Nearby Share's state for the tile: {mode, everyoneUntil, listening, network{…}, hereUntil, …}; empty when it isn't running
    Q_PROPERTY(QVariantMap status READ status NOTIFY statusChanged)

public:
    explicit NearbyAgent(QObject *parent = nullptr);

    QVariantList cards() const { return m_cards; }
    QVariantMap status() const { return m_status; }

    Q_INVOKABLE void answer(const QString &id, bool accept, bool always);
    Q_INVOKABLE void stop(const QString &sessionId);
    Q_INVOKABLE void dismiss(const QString &id);
    Q_INVOKABLE void copy(const QString &text);
    Q_INVOKABLE void openLink(const QString &url);
    Q_INVOKABLE void showFiles(const QString &path);
    /** off | known | everyone */
    Q_INVOKABLE void setMode(const QString &mode);
    /** Nearby Share's window, on a page: send | received | devices | who | how */
    Q_INVOKABLE void openApp(const QString &page = {});

signals:
    void cardsChanged();
    void statusChanged();

private slots:
    void onAsking(const QString &json);
    void onAskDone(const QString &id);
    void onMessage(const QString &json);
    void onReceived(const QString &json);
    void onChanged();

private:
    bool genuine();
    void refresh();
    void addCard(const QVariantMap &card);
    void removeCard(const QString &id);
    void call(const QString &method, const QVariantList &args);

    QVariantList m_cards;
    QVariantMap m_status;
    QTimer m_refresh;
};
