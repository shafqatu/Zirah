#pragma once
// The desktop's side of Zirah Phone (src/phone): the teal phone item in the
// top bar and its panel, the phone's cards top right (texts with a reply,
// notifications, calls, pairing, a phone's hotspot, files and the shared
// clipboard), the lock screen's counts, and the shared clipboard itself:
// copies here go to linked phones (never a secret: ClipboardWatch marks
// them), copies on the phone come onto the clipboard here.
//
// Only for the real phone link: the owner of org.zirah.Phone must run
// /usr/libexec/zirah-phone-bridge, unsteered (src/capture/trust.hpp). The
// bridge in turn answers the cards' calls only from this shell. Nothing runs
// while no phone is linked (~/.config/zirah/phone.json has none) and the
// service isn't up.
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class PhoneLink : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(PhoneLink)
    QML_SINGLETON
    // {name, phones: [{id, kind, name, here, battery, charging, signal, media, unread, notes, ringing, iphone…}], network…}; empty while off
    Q_PROPERTY(QVariantMap status READ status NOTIFY statusChanged)
    Q_PROPERTY(QVariantList phones READ phones NOTIFY statusChanged)
    // The cards to show (newest first), each {id, kind, phone, phoneName, …}; a clipboard card has no text
    Q_PROPERTY(QVariantList cards READ cards NOTIFY cardsChanged)
    // The lock screen's words: [{phone, count}] (never names or text)
    Q_PROPERTY(QVariantList lockCounts READ lockCounts NOTIFY cardsChanged)
    // The card being answered now (its reply box takes the keyboard), "" none
    Q_PROPERTY(QString replying READ replying NOTIFY replyingChanged)
    Q_PROPERTY(QVariantMap replyCard READ replyCard NOTIFY replyingChanged)

  public:
    explicit PhoneLink(QObject *parent = nullptr);
    QVariantMap status() const { return m_status; }
    QVariantList phones() const { return m_status.value(QStringLiteral("phones")).toList(); }
    QVariantList cards() const { return m_cards; }
    QVariantList lockCounts() const;
    QString replying() const { return m_replying; }
    QVariantMap replyCard() const;

    Q_INVOKABLE void startReply(const QString &cardId);
    Q_INVOKABLE void cancelReply();
    Q_INVOKABLE void sendReply(const QString &text);
    /** A notification's own button, or an iPhone's "positive"/"negative" */
    Q_INVOKABLE void act(const QString &cardId, const QString &action);
    Q_INVOKABLE void dismiss(const QString &cardId);
    Q_INVOKABLE void mute(const QString &phone);
    Q_INVOKABLE void ring(const QString &phone, bool on);
    Q_INVOKABLE void media(const QString &phone, const QString &action);
    Q_INVOKABLE void answerPair(const QString &cardId, bool yes);
    Q_INVOKABLE void answerHotspot(const QString &cardId, bool yes);
    Q_INVOKABLE void undoClipboard(const QString &cardId);
    Q_INVOKABLE void copy(const QString &text);
    Q_INVOKABLE void openLink(const QString &url);
    Q_INVOKABLE void showFile(const QString &path);
    /** The Phone window, on a page (messages, notifications, phone…) */
    Q_INVOKABLE void openApp(const QString &page = {}, const QString &phone = {});
    /** Send what's on the clipboard now to the phones, by hand (the panel's button) */
    Q_INVOKABLE void sendClipboard();

  signals:
    void statusChanged();
    void cardsChanged();
    void replyingChanged();

  private slots:
    void onChanged();
    void onCards();
    void onOwnerChanged(const QString &name, const QString &oldOwner, const QString &newOwner);

  private:
    bool linked() const;
    bool genuine();
    void refresh();
    void fetchCards();
    void call(const QString &method, const QVariantList &args);
    QVariantMap card(const QString &id) const;
    void dropCard(const QString &id);
    void copiedHere(const QString &text, bool secret);
    void watchClipboard();

    QVariantMap m_status;
    QVariantList m_cards;
    QString m_replying;
    QSet<QString> m_applied;          // clipboard cards already put on the clipboard
    QHash<QString, QString> m_before; // clipboard card → what was there before (for Undo)
    QString m_lastCopy;               // the last copy seen here (not secret)
    bool m_watching = false;
    QTimer m_refresh, m_cardTimer;
};
