#pragma once
// What can be shared: the open windows (from Wayfire's IPC) and the screens.
// Protected windows (Passwords, the keyring's prompts) are never offered, and
// the plugin draws them black anyway if they open during a share.
#include "grabber.h"

#include <QList>
#include <QLocalSocket>
#include <QRect>
#include <QString>

#include <memory>

namespace portal
{
struct Source
{
    QString key;            // "window:<view id>" or "screen:<output name>"
    Target target;
    QString title;          // the window's title, or the screen's name
    QString appId;          // a window's Wayland app id
    QString app;            // its desktop id when known
    QString appName;
    QString icon;
    int pid = 0;
    QRect logical;          // where it is, global logical coordinates
    QSize pixels;           // screens: the size in pixels
    bool focused = false;
};

class Sources
{
  public:
    virtual ~Sources() = default;
    /** Every mapped toplevel window, protected ones included (offered() filters). */
    virtual QList<Source> windows() = 0;
    virtual QList<Source> screens() = 0;
};

/**
 * Windows from Wayfire ($WAYFIRE_SOCKET), screens from Qt. @ipcSocket: the
 * connection to Wayfire's IPC socket made at start (ZirahCapture::
 * takeIpcSocket()), kept and used for every list, or -1 to connect each time.
 */
class DesktopSources : public Sources
{
  public:
    explicit DesktopSources(int ipcSocket = -1);
    ~DesktopSources() override;
    QList<Source> windows() override;
    QList<Source> screens() override;

  private:
    std::unique_ptr<QLocalSocket> m_ipc;
};

/** True for apps whose windows are never shown to other apps. */
bool isProtectedAppId(const QString &waylandAppId);
/** The windows that may be offered. */
QList<Source> offered(const QList<Source> &windows);
}
