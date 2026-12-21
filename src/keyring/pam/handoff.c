#define _GNU_SOURCE
#include "handoff.h"

#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int write_all(int fd, const char *p, size_t n)
{
    while (n) {
        ssize_t w = write(fd, p, n);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return -1;
        p += w;
        n -= (size_t)w;
    }
    return 0;
}

/* ---- root's connection to the keyring (see handoff.h) --------------------------------------------
   Everything below runs in the forked child, still root: only
   async-signal-safe calls, no allocation. */

/* One step on the way to the socket: the user's own, not a symlink, and a
   folder nobody else may write in. errno ENOENT when it isn't there (yet). */
static int open_own(int dir, const char *name, uid_t uid, int folder)
{
    const int fd = openat(dir, name, O_PATH | O_NOFOLLOW | O_CLOEXEC | (folder ? O_DIRECTORY : 0));
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_uid != uid
        || (folder ? !S_ISDIR(st.st_mode) || (st.st_mode & (S_IWGRP | S_IWOTH)) != 0 : !S_ISSOCK(st.st_mode))) {
        close(fd);
        errno = EPERM;
        return -1;
    }
    return fd;
}

/* "/proc/self/fd/N": connect() through it reaches exactly the inode @fd
   holds, whatever the folder holds by then. */
static void fd_path(char *out, int fd)
{
    static const char prefix[] = "/proc/self/fd/";
    char digits[12];
    int n = 0;
    do {
        digits[n++] = (char)('0' + fd % 10);
        fd /= 10;
    } while (fd > 0 && n < (int)sizeof digits);
    memcpy(out, prefix, sizeof prefix - 1);
    out += sizeof prefix - 1;
    while (n) *out++ = digits[--n];
    *out = '\0';
}

static int connect_once(const struct zirah_handoff *h, const char *name)
{
    int dir = -1, sub = -1, node = -1, sock = -1, flags = 0, moved = -1, err = 0;
    struct sockaddr_un addr;
    struct ucred peer;
    socklen_t len = sizeof peer;
    if ((dir = open_own(AT_FDCWD, h->runtime_dir, h->uid, 1)) < 0 || (sub = open_own(dir, "zirah-keyring", h->uid, 1)) < 0
        || (node = open_own(sub, name, h->uid, 0)) < 0)
        goto fail;
    /* Not blocking: a full backlog says EAGAIN (try again) rather than wait */
    if ((sock = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0)) < 0) goto fail;
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    fd_path(addr.sun_path, node);
    if (connect(sock, (struct sockaddr *)&addr, sizeof addr) != 0) goto fail;
    /* The listener runs as the user: their service manager (which holds the
       socket for the daemon) or the daemon itself, never a root service */
    if (getsockopt(sock, SOL_SOCKET, SO_PEERCRED, &peer, &len) != 0 || peer.uid != h->uid) {
        errno = EPERM;
        goto fail;
    }
    flags = fcntl(sock, F_GETFL);
    if (flags < 0 || fcntl(sock, F_SETFL, flags & ~O_NONBLOCK) != 0) goto fail;
    /* Above stdin, stdout and stderr, which are set up later */
    if (sock < 3) {
        moved = fcntl(sock, F_DUPFD_CLOEXEC, 3);
        if (moved < 0) goto fail;
        close(sock);
        sock = moved;
    }
    close(node);
    close(sub);
    close(dir);
    return sock;
fail:
    err = errno;
    if (sock >= 0) close(sock);
    if (node >= 0) close(node);
    if (sub >= 0) close(sub);
    if (dir >= 0) close(dir);
    errno = err;
    return -1;
}

/* Connected, or -1. The socket may not be there yet (the user's service
   manager is starting) or nobody listens yet: keep trying for up to @ms.
   Anything else (not the user's, a symlink, a stranger listening) won't get
   better by waiting. */
static int connect_control(const struct zirah_handoff *h, long ms)
{
    const char *name = h->socket_name ? h->socket_name : "control";
    struct timespec start, now;
    clock_gettime(CLOCK_MONOTONIC, &start);
    for (;;) {
        const int sock = connect_once(h, name);
        if (sock >= 0) return sock;
        if (errno != ENOENT && errno != ECONNREFUSED && errno != EAGAIN) return -1;
        clock_gettime(CLOCK_MONOTONIC, &now);
        if ((now.tv_sec - start.tv_sec) * 1000 + (now.tv_nsec - start.tv_nsec) / 1000000 >= ms) return -1;
        struct timespec pause = {0, 200 * 1000 * 1000};
        nanosleep(&pause, NULL);
    }
}

int zirah_handoff_run(const struct zirah_handoff *h)
{
    if (!h || !h->helper || !h->mode || !h->secret1 || !h->home || !h->user || !h->runtime_dir) return -1;
    if (h->socket_name && (!*h->socket_name || strchr(h->socket_name, '/'))) return -1;

    /* Everything the children need is made now, before fork. */
    char env_home[4096], env_user[512], env_logname[512], env_runtime[4096];
    if (snprintf(env_home, sizeof env_home, "HOME=%s", h->home) >= (int)sizeof env_home
        || snprintf(env_user, sizeof env_user, "USER=%s", h->user) >= (int)sizeof env_user
        || snprintf(env_logname, sizeof env_logname, "LOGNAME=%s", h->user) >= (int)sizeof env_logname
        || snprintf(env_runtime, sizeof env_runtime, "XDG_RUNTIME_DIR=%s", h->runtime_dir) >= (int)sizeof env_runtime)
        return -1;
    char env_path[] = "PATH=/usr/bin:/bin";
    char env_lang[] = "LANG=C.UTF-8";
    char *const envp[] = {env_home, env_user, env_logname, env_runtime, env_path, env_lang, NULL};
    char arg_flag[] = "--pam-helper";
    char arg_socket[] = "--socket-fd=3";
    char *const argv[] = {(char *)h->helper, arg_flag, (char *)h->mode, NULL};
    char *const argv_connected[] = {(char *)h->helper, arg_flag, (char *)h->mode, arg_socket, NULL};

    int data[2];
    if (pipe2(data, O_CLOEXEC) != 0) return -1;

    pid_t child = fork();
    if (child < 0) {
        close(data[0]);
        close(data[1]);
        return -1;
    }
    if (child == 0) {
        /* From here on only async-signal-safe calls: the login manager may
           have threads. Detach: the middle child exits at once and the
           grandchild is reparented, so nobody waits for it. */
        if (h->wait_ms == 0) {
            pid_t grand = fork();
            if (grand < 0) _exit(1);
            if (grand > 0) _exit(0);
            setsid();
        }
        /* Restore default signal handling the login manager may have changed. */
        struct sigaction dfl;
        memset(&dfl, 0, sizeof dfl);
        dfl.sa_handler = SIG_DFL;
        for (int sig = 1; sig < 32; ++sig)
            if (sig != SIGKILL && sig != SIGSTOP) sigaction(sig, &dfl, NULL);
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);

        /* Still root: the keyring's connection, opened now so the daemon
           sees root's credentials on it. Nothing else happens as root. */
        const int sock = connect_control(h, h->wait_ms > 0 ? 2000 : 30000);

        /* Become the user for good: groups, then gid, then uid (all three). */
        if (geteuid() == 0) {
            if (setgroups((size_t)h->ngroups, h->groups) != 0) _exit(10);
            if (setresgid(h->gid, h->gid, h->gid) != 0) _exit(11);
            if (setresuid(h->uid, h->uid, h->uid) != 0) _exit(12);
        }
        uid_t r, e, s;
        if (getresuid(&r, &e, &s) != 0 || r != h->uid || e != h->uid || s != h->uid) _exit(13);
        /* Changing ids already made us non-dumpable; say so anyway. */
        prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);

        /* A pipe holds 64 KiB, far more than a password: this can't block. */
        if (write_all(data[1], h->secret1, h->len1) != 0) _exit(14);
        if (h->secret2 && (write_all(data[1], "", 1) != 0 || write_all(data[1], h->secret2, h->len2) != 0)) _exit(14);
        close(data[1]);
        if (dup2(data[0], 0) != 0) _exit(15);
        int null = open("/dev/null", O_RDWR | O_CLOEXEC);
        if (null >= 0) {
            dup2(null, 1);
            dup2(null, 2);
        }
        if (sock >= 0) {
            /* The connection is the helper's fd 3, kept open across exec
               (dup2 clears close-on-exec); nothing else of the login
               manager's leaks into the helper. */
            if (sock == 3 ? fcntl(3, F_SETFD, 0) != 0 : dup2(sock, 3) != 3) _exit(16);
            close_range(4, ~0U, 0);
            execve(h->helper, argv_connected, envp);
        } else {
            close_range(3, ~0U, 0);
            execve(h->helper, argv, envp);
        }
        _exit(127);
    }
    close(data[0]);
    close(data[1]);

    /* The middle child (or the helper itself, with wait_ms) */
    int status = 0;
    long waited = 0;
    const long limit = h->wait_ms > 0 ? h->wait_ms : 5000;
    for (;;) {
        pid_t w = waitpid(child, &status, WNOHANG);
        if (w == child) break;
        if (w < 0 && errno != EINTR) return errno == ECHILD ? 0 : -1;   /* reaped by the login manager */
        if (waited >= limit) return -1;   /* still running: leave it, it has its own timeouts */
        struct timespec ts = {0, 20 * 1000 * 1000};
        nanosleep(&ts, NULL);
        waited += 20;
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : -1;
}
