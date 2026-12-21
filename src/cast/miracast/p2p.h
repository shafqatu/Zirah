#pragma once
// Wi-Fi Direct through iwd (3.8): Zirah's own Wi-Fi service already does
// P2P (net.connman.iwd.p2p.*), so Miracast needs neither wpa_supplicant nor
// NetworkManager. While someone looks for screens, the P2P device is switched
// on and discovers; displays (peers with a WFD sink, net.connman.iwd.p2p.Display)
// become screens. We register as a WFD source so displays see what we are.
// Connecting is iwd's: by button (the display asks "Allow?") or by the number
// the display shows. iwd gives the link its own addresses.
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QHash>
#include <QObject>
#include <QVariantMap>

#include <functional>

class P2P : public QObject
{
    Q_OBJECT

  public:
    struct Peer
    {
        QString path, name, address, category, subcategory;
        bool sink = false, audio = false, contentProtection = false;
        bool connected = false;
        QString interface, ip;   // while connected
    };

    explicit P2P(QObject *parent = nullptr);
    ~P2P() override;
    /** Wi-Fi Direct is there (iwd made a P2P device for a Wi-Fi card that can). */
    bool available() const { return !m_device.isEmpty(); }
    /** Look for displays (switches P2P on while looking; off again after, unless connected). */
    void setDiscovering(bool on);
    QList<Peer> displays() const;
    const Peer *peer(const QString &path) const;
    /** Connect by button (pin empty) or by the display's number. done(error) when iwd answers. */
    void connectPeer(const QString &path, const QString &pin, std::function<void(QString error)> done);
    void cancel(const QString &path);
    void disconnectPeer(const QString &path);
    /** How many links the card can add now (0 while busy; Wi-Fi and P2P at once needs 1 while joined). */
    int availableConnections() const { return m_available; }

  signals:
    void changed();

  private slots:
    void onInterfacesAdded(const QDBusObjectPath &path, const QVariantMap &interfaces);
    void onInterfacesRemoved(const QDBusObjectPath &path, const QStringList &interfaces);
    void onPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated, const QDBusMessage &msg);

  private:
    void load();
    void readPeer(const QString &path, const QString &interface, const QVariantMap &props);
    void registerSource();
    void setEnabled(bool on);

    QString m_device;          // the P2P device's path
    bool m_wasEnabled = false;
    bool m_discovering = false;
    bool m_registered = false;
    int m_available = 0;
    QHash<QString, Peer> m_peers;
};
