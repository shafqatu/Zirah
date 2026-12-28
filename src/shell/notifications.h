#pragma once
// Notifications: the shell is the desktop's notification server
// (org.freedesktop.Notifications on the session bus, the standard every Linux
// app uses), as designed in the desktop mockup and Control Panel ›
// Notifications:
//
//   - a banner at the top right, under any security question, for a few
//     seconds (urgent ones stay until dismissed);
//   - the list under the calendar in the clock's panel, with each
//     notification's buttons, until dismissed, cleared or older than the time
//     chosen (a day, a week or a month; kept on this computer only);
//   - the bell in the top bar counts the ones not seen yet;
//   - Do Not Disturb holds the banners back, except urgent ones: by hand
//     (Quick settings), every night between two times, while the screen is
//     shared or recorded, or while an app is full screen. Security questions
//     aren't notifications and always come through;
//   - each app may show banners and go in the list, go in the list only, or
//     not notify at all; the page shows how many each sent in the last week.
//     Since 0.9.6 that choice is at hand too (the canvas board "NotifyAccess",
//     21 Dec 2026): "⋯" on every banner and card, an app's first banner asks
//     once (not Zirah's own apps), the clock's list has "Apps", and the
//     bell's right click gives Do Not Disturb for an hour or until morning.
//
// Settings: ~/.config/zirah/notifications.json. The list and the counts:
// ~/.local/state/zirah/ (notifications.json, notification-apps.json).
#include <QDBusAbstractAdaptor>
#include <QDBusVariant>
#include <QDateTime>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

class NotificationServer : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Notifications)
    QML_SINGLETON
    // [{id, app, appId, icon, summary, body, actions: [{key, label}], urgency, time, read}], newest first
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    // The ones showing as banners right now, newest first
    Q_PROPERTY(QVariantList banners READ banners NOTIFY changed)
    Q_PROPERTY(int unread READ unread NOTIFY changed)
    // Do Not Disturb switched on by hand
    Q_PROPERTY(bool doNotDisturb READ doNotDisturb WRITE setDoNotDisturb NOTIFY changed)
    // Quiet now, for any reason; why: "", "hand", "schedule", "sharing", "game", "fullscreen"
    Q_PROPERTY(bool quiet READ quiet NOTIFY changed)
    Q_PROPERTY(QString quietReason READ quietReason NOTIFY changed)
    // {schedule: bool, from: "22:00", to: "07:00", whileSharing: bool, whileFullscreen: bool, keepDays: 1|7|30}
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY changed)
    // Do Not Disturb by hand until a time ("HH:mm"), or "" (until switched off)
    Q_PROPERTY(QString quietUntil READ quietUntil NOTIFY changed)
    // Every app that notified, as apps() (the clock's "Apps", Control Panel)
    Q_PROPERTY(QVariantList apps READ apps NOTIFY changed)
    // The last choice made from a notification, for its Undo card:
    // {key, name, mode, before} for a few seconds, else empty
    Q_PROPERTY(QVariantMap lastChange READ lastChange NOTIFY changed)
    // The clock's panel shows its "Apps" sheet (the bell's menu opens it there)
    Q_PROPERTY(bool showApps READ showApps WRITE setShowApps NOTIFY changed)

public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit NotificationServer(QObject *parent);
    static NotificationServer *instance();
    static NotificationServer *create(QQmlEngine *, QJSEngine *);
    // Take org.freedesktop.Notifications on the session bus
    bool registerOnBus();

    QVariantList items() const;
    QVariantList banners() const;
    int unread() const;
    bool doNotDisturb() const { return m_dnd; }
    void setDoNotDisturb(bool on);
    // Game mode (src/shell/gamemode.h): quiet while a game plays, never saved
    void setGameQuiet(bool on);
    bool quiet() const { return !m_quietReason.isEmpty(); }
    QString quietReason() const { return m_quietReason; }
    QVariantMap settings() const;
    QString quietUntil() const;
    QVariantMap lastChange() const { return m_lastChange; }
    bool showApps() const { return m_showApps; }
    void setShowApps(bool on) { if (on != m_showApps) { m_showApps = on; emit changed(); } }

    // How an app may notify, chosen on one of its notifications or in the
    // clock's "Apps": banners, list or off; kept at once, with Undo
    Q_INVOKABLE void choose(const QString &appKey, const QString &mode);
    Q_INVOKABLE void undoChoice();
    // The first notification's question, answered "Keep banners"
    Q_INVOKABLE void keep(uint id);
    // Do Not Disturb for a while: "hour", or "morning" (until the schedule's
    // end, or 7:00); "" switches it off
    Q_INVOKABLE void quietFor(const QString &howLong);

    // A button on a notification (closes it, unless the app asked it to stay)
    Q_INVOKABLE void invoke(uint id, const QString &actionKey);
    // Clicking the notification itself: its "default" action, if it has one
    Q_INVOKABLE void activate(uint id);
    Q_INVOKABLE void dismiss(uint id);
    Q_INVOKABLE void hideBanner(uint id);
    // A banner stays while its "⋯" menu is open, and goes a few seconds after
    Q_INVOKABLE void holdBanner(uint id, bool hold);
    Q_INVOKABLE void clearAll();
    // The list was seen (the clock's panel opened)
    Q_INVOKABLE void markRead();

    // Control Panel › Notifications (over the shell's D-Bus face): "" or why not
    QString setSetting(const QString &key, const QString &value);
    QString setAppMode(const QString &appKey, const QString &mode);   // banners, list, off
    // [{key, name, appId, icon, mode, week: [7 counts, oldest first], total, last}], most active first
    QVariantList apps() const;
    // Something that decides "quiet" changed (the screen shared, a window full screen)
    void reconsider();
    // Pictures of the shell (ZIRAH_SHELL_PICTURE_NOTIFY): made-up apps and
    // notifications: "banner", "first", "menu", "undo", "list", "apps"
    void sample(const QString &what);

    // The D-Bus interface (see NotificationsAdaptor)
    uint notify(const QString &appName, uint replacesId, const QString &appIcon, const QString &summary, const QString &body,
                const QStringList &actions, const QVariantMap &hints, int expireTimeout);
    // The same for an app over D-Bus (not the shell's own): its first banner may ask
    uint notifyFromApp(const QString &appName, uint replacesId, const QString &appIcon, const QString &summary, const QString &body,
                       const QStringList &actions, const QVariantMap &hints, int expireTimeout);
    void close(uint id, uint reason);
    // Every notice whose mark starts with this goes (closed by its sender, 3), also ones from
    // before a restart; but not one marked exactly keep
    void closeTagged(const QString &prefix, const QString &keep = QString());
    // A notice without a mark (said before marks were) from this app with these words goes
    void closeUnmarked(const QString &appName, const QString &summary);

signals:
    void changed();
    void closed(uint id, uint reason);          // 1 expired, 2 dismissed, 3 closed by the app
    void actionInvoked(uint id, const QString &actionKey);
    // A notification that asked for a sound came in (visual alerts, a11ykeys.h)
    void rang(const QString &appId);

private:
    struct Note {
        uint id = 0;
        QString app, appId, icon, summary, body;
        QList<QPair<QString, QString>> actions;   // key, label
        int urgency = 1;                          // 0 low, 1 normal, 2 critical
        bool resident = false, transient = false, read = false, banner = false;
        // From an app over D-Bus, not the shell; its first banner, which asks
        bool fromApp = false, first = false;
        // The shell's own mark for notices it takes back later (hint "x-zirah-tag"; kept in the list)
        QString tag;
        QDateTime time;
        QTimer *timer = nullptr;
    };
    struct AppStats {
        QString name, appId, icon;
        QDateTime last;
        QMap<QString, int> days;                  // "2026-12-01" → how many
    };
    QVariantMap toMap(const Note &n) const;
    static QString keyFor(const QString &appName, const QString &appId);
    void loadSettings();
    void saveSettings();
    void loadList();
    void saveList();
    void saveStats();
    void prune();
    QString computeQuiet() const;

    QList<Note> m_notes;   // newest first
    uint m_nextId = 1;
    bool m_dnd = false;
    bool m_schedule = true;
    QString m_from = QStringLiteral("22:00"), m_to = QStringLiteral("07:00");
    bool m_whileSharing = true, m_whileFullscreen = false;
    bool m_game = false;
    int m_keepDays = 7;
    QHash<QString, QString> m_modes;          // app key → banners | list | off
    QSet<QString> m_asked;                    // apps whose first banner asked
    QDateTime m_dndUntil;                     // Do Not Disturb by hand ends then (invalid: when switched off)
    QTimer m_dndEnd;
    QVariantMap m_lastChange;
    QTimer m_lastChangeEnd;
    bool m_showApps = false;
    bool m_fromApp = false;
    QHash<QString, AppStats> m_stats;
    QString m_quietReason;
    QTimer m_clock;                           // the schedule's edges
    QTimer m_saveList;
};

// org.freedesktop.Notifications, version 1.2 of the specification
class NotificationsAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")

public:
    explicit NotificationsAdaptor(NotificationServer *server);

public slots:
    QStringList GetCapabilities();
    uint Notify(const QString &app_name, uint replaces_id, const QString &app_icon, const QString &summary, const QString &body,
                const QStringList &actions, const QVariantMap &hints, int expire_timeout);
    void CloseNotification(uint id);
    QString GetServerInformation(QString &vendor, QString &version, QString &spec_version);

signals:
    void NotificationClosed(uint id, uint reason);
    void ActionInvoked(uint id, const QString &action_key);

private:
    NotificationServer *m_server;
};
