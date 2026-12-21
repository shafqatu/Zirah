#pragma once
// The screen reader (docs/design.md "Screen reader"; canvas board
// AccessibilityMore, steps "Screen reader", "Reader settings", "Reader
// choices"): GNOME's Orca, drawn by Zirah, from the add-on "orca"
// (mkosi/addons/orca) that is fetched the first time someone turns it on.
//
// The shell starts and stops Orca itself (/usr/libexec/zirah-orca, the
// add-on's launcher: no customizations, no GTK windows, no X11), on Control
// Panel's switch (the pref "a11y.reader") and on Super+Alt+S. It writes
// Orca's settings from Zirah's own (~/.config/zirah/reader.json), turns
// the accessibility bus on only while Orca runs (org.a11y.Status), and draws
// what Orca says in the speech panel (ReaderPanel.qml) from the socket it
// gave Orca on fd 3.
//
// On Wayland Orca 48 gets its keys from org.freedesktop.a11y.Manager's
// KeyboardMonitor (libatspi's AtspiDeviceA11yManager). The shell answers
// that name only while Orca runs, and only Orca's own connection: the
// process it started, checked by its PID with the bus. Watching and
// grabbing keys go to the compositor plugin zirah-a11y
// ("zirah-a11y/key-monitor" over Wayfire's IPC, which only the shell may
// call), and its key events come back as KeyEvent signals sent to Orca alone.
#include <QDBusVirtualObject>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QProcess;
class QSocketNotifier;
class QDBusServiceWatcher;
class WayfireIpc;
class ScreenReader;

// org.freedesktop.a11y.KeyboardMonitor at /org/freedesktop/a11y/Manager
class KeyboardMonitor : public QDBusVirtualObject
{
    Q_OBJECT
  public:
    explicit KeyboardMonitor(ScreenReader *reader);
    QString introspect(const QString &path) const override;
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override;

  private:
    ScreenReader *m_reader;
};

// Super+Alt+S and Control Panel: org.zirah.Shell.Reader at /org/zirah/Shell/Reader
class ReaderBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Shell.Reader")
  public:
    explicit ReaderBus(ScreenReader *reader);
  public slots:
    void Toggle();
    void Quiet();
    /** {"state", "installed", "error", "progress"} as JSON */
    QString State();

  private:
    ScreenReader *m_reader;
};

class ScreenReader : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Reader)
    QML_SINGLETON
    // off | getting (the add-on is on its way) | starting | on | stopping
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    // While getting: how far the add-on's download is, in % (0 before the first figure)
    Q_PROPERTY(int progress READ progress NOTIFY stateChanged)
    // The add-on is here (/usr/libexec/zirah-orca)
    Q_PROPERTY(bool installed READ installed NOTIFY stateChanged)
    // Why the last start didn't work, or ""
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    // What Orca says now: the first part (what has the focus) and the rest
    Q_PROPERTY(QString heading READ heading NOTIFY spokenChanged)
    Q_PROPERTY(QString detail READ detail NOTIFY spokenChanged)
    Q_PROPERTY(bool talking READ talking NOTIFY spokenChanged)
    // "Caps Lock" or "Insert": the reader key, for the panel's key help
    Q_PROPERTY(QString readerKey READ readerKey NOTIFY settingsChanged)
    // The speech panel shows while the reader is on (reader.json "panel")
    Q_PROPERTY(bool panel READ panel NOTIFY settingsChanged)

  public:
    explicit ScreenReader(QObject *parent = nullptr);
    ~ScreenReader() override;
    static ScreenReader *instance();

    QString state() const { return m_state; }
    int progress() const { return m_progress; }
    bool installed() const;
    QString error() const { return m_error; }
    QString heading() const { return m_heading; }
    QString detail() const { return m_detail; }
    bool talking() const { return m_talking; }
    QString readerKey() const;
    bool panel() const;

    /** Turn the reader on or off (the pref a11y.reader follows). */
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void stopTalking();
    /** Control Panel › Screen reader opens at the reader's page. */
    Q_INVOKABLE void openSettings();

    // The KeyboardMonitor's methods, for Orca's connection only
    bool allowed(const QString &sender);
    void watch(const QString &sender, bool on);
    void grabAll(const QString &sender, bool on);
    void setGrabs(const QString &sender, const QList<uint> &modifiers, const QList<QPair<uint, uint>> &keystrokes);

  signals:
    void stateChanged();
    void spokenChanged();
    void settingsChanged();

  private:
    void followPref();
    void start();
    void stop();
    void setState(const QString &s, const QString &error = QString());
    void getAddon();
    void checkAddon();
    void addonFailed(const QString &why);
    void writeOrcaSettings();
    void readLink();
    void send(const QJsonObject &message);
    void heard(const QJsonObject &message);
    void sendKeyMonitor();
    void onIpcEvent(const QString &name, const QJsonObject &data);
    void setA11yBus(bool on);
    void forget(const QString &sender);
    QJsonObject settings() const;

    QString m_state = QStringLiteral("off");
    QString m_error;
    QProcess *m_orca = nullptr;
    qint64 m_orcaPid = 0;
    int m_link = -1;                       // our end of Orca's socket (SOCK_SEQPACKET)
    QSocketNotifier *m_linkNotifier = nullptr;
    KeyboardMonitor *m_monitor = nullptr;
    bool m_nameOwned = false;
    WayfireIpc *m_ipc = nullptr;           // a connection of its own: key events come back on it
    QDBusServiceWatcher *m_watcher = nullptr;
    QHash<QString, qint64> m_pids;         // bus name → PID, as the bus said
    QSet<QString> m_watchers, m_grabbers;
    QList<uint> m_modifiers;
    QList<QPair<uint, uint>> m_grabs;
    bool m_reloaded = false;               // the user manager and the bus have seen the add-on
    // The add-on asked for: InstallAddon only queues it, so it's followed in
    // Addons() until it's on, failed or waiting for a restart
    QTimer m_follow;
    qint64 m_fetchSince = 0;
    int m_progress = 0;
    bool m_checking = false;
    bool m_asking = false;                 // InstallAddon hasn't answered yet (the password, maybe)
    uint m_failNote = 0;                   // the notification that says it didn't come
    bool m_wanted = false;                 // the pref says on
    QString m_heading, m_detail;
    bool m_talking = false;
    QTimer m_talkTimer;
    qint64 m_settingsStamp = 0;            // reader.json's time when last read (watched in the constructor)
};
