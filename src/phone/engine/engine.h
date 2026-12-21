#pragma once
// The phone link's engine: everything that reads what phones send, behind
// zirah-seal's walls (README.md). It speaks KDE Connect to Android phones
// itself (lan.h); an iPhone's bytes and files reach it through the bridge
// (ANCS notifications, MAP's bMessages, PBAP's names). It keeps the linked
// phones, their messages (store.h, encrypted) and the cards for the
// desktop, and answers the calls the bridge lets through.
#include "ancs.h"
#include "identity.h"
#include "lan.h"
#include "store.h"
#include "vault.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>

namespace phone
{
class FrameLink;

class Engine : public QObject
{
    Q_OBJECT
  public:
    struct Paths
    {
        QString settings;   // ~/.config/zirah/phone.json
        QString data;       // ~/.local/share/zirah/phone (identity/, messages/)
        QString run;        // $XDG_RUNTIME_DIR/zirah-phone (icons/, obex/)
        QString shares;     // ~/Downloads/Nearby
    };
    Engine(const Paths &paths, QObject *parent = nullptr);
    ~Engine() override;
    bool start();
    void attach(FrameLink *bridge);
    /** The message key from the keyring (or none: messages stay in memory). */
    void setKey(QByteArray &key);

    // The calls (README.md "Calls"); who: shell, own (Zirah's apps), lock
    QJsonValue call(const QString &method, const QJsonArray &args, const QString &who, QString *error);

  signals:
    void changed();
    void cardsChanged();

  private:
    struct Phone
    {
        QString id, kind, name, model;   // kind: android | iphone
        QString cert;                    // PEM (Android)
        QString address;                 // Bluetooth (iPhone)
        qint64 linkedAt = 0;
        QJsonObject shares, apps;
        // now
        QPointer<Link> link;
        qint64 since = 0, lastSeen = 0;
        int battery = -1;
        bool charging = false;
        QJsonObject signal, media, iphone;   // iphone: {bt, map, ancs, mapSince, gone}
        QJsonArray notes;                    // the notifications showing on the phone
        QJsonArray batteryToday;             // [[ms, level, charging]…]
        bool ringing = false;
        QHash<QString, QString> appNames;    // ANCS app id → name
        QSet<QString> asked;                 // conversations asked for, not answered yet
    };

    // settings
    void loadSettings();
    void saveSettings();
    QJsonObject phoneJson(const Phone &p, bool full) const;
    bool share(const Phone &p, const char *key) const;
    Phone *find(const QString &id);
    QJsonObject identityFor(const QString &peerId);

    // Android (android.cpp)
    void linked(Link *link);
    void packet(const QString &phone, const Packet &p);
    void pairPacket(Link *link, const Packet &p);
    void onLinked(Phone &ph);
    void onNotification(Phone &ph, const Packet &p);
    void onMessages(Phone &ph, const Packet &p);
    void onTelephony(Phone &ph, const Packet &p);
    void onClipboard(Phone &ph, const Packet &p);
    void onShare(Phone &ph, const Packet &p);
    void onContacts(Phone &ph, const Packet &p);
    void onMedia(Phone &ph, const Packet &p);
    void onAttachment(Phone &ph, const Packet &p);
    void fetchIcon(Phone &ph, const Packet &p, const QString &noteId);
    bool sendTo(const QString &phone, const QString &type, const QJsonObject &body = {});

    // iPhone (iphone.cpp)
    void bridgeFrame(const QJsonObject &f);
    void gatt(Phone &ph, const QString &ch, const QByteArray &bytes);
    void ancsNext(Phone &ph);
    void mapMessage(Phone &ph, const QString &file);
    void mapPushed(const QString &id, bool ok);
    void pbapNames(Phone &ph, const QString &file);
    void tellBridgePhones();

    // messages
    QJsonObject message(Phone &ph, const QString &thread, const QJsonObject &m, bool *isNew);
    void addCard(QJsonObject card);
    void dropCards(const QString &phone, const QString &kind, const QString &ref);
    QString nameFor(const QString &phone, const QString &number);
    void count(Phone &ph, const QString &app, bool shown);
    void touched(const QString &phone);

    // calls (engine.cpp)
    QJsonValue status(const QString &who);
    QJsonValue threads(const QString &phone);
    QJsonValue thread(const QString &phone, const QString &thread, bool older);
    QJsonValue send(const QJsonObject &o, QString *error);
    QJsonValue picture(const QString &phone, const QString &key);
    QString exportThread(const QString &phone, const QString &thread);
    void unlink(const QString &phone);
    bool pairAnswer(const QString &phone, bool yes);   // false: a yes to a request that is gone
    void startPairing(const QString &phone);
    void hotspotCheck();

    Paths m_paths;
    Identity m_me;
    Vault m_vault;
    Store m_store;
    LanProvider m_lan;
    QPointer<FrameLink> m_bridge;
    QString m_name, m_keyState = QStringLiteral("waiting");   // waiting | keyring | memory
    QHash<QString, Phone> m_phones;
    // Unknown phones heard while linking, and pairing in progress
    struct Pending { QString id, name, model, key; qint64 timestamp = 0; bool theyAsked = false; QPointer<Link> link; qint64 at = 0; };
    QHash<QString, Pending> m_pending;
    QHash<QString, QJsonObject> m_heard;
    QJsonArray m_cards;
    QJsonObject m_net;
    QJsonObject m_btDevices;   // address → {name, paired, connected, apple}
    QString m_btName;          // this computer's Bluetooth name
    QJsonObject m_bt;          // its adapter: {} (not known yet) or {present, on, visible, notes}
    QJsonArray m_hotspots;     // {network, phone, name, at}
    QStringList m_hotspotAsked;
    QHash<QString, int> m_hotspotTries;
    qint64 m_lookingUntil = 0, m_visibleUntil = 0;
    QString m_lastClip;
    qint64 m_lastClipAt = 0;
    QHash<QString, QJsonObject> m_pushes;   // map push id → {phone, thread, key}
    QHash<QString, ancs::Reassembler> m_ancs;
    QHash<QString, QList<quint32>> m_ancsQueue;
    QHash<QString, quint32> m_ancsAsking;
    QTimer m_flush, m_tick, m_announce, m_changed, m_ancsTimer;
    int m_cardSeq = 0;
};
}
