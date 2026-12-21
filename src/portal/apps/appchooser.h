#pragma once
// org.freedesktop.impl.portal.AppChooser: "Open with", when an app opens a
// file or a link (xdg-desktop-portal's OpenURI asks here when more than one
// app could, or when the app asked to choose). Zirah's card lists the apps
// xdg-desktop-portal offers, each with its icon (Zirah's own drawn ones),
// the last one chosen first; Enter opens, Escape says no.
#include "appsportal.h"

#include <QHash>
#include <QObject>
#include <QPointer>

namespace portal
{
class AppChooserPortal : public QObject
{
    Q_OBJECT

  public:
    explicit AppChooserPortal(AppsContext *ctx, QObject *parent = nullptr);
    void choose(const QDBusMessage &call, const QString &handle, const QString &appId, const QStringList &choices, const QVariantMap &options);
    void updateChoices(const QDBusMessage &call, const QString &handle, const QStringList &choices);
    /** The apps as the card shows them: [{ id, name, icon }]. */
    static QVariantList describe(const QStringList &ids);
    QQuickWindow *show(const QVariantMap &properties);

  private:
    AppsContext *m_ctx;
    QHash<QString, QPointer<QQuickWindow>> m_open;   // request handle → its card
};
}
