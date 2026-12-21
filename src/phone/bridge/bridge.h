#pragma once
// zirah-phone-bridge: the half of the phone link that is on the buses
// (README.md). It owns org.zirah.Phone on the session bus and lets through
// only Zirah's own callers (the desktop's cards only from the shell); it
// starts the sealed engine and hands it the calls, the network's state and
// the iPhone's bytes and files, unread. It never reads what a phone wrote.
//
//   org.zirah.Phone1 at /org/zirah/Phone
//     Call(s method, s argsJson) → s     the engine's calls (engine/engine.cpp), JSON out
//     signal Changed()                   something changed: ask again (no words in it)
//     signal Cards()                     the desktop's cards changed (the shell asks Cards)
#include <QDBusContext>
#include <QDBusMessage>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>

class QLocalServer;
class QProcess;

namespace phone
{
class FrameLink;
class Bluez;
class Obex;

class Bridge : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Phone1")
  public:
    explicit Bridge(QObject *parent = nullptr);
    ~Bridge() override;
    /** "" or why not */
    QString start();

  public slots:
    Q_SCRIPTABLE QString Call(const QString &method, const QString &args);

  signals:
    Q_SCRIPTABLE void Changed();
    Q_SCRIPTABLE void Cards();

  private slots:
    void network();

  private:
    QString who();   // shell | own | lock | "" (refused)
    void startEngine();
    void engineConnected();
    void engineFrame(const QJsonObject &f);
    void tellBluetooth();   // the devices and the adapter, to the engine
    bool inObexFolder(const QString &path) const;

    QString m_run;
    QLocalServer *m_server = nullptr;
    QProcess *m_engine = nullptr;
    QPointer<FrameLink> m_link;
    QList<qint64> m_starts;
    qint64 m_nextId = 0;
    QHash<qint64, QDBusMessage> m_waiting;
    QJsonObject m_net;
    QTimer m_netTimer;
    Bluez *m_bluez = nullptr;
    Obex *m_obex = nullptr;
    QSet<QString> m_iphones;   // linked iPhones' addresses (from the engine)
};
}
