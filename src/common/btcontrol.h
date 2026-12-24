#pragma once
// Bluetooth, for Control Panel › Bluetooth and Quick settings (the canvas
// board "Network, Bluetooth and Sound"): BlueZ's org.bluez on the system bus
// (people in the bluetooth group may use it). Pairing codes are shown and
// confirmed by the shell, which is BlueZ's agent (src/shell/btagent.cpp).
// The computer can be found by others only while Control Panel's Bluetooth
// page is open (setDiscoverable while it's shown).
#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class BtControl : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Bluetooth)
    QML_SINGLETON
    Q_PROPERTY(bool present READ present NOTIFY changed)          // an adapter and BlueZ
    Q_PROPERTY(bool powered READ powered NOTIFY changed)
    Q_PROPERTY(bool discoverable READ discoverable NOTIFY changed)
    Q_PROPERTY(bool discovering READ discovering NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)             // what others see
    // Paired devices: [{path, name, kind, connected, battery (-1: unknown), address}]
    Q_PROPERTY(QVariantList devices READ devices NOTIFY changed)
    // Not paired, in range: [{path, name, kind, named, rssi, address}]
    Q_PROPERTY(QVariantList nearby READ nearby NOTIFY changed)
    Q_PROPERTY(QString busy READ busy NOTIFY changed)             // a device being paired or connected
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    explicit BtControl(QObject *parent = nullptr);

    bool present() const { return !m_adapter.isEmpty(); }
    bool powered() const { return m_powered; }
    bool discoverable() const { return m_discoverable; }
    bool discovering() const { return m_discovering; }
    QString name() const { return m_name; }
    QVariantList devices() const { return m_devices; }
    QVariantList nearby() const { return m_nearby; }
    QString busy() const { return m_busy; }
    QString error() const { return m_error; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setPowered(bool on);
    Q_INVOKABLE void setDiscoverable(bool on);
    Q_INVOKABLE void startDiscovery();
    Q_INVOKABLE void stopDiscovery();
    // Pair, then trust and connect
    Q_INVOKABLE void pair(const QString &path);
    Q_INVOKABLE void connectDevice(const QString &path);
    Q_INVOKABLE void disconnectDevice(const QString &path);
    Q_INVOKABLE void forget(const QString &path);
    Q_INVOKABLE void clearError();
    // One device's name, for the agent's questions
    QString deviceName(const QString &path) const;
    QString deviceKind(const QString &path) const;

signals:
    void changed();

private slots:
    void somethingChanged();

private:
    void readObjects(const QJsonObject &objects);
    void call(const QString &path, const QString &iface, const QString &method, const QString &busyPath, std::function<void()> after = {});
    void setProperty(const QString &path, const QString &iface, const QString &name, const QVariant &value);

    QTimer m_debounce;
    QString m_adapter, m_name, m_busy, m_error;
    bool m_powered = false, m_discoverable = false, m_discovering = false;
    QVariantList m_devices, m_nearby;
    QVariantMap m_names, m_kinds;   // path → name, kind
};
