#pragma once
// org.freedesktop.impl.portal.Background: which apps run, and starting at login.
//
// xdg-desktop-portal 1.20 offers apps the Background portal only when a
// backend answers this. Asking to run in the background or to start at login
// is the frontend's own question, drawn by Zirah's Access card; once allowed,
// EnableAutostart writes ~/.config/autostart/APP.desktop, which the shell
// starts at login (as any XDG autostart file; Control Panel lists them).
//
// GetAppState: Zirah can't yet tell an app with a window from one without
// (that needs the shell's window list), so every running Flatpak app counts
// as running ("1"). The frontend therefore never says "X is running in the
// background" and never stops one for it; NotifyBackground, which would ask,
// is answered "allow this time" should it come.
#include "appsportal.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QSet>
#include <QTimer>

namespace portal
{
class BackgroundPortal : public QObject
{
    Q_OBJECT

  public:
    explicit BackgroundPortal(AppsContext *ctx, QObject *parent = nullptr);
    QVariantMap appState(const QDBusMessage &call);
    uint notifyBackground(const QDBusMessage &call, const QString &handle, const QString &appId, QVariantMap &results);
    bool enableAutostart(const QDBusMessage &call, const QString &appId, bool enable, const QStringList &commandline, uint flags);
    /** The Flatpak apps running now (their instance folders in $XDG_RUNTIME_DIR/.flatpak). */
    static QSet<QString> runningApps();

  signals:
    void runningChanged();

  private:
    void watch();
    AppsContext *m_ctx;
    QFileSystemWatcher m_watcher;
    QTimer m_settle;
    QSet<QString> m_last;
};
}
