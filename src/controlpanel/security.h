#pragma once
// Control Panel › Security Center: what protects this computer, read from
// the system as it is (nothing is claimed that isn't set up), and the
// switches of Zirah's security service (src/securityd): the level, each
// app's answers about going online, the USB devices USBGuard knows, and what
// happened lately.
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>
#include <QVariantMap>

class SecurityStatus : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Security)
    QML_SINGLETON
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)       // [{ title, detail, value, kind: ok|warn|none }]
    Q_PROPERTY(QVariantMap overall READ overall NOTIFY changed)    // { title, sub, kind }
    Q_PROPERTY(QString level READ level NOTIFY changed)            // standard | strict | "" (no service)
    Q_PROPERTY(QVariantList apps READ apps NOTIFY changed)         // the service's Apps()
    Q_PROPERTY(QVariantList devices READ devices NOTIFY changed)   // [{ id, ruleId, name, kind, state, sub, present, remembered }]
    Q_PROPERTY(QVariantList activity READ activity NOTIFY changed) // [{ time, kind, text }]
    Q_PROPERTY(QString error READ error NOTIFY changed)

  public:
    explicit SecurityStatus(QObject *parent = nullptr);
    QVariantList items() const { return m_items; }
    QVariantMap overall() const { return m_overall; }
    QString level() const { return m_level; }
    QVariantList apps() const { return m_apps; }
    QVariantList devices() const { return m_devices; }
    QVariantList activity() const { return m_activity; }
    QString error() const { return m_error; }

    Q_INVOKABLE void refresh();
    // Asks for the administrator's password (the shell's prompt)
    Q_INVOKABLE void setLevel(const QString &level);
    // verdict: allow | deny | ask
    Q_INVOKABLE void setAppRule(const QString &key, const QString &verdict);
    // A USB device: allow or block (and remember), or forget what was remembered
    Q_INVOKABLE void setDevice(uint id, bool allow);
    Q_INVOKABLE void forgetDevice(uint ruleId);
    Q_INVOKABLE QString when(qint64 secs) const;

  signals:
    void changed();

  private slots:
    void serviceChanged();

  private:
    void call(const QString &method, const QVariantList &args, bool interactive = false);
    void readDevices();
    QVariantList m_items;
    QVariantMap m_overall;
    QString m_level, m_error;
    QVariantMap m_status;
    QVariantList m_apps, m_devices, m_activity;
    bool m_dnsLookedAgain = false;   // refresh looked again once for a resolver still on the old level
};
