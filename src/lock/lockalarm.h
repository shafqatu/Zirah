#pragma once
// An alarm or a timer ringing while the screen is locked (Zirah Clocks'
// board "Locked"): zirah-lock draws its card itself, with Snooze and Stop,
// no password needed, nothing else opens. It asks zirah-clocks-agent over
// its socket (src/clocks/client), as the shell does.
#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class ClocksClient;
class QJSEngine;
class QQmlEngine;

class LockAlarm : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(LockAlarm)
    QML_SINGLETON
    // The newest ring: {key, kind (alarm|timer), name, at, soundName, snoozeMin}; {} none
    Q_PROPERTY(QVariantMap ring READ ring NOTIFY changed)

  public:
    static LockAlarm *create(QQmlEngine *, QJSEngine *);
    QVariantMap ring() const;
    Q_INVOKABLE void snooze(const QString &key);
    Q_INVOKABLE void stop(const QString &key);

  signals:
    void changed();

  private:
    explicit LockAlarm(QObject *parent = nullptr);
    ClocksClient *m_client = nullptr;
};
