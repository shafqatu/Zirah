#include "gate.hpp"
#include "trust.hpp"
#include "../once/onceclient.hpp"
#include <utility>

#include <wayfire/util/log.hpp>

#include <cstdlib>
#include <grp.h>
#include <cstring>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace zirah_capture
{
namespace
{
// The programs that may read the screen, installed setgid zirah-capture
// (mkosi.postinst.chroot). Compiled in on purpose; see gate.hpp. They are
// recognised by that group, not by these paths: they aren't dumpable, so
// their /proc can't be read. The paths name them in logs.
const char *const capture_programs[] = {
    "/usr/bin/zirah-screenshot",
    "/usr/libexec/xdg-desktop-portal-zirah",
    // Cast: the screen or one window on a TV, started by the shell only
    "/usr/libexec/zirah-cast-mirror",
};

#ifdef ZIRAH_CAPTURE_DEV_CLIENT
// Development builds only (cmake -DZIRAH_CAPTURE_DEV=ON): the test client,
// by its path and the checks below, like every other listed program.
const char *const dev_capture_clients[] = {
    "/usr/libexec/zirah/zirah-capture-test",
    ZIRAH_CAPTURE_DEV_CLIENT,
};
#endif

// A program that may see a sensitive global, and the program that must have
// started it, if any.
struct program_t
{
    const char *path;
    const char *parent = nullptr;
};

// Zirah Remote's screen program only as the shell's remote desktop (Control
// Panel › Remote access: the shell starts one for each connection, behind its door,
// a paired app's key and the account's password; src/remotedesktop). Started
// by anything else, it could watch the screen and type with nobody asked.
const program_t remoteDesktop{"/usr/libexec/zirah-remote-desktop", "/usr/bin/zirah-shell"};

// The shell itself: clipboard history (it reads what's copied without having
// the focus), and pasting a copy or a picked emoji and the on-screen
// keyboard's keys where no text box has the focus (it types through a
// virtual keyboard). Recognised like everything here: the same file as
// /usr/bin/zirah-shell, with nothing loaded into it (distrust()).
const program_t shell{"/usr/bin/zirah-shell"};

// Fcitx 5, the typing service, only as the shell started it (src/shell/
// typing.cpp: the shell's own environment, its private link on a file
// descriptor, its fixed list of add-ons). An Fcitx any app started could
// come with that app's environment and add-ons. Wayfire's input-method-v1
// plugin hands the input method to whichever program binds it first, so
// these globals must never be offered to anyone else, from the session's
// first moment.
const program_t fcitx{"/usr/bin/fcitx5", "/usr/bin/zirah-shell"};

// Every sensitive global and the programs that may see it (see gate.hpp). An
// empty list hides the global from everyone.
struct sensitive_t
{
    const char *interface;
    std::vector<program_t> programs;
};

const std::vector<sensitive_t>& sensitive_globals()
{
    static const std::vector<sensitive_t> list = {
        // Reading the screen: remote desktop (Control Panel › Remote access) uses
        // wlr-screencopy; export-dmabuf nobody yet
        {"zwlr_screencopy_manager_v1", {remoteDesktop}},
        {"zwlr_export_dmabuf_manager_v1", {remoteDesktop}},
        // Typing and moving the pointer as if the person did: remote desktop,
        // the shell (pasting, the on-screen keyboard outside text boxes) and
        // Fcitx 5 (input-method-v2 types through it)
        {"zwp_virtual_keyboard_manager_v1", {remoteDesktop, shell, fcitx}},
        {"zwlr_virtual_pointer_manager_v1", {remoteDesktop}},
        // The pointer's picture and place (zirah-pointer-v1.xml, pointer.hpp):
        // remote desktop, so the other computer shows it as its own pointer
        {"zirah_pointer_manager_v1", {remoteDesktop}},
        // Reading and setting the clipboard without being the focused app:
        // the shell keeps clipboard history (Super+V) and puts a copy back.
        // Remote desktop doesn't share the clipboard (yet), so not it; Fcitx's
        // own clipboard add-on is never started, so not Fcitx.
        {"zwlr_data_control_manager_v1", {shell}},
        {"ext_data_control_manager_v1", {shell}},
        // Seeing what's typed into other apps and typing into them: being the
        // input method. Fcitx 5 only, as the shell started it: input-method-v1
        // (Wayfire's plugin "input-method-v1": the method and its panel, the
        // candidate list's surface) and input-method-v2 (off in Wayfire,
        // workarounds/enable_input_method_v2, but kept closed too). Apps keep
        // text-input-v1/v3, which only ever see their own text box.
        {"zwp_input_method_v1", {fcitx}},
        {"zwp_input_panel_v1", {fcitx}},
        {"zwp_input_method_manager_v2", {fcitx}},
        // Locking the screen: a program that could would draw its own lock
        // screen and ask for the password. Zirah's lock screen alone
        // (src/lock; started by swayidle, so no parent is required)
        {"ext_session_lock_manager_v1", {{"/usr/bin/zirah-lock"}}},
        // The screen's colours (night light), turning screens off when idle,
        // and their resolution and layout (Control Panel › Displays)
        {"zwlr_gamma_control_manager_v1", {{"/usr/bin/wlsunset"}}},
        {"zwlr_output_power_manager_v1", {{"/usr/bin/wlopm"}}},
        {"zwlr_output_manager_v1", {{"/usr/bin/wlr-randr"}}},
        // Every window's title, and activating or closing any of them: the
        // shell uses Wayfire's IPC instead, and nothing else needs it
        {"zwlr_foreign_toplevel_manager_v1", {}},
        {"ext_foreign_toplevel_list_v1", {}},
    };
    return list;
}

/**
 * What a program in a once-locker ("Open it just this once", src/once) isn't
 * offered although others are: panels and overlays, which the compositor
 * doesn't frame, so they'd be on the screen without the dashed edge; and
 * keeping the desktop's own shortcuts for itself.
 */
bool not_for_once(const char *interface)
{
    return !strcmp(interface, "zwlr_layer_shell_v1") ||
           !strcmp(interface, "zwp_keyboard_shortcuts_inhibit_manager_v1");
}

const sensitive_t *sensitive(const char *interface)
{
    for (const auto& s : sensitive_globals())
    {
        if (!strcmp(s.interface, interface))
        {
            return &s;
        }
    }

    return nullptr;
}

}

// The process runs exactly this file: the same inode as the path seen from
// the compositor (trust.cpp, shared with Screenshot's check of the shell).
bool runs(pid_t pid, const char *path)
{
    return zirah_trust::runs(pid, path);
}

namespace
{
template<size_t N>
const char *listed(pid_t pid, const char *const (&list)[N])
{
    for (auto path : list)
    {
        if (runs(pid, path))
        {
            return path;
        }
    }

    return nullptr;
}
}

// Why an allowlisted program can't be trusted right now, or "" if it can
// (trust.cpp). Snapshots taken when it connects: they stop the easy ways of
// getting code into a listed program, not a determined attacker running as
// the same user, which only sandboxing other apps would.
std::string distrust(pid_t pid, const std::string& exe)
{
    return zirah_trust::distrust(pid, exe);
}

gid_t capture_gid()
{
    static const gid_t gid = [] {
        const group *g = getgrnam("zirah-capture");
        return g ? g->gr_gid : static_cast<gid_t>(-1);
    }();
    return gid;
}

std::string capture_program(pid_t pid)
{
    const std::string exe = zirah_trust::exe_of(pid);
    if (!exe.empty())
    {
        return exe;
    }

    // The kernel keeps 15 characters of the program's name
    const std::string comm = zirah_trust::comm_of(pid);
    for (auto path : capture_programs)
    {
        const std::string name = std::string(path).substr(std::string(path).rfind('/') + 1);
        if (!comm.empty() && (name.compare(0, 15, comm) == 0))
        {
            return path;
        }
    }

    return comm.empty() ? "a capture program" : comm;
}

namespace
{
pid_t parent_of(pid_t pid)
{
    return zirah_trust::parent_of(pid);
}

// The program was started by @parent (if it must be), and that parent can be
// trusted too.
bool started_as_needed(pid_t pid, const program_t& program)
{
    if (!program.parent)
    {
        return true;
    }

    const pid_t ppid = parent_of(pid);
    if (ppid <= 1)
    {
        return false;
    }

    // The shell can't be looked at (not dumpable): its saved group says it's
    // the protected shell (trust.hpp), and only its ancestors, Wayfire and
    // the login session, could attach to what it starts
    if (!strcmp(program.parent, shell.path))
    {
        return zirah_trust::is_protected(ppid, -1, zirah_trust::protected_program::shell, getuid());
    }

    if (!runs(ppid, program.parent))
    {
        return false;
    }

    const std::string why = distrust(ppid, program.parent);
    if (!why.empty())
    {
        LOGW("zirah-capture: not trusting ", program.path, " (pid ", pid, "): its parent ", program.parent,
            " ", why);
        return false;
    }

    return true;
}

client_info inspect(const wl_client *client)
{
    client_info ci;
    pid_t pid;
    uid_t uid;
    gid_t gid;
    wl_client_get_credentials(const_cast<wl_client*>(client), &pid, &uid, &gid);
    ci.pid = pid;
    ci.once = !zirah_once_id(pid).empty();   // (also as another user: the root of its own box)
    if (uid != getuid())
    {
        return ci;
    }

    // The shell or the lock screen: installed setgid to a group of their own,
    // which they keep as their saved group id only when they reached this
    // compositor as the session's own (capture.h, "Starting a protected
    // desktop program"). Not dumpable, so known by that group, never by their
    // file. Asked when the client first looks at the globals, after it has
    // made up its mind.
    const int fd = wl_client_get_fd(const_cast<wl_client*>(client));
    const std::pair<zirah_trust::protected_program, const char*> protected_programs[] = {
        {zirah_trust::protected_program::shell, shell.path},
        {zirah_trust::protected_program::lock, "/usr/bin/zirah-lock"},
    };
    for (const auto& [which, path] : protected_programs)
    {
        if (!zirah_trust::peer_is_protected(fd, which))
        {
            continue;
        }

        ci.exe = path;
        std::string names;
        for (const auto& s : sensitive_globals())
        {
            for (const auto& program : s.programs)
            {
                if (!strcmp(program.path, path))
                {
                    ci.allowed.insert(s.interface);
                    names += (names.empty() ? "" : ", ") + std::string(s.interface);
                    break;
                }
            }
        }

        if (!names.empty())
        {
            LOGI("zirah-capture: ", ci.exe, " (pid ", pid, ") may use ", names);
        }

        return ci;
    }

    // One of Zirah's capture programs: it held the zirah-capture group when
    // it connected (the kernel's record, taken at connect). Not dumpable from
    // its first instruction, so nothing can have attached to it or loaded
    // code into it since, and it clears the loader variables itself
    // (capture.h); only a tracer (root's) is left to look for, here and again
    // on every copy (plugin.cpp).
    if ((capture_gid() != static_cast<gid_t>(-1)) && (gid == capture_gid()))
    {
        ci.exe = capture_program(pid);
        if (zirah_trust::traced(pid))
        {
            LOGW("zirah-capture: not offering screen capture to ", ci.exe, " (pid ", pid, "): it is being traced");
            return ci;
        }

        ci.capture = true;
        LOGI("zirah-capture: ", ci.exe, " (pid ", pid, ") may capture the screen");
        return ci;
    }

    char exe[4096];
    const ssize_t n = readlink(("/proc/" + std::to_string(pid) + "/exe").c_str(), exe, sizeof(exe) - 1);
    if (n <= 0)
    {
        return ci;
    }

    ci.exe.assign(exe, n);
#ifdef ZIRAH_CAPTURE_DEV_CLIENT
    const char *capture = listed(pid, dev_capture_clients);
#else
    const char *capture = nullptr;
#endif
    std::unordered_set<std::string> allowed;
    std::string names;
    for (const auto& s : sensitive_globals())
    {
        for (const auto& program : s.programs)
        {
            if (runs(pid, program.path) && started_as_needed(pid, program))
            {
                allowed.insert(s.interface);
                names += (names.empty() ? "" : ", ") + std::string(s.interface);
                break;
            }
        }
    }

    if (!capture && allowed.empty())
    {
        return ci;
    }

    const std::string why = distrust(pid, ci.exe);
    if (!why.empty())
    {
        LOGW("zirah-capture: not offering screen capture or other sensitive globals to ", ci.exe,
            " (pid ", pid, "): it ", why);
        return ci;
    }

    ci.capture = capture != nullptr;
    ci.allowed = std::move(allowed);
    if (ci.capture)
    {
        LOGI("zirah-capture: ", ci.exe, " (pid ", pid, ") may capture the screen");
    }

    if (!names.empty())
    {
        LOGI("zirah-capture: ", ci.exe, " (pid ", pid, ") may use ", names);
    }

    return ci;
}
}

// A wl_listener calling a std::function. The listener is the first member of
// a standard-layout struct, so the callback finds its way back.
struct gate_t::hook_t
{
    struct link_t
    {
        wl_listener listener;
        hook_t *self;
    } link;
    std::function<void(void*)> fn;

    hook_t()
    {
        link.self = this;
        link.listener.notify = [] (wl_listener *l, void *data)
        {
            reinterpret_cast<link_t*>(l)->self->fn(data);
        };
        wl_list_init(&link.listener.link);
    }

    ~hook_t()
    {
        wl_list_remove(&link.listener.link);
    }

    hook_t(const hook_t&) = delete;
    hook_t& operator =(const hook_t&) = delete;

    wl_listener *listener()
    {
        return &link.listener;
    }
};

struct gate_t::tracked_client
{
    bool inspected = false;
    client_info info;
    hook_t destroyed;
    hook_t resource_created;
};

gate_t::gate_t(wl_display *display) : display(display)
{
    client_created     = std::make_unique<hook_t>();
    client_created->fn = [this] (void *data) { track(static_cast<wl_client*>(data)); };
    wl_display_add_client_created_listener(display, client_created->listener());

    // Clients that connected before the plugin was loaded.
    wl_client *client;
    wl_client_for_each(client, wl_display_get_client_list(display))
    {
        track(client);
        wl_client_for_each_resource(client, [] (wl_resource *resource, void *data)
        {
            static_cast<gate_t*>(data)->watch_resource(resource);
            return WL_ITERATOR_CONTINUE;
        }, this);
    }

    wl_display_set_global_filter(display, &gate_t::filter, this);
}

gate_t::~gate_t()
{
    wl_display_set_global_filter(display, nullptr, nullptr);
    client_created.reset();
    clients.clear();
    for (hook_t *h : lock_hooks)
    {
        delete h;
    }

    lock_hooks.clear();
}

gate_t::tracked_client& gate_t::track(wl_client *client)
{
    auto& slot = clients[client];
    if (slot)
    {
        return *slot;
    }

    slot = std::make_unique<tracked_client>();
    slot->destroyed.fn = [this, client] (void*)
    {
        // Erasing removes our resource listener while the client still exists.
        clients.erase(client);
    };
    wl_client_add_destroy_listener(client, slot->destroyed.listener());
    slot->resource_created.fn = [this] (void *data) { watch_resource(static_cast<wl_resource*>(data)); };
    wl_client_add_resource_created_listener(client, slot->resource_created.listener());
    return *slot;
}

void gate_t::watch_resource(wl_resource *resource)
{
    if (strcmp(wl_resource_get_class(resource), "ext_session_lock_v1") != 0)
    {
        return;
    }

    ++locks;
    auto hook = new hook_t();
    lock_hooks.insert(hook);
    hook->fn = [this, hook] (void*)
    {
        --locks;
        lock_hooks.erase(hook);
        delete hook;
    };
    wl_resource_add_destroy_listener(resource, hook->listener());
}

const client_info& gate_t::info(const wl_client *client)
{
    auto& tc = track(const_cast<wl_client*>(client));
    if (!tc.inspected)
    {
        tc.info = inspect(client);
        tc.inspected = true;
    }

    return tc.info;
}

bool gate_t::filter(const wl_client *client, const wl_global *global, void *data)
{
    auto self = static_cast<gate_t*>(data);
    const char *name = wl_global_get_interface(global)->name;
    if (!strcmp(name, "zirah_capture_manager_v1"))
    {
        return self->info(client).capture;
    }

    if (sensitive(name))
    {
        return self->info(client).allowed.count(name) > 0;
    }

    if (not_for_once(name))
    {
        return !self->info(client).once;
    }

    return true;
}
}
