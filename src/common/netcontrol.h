#pragma once
// Wi-Fi and wired networks, for Control Panel › Network and Quick settings
// (the canvas board "Network, Bluetooth and Sound"). Wi-Fi is iwd's
// (net.connman.iwd on the system bus; people in the netdev group may use it),
// addresses come from systemd-networkd, names (DNS) from systemd-resolved.
// Joining a network that needs a password asks through the shell, which is
// iwd's agent (src/shell/wifiagent.cpp), so the question looks the same from
// Control Panel, Quick settings or anywhere else.
//
// Turning Wi-Fi on does what it takes (docs/design.md, "When Wi-Fi stops"):
// it lifts a soft block of the radio (rfkill: the aeroplane key the kernel
// answers, Fn+F3 on an Acer, or a program), turns the card on (iwd), and
// restarts a card that stopped answering (zirah-wifi-helper restart). For a
// hard block, which only the computer's own key or switch can lift, it says
// so plainly (blockedWords) instead of doing nothing.
#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QFileSystemWatcher;
class QSocketNotifier;

class NetControl : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Network)
    QML_SINGLETON
    Q_PROPERTY(bool wifiPresent READ wifiPresent NOTIFY changed)   // a Wi-Fi device and iwd
    Q_PROPERTY(bool powered READ powered NOTIFY changed)           // Wi-Fi on
    Q_PROPERTY(bool scanning READ scanning NOTIFY changed)
    // connected | connecting | disconnected | roaming | disconnecting | off
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // Networks in range, the connected one first, then by signal:
    // [{path, name, type: open|psk|8021x|wep, security, bars 0-4, dbm, known, connected, autoConnect, canJoin}]
    Q_PROPERTY(QVariantList networks READ networks NOTIFY changed)
    // The connected network (empty when none): {name, type, bars, security, autoConnect}
    Q_PROPERTY(QVariantMap current READ current NOTIFY changed)
    // Every network this computer keeps, in range or not, the last used first:
    // [{path, name, type, autoConnect, inRange, connected, lastUsed (ms, 0 = never)}]
    Q_PROPERTY(QVariantList saved READ saved NOTIFY changed)
    // Wired: {present, connected, iface, speed (Mb/s), address}
    Q_PROPERTY(QVariantMap wired READ wired NOTIFY changed)
    // Why the last join failed, in plain words ("" if it didn't)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // A network being joined now (its path), for a spinner
    Q_PROPERTY(QString joining READ joining NOTIFY changed)
    // Why the radio is off when it isn't Zirah's switch (rfkill, src/common/radioswitch.h):
    // "" (it isn't), "soft" (the switch lifts it), "hard" (only the computer's own key or switch can)
    Q_PROPERTY(QString blocked READ blocked NOTIFY changed)
    // For a hard block, what to do, in plain words ("Press Fn+F3…"); "" otherwise
    Q_PROPERTY(QString blockedWords READ blockedWords NOTIFY changed)
    // "Restarting Wi-Fi…" while the switch restarts a card that stopped answering; "" otherwise
    Q_PROPERTY(QString busy READ busy NOTIFY changed)

public:
    explicit NetControl(QObject *parent = nullptr);
    ~NetControl() override;

    // By the device: iwd takes the station away while Wi-Fi is off, and the
    // switch that turns it on again has to stay. Also while a radio switch
    // holds the card off, or the card is in the computer but stopped answering
    bool wifiPresent() const { return !m_device.isEmpty() || m_cardHere; }
    bool powered() const { return m_powered; }
    QString blocked() const;
    QString blockedWords() const;
    QString busy() const;
    bool scanning() const { return m_scanning; }
    QString state() const { return m_state; }
    QVariantList networks() const { return m_networks; }
    QVariantList saved() const { return m_saved; }
    QVariantMap current() const;
    QVariantMap wired() const { return m_wired; }
    QString error() const { return m_error; }
    QString joining() const { return m_joining; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setPowered(bool on);
    Q_INVOKABLE void scan();
    Q_INVOKABLE void join(const QString &path);
    Q_INVOKABLE void joinHidden(const QString &name);
    Q_INVOKABLE void disconnectWifi();
    // Saved networks, by name
    Q_INVOKABLE void forget(const QString &name);
    Q_INVOKABLE void setAutoConnect(const QString &name, bool on);
    // One of `saved`, by its path: two can have the same name (one open, one not)
    Q_INVOKABLE void forgetSaved(const QString &path);
    // Everything about the connected network: signal, security, mode, rate,
    // address, router, names, hardware address
    Q_INVOKABLE QVariantMap details();
    Q_INVOKABLE void clearError();

    // The desktop (zirah-shell) only, before any NetControl: a Wi-Fi card that
    // falls over by itself while on (radioswitch::wifiCardLostSettings) is
    // restarted without being asked, at most once in two minutes. One
    // NetControl of the program does it
    static void mendCardsInThisProgram();

signals:
    void changed();

private slots:
    void propertiesChanged();

private:
    void readObjects(const QByteArray &json);
    void readOrder(const QByteArray &json);
    void readWired();
    void readRadio();
    void setError(const QString &e);
    // Turning on, one step at a time, until it's on, or there's nothing more the switch can do
    void keepTurningOn();
    void powerUp();
    void restartCard();
    void giveUp();
    // Turns on (restarting the card) if it fell over by itself; wasOn: it was on before this look
    void mendIfFallen(bool wasOn);
    // Another program (or another NetControl here) restarting the card: its note (radioswitch::restartNote)
    void readRestartNote();
    QString knownPath(const QString &name) const;

    QTimer m_debounce, m_poll;
    QTimer m_wiredSoon;                    // after the kernel says a link or an address changed
    int m_linkFd = -1;                     // rtnetlink, for those changes
    QSocketNotifier *m_linkNotifier = nullptr;
    QString m_device, m_station;          // object paths (the same object in iwd)
    QString m_adapter;                    // iwd's for the card (its radio switch)
    QString m_iface, m_connectedPath, m_state = QStringLiteral("off");
    bool m_powered = false, m_scanning = false;
    QVariantMap m_networkInfo;            // path → {name, type, known, connected}
    QVariantMap m_known;                  // name → {path, autoConnect, type}
    QVariantList m_networks, m_saved;
    QVariantMap m_wired;
    QString m_error, m_joining;
    // The radio's switches (rfkill), and their changes as /dev/rfkill tells them
    bool m_soft = false, m_hard = false, m_anySoft = false, m_radioCard = false, m_cardHere = false;
    bool m_seenWifi = false;               // Wi-Fi had a device since this program started
    int m_rfkillFd = -1;
    QSocketNotifier *m_rfkillNotifier = nullptr;
    // Turning on: asked when (m_wantOn), the soft block just lifted (m_settle:
    // iwd needs a moment), the card being turned on or restarted
    bool m_wantOn = false, m_poweringUp = false, m_restarted = false, m_restarting = false;
    int m_powerTries = 0;
    QElapsedTimer m_wantSince;
    QElapsedTimer m_lastMend;              // the last time a card that fell over was restarted unasked
    bool m_elsewhere = false;              // someone else is restarting the card ("Restarting Wi-Fi…" here too)
    QString m_runtimeDir, m_who;           // where the note goes, and who this NetControl is in it
    QFileSystemWatcher *m_notes = nullptr;
    QTimer m_noteAge;                      // a note left behind stops counting after a minute
    QTimer m_settle;
};
