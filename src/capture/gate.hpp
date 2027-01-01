#pragma once

// Who may read the screen, or act on the desktop as if they were the person.
// Wayland has no permissions of its own: every client sees every global.
// Zirah installs a global filter that offers each sensitive global only to the
// programs that need it. The capture global goes to Zirah's capture
// programs, recognised by the group zirah-capture the kernel recorded when
// they connected (they are installed setgid to it, which also keeps every app
// from attaching to them; src/capture/capture.h). The rest go to programs
// recognised by the executable they run: wlr-screencopy, export-dmabuf, the
// virtual keyboard and pointer and the pointer's picture (zirah-pointer-v1) to
// Zirah Remote's screen program when the shell started it (remote desktop); clipboard reading (data-control) and the virtual
// keyboard to the shell; the session lock to zirah-lock;
// gamma to wlsunset; output power to wlopm; output management to wlr-randr.
// Listing and closing every
// window (foreign-toplevel) and being an input method go to no one until
// Zirah ships something that needs them. The lists are compiled in, so
// nothing at run time can widen them.
//
// The gate also watches for ext-session-lock objects, so captures can be
// refused from the moment a lock is asked for until the unlock.

#include <wayland-server-core.h>

#include <functional>
#include <memory>
#include <string>
#include <sys/types.h>
#include <unordered_map>
#include <unordered_set>

namespace zirah_capture
{
/**
 * The group Zirah's capture programs are installed setgid to
 * (zirah-capture), or (gid_t)-1 if the system has none. A connection made
 * with it as the effective group comes from one of them: the kernel records
 * the group at connect, and no app can get it into a connection of its own.
 */
gid_t capture_gid();

/**
 * Which installed capture program a process runs, for logs and the shell's
 * light: its program file, or (it isn't dumpable, so that can't be read) the
 * one whose name the kernel keeps for it. Identity comes from capture_gid().
 */
std::string capture_program(pid_t pid);

/** The process runs exactly the file at @path (the same inode). */
bool runs(pid_t pid, const char *path);

/**
 * Why a process running an allowlisted program can't be trusted right now,
 * or "" if it can: another mount namespace, being traced, loader variables
 * (LD_PRELOAD, QT_PLUGIN_PATH, ...), or code mapped from outside /usr other
 * than @exe itself and Qt's QML JIT memory. The IPC server (ipc-server.hpp)
 * asks the same.
 */
std::string distrust(pid_t pid, const std::string& exe);

struct client_info
{
    pid_t pid = 0;
    std::string exe;
    bool capture = false;   // may see zirah_capture_manager_v1
    bool once = false;      // opened just this once (src/once): gets nothing it could draw without its dashed edge
    std::unordered_set<std::string> allowed;   // the sensitive globals it may see
};

class gate_t
{
  public:
    explicit gate_t(wl_display *display);
    ~gate_t();
    gate_t(const gate_t&) = delete;
    gate_t& operator =(const gate_t&) = delete;

    /** What this client may see; worked out once, when first asked. */
    const client_info& info(const wl_client *client);

    /** ext_session_lock_v1 objects alive (a lock asked for, held, or not yet released). */
    int lock_objects() const
    {
        return locks;
    }

  private:
    struct tracked_client;
    wl_display *display;
    std::unordered_map<const wl_client*, std::unique_ptr<tracked_client>> clients;
    int locks = 0;

    struct hook_t;
    std::unique_ptr<hook_t> client_created;
    std::unordered_set<hook_t*> lock_hooks;   // one per live lock object

    tracked_client& track(wl_client *client);
    void watch_resource(wl_resource *resource);

    static bool filter(const wl_client *client, const wl_global *global, void *data);
};
}
