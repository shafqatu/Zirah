#pragma once
/*
 * Which of the browsers in browsers.h is at the other end of a unix socket,
 * by the kernel's word: SO_PEERCRED (this user), SO_PEERPIDFD (the same
 * process throughout), and the /.flatpak-info Flatpak put in that process's
 * sandbox, read through /proc/PID/root (an app in its sandbox can't replace
 * it: Flatpak's seccomp filter refuses it new mount namespaces). The systemd
 * scope Flatpak starts each app in, when there is one, must name the same app.
 *
 * Shared by zirah-browser-host (C) and Zirah Downloads (C++). The keyring
 * has its own (src/keyring/callers.cpp, resolvePeer) and checks browsers.h on
 * top of it.
 */
#include "browsers.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef SO_PEERPIDFD
#define SO_PEERPIDFD 77   /* Linux 6.5; older C headers lack the name */
#endif

#define ZIRAH_PEER_MAX_INFO (16 * 1024)

/* A small file, read without following a symlink at its last step, without
 * waiting on a FIFO, only if it is an ordinary file of at most `max` bytes;
 * NUL-terminated (buf holds max + 1). -1 if not. */
static inline long zirah_read_small(const char *path, char *buf, size_t max)
{
    const int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC | O_NOCTTY);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 || (size_t)st.st_size > max) {
        close(fd);
        return -1;
    }
    size_t got = 0;
    while (got < max) {
        const ssize_t n = read(fd, buf + got, max - got);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        got += (size_t)n;
    }
    close(fd);
    buf[got] = '\0';
    return (long)got;
}

static inline void zirah_trim(const char **s, const char **end)
{
    while (*s < *end && (**s == ' ' || **s == '\t' || **s == '\r')) ++*s;
    while (*end > *s && ((*end)[-1] == ' ' || (*end)[-1] == '\t' || (*end)[-1] == '\r')) --*end;
}

/* name= in [Application] of a .flatpak-info, into `out`; 0 if none */
static inline int zirah_flatpak_app(const char *info, char *out, size_t outlen)
{
    int in_app = 0;
    const char *p = info;
    while (*p) {
        const char *nl = strchr(p, '\n');
        const char *s = p, *e = nl ? nl : p + strlen(p);
        p = nl ? nl + 1 : e;
        zirah_trim(&s, &e);
        if (s < e && *s == '[') {
            in_app = (size_t)(e - s) == strlen("[Application]") && strncmp(s, "[Application]", (size_t)(e - s)) == 0;
            continue;
        }
        if (!in_app || e - s < 5 || strncmp(s, "name", 4) != 0) continue;
        const char *k = s + 4;
        while (k < e && (*k == ' ' || *k == '\t')) ++k;
        if (k >= e || *k != '=') continue;
        const char *v = k + 1, *ve = e;
        zirah_trim(&v, &ve);
        if (ve <= v || (size_t)(ve - v) >= outlen) return 0;
        memcpy(out, v, (size_t)(ve - v));
        out[ve - v] = '\0';
        return 1;
    }
    return 0;
}

/* The app of a Flatpak scope (app-flatpak-<id>-<n>.scope) in a /proc/PID/cgroup, "" if none */
static inline void zirah_scope_app(const char *cgroup, char *out, size_t outlen)
{
    out[0] = '\0';
    const char *p = strstr(cgroup, "/app-flatpak-");
    if (!p) return;
    p += strlen("/app-flatpak-");
    const char *end = strstr(p, ".scope");
    if (!end) return;
    const char *dash = end;
    while (dash > p && dash[-1] >= '0' && dash[-1] <= '9') --dash;
    if (dash == end || dash <= p || dash[-1] != '-') return;
    const size_t n = (size_t)(dash - 1 - p);
    if (n == 0 || n >= outlen) return;
    memcpy(out, p, n);
    out[n] = '\0';
}

/* The browser at the other end of `fd`, or NULL with `*why` (plain words for the journal) */
static inline const struct zirah_browser *zirah_browser_peer(int fd, const char **why)
{
    struct ucred cred;
    socklen_t len = sizeof cred;
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 || cred.pid <= 0) {
        *why = "no peer";
        return NULL;
    }
    if (cred.uid != getuid()) {
        *why = "another user";
        return NULL;
    }
    int pidfd = -1;
    len = sizeof pidfd;
    if (getsockopt(fd, SOL_SOCKET, SO_PEERPIDFD, &pidfd, &len) != 0) {
        /* The caller is gone (ESRCH); an older kernel (ENOPROTOOPT, EINVAL) gives the PID alone */
        if (errno != ENOPROTOOPT && errno != EINVAL) {
            *why = "the caller is gone";
            return NULL;
        }
        pidfd = -1;
    }

    const struct zirah_browser *browser = NULL;
    char path[64];
    static char info[ZIRAH_PEER_MAX_INFO + 1];
    char app[256], scope[256], cgroup[8192];
    snprintf(path, sizeof path, "/proc/%d/root/.flatpak-info", (int)cred.pid);
    if (zirah_read_small(path, info, ZIRAH_PEER_MAX_INFO) < 0) {
        *why = "not a Flatpak app";
        goto out;
    }
    if (!zirah_flatpak_app(info, app, sizeof app)) {
        *why = "a sandbox that names no app";
        goto out;
    }
    browser = zirah_browser_find(app);
    if (!browser) {
        *why = "not one of the browsers Zirah's helpers work in";
        goto out;
    }
    snprintf(path, sizeof path, "/proc/%d/cgroup", (int)cred.pid);
    scope[0] = '\0';
    if (zirah_read_small(path, cgroup, sizeof cgroup - 1) >= 0) zirah_scope_app(cgroup, scope, sizeof scope);
    if (scope[0] && strcmp(scope, app) != 0) {
        *why = "a sandbox and a scope that name different apps";
        browser = NULL;
        goto out;
    }
    if (pidfd >= 0) {
        /* Still the same process: what was read was its own */
        struct pollfd p = {pidfd, POLLIN, 0};
        if (poll(&p, 1, 0) != 0) {
            *why = "the caller is gone";
            browser = NULL;
        }
    }
out:
    if (pidfd >= 0) close(pidfd);
    return browser;
}
