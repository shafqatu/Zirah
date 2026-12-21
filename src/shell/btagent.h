#pragma once
// The shell is BlueZ's pairing agent: codes to compare or type, and devices
// asking to pair, show as one card (Overlay.qml), whichever app started the
// pairing. A keyboard pairs only when its code is typed on it, so a
// keyboard nearby can't pair by itself and type commands. Devices that
// aren't paired can't use this computer's services.
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

class BtAgent : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.Agent1")
    QML_NAMED_ELEMENT(BtAgent)
    QML_SINGLETON
    // {kind: confirm|display|pin|passkey|authorize, device, kind of device, code, entered} or empty
    Q_PROPERTY(QVariantMap request READ request NOTIFY requestChanged)

public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit BtAgent(QObject *parent);
    static BtAgent *instance();
    static BtAgent *create(QQmlEngine *, QJSEngine *);
    QVariantMap request() const { return m_request; }

    Q_INVOKABLE void accept(const QString &typed = {});
    Q_INVOKABLE void reject();

public slots:   // BlueZ calls these
    void Release();
    QString RequestPinCode(const QDBusObjectPath &device);
    void DisplayPinCode(const QDBusObjectPath &device, const QString &pincode);
    uint RequestPasskey(const QDBusObjectPath &device);
    void DisplayPasskey(const QDBusObjectPath &device, uint passkey, ushort entered);
    void RequestConfirmation(const QDBusObjectPath &device, uint passkey);
    void RequestAuthorization(const QDBusObjectPath &device);
    void AuthorizeService(const QDBusObjectPath &device, const QString &uuid);
    void Cancel();

signals:
    void requestChanged();

private slots:
    void bluezAppeared();
    void devicePropertiesChanged(const QString &iface, const QVariantMap &changed, const QStringList &invalidated);

private:
    void show(const QDBusObjectPath &device, const QString &kind, const QString &code, bool needsReply);
    void close();

    QVariantMap m_request;
    QDBusMessage m_pending;
    bool m_waiting = false;
    QString m_watched;   // the device whose Paired is watched while its code shows
};
