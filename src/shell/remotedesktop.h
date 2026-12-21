#pragma once
// Remote desktop, the session's side (Control Panel > Sharing turns it on;
// the security service keeps the switch, the end time and the firewall).
//
// While it's on for this person, the shell keeps the door: it listens on
// port 5900 and holds each new connection until someone here answers the
// question at the top right (SecurityPrompts.qml) — it never takes the
// keyboard, so the other computer can't answer it. No answer in 30 seconds
// means no. Allowed, the connection is passed to wayvnc, which listens only
// on this computer: 5901 to see and use the screen, 5902 only to see it.
// wayvnc then asks for this account's password over an encrypted connection
// (RSA-AES, or TLS), so being let in at the door isn't enough on its own.
//
// When it's set to let in anyone with the password, connections go straight
// to wayvnc. "Screen shared" in the top bar lists who is connected.
#include <QHash>
#include <QObject>
#include <QProcess>
#include <QTcpServer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;
class QTcpSocket;
class QTimer;

class RemoteDesktop : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(RemoteDesktop)
    QML_SINGLETON
    Q_PROPERTY(bool on READ on NOTIFY changed)
    // Who is connected now: [{id, address, since, can: use|see}]
    Q_PROPERTY(QVariantList sessions READ sessions NOTIFY changed)

public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit RemoteDesktop(QObject *parent);
    ~RemoteDesktop() override;
    static RemoteDesktop *instance();
    static RemoteDesktop *create(QQmlEngine *, QJSEngine *);

    bool on() const { return m_on; }
    QVariantList sessions() const;

    // The security service's state for remote desktop (Status().remote)
    void apply(const QVariantMap &remote);
    // The question's answer: can is "use" or "see"
    void answer(const QString &id, bool allow, const QString &can);
    // Ends one connection, or all of them
    Q_INVOKABLE void stop(const QString &id);
    Q_INVOKABLE void stopAll();

signals:
    void changed();

private:
    struct Pending {
        QTcpSocket *client = nullptr;
        QString address;
        QTimer *timer = nullptr;
    };
    struct Link {
        QTcpSocket *client = nullptr, *vnc = nullptr;
        QString address, can;
        qint64 since = 0;
    };
    void start();
    void shutdown();
    bool prepareFiles();
    void startServers();
    void incoming();
    void refuse(const QString &id, bool counts);
    void link(QTcpSocket *client, const QString &address, const QString &can);
    void unlink(const QString &id);
    bool tooMany(const QString &address);

    bool m_on = false, m_ask = true;
    QString m_can = QStringLiteral("use"), m_network;
    QString m_dir;
    QTcpServer m_door;
    QProcess m_use, m_see;
    QHash<QString, Pending> m_pending;
    QHash<QString, Link> m_links;
    QHash<QString, QList<qint64>> m_refused;   // address → when it was turned away
    int m_next = 0;
};
