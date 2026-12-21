#pragma once
// The earbuds as the Control Panel and the shell show them: the QML singleton
// Earbuds, a picture of what the earbuds service (src/earbuds/service) says.
// Nothing is kept here. The service is asked, and so started, only after look():
// a computer without earbuds never runs it.
// ZIRAH_EARBUDS_SAMPLE=FILE shows made-up data (the pages' renders).
#include <QHash>
#include <QObject>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <functional>

class Earbuds : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The service's Status: {present, powered, aac, ready, listening, pairs: […]}
    Q_PROPERTY(QVariantMap status READ status NOTIFY changed)
    Q_PROPERTY(QVariantList pairs READ pairs NOTIFY changed)
    // The connected pair, or {} (two connected: the one that answered first)
    Q_PROPERTY(QVariantMap now READ now NOTIFY changed)
    Q_PROPERTY(bool known READ known NOTIFY changed)       // the service has answered
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // Address → [the case or pair, left, right], once asked for
    Q_PROPERTY(QVariantMap serials READ serials NOTIFY serialsChanged)

  public:
    explicit Earbuds(QObject *parent = nullptr);

    QVariantMap status() const { return m_status; }
    QVariantList pairs() const { return m_status.value(QStringLiteral("pairs")).toList(); }
    QVariantMap now() const;
    bool known() const { return m_known; }
    QString error() const { return m_error; }
    QVariantMap serials() const { return m_serials; }
    bool sample() const { return m_sample; }

    /** Ask the service from now on (starts it if it isn't running) */
    Q_INVOKABLE void look();
    Q_INVOKABLE QVariantMap pair(const QString &address) const;
    /** A setting by its name in the service ("noise", "level", "pause" …); shown at once */
    Q_INVOKABLE void set(const QString &address, const QString &key, int value);
    Q_INVOKABLE void connectPair(const QString &address) { send(QStringLiteral("Connect"), {address}); }
    Q_INVOKABLE void disconnectPair(const QString &address) { send(QStringLiteral("Disconnect"), {address}); }
    Q_INVOKABLE void rename(const QString &address, const QString &name) { send(QStringLiteral("Rename"), {address, name}); }
    Q_INVOKABLE void forget(const QString &address) { send(QStringLiteral("Forget"), {address}); }
    /** Unpair them to pair them once more: what was chosen for them stays */
    Q_INVOKABLE void beep(const QString &address, bool on) { send(QStringLiteral("Beep"), {address, on}); }
    Q_INVOKABLE void askSerials(const QString &address);
    Q_INVOKABLE void clearError();

    /** Set by the shell: is it the real service that answers? (the Control Panel only shows what it says) */
    static inline std::function<bool()> genuine;

  public slots:
    void refresh();

  signals:
    void changed();
    void serialsChanged();

  private slots:
    void onOwnerChanged(const QString &name, const QString &before, const QString &now);

  private:
    void fetch();
    void show();
    void send(const QString &method, const QVariantList &args);
    void flush();

    QVariantMap m_status;      // what's shown: the service's, with changes made here on top
    QVariantMap m_said;        // what the service said
    struct Mine { QString address, key; int value; qint64 at; };
    QList<Mine> m_mine;        // changed here a moment ago: shown until the service says the same
    QHash<QString, Mine> m_waiting;   // a slider on the move: sent a few times a second, not at every step
    QVariantMap m_serials;
    QString m_error;
    QTimer m_refresh, m_flush, m_settle;
    bool m_sample = false, m_known = false, m_asked = false;
};
