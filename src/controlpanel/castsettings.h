#pragma once
// Control Panel › Casting: the switch for casting, what each cast starts
// with, the screens nearby and what is cast now. The choices live in
// ~/.config/zirah/cast.json, the Cast service's own file (src/cast): "on",
// "sound" (tv | both | here), "pointer" and the screens added by address.
// The shell reads the same file (its Cast tile and panel). The screens and
// the casts come from the Cast service (org.zirah.Cast, session bus), and
// only while the page is open and casting is on: the page looks for
// screens as the Cast panel does. Off asks nothing of the service unless it
// runs (then it stops what is cast): the file says off, and the service
// reads it when it starts.
#include <QJsonValue>
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>
#include <QVariantMap>

class QFileSystemWatcher;

class CastSettings : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(CastSettings)
    QML_SINGLETON
    Q_PROPERTY(bool on READ on NOTIFY settingsChanged)
    Q_PROPERTY(QString sound READ sound NOTIFY settingsChanged)
    Q_PROPERTY(bool pointer READ pointer NOTIFY settingsChanged)
    // While watching: the service's Screens() and Status() ({on, looking, sessions, wifiDirect})
    Q_PROPERTY(QVariantList screens READ screens NOTIFY changed)
    Q_PROPERTY(QVariantList sessions READ sessions NOTIFY changed)
    Q_PROPERTY(bool looking READ looking NOTIFY changed)
    // The Cast service is installed (it starts when asked)
    Q_PROPERTY(bool service READ service CONSTANT)
    Q_PROPERTY(QString error READ error NOTIFY changed)

  public:
    explicit CastSettings(QObject *parent = nullptr);
    ~CastSettings() override;
    static CastSettings *create(QQmlEngine *, QJSEngine *);

    bool on() const { return m_on; }
    QString sound() const { return m_sound; }
    bool pointer() const { return m_pointer; }
    QVariantList screens() const { return m_screens; }
    QVariantList sessions() const { return m_sessions; }
    bool looking() const { return m_looking; }
    bool service() const;
    QString error() const { return m_error; }

    Q_INVOKABLE void setOn(bool on);
    Q_INVOKABLE void setSound(const QString &where);
    Q_INVOKABLE void setPointer(bool on);
    // While the page shows: look for screens, and follow what is cast
    Q_INVOKABLE void watch(bool on);
    // A Google Cast device by its address, for networks that hide their TVs
    Q_INVOKABLE void addScreen(const QString &address);
    Q_INVOKABLE void forgetScreen(const QString &id);
    Q_INVOKABLE void stopAll();
    // The shell's Cast panel (Quick settings)
    Q_INVOKABLE void openCast();

  signals:
    void settingsChanged();
    void changed();
    void added(const QString &id);

  private slots:
    void refresh();

  private:
    void readSettings();
    void write(const QString &key, const QJsonValue &value);
    bool running() const;
    void call(const QString &method, const QVariantList &args);

    bool m_on = true, m_pointer = true, m_watching = false, m_looking = false;
    QString m_sound = QStringLiteral("tv");
    QString m_error;
    QVariantList m_screens, m_sessions;
    QFileSystemWatcher *m_watch = nullptr;
};
