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
//
// Settings: ~/.config/zirah/notifications.json. The list and the counts:
// ~/.local/state/zirah/ (notifications.json, notification-apps.json).
#include <QDBusAbstractAdaptor>
#include <QDBusVariant>
#include <QDateTime>
#include <QObject>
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
    // Quiet now, for any reason; why: "", "hand", "schedule", "sharing", "fullscreen"
    Q_PROPERTY(bool quiet READ quiet NOTIFY changed)
    Q_PROPERTY(QString quietReason READ quietReason NOTIFY changed)
    // {schedule: bool, from: "22:00", to: "07:00", whileSharing: bool, whileFullscreen: bool, keepDays: 1|7|30}
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY changed)

public:
    explicit NotificationServer(QObject *parent = nullptr);
    static NotificationServer *instance();
    static NotificationServer *create(QQmlEngine *, QJSEngine *);
    // Take org.freedesktop.Notifications on the session bus
    bool registerOnBus();

    QVariantList items() const;
    QVariantList banners() const;
    int unread() const;
    bool doNotDisturb() const { return m_dnd; }
    void setDoNotDisturb(bool on);
    bool quiet() const { return !m_quietReason.isEmpty(); }
    QString quietReason() const { return m_quietReason; }
    QVariantMap settings() const;

    // A button on a notification (closes it, unless the app asked it to stay)
    Q_INVOKABLE void invoke(uint id, const QString &actionKey);
    // Clicking the notification itself: its "default" action, if it has one
    Q_INVOKABLE void activate(uint id);
    Q_INVOKABLE void dismiss(uint id);
    Q_INVOKABLE void hideBanner(uint id);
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

    // The D-Bus interface (see NotificationsAdaptor)
    uint notify(const QString &appName, uint replacesId, const QString &appIcon, const QString &summary, const QString &body,
                const QStringList &actions, const QVariantMap &hints, int expireTimeout);
    void close(uint id, uint reason);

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
    int m_keepDays = 7;
    QHash<QString, QString> m_modes;          // app key → banners | list | off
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
