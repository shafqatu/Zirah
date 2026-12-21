#pragma once
// Playing on a speaker or TV through Zirah's Cast service (src/cast,
// org.zirah.Cast on the session bus). The devices offered are the ones that
// play sound (Google Cast devices, speaker groups included; Miracast is for
// showing the screen). While casting, the music here pauses; when a song
// ends there, the queue moves on and the next song is sent; skipping here
// sends the new song.
#include <QDBusMessage>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

namespace Audio
{
class Player;
class QueueModel;

class CastLink : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(CastLink)
    QML_UNCREATABLE("Use AudioApp.cast")
    Q_PROPERTY(bool available READ available NOTIFY devicesChanged)       // the Cast service is there
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)   // [{id, name, model, group, casting, genuine}]
    Q_PROPERTY(bool active READ active NOTIFY stateChanged)               // casting now
    Q_PROPERTY(QString deviceId READ deviceId NOTIFY stateChanged)
    Q_PROPERTY(QString deviceName READ deviceName NOTIFY stateChanged)
    Q_PROPERTY(QString phase READ phase NOTIFY stateChanged)              // connecting, launching, loading, playing
    Q_PROPERTY(bool paused READ paused NOTIFY stateChanged)
    Q_PROPERTY(double position READ position NOTIFY positionChanged)
    Q_PROPERTY(double duration READ duration NOTIFY stateChanged)
    Q_PROPERTY(double volume READ volume NOTIFY stateChanged)             // 0..1, the device's
    Q_PROPERTY(QVariantMap problem READ problem NOTIFY problemChanged)    // {device, text, notProven}; {} when none

  public:
    CastLink(Player *player, QueueModel *queue, QObject *parent = nullptr);

    bool available() const { return m_available; }
    QVariantList devices() const { return m_devices; }
    bool active() const { return !m_deviceId.isEmpty(); }
    QString deviceId() const { return m_deviceId; }
    QString deviceName() const { return m_deviceName; }
    QString phase() const { return m_phase; }
    bool paused() const { return m_paused; }
    double position() const;
    double duration() const { return m_duration; }
    double volume() const { return m_volume; }
    QVariantMap problem() const { return m_problem; }

    /** Look for devices while a list of them shows */
    Q_INVOKABLE void look(bool on);
    /** trust: cast to a device that couldn't be proven genuine (after asking the person) */
    Q_INVOKABLE void castTo(const QString &deviceId, bool trust = false);
    /** Back to this computer, paused where the device was */
    Q_INVOKABLE void stop();
    Q_INVOKABLE void setPaused(bool on);
    Q_INVOKABLE void togglePause() { setPaused(!m_paused); }
    Q_INVOKABLE void seek(double seconds);
    Q_INVOKABLE void setVolume(double level);
    Q_INVOKABLE void dismissProblem();

    /** --screenshot: devices as the design shows them */
    void setDemoDevices(const QVariantList &devices)
    {
        m_available = true;
        m_devices = devices;
        emit devicesChanged();
    }
    /** The devices in Screens()'s answer that play sound */
    static QVariantList soundDevices(const QString &screensJson);
    /** The session in Status()'s answer, {} when it's gone */
    static QVariantMap sessionIn(const QString &statusJson, const QString &session);

  signals:
    void devicesChanged();
    void stateChanged();
    void positionChanged();
    void problemChanged();

  private slots:
    void onChanged();

  private:
    void callAsync(const QString &method, const QVariantList &args, std::function<void(const QDBusMessage &)> then = {});
    void refresh();
    void castPath(const QString &path, double at);
    void readStatus(const QString &json);
    void end(const QString &why);
    void songChanged();

    Player *m_player;
    QueueModel *m_queue;
    bool m_available = false, m_looking = false, m_connected = false;
    QVariantList m_devices;
    QString m_deviceId, m_deviceName, m_session, m_phase, m_castPath;
    bool m_paused = false, m_trust = false, m_sending = false;
    double m_position = 0, m_duration = 0, m_volume = 1;
    qint64 m_positionAt = 0;
    QVariantMap m_problem;
    QTimer m_poll;
};
}
