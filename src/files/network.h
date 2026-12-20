#pragma once
// Files > Network: other computers' shared folders, opened as folders.
//   Found: computers on this network that share (Avahi: Windows/Samba
//          _smb._tcp, SSH _sftp-ssh._tcp and _ssh._tcp).
//   SFTP:  sshfs, as you, at $XDG_RUNTIME_DIR/ferrix-net/NAME. The first time,
//          the computer's key fingerprint is shown to trust (or not); it then
//          goes in ~/.ssh/known_hosts, and a changed key is refused.
//   SMB:   mount.cifs through ferrix-netmount-helper (pkexec), at
//          /run/ferrix-net/UID/NAME: SMB 3 or later, nothing on it runs.
// Passwords are never kept; the addresses you used are (~/.config/ferrix/network).
#include <QDBusMessage>
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

class NetPlaces : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantList found READ found NOTIFY foundChanged)          // [{ name, kind (smb|sftp), host, port, address }]
    Q_PROPERTY(QVariantList connected READ connected NOTIFY connectedChanged)   // [{ name, kind, address, path, host, remote }]
    Q_PROPERTY(QStringList recent READ recent NOTIFY recentChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

  public:
    explicit NetPlaces(QObject *parent = nullptr);
    QVariantList found() const { return m_found; }
    QVariantList connected() const;
    QStringList recent() const;
    bool busy() const { return m_busy; }

    /** Start looking for computers (once) */
    Q_INVOKABLE void browse();
    /** smb://host/share/path or sftp://user@host:port/path: { kind, host, port, share, path, user, error } */
    Q_INVOKABLE QVariantMap parse(const QString &address) const;
    /** Connect; connectedTo(), failed() or needsTrust() say how it went */
    Q_INVOKABLE void connectTo(const QString &address, const QString &user, const QString &password);
    /** The key shown in needsTrust() is the right one: keep it and connect */
    Q_INVOKABLE void trustAndConnect();
    Q_INVOKABLE QString disconnect(const QString &path);
    Q_INVOKABLE void forget(const QString &address);

  signals:
    void foundChanged();
    void connectedChanged();
    void recentChanged();
    void busyChanged();
    void connectedTo(const QString &path);
    void failed(const QString &message);
    void needsTrust(const QString &host, const QString &fingerprint);

  private slots:
    void itemNew(int interface, int protocol, const QString &name, const QString &type, const QString &domain, uint flags);
    void itemRemove(int interface, int protocol, const QString &name, const QString &type, const QString &domain, uint flags);

  private:
    void browseType(const QString &type);
    void connectSftp(const QVariantMap &where, const QString &user, const QString &password);
    void connectSmb(const QVariantMap &where, const QString &user, const QString &password);
    void remember(const QString &address);
    void setBusy(bool busy);
    QVariantList m_found;
    bool m_browsing = false, m_busy = false;
    // waiting for the person to trust a key
    QVariantMap m_pendingWhere;
    QString m_pendingUser, m_pendingPassword, m_pendingAddress;
    QByteArray m_pendingKeys;
};
