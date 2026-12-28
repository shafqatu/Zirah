// Starting a capture program (capture.h, "Starting a capture program").
#include "capture.h"
#include "trust.hpp"

#include <QFileInfo>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <malloc.h>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <systemd/sd-login.h>
#include <unistd.h>

namespace ZirahCapture {

namespace {

int g_ipcSocket = -1;

// Variables that make a program load code it wasn't built with, or read
// compiled code from a place any app can write. The gate refuses a program
// started with the first group (src/capture/trust.cpp); an installed capture
// program can't be looked at, so it clears them itself.
const char *const kCodeVariables[] = {
    "LD_PRELOAD", "LD_LIBRARY_PATH", "LD_AUDIT",
    "QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH", "QML_IMPORT_PATH", "QML2_IMPORT_PATH",
    "QT_QUICK_CONTROLS_STYLE_PATH", "QML_FORCE_DISK_CACHE",
    "LIBGL_DRIVERS_PATH", "GBM_BACKENDS_PATH", "__EGL_VENDOR_LIBRARY_DIRS", "__EGL_VENDOR_LIBRARY_FILENAMES",
    "MESA_LOADER_DRIVER_OVERRIDE", "LIBVA_DRIVERS_PATH", "VDPAU_DRIVER_PATH",
    "SPA_PLUGIN_DIR", "PIPEWIRE_MODULE_DIR",
    "GIO_EXTRA_MODULES", "GIO_MODULE_DIR", "GTK_PATH", "GTK_MODULES",
    "GST_PLUGIN_PATH", "GST_PLUGIN_PATH_1_0", "GST_PLUGIN_SYSTEM_PATH", "GST_PLUGIN_SYSTEM_PATH_1_0",
    // libglvnd's EGL platforms (egl-wayland) are libraries named in these
    "__EGL_EXTERNAL_PLATFORM_CONFIG_DIRS", "__EGL_EXTERNAL_PLATFORM_CONFIG_FILENAMES",
    // A PipeWire client's config can load modules, and a filter chain any audio plugin
    "PIPEWIRE_CONFIG_DIR", "PIPEWIRE_CONFIG_NAME", "PIPEWIRE_CONFIG_PREFIX", "LADSPA_PATH", "LV2_PATH",
    // Qt Quick's pipeline cache files
    "QSG_RHI_PIPELINE_CACHE_LOAD", "QSG_RHI_PIPELINE_CACHE_SAVE",
    // Buses: a system bus of someone's own could pose as polkit and have the
    // shell ask for a password. The session bus is pinned below.
    "DBUS_SYSTEM_BUS_ADDRESS", "DBUS_STARTER_ADDRESS", "DBUS_STARTER_BUS_TYPE",
};

// The kernel's own answer: in the shell and the lock screen, getresgid() is
// keptgroup.cpp's, which leaves out the kept group
int kernelResgid(gid_t *r, gid_t *e, gid_t *s)
{
    return int(syscall(SYS_getresgid, r, e, s));
}

std::string env(const char *name)
{
    const char *v = getenv(name);
    return v ? std::string(v) : std::string();
}

bool ownedDirectory(const std::string &path)
{
    struct stat st;
    return lstat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode) && st.st_uid == getuid() && (st.st_mode & 077) == 0;
}

// The newest socket in @dir whose name starts with @prefix and ends with
// @suffix (and isn't a lock file), "" if none
std::string newestSocket(const std::string &dir, const std::string &prefix, const std::string &suffix)
{
    DIR *d = opendir(dir.c_str());
    if (!d) return {};
    std::string best;
    time_t bestTime = 0;
    while (dirent *e = readdir(d)) {
        const std::string name = e->d_name;
        if (name.rfind(prefix, 0) != 0 || name.size() < suffix.size()
            || name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0
            || name.find(".lock") != std::string::npos)
            continue;
        struct stat st;
        if (lstat((dir + "/" + name).c_str(), &st) != 0 || !S_ISSOCK(st.st_mode) || st.st_uid != getuid()) continue;
        if (best.empty() || st.st_mtime > bestTime) {
            best = name;
            bestTime = st.st_mtime;
        }
    }
    closedir(d);
    return best;
}

int connectTo(const std::string &path)
{
    sockaddr_un addr{};
    if (path.empty() || path.size() >= sizeof(addr.sun_path)) return -1;
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, path.c_str(), path.size() + 1);
    if (connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

// Where the compositor is: WAYLAND_DISPLAY, or (started by D-Bus before the
// session told the service manager) the newest wayland-* socket
std::string waylandPath(const std::string &runtime)
{
    const std::string platform = env("QT_QPA_PLATFORM");
    if (!platform.empty() && platform.rfind("wayland", 0) != 0) return {};
    std::string display = env("WAYLAND_DISPLAY");
    if (display.empty() && !runtime.empty()) {
        display = newestSocket(runtime, "wayland-", "");
        if (!display.empty()) setenv("WAYLAND_DISPLAY", display.c_str(), 1);
    }
    if (display.empty()) return {};
    return display[0] == '/' ? display : runtime + "/" + display;
}

// Wayfire's IPC socket: WAYFIRE_SOCKET, or where Zirah's compositor puts it
// (src/capture/ipc-server.hpp), or the newest one
std::string ipcPath(const std::string &runtime)
{
    std::string path = env("WAYFIRE_SOCKET");
    if (path.empty() && !runtime.empty()) {
        const std::string display = env("WAYLAND_DISPLAY");
        struct stat st;
        const std::string ours = runtime + "/wayfire-" + display + ".socket";
        if (!display.empty() && display.find('/') == std::string::npos && lstat(ours.c_str(), &st) == 0
            && S_ISSOCK(st.st_mode) && st.st_uid == getuid()) {
            path = ours;
        } else {
            const std::string newest = newestSocket(runtime, "wayfire-", ".socket");
            if (!newest.empty()) path = runtime + "/" + newest;
        }
        if (!path.empty()) setenv("WAYFIRE_SOCKET", path.c_str(), 1);
    }
    return path;
}

// Qt's own command-line options (QGuiApplication reads them with one dash or
// two), and whether the next word is their value
struct ToolkitOption { const char *name; bool value; };
const ToolkitOption kToolkitOptions[] = {
    {"platformpluginpath", true}, {"platform", true}, {"platformtheme", true}, {"plugin", true},
    {"qmljsdebugger", true}, {"qwindowgeometry", true}, {"geometry", true}, {"qwindowtitle", true},
    {"title", true}, {"qwindowicon", true}, {"icon", true}, {"session", true}, {"display", true},
    {"name", true}, {"style", true}, {"stylesheet", true}, {"reverse", false}, {"testability", false},
    {"nograb", false}, {"dograb", false}, {"sync", false}, {"widgetcount", false},
};

void dropToolkitOptions(int &argc, char **argv)
{
    int out = 1;
    for (int i = 1; i < argc; ++i) {
        const char *a = argv[i];
        bool drop = false, value = false;
        if (a[0] == '-') {
            std::string name = a + (a[1] == '-' ? 2 : 1);
            const size_t eq = name.find('=');
            const bool inlineValue = eq != std::string::npos;
            if (inlineValue) name.resize(eq);
            for (const ToolkitOption &o : kToolkitOptions)
                if (name == o.name) { drop = true; value = o.value && !inlineValue; break; }
        }
        if (drop) {
            std::fprintf(stderr, "zirah-capture: left out %s\n", a);
            if (value && i + 1 < argc) ++i;
            continue;
        }
        argv[out++] = argv[i];
    }
    argv[out] = nullptr;
    argc = out;
}

// Is the compositor at the other end of @fd the session's own: Wayfire, run
// by this person in their active login session, started by the session
// itself (the login manager's session process, or the one command it ran:
// zirah-session execs Wayfire), with nothing loaded into it? Anyone can
// start a compositor of their own and point a program at it, and that
// compositor could click the program's buttons. This process must also be
// in that login session (not an SSH login's, not a background service's).
// Reads the compositor's /proc as the person: call without the group.
std::string sessionCompositor(int fd)
{
    ucred cred{};
    socklen_t len = sizeof(cred);
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 || cred.pid <= 0) return "the compositor can't be identified";
    if (cred.uid != getuid()) return "the compositor runs as someone else";
    // In the session's own user namespace, the computer's first: in one made
    // by a process (unshare -U), it could point its exe link at any program
    // (trust.hpp); distrust() then also finds the compositor in this one
    if (!zirah_trust::in_initial_user_namespace()) return "this program runs in a user namespace of its own";
    const char *wayfire = "/usr/bin/wayfire";
    if (!zirah_trust::runs(cred.pid, wayfire)) return "the compositor isn't Wayfire";
    const std::string why = zirah_trust::distrust(cred.pid, wayfire);
    if (!why.empty()) return "the compositor " + why;
    char *session = nullptr, *mine = nullptr;
    if (sd_pid_get_session(cred.pid, &session) < 0 || !session) return "the compositor isn't in a login session";
    uid_t owner = uid_t(-1);
    pid_t leader = 0;
    const bool active = sd_session_is_active(session) > 0 && sd_session_get_uid(session, &owner) >= 0 && owner == getuid()
        && sd_session_get_leader(session, &leader) >= 0 && leader > 1;
    // This program runs in that same session: not one started from an SSH
    // login or a background service of the person's. (Not "started by the
    // compositor": Wayfire starts programs through a double fork, so their
    // parent is a shell that init took over, which anyone can arrange.)
    const bool same = sd_pid_get_session(0, &mine) >= 0 && mine && std::strcmp(mine, session) == 0;
    free(session);
    free(mine);
    if (!active) return "the compositor's login session isn't this person's, or isn't the one in use";
    // (a lent desktop's Wayfire is its session's leader itself: zirah-session
    // becomes it, src/lend/system/zirah-lent-session@.service)
    const pid_t up = zirah_trust::parent_of(cred.pid);
    if (cred.pid != leader && up != leader && (up <= 1 || zirah_trust::parent_of(up) != leader))
        return "the compositor wasn't started by the login session";
    if (!same) return "this program isn't in the compositor's login session";
    return {};
}

const char *programName(Protected which)
{
    return which == Protected::Shell ? "zirah-shell" : "zirah-lock";
}

} // namespace

void cleanStart(int &argc, char **argv)
{
    // Two memory pools of the C library's, as for every app (zirah::prepareRendering):
    // with a graphics card the shell's drawing threads filled 16, and it was
    // 245 MB instead of 105 without. A program installed setgid can't be told
    // this from outside: the C library ignores MALLOC_ARENA_MAX and every other
    // MALLOC_ variable for it (25 Dec 2026). The first thing, before any thread.
    mallopt(M_ARENA_MAX, 2);
    for (const char *name : kCodeVariables) unsetenv(name);
    // Caches of compiled code in the home folder, which any app can write:
    // llvmpipe keeps machine code in Mesa's, Qt keeps the GL driver's program
    // binaries in its own, and .qmlc files are compiled QML.
    // The QML compiled into the program itself is still used.
    setenv("MESA_SHADER_CACHE_DISABLE", "true", 1);
    setenv("QT_DISABLE_SHADER_DISK_CACHE", "1", 1);
    setenv("QML_DISK_CACHE", "aot", 1);
    if (getgid() == getegid()) return;   // a build tree, or setgid didn't count (no new privileges)

    // Qt's options are for whoever runs a program as themselves, not for
    // whoever starts one that holds a group of its own
    dropToolkitOptions(argc, argv);

    // The session's own runtime folder, session bus and programs, whatever
    // the program that started this one said
    const std::string ours = "/run/user/" + std::to_string(getuid());
    unsetenv("DBUS_SESSION_BUS_ADDRESS");
    if (ownedDirectory(ours)) {
        setenv("XDG_RUNTIME_DIR", ours.c_str(), 1);
        struct stat st;
        if (lstat((ours + "/bus").c_str(), &st) == 0 && S_ISSOCK(st.st_mode))
            setenv("DBUS_SESSION_BUS_ADDRESS", ("unix:path=" + ours + "/bus").c_str(), 1);
    }
    setenv("PATH", "/usr/local/bin:/usr/bin:/bin", 1);
}

void giveUpGroup()
{
    const gid_t real = getgid();
    gid_t r, e, s;
    if (kernelResgid(&r, &e, &s) == 0 && e == real && s == real) return;
    if (setresgid(real, real, real) != 0 || kernelResgid(&r, &e, &s) != 0 || e != real || s != real) {
        std::fprintf(stderr, "zirah: couldn't give up the program's group\n");
        _exit(1);
    }
    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
}

bool connectProtected(Protected which)
{
    const gid_t real = getgid(), effective = getegid();
    const std::string runtime = env("XDG_RUNTIME_DIR");
    if (real == effective) {
        // A build tree: the compositor and the services won't trust it.
        // Still find the display the way the installed program does.
        waylandPath(runtime);
        ipcPath(runtime);
        return false;
    }
    ipcPath(runtime);   // WAYFIRE_SOCKET, if the session didn't say

    // A protected program shows itself on the session's compositor only
    // (QT_QPA_PLATFORM=vnc would let anyone click it from afar)
    setenv("QT_QPA_PLATFORM", "wayland", 1);
    // Connected while the group is held: the kernel records it, and the
    // compositor's gate knows the program by it
    const int wayland = connectTo(waylandPath(runtime));
    if (wayland >= 0) setenv("WAYLAND_SOCKET", std::to_string(wayland).c_str(), 1);
    // From here the group is the saved group id only (services read it in
    // /proc/<pid>/status), and the compositor's /proc is read as the person
    if (setresgid(real, real, effective) != 0 || getegid() != real) {
        std::fprintf(stderr, "%s: couldn't set its groups\n", programName(which));
        _exit(1);
    }

    // The compositor's gate and Wayfire's IPC server (src/capture) know the
    // program by that saved group whenever it connects, so the shell's other
    // connections (typing, clipboard history, IPC) need nothing more here
    const std::string why = wayland < 0 ? std::string("there is no compositor to reach") : sessionCompositor(wayland);
    if (!why.empty()) {
        std::fprintf(stderr, "%s: not trusted: %s\n", programName(which), why.c_str());
        giveUpGroup();
    }
    // Not dumpable already (changed credentials at exec and here); this also
    // holds if fs.suid_dumpable says otherwise
    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
    return why.empty();
}

void startProgram(int &argc, char **argv)
{
    cleanStart(argc, argv);
    const gid_t real = getgid(), effective = getegid();
    std::string runtime = env("XDG_RUNTIME_DIR");
    if (real == effective) {
        // A build tree, or started where setgid doesn't count (no new
        // privileges): the compositor won't let this program capture.
        // Still find the display the way the installed program does.
        waylandPath(runtime);
        ipcPath(runtime);
        return;
    }

    // Connected while the group is held: the kernel records it on both
    const int wayland = connectTo(waylandPath(runtime));
    if (wayland >= 0) setenv("WAYLAND_SOCKET", std::to_string(wayland).c_str(), 1);
    g_ipcSocket = connectTo(ipcPath(runtime));

    // Then never again. A program that can't let go must not go on.
    if (setresgid(real, real, real) != 0 || getegid() != real) {
        std::fprintf(stderr, "zirah-capture: couldn't give up the capture group\n");
        _exit(1);
    }
    // Not dumpable already (changed credentials at exec and here); this also
    // holds if fs.suid_dumpable says otherwise
    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
}

int takeIpcSocket()
{
    const int fd = g_ipcSocket;
    g_ipcSocket = -1;
    return fd;
}

bool isCaptureProgram(int pid, const QString &path)
{
    if (pid <= 0 || path.isEmpty()) return false;
    const std::string want = path.toStdString();
    const std::string exe = zirah_trust::exe_of(pid);
    if (!exe.empty()) return zirah_trust::runs(pid, want.c_str()) && zirah_trust::distrust(pid, exe).empty();
    // Not dumpable: its files in /proc belong to root while the folder is still the person's
    struct stat dir, file;
    const std::string proc = "/proc/" + std::to_string(pid);
    if (stat(proc.c_str(), &dir) != 0 || dir.st_uid != getuid() || stat((proc + "/environ").c_str(), &file) != 0
        || file.st_uid != 0)
        return false;
    // The kernel keeps 15 characters of the program's name
    return zirah_trust::comm_of(pid) == QFileInfo(path).fileName().left(15).toStdString();
}

QString foreignCode()
{
    // /usr's layers as merged now, pinned: libraries this program mapped from
    // /usr show with a path outside it once a system add-on joins and the
    // merge is replaced, and are recognised by the pinned device (trust.hpp)
    zirah_trust::pin_system_layers();
    char self[4096];
    const ssize_t n = readlink("/proc/self/exe", self, sizeof(self) - 1);
    const std::string exe = n > 0 ? std::string(self, size_t(n)) : std::string();
    std::istringstream maps(zirah_trust::read_file("/proc/self/maps", 8 << 20));
    for (std::string line; std::getline(maps, line);) {
        std::istringstream fields(line);
        std::string range, perms, offset, dev, inode, file;
        fields >> range >> perms >> offset >> dev >> inode;
        std::getline(fields >> std::ws, file);
        if (perms.size() < 3 || perms[2] != 'x' || file.empty() || file[0] != '/') continue;
        // The QML engine's compiled JavaScript (see trust.cpp)
        if (file == "/memfd:JITCode:QtQml (deleted)" || file == "/memfd:JITCode:QtQml") continue;
        if (!zirah_trust::system_code(file, dev, inode, exe)) return QString::fromStdString(file);
    }
    return {};
}

} // namespace ZirahCapture
