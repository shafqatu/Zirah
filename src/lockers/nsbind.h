#pragma once
// Putting one host device file into a running Linux box (Lockers), as the
// person, with no help from root: the file shows up in the box at the same
// path (/dev/ttyUSB0, /dev/bus/usb/001/005, …) and goes away again.
//
// A box is a rootless Podman container: its mount namespace belongs to a user
// namespace nested in Podman's own (the one `podman unshare` enters), which
// belongs to the person. So a child process of ours can join Podman's user
// and mount namespaces (those of the box's conmon), clone the host's device
// file there as a detached mount (open_tree, OPEN_TREE_CLONE: a bind mount
// that isn't attached anywhere yet), then join the box's mount namespace and
// attach it at the same path (move_mount). The box's /dev is a tmpfs mounted
// inside its user namespace, so device files the box makes itself don't work
// ("nodev"); a bind of the host's devtmpfs file does. Opening it still takes
// the file's own permissions: the box gets nothing its person couldn't open.
//
// Everything runs in a forked child (a process with threads can't change its
// mount namespace), which only makes system calls and writes one result per
// step to a pipe.
#include <string>
#include <sys/types.h>
#include <vector>

namespace lockers::nsbind
{
struct Op
{
    enum Kind {
        Bind,      // the host's file at path, put at the same path in the box (must be a character device of rdev)
        Unbind,    // take away what is mounted at path in the box, and the empty file under it
        Link,      // a symbolic link at path in the box, pointing at target
        Unlink,    // remove the symbolic link at path in the box (never anything else)
        BindFile,  // the host's program at target, read only at path in the box (only Zirah's
                   // xwayland-satellite: kX11Program or kX11ProgramEl9 → kX11InBox; the box's
                   // xdg-open, kOpenProgram → kOpenInBox; its browser entry, kBrowserEntry →
                   // kBrowserEntryInBox; the Calculator's bridge, kCalcProgram → kCalcMcpInBox
                   // and kCalcInBox, and its skill, kCalcSkill → kCalcSkillInBox)
        BindDir,   // the host's folder at target at path in the box: only a box's doors
                   // (doorsFolder(…) → doorsInBox(), see boxdoors.cpp), never runnable
    } kind;
    std::string path;
    std::string target;   // Link: the link's text; BindFile: the host file
    dev_t rdev = 0;       // Bind only: the device numbers the host's file must have
};

/** The only programs BindFile puts into boxes (Lockers' "Apps that need X11"):
 *  Zirah's xwayland-satellite as built on Debian 13 (for boxes with glibc
 *  2.39 or newer), or the same built on Rocky Linux 9 (glibc 2.34 to 2.38) */
inline constexpr const char *kX11Program = "/usr/libexec/zirah/xwayland-satellite";
inline constexpr const char *kX11ProgramEl9 = "/usr/libexec/zirah/xwayland-satellite-el9";
inline constexpr const char *kX11InBox = "/usr/local/libexec/zirah/xwayland-satellite";

/** The doors in a box's walls (boxdoors.cpp): xdg-open for web links, and the
 *  desktop entry that makes it the box's browser for GTK's and GLib's apps */
inline constexpr const char *kOpenProgram = "/usr/libexec/zirah/zirah-box-open";
inline constexpr const char *kOpenInBox = "/usr/local/bin/xdg-open";
inline constexpr const char *kBrowserEntry = "/usr/share/zirah/lockers/zirah-box-browser.desktop";
inline constexpr const char *kBrowserEntryInBox = "/usr/local/share/applications/zirah-box-browser.desktop";
/** The Calculator for AI tools (0.9.8, boxdoors.cpp): the box-side bridge (boxcalc.c) as the
 *  MCP server AI apps start and as a command line, and the skill that tells them how to use it */
inline constexpr const char *kCalcProgram = "/usr/libexec/zirah/zirah-box-calculator";
inline constexpr const char *kCalcMcpInBox = "/usr/local/bin/zirah-calculator-mcp";
inline constexpr const char *kCalcInBox = "/usr/local/bin/zirah-calculator";
inline constexpr const char *kCalcSkill = "/usr/share/zirah/skills/calculator/SKILL.md";
inline constexpr const char *kCalcSkillInBox = "/usr/local/share/zirah/skills/calculator/SKILL.md";
/** The folder of one box's doors on this computer: $XDG_RUNTIME_DIR/zirah-box-doors/<leaf>
 *  (leaf: the box's name and its start, letters, digits, . _ -); "" for a leaf that isn't one */
std::string doorsFolder(const std::string &leaf);
/** Where that folder is in the box: /run/user/UID/zirah-doors (its session bus, `bus`, also
 *  as /run/user/UID/bus, a link to it) */
std::string doorsInBox();
std::string busLinkInBox();

/** Does the steps inside the box whose first process is boxPid, cloning host
 *  files in the namespaces of conmonPid (the box's conmon, in Podman's own
 *  namespaces). Returns 0 or an errno per step; *error says what failed
 *  before any step could run (empty when the steps ran). */
std::vector<int> run(pid_t conmonPid, pid_t boxPid, const std::vector<Op> &ops, std::string *error);

/** A device-file bind in a box, from /proc/PID/mountinfo. */
struct Mount
{
    std::string path;      // where it is in the box
    std::string source;    // the file in devtmpfs it shows ("/ttyUSB0")
    bool deleted = false;  // that file is gone from the host (unplugged): the bind is stale
};
/** The binds of devtmpfs files in a box at paths Zirah manages (/dev/ttyUSB*,
 *  /dev/ttyACM*, /dev/hidraw*, /dev/bus/usb/*, and the printer box's /dev/usb/lp*). Others (/dev/null, /dev/dri…)
 *  are Podman's and are left alone. */
std::vector<Mount> managedMounts(pid_t boxPid, bool *ok);
/** Whether a path in a box is one Zirah manages. */
bool managedPath(const std::string &path);
}
