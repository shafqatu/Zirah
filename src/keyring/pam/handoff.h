#ifndef ZIRAH_KEYRING_HANDOFF_H
#define ZIRAH_KEYRING_HANDOFF_H
/*
 * Handing the login password from PAM to the user's keyring, without PAM
 * headers so it can be tested on its own.
 *
 * The PAM module runs as root inside the login manager (greetd). It forks; the
 * child forks again and exits, so the grandchild belongs to nobody and the
 * login never waits for it. While it is still root, the grandchild connects to
 * the keyring's control socket, $XDG_RUNTIME_DIR/zirah-keyring/control
 * (waiting up to 30 s, 2 s for passwd, for the user's service manager to make
 * it). Then it drops to the user (groups, gid, uid: all three ids, no way
 * back), makes itself non-dumpable, writes the password into a pipe and execs
 * the keyring's helper with that pipe as stdin, the connected socket as fd 3
 * ("--socket-fd=3") and a fixed, minimal environment. The helper sends the
 * password over that connection.
 *
 * Why connect as root: the socket is the user's, so every program the user
 * runs can reach it and say it's PAM. The kernel keeps the credentials of
 * connect() for the connection's life (SO_PEERCRED), so the daemon sees uid 0
 * on this one and on no connection a program of the user opens: only on such
 * a connection does it set up a keyring, take a changed login password or the
 * finger broker's keys (control.h). Without one (no socket in time, no /proc)
 * the helper connects itself, as the user, and the keyring only opens if the
 * password does.
 *
 * Why this is safe:
 *   - The password is never on disk: it goes PAM → pipe → helper → Unix
 *     socket → daemon, all in memory, all between processes of this user.
 *   - Root does nothing with the user's files but find the socket: each step
 *     (the runtime folder, zirah-keyring/, the socket) is opened O_PATH and
 *     O_NOFOLLOW and must be the user's own, the folders writable by nobody
 *     else; connect() then goes through /proc/self/fd to exactly that inode,
 *     and the listener must run as the user (their service manager or the
 *     daemon). A symlink or a planted socket can't point root's connection at
 *     a root service. Nothing is written until the drop.
 *   - The helper and the daemon aren't dumpable, so the user's other
 *     programs can't read them through ptrace or /proc/PID/mem, nor take the
 *     inherited connection from the helper (Yama's ptrace_scope 1 keeps them
 *     off it in the moment before the helper makes itself non-dumpable); the
 *     control socket is 0600 in a 0700 folder, and the daemon checks the
 *     peer's uid.
 *   - A program of the same user that had replaced the socket could receive
 *     the password; that program could equally watch the user type it, so
 *     this adds no new exposure (see FORMAT.md, "Limits").
 *   - Login never depends on any of it: every failure here is ignored.
 */
#include <stddef.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

struct zirah_handoff {
    const char *helper;        /* /usr/libexec/zirah/zirah-keyring */
    const char *mode;          /* "unlock", "unlock-keys" or "change" */
    uid_t uid;
    gid_t gid;
    const gid_t *groups;       /* supplementary groups, from getgrouplist() */
    int ngroups;
    const char *user, *home, *runtime_dir;
    const char *secret1;       /* the password, or the old one */
    size_t len1;
    const char *secret2;       /* the new password (change), or NULL */
    size_t len2;
    int wait_ms;               /* 0: don't wait for the helper; otherwise up to this long */
    const char *socket_name;   /* in runtime_dir/zirah-keyring/: NULL for "control" (tests name their own) */
};

/*
 * Start the helper. Returns 0 when it was started (and, with wait_ms, exited
 * with status 0 in time), -1 otherwise. Async-signal-safe after fork: every
 * allocation happens before.
 */
int zirah_handoff_run(const struct zirah_handoff *h);

#ifdef __cplusplus
}
#endif
#endif
