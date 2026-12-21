// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The hotspot (Control Panel › Network › Hotspot, the canvas board "Hotspot"):
// this computer shares its connection over Wi-Fi.
//
// - iwd's own hotspot mode: the Wi-Fi card is switched to "ap" and started
//   from a profile in /var/lib/iwd/ap (name, password, channel). iwd offers
//   WPA2 Personal only, and uses a card for one job at a time, so a computer
//   online only through that card has nothing to share.
// - iwd's own DHCP needs EnableNetworkConfiguration, which Zirah leaves to
//   systemd-networkd: /run/systemd/network/70-zirah-hotspot.network gives
//   the card 10.42.0.1/24, hands out addresses (with the uplink's names
//   servers) and shares the connection (IPMasquerade).
// - The firewall (/etc/nftables.conf): the card's name goes in the set
//   hotspot_if (devices may get an address and pass through to the
//   internet), and in hotspot_open_if when they may reach this computer too;
//   blocked devices' hardware addresses in hotspot_blocked.
// - Turns itself off when nobody has been joined for a while, and on a low
//   battery.
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSet>

class Hotspot : public QObject
{
    Q_OBJECT
public:
    explicit Hotspot(QObject *parent = nullptr);
    void load(const QJsonObject &saved);
    QJsonObject saved() const;
    void start();       // securityd starting: a hotspot left on is turned off
    void stop();        // securityd stopping

    QJsonObject status() const;
    QString turnOn();
    void turnOff(const QString &why = QStringLiteral("you"));
    // ssid, password, band (2.4 | 5), reach (internet | all), idleMinutes (0 = never),
    // batteryPercent (0 = never), meteredHint (auto | on | off), noteOnJoin
    QString set(const QJsonObject &o);
    QString newPassword() const;
    QString block(const QString &mac, bool on);
    void tick(bool metered);
    bool on() const { return m_on; }
    QString iface() const { return m_on ? m_iface : QString(); }

signals:
    void changed();
    void saveMe();
    void logged(const QString &kind, const QString &text);
    // Something for the shell to say: off-idle, off-battery, off-uplink, joined
    void note(const QString &kind, const QJsonObject &what);

private:
    struct Card {
        QString device, iface, adapter, model;   // iwd's object paths, the interface, the card's name
        bool ap = false, station = false;
    };
    struct Device {
        QString mac, ip, name;
        qint64 since = 0, bytes = 0;
    };
    QList<Card> cards() const;
    QJsonObject uplink() const;                  // {iface, kind: wired|usb|wifi|none, name, speed}
    void writeNetwork(bool metered);
    void setSets();
    void readDevices();
    void countBytes();

    QString m_ssid, m_password, m_band = QStringLiteral("2.4"), m_reach = QStringLiteral("internet"), m_meteredHint = QStringLiteral("auto");
    int m_idleMinutes = 10, m_battery = 30;
    bool m_noteOnJoin = false;
    QStringList m_blocked;                        // hardware addresses
    bool m_on = false, m_metered = false, m_fellBack = false, m_forwardWas = false;
    QString m_iface, m_device, m_error, m_uplinkIface;
    int m_channel = 0;
    qint64 m_since = 0, m_alone = 0, m_bytesAtStart = 0;
    QHash<QString, Device> m_devices;             // mac → device, while joined
    QSet<QString> m_seenEver;                     // macs that joined before (no second note)
    QHash<QString, qint64> m_flowBytes;           // conntrack tuple → bytes counted
    QHash<QString, qint64> m_ipBytes;             // device address → bytes
    QJsonArray m_hist;                            // bytes shared per minute, last 20
    qint64 m_histAt = 0, m_histBytes = -1;
    int m_ticks = 0;
};
