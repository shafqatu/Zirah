#pragma once
// Zirah's updates, on the desktop (the canvas board "Updates", Ready: "How
// Zirah tells you"). While an update waits for a restart, the top bar's power
// button has a dot and its menu "Restart to update" (TopBar.qml,
// PowerMenu.qml); one notification says so ("Zirah 1.5 is ready · Restart
// when it suits you."), and a security fix that has waited three days asks
// once more. Never a countdown, never a restart by itself.
//
// It listens to Zirah's update service (zirah-updated, src/updated:
// org.zirah.Updates1 on the system bus), whose Changed() means "read
// Status() again". A build without the service has nothing to show, and
// nothing is logged: the shell asks once, a moment after it starts (which
// starts the service if it's installed), and otherwise waits for the name to
// appear on the bus. What was said already is kept in
// ~/.local/state/zirah/updates-shown.json, so the shell starting again
// doesn't say it twice.
//
// How updates come (0.9.6, docs/design.md "Update choices"): with "Ask me
// first" (and after a check with "Only when I check") a new version gets a
// card, "Zirah 0.9.7 is out", with its size and what's new, and Download,
// Later and Skip this version; the ready card has Skip too. Later says it
// again the next day. Skipping a security fix asks once more, in Control
// Panel. With "Only when I check", 30 days without a check is said once.
// While an update is ready, the power menu's plain Restart and Shut down
// keep today's version for the next start, this once (KeepForNextStart).
//
// System add-ons (docs/design.md, "System add-ons"): when a graphics add-on
// such as NVIDIA's didn't load at this start, Zirah started with the free
// driver; one note after login says so ("Safe graphics this time"), with
// Open Drivers. Once per start.
#include <QHash>
#include <QObject>

#include <functional>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

class UpdatesWatch : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(SystemUpdates)
    QML_SINGLETON
    // An update is in the spare copy, waiting for a restart
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(QString readyVersion READ readyVersion NOTIFY changed)
    // …and it has a security fix
    Q_PROPERTY(bool security READ security NOTIFY changed)

public:
    explicit UpdatesWatch(QObject *parent = nullptr);
    static UpdatesWatch *instance();
    static UpdatesWatch *create(QQmlEngine *, QJSEngine *);

    bool ready() const { return !m_ready.isEmpty(); }
    QString readyVersion() const { return m_ready; }
    bool security() const { return m_security; }

    /** Restart into the update that's ready (the service restarts the computer) */
    Q_INVOKABLE void restartToUpdate();
    /** Control Panel › Updates & Recovery */
    Q_INVOKABLE void openPage();
    /** The power menu's Restart or Shut down while an update is ready: without it, this once */
    Q_INVOKABLE void powerWithout(const QString &what);
    /** Before the computer goes down without the update: the next start is today's version (then()) */
    void keepThen(const std::function<void()> &then);

signals:
    void changed();

private slots:
    void serviceChanged();

private:
    void read();
    void consider();
    bool say(const QString &summary, const QString &body, const QStringList &actions, const QString &about = QString(), const QString &tag = QString());
    void closeSaid(const QString &prefix, const QString &keep);
    void act(const QString &key, const QString &version);
    void callService(const QString &method, const QVariantList &args, const QString &failTitle);
    void readAddons();
    void loadShown();
    void saveShown();
    QString iconPath() const;

    QString m_ready;                          // the version waiting, "" if none
    bool m_security = false;                  // (of the ready version, or else of the one available)
    QString m_available, m_mode, m_state;     // a new version not downloaded; auto | ask | manual; idle | downloading…
    qint64 m_size = 0, m_lastCheck = 0, m_modeSince = 0;
    QStringList m_newsTitles;                 // what's new in it, for the card
    QString m_shownAvailable;                 // the version whose "is out" card was shown
    qint64 m_shownStale = 0;                  // the last check whose 30-day note was shown
    QHash<QString, qint64> m_later;           // Later: a version, when to say it again
    qint64 m_readySince = 0;
    bool m_reading = false, m_readAgain = false;
    QString m_shownReady, m_shownReminder;    // the versions already told about
    QString m_shownAddonBoot;                 // the start whose add-on note was shown (boot id)
    QHash<uint, QString> m_notes;             // the notifications on show (their buttons are ours), with their version
    bool m_hooked = false;
    QTimer m_soon;                            // Changed() comes in bursts while downloading
    QTimer m_reminder;                        // when a security fix will have waited three days
};
