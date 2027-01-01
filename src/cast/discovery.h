#pragma once
// Finding screens on the network: Google Cast devices (_googlecast._tcp) and
// network Miracast displays (MS-MICE, _display._tcp), through Avahi over
// D-Bus. Avahi in Zirah only listens: this computer never announces itself
// (/etc/avahi/avahi-daemon.conf), and the daemon starts when first asked.
// Browsing runs only while someone looks (the Cast panel is open, an app
// shows its TV button, or a cast is on).
#include <QDBusObjectPath>
#include <QHash>
#include <QHostAddress>
#include <QObject>
#include <QStringList>

struct Screen
{
    QString id;          // stable: Google Cast's id= TXT, MICE's container id, Miracast's peer path
    QString kind;        // "googlecast", "mice" (network Miracast), "miracast" (Wi-Fi Direct)
    QString name;        // the owner's name for it ("Living room TV")
    QString model;       // "Google TV Streamer", "Chromecast", ...
    QString status;      // what it shows now, if it says ("Sam's music"); empty when idle
    QHostAddress address;
    quint16 port = 0;
    int interfaceIndex = -1;
    bool group = false;  // a Google Cast speaker group: sound only
    bool video = true;   // has a picture (ca= bit 1)
};

class Discovery : public QObject
{
    Q_OBJECT

  public:
    explicit Discovery(QObject *parent = nullptr);
    /** Starts or stops browsing; the list stays as last seen while stopped. */
    void setActive(bool on);
    bool active() const { return m_active; }
    QList<Screen> screens() const { return m_screens.values(); }
    const Screen *screen(const QString &id) const;
    /** Adds a screen by hand (tests, or an address the person typed). */
    void addManual(const Screen &s);
    /** Takes one added by hand away again. */
    void removeManual(const QString &id);

  signals:
    void changed();

  private slots:
    void onItemNew(int interface, int protocol, const QString &name, const QString &type, const QString &domain, uint flags);
    void onItemRemove(int interface, int protocol, const QString &name, const QString &type, const QString &domain, uint flags);
    void onAvahiOwner(const QString &name, const QString &oldOwner, const QString &newOwner);

  private:
    void startBrowsers();
    void stopBrowsers();
    void resolve(int interface, int protocol, const QString &name, const QString &type, const QString &domain);
    static QHash<QString, QString> txt(const QList<QByteArray> &records);

    bool m_active = false;
    bool m_subscribed = false;
    QList<QDBusObjectPath> m_browsers;
    QHash<QString, Screen> m_screens;      // by id
    QHash<QString, QString> m_byService;   // "type|name" → id
};
