#pragma once
// org.freedesktop.impl.portal.Notification: an app's notifications go to the
// shell's own (org.freedesktop.Notifications, src/shell/notifications.cpp),
// named by the app's desktop file (desktop-entry), so they show its icon and
// follow its notification settings like any other app's. Buttons and a click
// on the notification come back to the app as its actions; a priority becomes
// urgency, "transient" stays out of the list. An icon the app sends as a
// picture is kept in $XDG_RUNTIME_DIR/zirah-portal-notes while shown.
#include "appsportal.h"

#include <QHash>
#include <QObject>

namespace portal
{
class NotificationPortal : public QObject
{
    Q_OBJECT

  public:
    explicit NotificationPortal(AppsContext *ctx, QObject *parent = nullptr);
    void add(const QDBusMessage &call, const QString &appId, const QString &id, const QVariantMap &notification);
    void remove(const QDBusMessage &call, const QString &appId, const QString &id);

  signals:
    void actionInvoked(const QString &appId, const QString &id, const QString &action, const QVariantList &parameter);

  private slots:
    void onActionInvoked(uint serverId, const QString &key);
    void onActivationToken(uint serverId, const QString &token);
    void onClosed(uint serverId, uint reason);

  private:
    struct Action { QString name; QVariant target; bool hasTarget = false; };
    struct Shown
    {
        QString appId, id;
        QHash<QString, Action> actions;   // the server's key ("default", "b0"…) → the app's action
        QString iconFile;                 // a picture we wrote, removed when it goes
        QString token;                    // the activation token for the next action
    };
    AppsContext *m_ctx;
    QHash<QString, uint> m_ids;    // app id + "\n" + its id → the server's id
    QHash<uint, Shown> m_shown;
    bool m_markup = false;
    bool m_asked = false;
};
}
