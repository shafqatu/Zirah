#pragma once

// Is this process the program it says it is, and can it be trusted right now?
// The checks the compositor's gate (gate.cpp) makes before it lets a program
// near the screen, in plain C++ so that Zirah's other gatekeepers make the
// very same ones: Screenshot's D-Bus service checks that a "take it now"
// request really comes from the shell (src/screenshot/callers.cpp).
//
// These read /proc/<pid> as the same user. A program that is not dumpable
// (Zirah's capture programs, see program.cpp) hides its exe, maps, environ
// and namespaces from everyone but root, so it can't be checked this way;
// the gate recognises those by the group the kernel recorded when they
// connected instead.

#include <functional>
#include <istream>
#include <string>
#include <sys/types.h>

namespace zirah_trust
{
/** Up to @limit bytes of a file (a /proc file: its size says nothing). "" if unreadable. */
std::string read_file(const std::string& path, size_t limit = 1 << 20);

/**
 * The process runs exactly this file: the same inode as @path seen from here.
 * A copy, or a file bind-mounted over the path in another namespace, has
 * another inode even when /proc/<pid>/exe shows the same name.
 *
 * System add-ons that join the running system (systemd-sysext merges /usr
 * again, Live=yes) put /usr's files behind another device: the image's own
 * erofs, then an overlay whose files get an anonymous device of their own
 * (major 0), a new one at each merge. A program started before a merge (the
 * shell) runs the same file as /usr's path now, seen through the /usr of
 * then. For a path under /usr/ that still counts as the same file (regular
 * file, same inode, size and time) when the process's file is on:
 *   - a real block device (major != 0) mounted at /usr now, as
 *     /proc/self/mountinfo lists it, covered ones included (the image under
 *     sysext's overlay). Only root makes or mounts those.
 *   - an anonymous device this process pins: each time it sees /usr's file
 *     on an anonymous device it hasn't seen (remember_system_file() at
 *     start, and every runs() for a /usr path), it opens that file O_PATH
 *     and keeps the descriptor for good. A pinned superblock can't be freed,
 *     so its device number can't be handed to another mount. An anonymous
 *     number this process merely saw once could be: an ordinary user's FUSE
 *     mount (fusermount3 is setuid; cloud drives use FUSE) can get a freed
 *     number and report any inode, size and time it likes.
 * The cost: the old merges' add-on images stay held until this process
 * exits, as they are anyway by the shell and every program started from them.
 *
 * Both fail closed: a process's file on a real block device that isn't at
 * /usr now (an add-on image's own erofs: only anonymous devices are pinned)
 * doesn't count, and an anonymous device neither pinned nor root's (below)
 * doesn't either: the program is refused, never let in.
 *
 * A checker started after a merge never saw the merge before it, so it also
 * accepts the merges root keeps: just before systemd-sysext replaces /usr's
 * merge (a Live=yes add-on joins) or takes it down, zirah-keep-merge keeps
 * the old one mounted at /run/zirah/usr-merges/<n> (read-only, nothing runs
 * from there). An unpinned anonymous device counts when the process's file
 * is the same file as @path's in such a merge, as this process's mount table
 * lists it (an overlay, mounted from its root), looked up inside that merge
 * only (openat2 RESOLVE_BENEATH, RESOLVE_NO_XDEV): its device and inode,
 * size and time. Only when this process is in the computer's own user
 * namespace (all ids mapped as they are): nobody but root mounts anything in
 * its mount namespace then. That merge is pinned too, by that file and by its
 * root, so distrust() knows the code mapped from it. (Found on 28 Dec 2026:
 * until then every new lock screen refused Wayfire once an add-on joined on
 * a computer whose /usr was merged already at start, the Acer's NVIDIA
 * add-on, so the screen didn't lock at all and Lend couldn't lend; a shell
 * started again by zirah-desktop-keeper refused it too.)
 */
bool runs(pid_t pid, const char *path);

/** Pins the device /usr's file @path is on now (see runs()); call at start,
    before any add-on joins, so programs started then are recognised after.
    Pins each layer of /usr's merge too (pin_system_layers()). */
void remember_system_file(const char *path);

/**
 * Pins /usr's merge as it is now: the overlay's own device (its directories,
 * and the device /proc/<pid>/maps shows for every file mapped from it) and
 * each layer's (stat and /proc/<pid>/exe show a file's layer device: one file
 * of each, /usr/lib/os-release and the add-ons' extension-release files,
 * stands for its layer). Code a process mapped from /usr shows in its maps
 * with a path outside /usr once the merge is replaced (a detached mount's
 * paths start at its own root: "/lib/aarch64-linux-gnu/…"); system_code()
 * accepts it by the pinned device. Nothing is pinned while /usr is the
 * image's own erofs (a real block device). The merges root keeps (runs()) are
 * pinned too, by their own device. Call it early in a program that checks its
 * own maps (a capture program), and before each check.
 */
void pin_system_layers();

/**
 * This process runs in the computer's own user namespace (the first, which
 * maps every user id to itself), as a desktop session does: not in one a
 * process made itself (unshare -U), where it may point its exe link at any
 * program and hold no group of the system's.
 */
bool in_initial_user_namespace();

/**
 * Code mapped from @path (a /proc/<pid>/maps line: its path, its "major:minor"
 * device field in hex and its inode) is the system's: on a merge of /usr this
 * process pinned (the one now, an earlier one it saw, one root keeps), the
 * very file at @path now when that is under /usr/ or is the program file @exe
 * itself (same device and inode), or on a whole file system mounted at /usr
 * (the image's own, covered by a merge since). A path alone counts for
 * nothing (28 Dec 2026): a file mapped from a mount in another namespace,
 * someone's own, shows that namespace's path, "/usr/lib/…" if they like, and
 * a file deleted since ("… (deleted)", a development image after a push) is
 * no longer the one there.
 */
bool system_code(const std::string& path, const std::string& device, const std::string& inode, const std::string& exe);

/** The program file a process runs, "" when it can't be read (other user, not dumpable). */
std::string exe_of(pid_t pid);

/** Its parent, 0 if gone. */
pid_t parent_of(pid_t pid);

/** Its name as the kernel keeps it (/proc/<pid>/stat, readable even when not dumpable). */
std::string comm_of(pid_t pid);

/** Something is ptrace-attached to it (TracerPid, readable even when not dumpable). */
bool traced(pid_t pid);

/**
 * Why a program that runs a trusted file can't be trusted right now, or ""
 * if it can: it runs in another mount namespace or user namespace than this
 * process (in one it made itself a process can point its exe link at any
 * program, 28 Dec 2026), is being traced, was started with variables that
 * make it load code it wasn't built with, or has executable code mapped from
 * anything but the system's own files (system_code()). Snapshots: they stop the
 * easy ways of getting code into a trusted program, not a determined
 * attacker running as the same user, which only sandboxing other apps would.
 */
std::string distrust(pid_t pid, const std::string& exe);

/**
 * For a system service with a mount namespace of its own (distrust() would
 * compare with that one): @pid runs exactly @path (runs()), in the
 * computer's own mount and user namespaces (PID 1's), isn't being traced,
 * and wasn't started with variables that make it load other code.
 */
bool runs_plainly(pid_t pid, const char *path);

/**
 * The line of a mountinfo table (/proc/<pid>/mountinfo) for the first mount
 * it shows at "/": the root the process was given, which stays mounted while
 * anything has it as its root (PID 1's, for as long as the computer runs).
 * "" if there's none. Reads no further than that line.
 */
std::string root_mount(std::istream& table);

/** @table has a line that is exactly @mount (read until it's found). */
bool has_mount(std::istream& table, const std::string& mount);

/**
 * same_mounts() with its readers given (to test it): the root mount's line
 * (reference_root, read before and after), which the other table must have
 * (theirs_have). A moment's difference (a remount of "/") means looking
 * again, a little later each time, five times at most.
 */
bool same_root_mount(const std::function<std::string()>& reference_root, const std::function<bool(const std::string&)>& theirs_have);

/**
 * @pid is in @reference's mount namespace and has the same root: its
 * /proc/<pid>/mountinfo (which the kernel lets anyone read, without the
 * ptrace access a namespace's link takes) has @reference's root mount,
 * exactly as @reference's shows it. A mount's id is its own while it's
 * mounted, and a mount is in one namespace only (a namespace copied gets
 * copies, each with an id of its own), so no other namespace has it. Its
 * place, "/", is where it is from the reading process's root: a process with
 * another root (chroot) sees it elsewhere, or not at all. @reference's line is
 * read before and after, so it stayed mounted, and its id wasn't anyone
 * else's meanwhile. Nothing else in the tables counts: anyone may mount
 * (FUSE, through the setuid fusermount3), a stick or a share may come and
 * go, and none of that changes the answer, however many or long the lines.
 */
bool same_mounts(pid_t reference, pid_t pid);

/**
 * runs_plainly() for a helper that may read no process's /proc but @pid's
 * (its AppArmor profile: PID 1's would take ptrace access to every process
 * that isn't confined): the computer's mount namespace and root told by PID
 * 1's root mount in @pid's mount table (same_mounts(1, @pid)), and its user
 * namespace by this process's own, which must be the computer's (every user
 * id mapped as it is).
 */
bool runs_plainly_by_mounts(pid_t pid, const char *path);

// ---- Kernel-protected desktop programs -------------------------------------
//
// The shell and the lock screen are installed setgid to a group of their own
// (zirah-shell, zirah-lock: mkosi.postinst.chroot) and keep that group as
// their saved group id for life (src/capture/capture.h, startProgram with
// Keep::SavedGroup). Executing a setgid file makes a process non-dumpable,
// so no other process of the same person can attach to it, read or write its
// memory, or load code into it; and no process can come to hold the group
// other than by executing that file (a child gets its own group back at
// exec). Each also gives the group up for good at start when the compositor
// it reached isn't the session's own (startProgram), so a copy started
// against a compositor of someone else's, who could click its buttons, is
// never recognised. That's what a service checks before it takes an answer
// to a security question (the shell) or a lock-screen unlock (the lock).

enum class protected_program
{
    shell,   // /usr/bin/zirah-shell, group zirah-shell
    lock,    // /usr/bin/zirah-lock, group zirah-lock
};

/** The program's group id; false when the group doesn't exist (a build tree, a test). */
bool protected_group(protected_program program, gid_t* gid);

/**
 * @pid runs that program as @uid: every user id is @uid, it holds the
 * program's group as its effective or saved group id, and its name is the
 * program's. @pidfd, when >= 0, refers to the same process (D-Bus's
 * ProcessFD, SO_PEERPIDFD) and is checked again after /proc was read, so a
 * process that ended and whose pid was reused meanwhile doesn't pass;
 * without one, a pidfd is opened here (which narrows the window to the time
 * between the caller learning the pid and this call). /proc/<pid>/status is
 * readable for every process, non-dumpable ones too.
 */
bool is_protected(pid_t pid, int pidfd, protected_program program, uid_t uid);

/** The peer of a connected Unix socket is that program, run by the socket's own user (SO_PEERCRED, SO_PEERPIDFD). */
bool peer_is_protected(int socket, protected_program program);

/**
 * The same, and it held the program's group as its effective group when it
 * connected or listened: SO_PEERCRED's group is what the kernel recorded
 * then, not what the process is now. peer_is_protected alone looks at the
 * process as it is: a program that made a socket, then executed the
 * protected file and was stopped there (the same person may stop it), would
 * pass it with a socket of its own. Only the protected program's own code
 * can make a socket while holding the group (hold_group).
 */
bool peer_held_group(int socket, protected_program program);

/**
 * This process, the protected program holding its group as its saved group
 * id: the effective group set to it (on) or back to the real one (off), for
 * a socket() and connect() or bind() and listen() that peer_held_group knows
 * it by. false: it doesn't hold it (a build tree), or the kernel said no.
 */
bool hold_group(protected_program program, bool on);
}
