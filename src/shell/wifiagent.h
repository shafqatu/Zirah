#pragma once
// The shell is iwd's agent: when a Wi-Fi network needs a password (joined
// from Control Panel, Quick settings or anywhere else), iwd asks here and
// the shell shows one card, "Join “Home”", with the password field
// (Overlay.qml). The answer goes straight back to iwd, which keeps the
// password in /var/lib/iwd, readable only by the system.
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

class WifiAgent : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "net.connman.iwd.Agent")
    QML_NAMED_ELEMENT(WifiAgent)
    QML_SINGLETON
    // The open question: {kind: passphrase|userpass|password, name, security, user} or empty
    Q_PROPERTY(QVariantMap request READ request NOTIFY requestChanged)

public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit WifiAgent(QObject *parent);
    static WifiAgent *instance();
    static WifiAgent *create(QQmlEngine *, QJSEngine *);
    QVariantMap request() const { return m_request; }

    // From the card
    Q_INVOKABLE void answer(const QString &secret, const QString &user, bool autoJoin);
    // A Wi-Fi code the person chose to join (Zirah Camera, cameraguard.h): the next
    // passphrase question for that network, within a minute, is answered with it
    void presetPassphrase(const QString &name, const QString &passphrase);
    Q_INVOKABLE void cancel();

public slots:   // iwd calls these (D-Bus)
    void Release();
    QString RequestPassphrase(const QDBusObjectPath &network);
    QString RequestPrivateKeyPassphrase(const QDBusObjectPath &network);
    QString RequestUserNameAndPassword(const QDBusObjectPath &network);
    QString RequestUserPassword(const QDBusObjectPath &network, const QString &user);
    void Cancel(const QString &reason);

signals:
    void requestChanged();

private slots:
    void iwdAppeared();

private:
    void ask(const QDBusObjectPath &network, const QString &kind, const QString &user = {});
    void finishWith(const QDBusMessage &reply);

    QVariantMap m_request;
    QString m_presetName, m_presetPass;
    qint64 m_presetUntil = 0;
    QDBusMessage m_pending;
    bool m_waiting = false;
};
