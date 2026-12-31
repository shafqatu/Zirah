#pragma once
// Control Panel › Sharing & Casting (the canvas board "Remote access"):
// remote login (SSH) and remote desktop (Zirah Remote, for the Zirah Remote
// app on a Mac, a Windows PC or another Linux), both off until turned on here.
// The security service (src/securityd/remote.cpp) keeps the switches, the end
// times and the firewall; turning one on asks for the administrator's
// password (the shell's prompt). The keys that may log in are this person's
// own (~/.ssh/authorized_keys), kept here.
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>
#include <QVariantMap>

class SharingStatus : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Sharing)
    QML_SINGLETON
    // The service's Remote(): {network, address, login{on, until, where, here, owner, who, keys, fingerprint, sessions[]}, desktop{…}}
    Q_PROPERTY(QVariantMap remote READ remote NOTIFY changed)
    Q_PROPERTY(bool service READ service NOTIFY changed)
    Q_PROPERTY(bool strict READ strict NOTIFY changed)
    Q_PROPERTY(QString userName READ userName CONSTANT)
    Q_PROPERTY(bool admin READ admin CONSTANT)
    // [{type, comment, short, line}] from ~/.ssh/authorized_keys
    Q_PROPERTY(QVariantList keys READ keys NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    // The network this computer is on, as the service knows it: {id, name, trusted}
    // (Network › details, "Trust this network")
    Q_PROPERTY(QVariantMap network READ network NOTIFY changed)
    // Nearby Share's choice of who may send (its own settings file): off | known | everyone
    Q_PROPERTY(QString nearbyMode READ nearbyMode NOTIFY changed)
    // This computer's name on the network (the app finds it by this)
    Q_PROPERTY(QString computerName READ computerName CONSTANT)

public:
    explicit SharingStatus(QObject *parent = nullptr);
    QVariantMap remote() const { return m_remote; }
    bool service() const { return !m_remote.isEmpty(); }
    bool strict() const { return m_strict; }
    QString userName() const;
    bool admin() const;
    QVariantList keys() const { return m_keys; }
    QString error() const { return m_error; }
    bool busy() const { return m_busy; }
    QVariantMap network() const { return m_network; }
    QString nearbyMode() const { return m_nearbyMode; }
    QString computerName() const;
    // Nearby Share's window, on its "Who can send" page
    Q_INVOKABLE void openNearby();
    // Cast: the shell's Cast panel (what to show, which TV)
    Q_INVOKABLE void openCast();

    Q_INVOKABLE void refresh();
    // which: login | desktop; choices as the service takes them
    Q_INVOKABLE void turnOn(const QString &which, const QVariantMap &choices);
    Q_INVOKABLE void turnOff(const QString &which);
    Q_INVOKABLE void keepOn(const QString &which);
    Q_INVOKABLE void disconnect(const QString &session);
    // Zirah Remote: pairing an app (the administrator password; the six
    // numbers show on the screen's own card, never here), stopping it,
    // forgetting an app, what it may do (use: the administrator password)
    Q_INVOKABLE void pair(const QString &may);
    Q_INVOKABLE void stopPairing();
    Q_INVOKABLE void forgetApp(const QString &key);
    Q_INVOKABLE void setAppMay(const QString &key, const QString &may);
    // How long a session whose line dropped is kept for its app (seconds)
    Q_INVOKABLE void setComeBack(int seconds);
    // Trust the network this computer is on now, or stop trusting it
    Q_INVOKABLE void setTrusted(bool on);
    // A public key pasted in: "" or why it can't be used
    Q_INVOKABLE QString addKey(const QString &text);
    Q_INVOKABLE void removeKey(const QString &line);
    Q_INVOKABLE void copy(const QString &text);
    Q_INVOKABLE QString clock(qint64 secs) const;
    Q_INVOKABLE QString left(qint64 secs) const;

signals:
    void changed();

private slots:
    void serviceChanged();

private:
    void call(const QString &method, const QVariantList &args, bool interactive);
    void readKeys();
    QString keysFile() const;
    QVariantMap m_remote, m_network;
    QString m_nearbyMode = QStringLiteral("known");
    QVariantList m_keys;
    bool m_strict = false, m_busy = false;
    QString m_error;
};
