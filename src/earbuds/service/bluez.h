#pragma once
// BlueZ on the system bus, as much as earbuds need: the paired devices and
// whether they're connected, connecting and letting go, listening for an
// opening AirPods case (an advertisement monitor, done by the Bluetooth chip
// itself where it can), the serial channel Galaxy Buds speak over, and
// telling the earbuds whether music plays, so one press means the right thing.
#include <QByteArray>
#include <QDBusMessage>
#include <QHash>
#include <QMap>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

#include <functional>

namespace earbuds
{
class Monitor;
class MonitorRoot;
class Serial;
class Presses;

struct Device {
    QString path, address, name, modalias, icon;
    QStringList uuids;
    int battery = -1;          // what Bluetooth itself says, in percent
    bool paired = false, connected = false, trusted = false, resolved = false;
};

class Bluez : public QObject
{
    Q_OBJECT
  public:
    explicit Bluez(QObject *parent = nullptr);

    QList<Device> devices() const;
    Device device(const QString &path) const;
    bool present() const { return !m_adapter.isEmpty(); }
    bool powered() const;
    /** This computer's own address */
    QString address() const;

    using Done = std::function<void(const QString &error)>;     // BlueZ's error name, "" fine
    void connectDevice(const QString &path, Done done = {});
    void disconnectDevice(const QString &path, Done done = {});
    void forget(const QString &path);
    void trust(const QString &path);
    void rename(const QString &path, const QString &name);
    /** Only its music, after another device had it */
    void connectMusic(const QString &path, Done done = {});

    // ---- The case ----
    enum class Listening { Off, Chip, Software, Cannot };
    /** @wanted: a known pair isn't connected. @thrifty: on battery, so only if the chip does it alone */
    void listen(bool wanted, bool thrifty);
    Listening listening() const { return m_listening; }

    // ---- Galaxy Buds' channel: serial() brings it ----
    void openSerial(const QString &path, const QString &uuid, Done done = {});

    /** Whether music plays, for a press on the earbuds; presses come as pressed() */
    void playing(bool on);

  signals:
    /** Any device changed, came or went; or the adapter did */
    void changed();
    /** Apple's part of an advert, from an address */
    void advert(const QString &address, const QByteArray &data);
    void serial(const QString &path, int fd);
    /** Play, Pause, PlayPause, Stop, Next or Previous, pressed on a headset */
    void pressed(const QString &what);

  private slots:
    void added(const QDBusMessage &m);
    void removed(const QDBusMessage &m);
    void props(const QString &iface, const QVariantMap &changed, const QStringList &gone, const QDBusMessage &m);

  private:
    friend class Monitor;
    friend class Serial;
    friend class Presses;
    void load();
    void lost();
    void take(const QString &path, const QMap<QString, QVariantMap> &ifaces);
    void told();
    void found(const QString &path);
    void sendAdvert(const QString &path);
    void registerPresses();
    void call(const QString &path, const QString &iface, const QString &method, const QVariantList &args, Done done, int timeout = 45000);

    QString m_adapter;
    QMap<QString, QVariantMap> m_adapters, m_monitors;     // path → Adapter1, AdvertisementMonitorManager1
    QMap<QString, QVariantMap> m_devices;                  // path → Device1
    QHash<QString, int> m_batteries;                       // path → percent
    Device from(const QString &path, const QVariantMap &d) const;
    Listening m_listening = Listening::Off;
    bool m_wanted = false, m_thrifty = false, m_registered = false;
    MonitorRoot *m_root = nullptr;
    Monitor *m_monitor = nullptr;
    QHash<QString, Serial *> m_serial;                     // uuid → our end of it
    Presses *m_presses = nullptr;
    QTimer m_tell;
};
}
