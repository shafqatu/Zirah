#pragma once
// What Nearby Share keeps between runs:
//
//   ~/.config/zirah/nearby.json            who can send, the name others see, where files go,
//                                           devices you know (by key) and ones seen once
//   ~/.local/share/zirah/nearby/history.json   what was sent and received (30 days, 500 entries)
//
// Nothing here leaves the computer.
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>

class Store : public QObject
{
    Q_OBJECT

public:
    explicit Store(QObject *parent = nullptr);
    void load();

    // ---- who can send: "off", "known", "everyone" (everyone ends by itself)
    QString mode() const;
    QString savedMode() const { return m_s.value(QLatin1String("mode")).toString(); }
    qint64 everyoneUntil() const { return m_s.value(QLatin1String("everyoneUntil")).toInteger(); }
    void setMode(const QString &mode, qint64 everyoneUntil = 0);

    QString name() const;                 // what other devices show: "Alex’s computer"
    void setName(const QString &name);
    QString saveDir() const;              // absolute; ~/Downloads/Nearby by default
    void setSaveDir(const QString &dir);

    // ---- devices: {fingerprint, alias, model, type, autoAccept, kept, lastSeen, network, sent, received}
    QJsonArray known() const { return m_s.value(QLatin1String("known")).toArray(); }
    QJsonObject knownDevice(const QString &fingerprint) const;
    bool isKnown(const QString &fingerprint) const { return !knownDevice(fingerprint).isEmpty(); }
    void keep(const QJsonObject &device);
    void forget(const QString &fingerprint);
    void setAutoAccept(const QString &fingerprint, bool on);
    void rename(const QString &fingerprint, const QString &alias);
    /** A device seen sending or receiving: its last time, its name now; counts for the Devices page. */
    void seen(const QJsonObject &device, const QString &network, qint64 sentBytes, qint64 receivedBytes);
    // Devices that sent with the code but weren't kept (forgotten after 30 days)
    QJsonArray notKept() const { return m_s.value(QLatin1String("notKept")).toArray(); }

    // ---- history
    QJsonArray history() const { return m_history; }
    void addHistory(const QJsonObject &entry);
    void updateHistory(const QString &id, const QJsonObject &changes);
    void clearHistory() { m_history = {}; saveHistory(); }

signals:
    void changed();
    void historyChanged();

private:
    void save();
    void saveHistory();
    static qint64 now();

    QJsonObject m_s;
    QJsonArray m_history;
};
