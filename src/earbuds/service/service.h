#pragma once
// Zirah's earbuds service (user unit zirah-earbuds.service, D-Bus
// org.zirah.Earbuds): AirPods and Galaxy Buds in their makers' own words,
// and earbuds and headphones of any other make as far as Bluetooth goes.
//
// On the bus: Call(method, JSON arguments) → JSON, only for Zirah's desktop
// and Control Panel; the cards only for the desktop. The signals carry no
// words, since everyone on the bus hears them.
#include "advert.h"
#include "bluez.h"
#include "channel.h"
#include "mic.h"
#include "models.h"
#include "players.h"
#include "rules.h"
#include "sound.h"
#include "store.h"

#include <QDBusContext>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QTimer>

#include <memory>

namespace earbuds
{
class AppleTalk;

class Service : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Earbuds1")
  public:
    explicit Service(QObject *parent = nullptr);
    ~Service() override;
    /** "" or why it can't run */
    QString start();

  public slots:
    Q_SCRIPTABLE QString Call(const QString &method, const QString &args);

  signals:
    Q_SCRIPTABLE void Changed();
    Q_SCRIPTABLE void Cards();
    /** A bud was held where holding means Ask Professor */
    Q_SCRIPTABLE void Held();

  private:
    struct Pair {
        Device device;
        Model model;
        std::unique_ptr<Talk> talk;
        std::unique_ptr<Channel> channel;
        std::unique_ptr<Mic> mic;
        WearRule wear;
        int worn = -1;                  // as the rule was last told
        LowRule low;
        TryRule tries;
        QTimer open;                    // until its channel is opened (again)
        QTimer talking;                 // Conversation Awareness: the music comes back if they stop saying
        bool connected = false;
        bool asked = false;             // the person asked for this connection, so no card says it's there
        bool tookOff = false;           // the stereo microphone failed: the ordinary way until they connect again
        QString busy;                   // "connecting", "disconnecting"
        // Whose sound plays through them (another device's, maybe)
        QString source;                 // whose sound plays through them
        int sourceKind = 0;             // 0 nobody's, 1 a call, 2 sound
        bool released = false, owned = false;
        qint64 readyAt = 0;
        // The case, while it's open nearby
        LidRule lid;
        Charges seen;
        bool lidOpen = false, elsewhere = false;
    };
    struct Card { QString id, kind, address; QJsonObject data; };

    QString who();
    QJsonValue answer(const QString &method, const QJsonArray &args, bool shell, QString *error);

    void sync();
    void connected(Pair &p);
    void disconnected(Pair &p);
    void openChannel(Pair &p);
    void ready(Pair &p);
    void changed(Pair &p);
    void heard(Pair &p, const Event &e);
    void wearing(Pair &p);
    void microphone(Pair &p);
    bool aac() const;
    void playingChanged(bool playing);
    void advert(const QString &address, const QByteArray &data);
    bool change(Pair &p, const QString &key, int value, QString *error);
    void connectPair(Pair &p, bool asked);

    // When they play on another device
    void giveUp(Pair &p);
    void mayTakeOver(Pair &p);
    QString otherName(const QString &address) const;

    QString card(const QString &kind, const Pair &p, const QJsonObject &data = {});
    void dropCards(const QString &kind, const QString &address);
    QJsonObject describe(Pair &p);
    Pair *pair(const QString &address);
    static bool onBattery();
    void tell();

    Store m_store;
    Bluez m_bluez;
    Players m_players;
    Sound m_sound;
    std::map<QString, std::unique_ptr<Pair>> m_pairs;      // by address, in capitals
    QList<Card> m_cards;
    int m_nextCard = 0;
    bool m_synced = false;
    bool m_debug = false;               // ZIRAH_EARBUDS_DEBUG: what the AirPods say, in the log
    QTimer m_changed, m_save, m_power;
};
}
