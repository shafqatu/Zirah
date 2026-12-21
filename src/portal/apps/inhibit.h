#pragma once
// org.freedesktop.impl.portal.Inhibit: an app keeping the computer awake
// (a download, a call, a video) until it lets go (it closes the request).
//
//   Suspend (4): a logind "sleep" lock ("block"), held while the app holds
//                on, so Zirah's sleep-after timer (swayidle's `systemctl
//                suspend`) can't put the computer to sleep. Closing the lid
//                still does (logind's LidSwitchIgnoreInhibited=yes). Note:
//                the power menu's Sleep (`systemctl suspend` too) is refused
//                as well while a lock is held; logind names who holds it
//                (ListInhibitors), for the shell to say so.
//   Idle (8):    the screen stays on and doesn't lock: a Wayland idle
//                inhibitor (zwp_idle_inhibit_manager_v1, which Wayfire
//                honours; swayidle listens to Wayfire) on a surface of our
//                own, plus logind's "idle" lock for anything that asks it.
//   Logout (1) and user switching (2): Zirah has no session manager that
//                could hold these back; they are accepted and do nothing.
//
// CreateMonitor gives the app a session that says "running"; Zirah doesn't
// ask apps before logging out (QueryEndResponse is accepted and ignored).
#include "appsportal.h"

#include <QHash>
#include <QObject>

struct wl_display;
struct wl_event_queue;
struct wl_registry;
struct wl_compositor;
struct wl_surface;
struct zwp_idle_inhibit_manager_v1;

namespace portal
{
class InhibitPortal : public QObject
{
    Q_OBJECT

  public:
    explicit InhibitPortal(AppsContext *ctx, QObject *parent = nullptr);
    ~InhibitPortal() override;
    void inhibit(const QDBusMessage &call, const QString &handle, const QString &appId, uint flags, const QVariantMap &options);
    uint createMonitor(const QDBusMessage &call, const QString &handle, const QString &sessionHandle, const QString &appId);
    /** How many holds there are now: { sleep, idle } (for tests). */
    QVariantMap holds() const;

    // The Wayland registry's listener
    static void global(void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t version);
    static void globalRemove(void *data, wl_registry *registry, uint32_t name);

  signals:
    void stateChanged(const QDBusObjectPath &session, const QVariantMap &state);

  private:
    friend class InhibitHold;
    void holdIdle(bool on);
    AppsContext *m_ctx;
    int m_idleHolds = 0;
    int m_sleepHolds = 0;
    // Wayland, on our own queue
    wl_display *m_display = nullptr;
    wl_display *m_wrapper = nullptr;
    wl_event_queue *m_queue = nullptr;
    wl_registry *m_registry = nullptr;
    wl_compositor *m_compositor = nullptr;
    zwp_idle_inhibit_manager_v1 *m_manager = nullptr;
    wl_surface *m_surface = nullptr;
    void *m_inhibitor = nullptr;   // zwp_idle_inhibitor_v1
};
}
