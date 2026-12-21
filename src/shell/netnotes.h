#pragma once
// The network's notes, as notifications with buttons (the canvas boards
// "VPN" step "Top bar", "Hotspot" step "Quick settings" and "Metered
// networks" step "When you join"). Zirah's security service sends them
// (NetNote on org.zirah.Security1; NetExtras::note) and says each only
// once; this turns them into words:
//
//   vpn-dropped          "Brightline VPN dropped" · Stop blocking, Use another VPN
//                        (gone again by itself when the VPN is back or off)
//   metered              "Sam’s phone is metered" · It isn’t metered, OK
//   plan                 "8 GB of 10 GB used on Sam’s phone" · See data used
//   hotspot-off-idle     "Hotspot turned itself off" · Turn on again
//   hotspot-off-battery  "Hotspot off to save battery" · Turn on anyway
//   hotspot-off-uplink   "Hotspot turned off"
//   hotspot-joined       "A device joined your hotspot"
//
// A note of the same kind replaces the one before it.
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QVariantMap>

#include <functional>

class NetExtras;

class NetNotes : public QObject
{
    Q_OBJECT
public:
    explicit NetNotes(NetExtras *extras, QObject *parent = nullptr);

private:
    void onNote(const QString &kind, const QVariantMap &what);
    void onChanged();
    using Act = std::function<void(const QString &key)>;
    // actions: key, label pairs ("default" with no label is a click on the note)
    void say(const QString &kind, const QString &summary, const QString &body, const QStringList &actions, Act act, bool urgent = false);
    void openPage(const QString &page);
    QString iconPath() const;

    NetExtras *m_extras;
    QHash<uint, Act> m_acts;             // the notes on show (their buttons are ours)
    QHash<QString, uint> m_byKind;       // one note of each kind at a time
    bool m_hooked = false;
};
