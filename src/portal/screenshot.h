#pragma once
// Screenshot and PickColor for other apps.
//
// Interactive screenshots and colour picking are Zirah Screenshot's own
// overlays (org.zirah.Screenshot PickArea and PickColour): the person
// chooses, so nothing more is asked. A screenshot without choosing is the
// whole screen, after the "X wants a screenshot" card unless the app is
// always allowed. Pictures are handed over as PNG files in
// $XDG_RUNTIME_DIR/zirah-portal (wiped at logout; older than 10 minutes are
// removed as new ones come).
#include "portal.h"

#include <QDBusMessage>
#include <QObject>

namespace portal
{
class Request;

class ScreenshotPortal : public QObject
{
    Q_OBJECT

  public:
    explicit ScreenshotPortal(PortalContext *ctx, QObject *parent = nullptr);
    void screenshot(const QDBusMessage &call, const QString &handle, const QString &appId, const QVariantMap &options);
    void pickColor(const QDBusMessage &call, const QString &handle, const QString &appId);

    static QString outputFolder();

  private:
    void pickArea(Request *request, const AppInfo &app);
    void askThenShoot(Request *request, const AppInfo &app);
    void shoot(Request *request, const AppInfo &app);
    /** Re-saves zirah-screenshot's file as our own PNG, if it is one. "" otherwise. */
    QString adopt(const QString &path);

    PortalContext *m_ctx;
};
}
