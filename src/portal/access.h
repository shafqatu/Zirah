#pragma once
// org.freedesktop.impl.portal.Access: xdg-desktop-portal's own yes/no
// questions, drawn as Zirah's card. xdg-desktop-portal 1.20 offers the
// Screenshot portal to apps only when some backend answers Access, and
// Debian's only ones are GTK, GNOME or KDE dialogs; with this one the camera
// and location questions are Zirah's card too. xdg-desktop-portal keeps
// those answers itself (its permission store), so there's no Next time here.
#include "portal.h"

#include <QObject>

namespace portal
{
class AccessPortal : public QObject
{
    Q_OBJECT

  public:
    explicit AccessPortal(PortalContext *ctx, QObject *parent = nullptr);
    void accessDialog(const QDBusMessage &call, const QString &handle, const QString &appId, const QString &title,
                      const QString &subtitle, const QString &body, const QVariantMap &options);

  private:
    PortalContext *m_ctx;
};
}
