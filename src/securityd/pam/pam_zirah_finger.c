/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * pam_zirah_finger: Zirah's one PAM step for "password or finger".
 *
 * pam_fprintd takes a finger or a password one after the other; greetd and a
 * lock screen run a single PAM conversation, so a person would wait out a
 * fingerprint timer before typing. This step asks once, "Password, or touch
 * the reader", and takes whichever comes first. It never decides about a
 * finger itself: the finger broker in zirah-securityd (fingerbroker.h) checks
 * it with fprintd and applies every rule, and this step only believes its
 * answer.
 *
 *   auth (default)  ask the broker whether a finger may be used here
 *                   (OFFER); if so, tell the screen with an info message
 *                   "zirah-finger:<token>" and prompt. The screen watches
 *                   that token on the system bus and, when the broker says
 *                   the finger matched, answers the prompt with nothing;
 *                   then this step asks the broker (RESULT) and succeeds
 *                   only on its MATCH. A typed password goes on to pam_unix
 *                   (as root), or, as the person (the lock screen), to the
 *                   broker, which checks it with PAM as root (CHECK) and so
 *                   knows the password was used.
 *   auth report     after pam_unix took the password (greetd, polkit): tell
 *                   the broker (PASSED), which resets 48 hours and the misses
 *   session         after a finger login at greetd: fetch the keyring's
 *                   sealed keys from the broker (RELEASE) and hand them to
 *                   the person's keyring the way pam_zirah_keyring hands
 *                   the password (src/keyring/pam/handoff.h)
 *
 * Without the broker (not running, not answering) it asks for the password
 * alone and hands it to pam_unix (PAM_IGNORE, PAM_AUTHTOK set). It always asks
 * the one question, so pam_unix runs with use_first_pass and nobody is asked
 * twice.
 *
 * /etc/pam.d/zirah-finger-auth (included by greetd, polkit-1, zirah-lock):
 *   auth  [success=done ignore=ignore default=die]  pam_zirah_finger.so
 *   auth  [success=1 default=ignore]  pam_unix.so nullok use_first_pass
 *   auth  requisite  pam_deny.so
 *   auth  optional   pam_zirah_finger.so report
 *   auth  required   pam_permit.so
 */
#define _GNU_SOURCE
#define PAM_SM_AUTH
#define PAM_SM_SESSION
#include <security/pam_ext.h>
#include <security/pam_modules.h>

#include "../../keyring/pam/handoff.h"

#include <errno.h>
#include <grp.h>
#include <pwd.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <syslog.h>
#include <unistd.h>

#ifndef ZIRAH_KEYRING_HELPER
#define ZIRAH_KEYRING_HELPER "/usr/libexec/zirah/zirah-keyring"
#endif
#define BROKER_SOCKET "/run/zirah-finger/pam.sock"

static const char kTicket[] = "zirah_finger_ticket";

#define EXPORTED __attribute__((visibility("default")))

static int debug_on(int argc, const char **argv)
{
    for (int i = 0; i < argc; ++i)
        if (strcmp(argv[i], "debug") == 0) return 1;
    return 0;
}

static int has_arg(int argc, const char **argv, const char *what)
{
    for (int i = 0; i < argc; ++i)
        if (strcmp(argv[i], what) == 0) return 1;
    return 0;
}

/* ---- talking to the broker ------------------------------------------------------- */

struct link {
    int fd;
    char buf[512];
    size_t have;
};

static void set_timeout(int fd, int seconds)
{
    struct timeval tv = {.tv_sec = seconds, .tv_usec = 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
}

static int link_open(struct link *l)
{
    memset(l, 0, sizeof *l);
    l->fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (l->fd < 0) return -1;
    struct sockaddr_un a = {.sun_family = AF_UNIX};
    snprintf(a.sun_path, sizeof a.sun_path, "%s", BROKER_SOCKET);
    set_timeout(l->fd, 5);
    if (connect(l->fd, (struct sockaddr *)&a, sizeof a) != 0) {
        close(l->fd);
        l->fd = -1;
        return -1;
    }
    return 0;
}

static void link_close(struct link *l)
{
    if (l->fd >= 0) close(l->fd);
    explicit_bzero(l->buf, sizeof l->buf);
    l->fd = -1;
    l->have = 0;
}

static int write_all(int fd, const void *p, size_t n)
{
    const char *c = p;
    while (n) {
        ssize_t w = send(fd, c, n, MSG_NOSIGNAL);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return -1;
        c += w;
        n -= (size_t)w;
    }
    return 0;
}

static int link_send(struct link *l, const char *fmt, ...)
{
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof line - 1, fmt, ap);
    va_end(ap);
    if (n < 0 || n >= (int)sizeof line - 1) return -1;
    line[n++] = '\n';
    return write_all(l->fd, line, (size_t)n);
}

/* The next line that isn't a STATE line (those come unasked while a finger is checked). */
static int link_line(struct link *l, char *out, size_t size)
{
    for (;;) {
        char *nl = memchr(l->buf, '\n', l->have);
        if (nl) {
            size_t len = (size_t)(nl - l->buf);
            int state = len >= 6 && memcmp(l->buf, "STATE ", 6) == 0;
            if (!state) {
                if (len >= size) len = size - 1;
                memcpy(out, l->buf, len);
                out[len] = '\0';
            }
            size_t used = (size_t)(nl - l->buf) + 1;
            memmove(l->buf, l->buf + used, l->have - used);
            l->have -= used;
            if (!state) return 0;
            continue;
        }
        if (l->have == sizeof l->buf) l->have = 0;   /* a line too long: drop it */
        ssize_t r = recv(l->fd, l->buf + l->have, sizeof l->buf - l->have, 0);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return -1;
        l->have += (size_t)r;
    }
}

/* Exactly n bytes after a line (KEYS). */
static int link_bytes(struct link *l, char *out, size_t n)
{
    size_t got = l->have < n ? l->have : n;
    memcpy(out, l->buf, got);
    memmove(l->buf, l->buf + got, l->have - got);
    l->have -= got;
    while (got < n) {
        ssize_t r = recv(l->fd, out + got, n - got, 0);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return -1;
        got += (size_t)r;
    }
    return 0;
}

/* ---- the PAM side --------------------------------------------------------------------- */

static void free_ticket(pam_handle_t *pamh, void *data, int status)
{
    (void)pamh;
    (void)status;
    if (!data) return;
    explicit_bzero(data, strlen(data));
    free(data);
}

/* The reasons a screen says something about (login screen, lock screen) */
static int worth_saying(const char *reason)
{
    static const char *const shown[] = {"restart", "hours", "misses", "reader", "lid", "remote", "strict", "fingers-changed",
                                        "password-changed", "level", NULL};
    for (int i = 0; shown[i]; ++i)
        if (strcmp(reason, shown[i]) == 0) return 1;
    return 0;
}

static int ask(pam_handle_t *pamh, const char *prompt, char **answer)
{
    *answer = NULL;
    int r = pam_prompt(pamh, PAM_PROMPT_ECHO_OFF, answer, "%s", prompt);
    if (r != PAM_SUCCESS) {
        if (*answer) {
            explicit_bzero(*answer, strlen(*answer));
            free(*answer);
            *answer = NULL;
        }
        return r;
    }
    if (!*answer) *answer = strdup("");
    return *answer ? PAM_SUCCESS : PAM_BUF_ERR;
}

static void forget(char **s)
{
    if (!*s) return;
    explicit_bzero(*s, strlen(*s));
    free(*s);
    *s = NULL;
}

static int report(pam_handle_t *pamh, const char *user, int debug)
{
    /* Only root's word counts (greetd, polkit's helper); the lock screen's
       password the broker checked itself */
    if (geteuid() != 0) return PAM_IGNORE;
    struct link l;
    if (link_open(&l) != 0) return PAM_IGNORE;
    char reply[128] = "";
    if (link_send(&l, "PASSED %s", user) == 0) link_line(&l, reply, sizeof reply);
    link_close(&l);
    if (debug) pam_syslog(pamh, LOG_DEBUG, "password used: %s", reply);
    return PAM_IGNORE;
}

PAM_EXTERN EXPORTED int pam_sm_authenticate(pam_handle_t *pamh, int flags, int argc, const char **argv)
{
    (void)flags;
    const int debug = debug_on(argc, argv);
    const char *user = NULL;
    if (pam_get_user(pamh, &user, NULL) != PAM_SUCCESS || !user || !*user || strchr(user, ' ') || strchr(user, '\n'))
        return PAM_IGNORE;
    if (has_arg(argc, argv, "report")) return report(pamh, user, debug);

    const int root = geteuid() == 0;
    const void *service = NULL;
    pam_get_item(pamh, PAM_SERVICE, &service);
    const int polkit = service && strcmp(service, "polkit-1") == 0;

    /* Ask the broker whether a finger may be used here. Whatever it says,
       this step asks the one question (pam_unix then takes the typed
       password with use_first_pass, so nobody is asked twice). */
    struct link l;
    char reply[256] = "";
    int offered = 0, linked = link_open(&l) == 0;
    if (linked && (link_send(&l, "OFFER %s", user) != 0 || link_line(&l, reply, sizeof reply) != 0)) {
        link_close(&l);
        linked = 0;
    }
    if (!linked) {
        if (debug) pam_syslog(pamh, LOG_DEBUG, "no finger broker: the password only");
    } else if (strncmp(reply, "TOKEN ", 6) == 0) {
        offered = 1;
        pam_info(pamh, "zirah-finger:%s", reply + 6);
    } else {
        const char *reason = strncmp(reply, "NO ", 3) == 0 ? reply + 3 : "";
        if (debug) pam_syslog(pamh, LOG_DEBUG, "no finger: %s", reason);
        /* The login and lock screens say why ("after a restart, your
           password first"); polkit's card needs nothing */
        if (!polkit && worth_saying(reason)) pam_info(pamh, "zirah-finger-off:%s", reason);
        /* As root pam_unix takes the password; as the person the broker
           checks it (below), so the link stays */
        if (root) {
            link_close(&l);
            linked = 0;
        }
    }

    /* Wait for whichever comes first: a typed password, or the screen saying
       the broker saw a match (an empty answer). No timeout: the screen
       decides how long to wait. */
    if (linked) set_timeout(l.fd, 0);
    char *answer = NULL;
    int r = ask(pamh, offered ? "Password, or touch the reader: " : "Password: ", &answer);
    if (linked) set_timeout(l.fd, 30);
    if (r != PAM_SUCCESS) {
        if (linked) {
            link_send(&l, "STOP");
            link_close(&l);
        }
        return r;
    }

    if (offered && answer[0] == '\0') {
        forget(&answer);
        if (link_send(&l, "RESULT") != 0 || link_line(&l, reply, sizeof reply) != 0) {
            link_close(&l);
            return PAM_AUTH_ERR;
        }
        link_close(&l);
        if (strncmp(reply, "MATCH ", 6) != 0) return PAM_AUTH_ERR;
        char *ticket = strdup(reply + 6);
        explicit_bzero(reply, sizeof reply);
        if (ticket && pam_set_data(pamh, kTicket, ticket, free_ticket) != PAM_SUCCESS) free_ticket(pamh, ticket, 0);
        if (debug) pam_syslog(pamh, LOG_DEBUG, "the finger matched");
        return PAM_SUCCESS;
    }

    /* A password */
    if (offered) {
        char ok[32] = "";
        if (link_send(&l, "STOP") == 0) link_line(&l, ok, sizeof ok);
    }
    if (root || !linked) {
        if (linked) link_close(&l);
        r = pam_set_item(pamh, PAM_AUTHTOK, answer);
        forget(&answer);
        return r == PAM_SUCCESS ? PAM_IGNORE : r;
    }
    /* As the person (the lock screen): the broker checks it as root, so it
       knows the password was used */
    const size_t len = strlen(answer);
    int verdict = -1;
    if (len > 0 && len < 1024 && link_send(&l, "CHECK %s %zu", user, len) == 0 && write_all(l.fd, answer, len) == 0
        && link_line(&l, reply, sizeof reply) == 0) {
        if (strcmp(reply, "OK") == 0) verdict = 1;
        else if (strcmp(reply, "FAIL") == 0) verdict = 0;
    }
    link_close(&l);
    if (verdict >= 0) {
        forget(&answer);
        return verdict ? PAM_SUCCESS : PAM_AUTH_ERR;
    }
    /* The broker couldn't check it: pam_unix will (unix_chkpwd) */
    r = pam_set_item(pamh, PAM_AUTHTOK, answer);
    forget(&answer);
    return r == PAM_SUCCESS ? PAM_IGNORE : r;
}

PAM_EXTERN EXPORTED int pam_sm_setcred(pam_handle_t *pamh, int flags, int argc, const char **argv)
{
    (void)pamh;
    (void)flags;
    (void)argc;
    (void)argv;
    return PAM_IGNORE;
}

/* After a finger login at greetd: the keyring's keys, from the broker to the
   person's keyring (as handoff.h hands the password) */
PAM_EXTERN EXPORTED int pam_sm_open_session(pam_handle_t *pamh, int flags, int argc, const char **argv)
{
    (void)flags;
    const int debug = debug_on(argc, argv);
    const void *data = NULL;
    if (geteuid() != 0 || pam_get_data(pamh, kTicket, &data) != PAM_SUCCESS || !data) return PAM_IGNORE;
    const char *user = NULL;
    if (pam_get_user(pamh, &user, NULL) != PAM_SUCCESS || !user) return PAM_IGNORE;

    struct passwd pw, *found = NULL;
    char pwbuf[4096];
    if (getpwnam_r(user, &pw, pwbuf, sizeof pwbuf, &found) != 0 || !found || pw.pw_uid == 0) return PAM_IGNORE;
    gid_t groups[256];
    int ngroups = (int)(sizeof groups / sizeof groups[0]);
    if (getgrouplist(pw.pw_name, pw.pw_gid, groups, &ngroups) < 0) {
        groups[0] = pw.pw_gid;
        ngroups = 1;
    }
    char runtime[256];
    const char *rt = pam_getenv(pamh, "XDG_RUNTIME_DIR");
    if (rt && *rt) snprintf(runtime, sizeof runtime, "%s", rt);
    else snprintf(runtime, sizeof runtime, "/run/user/%u", (unsigned)pw.pw_uid);

    struct link l;
    if (link_open(&l) != 0) return PAM_IGNORE;
    char reply[64] = "";
    char keys[512];
    size_t n = 0;
    if (link_send(&l, "RELEASE %s", (const char *)data) == 0 && link_line(&l, reply, sizeof reply) == 0
        && strncmp(reply, "KEYS ", 5) == 0) {
        n = (size_t)strtoul(reply + 5, NULL, 10);
        if (n == 0 || n > sizeof keys || link_bytes(&l, keys, n) != 0) n = 0;
    }
    link_close(&l);
    pam_set_data(pamh, kTicket, NULL, NULL);   /* used once */
    if (n == 0) {
        if (debug) pam_syslog(pamh, LOG_DEBUG, "no keyring copy: the keyring asks when needed");
        return PAM_IGNORE;
    }
    const struct zirah_handoff h = {
        .helper = ZIRAH_KEYRING_HELPER, .mode = "unlock-keys",
        .uid = pw.pw_uid, .gid = pw.pw_gid, .groups = groups, .ngroups = ngroups,
        .user = pw.pw_name, .home = pw.pw_dir, .runtime_dir = runtime,
        .secret1 = keys, .len1 = n, .secret2 = NULL, .len2 = 0,
        .wait_ms = 0,
    };
    const int r = zirah_handoff_run(&h);
    explicit_bzero(keys, sizeof keys);
    if (debug) pam_syslog(pamh, LOG_DEBUG, r == 0 ? "keyring keys handed over" : "couldn't start the keyring helper");
    return PAM_IGNORE;
}

PAM_EXTERN EXPORTED int pam_sm_close_session(pam_handle_t *pamh, int flags, int argc, const char **argv)
{
    (void)pamh;
    (void)flags;
    (void)argc;
    (void)argv;
    return PAM_IGNORE;
}
