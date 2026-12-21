#pragma once
// Downloads on the session bus: org.zirah.Downloads at /org/zirah/Downloads.
//
//   Show()                       the window
//   ShowLinks(as links)          the window, with links in the Add sheet (nothing starts by itself)
//   Resume(b atLogin)            carry on with saved downloads (the session's autostart, at login)
//   FirefoxSettings() → a{sv}    {enabled, minBytes} for the Firefox add-on
//   HandOver(a{sv}) → (s, s)     a download from Firefox, through zirah-downloads-bridge only;
//                                declined after its "deadline" (ms since the epoch), when the bridge
//                                had stopped waiting and Firefox kept its own copy
//   TakeBack(s id) → b           "Keep in Firefox": drop it again
//   SpeakFor(h socket)           zirah-downloads-bridge only, for a Chrome-type browser's extension
//                                (src/browser-helpers): the browser at the other end of the socket,
//                                read here from its Flatpak sandbox, hands over and takes back what
//                                this bridge sends next. Only the four browsers in browsers.h.
//   Request(s url, s name) → s   any other app asking for a download: the person is asked first
//   ShowFile(s path)             the window, with the download of that file chosen (the Installer's
//                                "Open Downloads" for a locked package)
//   About(s path) → a{sv}        Zirah's Files and Installer only: where a file Downloads finished
//                                came from (a locked one can't say it itself)
//
// Downloads only fetches what the person starts, or what Firefox hands over
// (checked by the caller's program: the bridge, started by Firefox), or a
// Chrome-type browser from the Zirah Store (the bridge, speaking for the
// browser at the other end of its socket, which Downloads reads). Anything
// another app asks for waits for the person's answer on a card, so no app can
// use Downloads to reach a site the firewall keeps it from.
//
// It also tells the dock its progress (com.canonical.Unity.LauncherEntry) and
// says things in notifications: carried on after a restart, a file arrived, a
// checksum didn't match, a download stopped.
#include <QDBusContext>
#include <QDBusServiceWatcher>
#include <QDBusUnixFileDescriptor>
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QVariantMap>

class App;
class Engine;
class DownloadSettings;

class Service : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Downloads")

  public:
    Service(App *app, Engine *engine, DownloadSettings *settings, QObject *parent = nullptr);
    bool registerOnBus();
    /** Requests still waiting for the person's answer. */
    int pendingRequests() const { return int(m_requests.size()); }

  public slots:
    Q_SCRIPTABLE void Show();
    Q_SCRIPTABLE void ShowLinks(const QStringList &links);
    Q_SCRIPTABLE void Resume(bool atLogin);
    Q_SCRIPTABLE QVariantMap FirefoxSettings();
    Q_SCRIPTABLE QString HandOver(const QVariantMap &item, QString &id);
    Q_SCRIPTABLE bool TakeBack(const QString &id);
    Q_SCRIPTABLE void SpeakFor(const QDBusUnixFileDescriptor &socket);
    Q_SCRIPTABLE QString Request(const QString &url, const QString &name);
    Q_SCRIPTABLE void ShowFile(const QString &path);
    Q_SCRIPTABLE QVariantMap About(const QString &path);

  private slots:
    void onAction(uint id, const QString &key);
    void onClosed(uint id, uint reason);

  private:
    struct Asked
    {
        QString url, name, app;
    };
    uint callerPid() const;
    bool callerIsFirefoxBridge() const;
    /** The Chrome-type browser (Flatpak id) the bridge calling now speaks for, "" if none. */
    QString callerBrowser() const;
    QString callerAppName() const;
    uint notify(const QString &summary, const QString &body, const QStringList &actions, int urgency, uint replaces = 0);
    void updateDock();

    App *m_app;
    Engine *m_engine;
    DownloadSettings *m_settings;
    QHash<uint, Asked> m_requests;          // notification id → what an app asked for
    QHash<uint, QString> m_about;           // notification id → download id (finished, mismatch, stopped)
    uint m_carriedOn = 0;
    QHash<QString, int> m_askedBy;          // app → requests waiting
    QHash<QString, QString> m_speakers;     // the bridge's bus name → the browser it speaks for (SpeakFor)
    QDBusServiceWatcher m_speakerWatch;     // …forgotten when the bridge leaves the bus
    qint64 m_lastDock = 0;
    bool m_dockShown = false;
};
