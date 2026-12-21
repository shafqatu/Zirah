/*
 * pam_zirah_keyring: unlocks the Zirah keyring with the login password.
 *
 *   auth      keeps a copy of the password the person typed (wiped when PAM ends)
 *   session   hands it to the user's keyring (see handoff.h) and wipes it
 *   password  when the login password changes, wraps the keyring's keys
 *             with the new one (old and new come from PAM)
 *
 * It never decides anything: every path returns PAM_IGNORE (or PAM_SUCCESS
 * where PAM wants it), so a missing keyring, a slow start or any error can't
 * delay or break a login or a password change. Option: "debug".
 *
 * /etc/pam.d/greetd (after "@include login"):
 *   -auth     optional  pam_zirah_keyring.so
 *   -session  optional  pam_zirah_keyring.so
 * /etc/pam.d/common-password (the pam-auth-update profile adds it):
 *   password  optional  pam_zirah_keyring.so
 */
#define _GNU_SOURCE
#define PAM_SM_AUTH
#define PAM_SM_SESSION
#define PAM_SM_PASSWORD
#include <security/pam_ext.h>
#include <security/pam_modules.h>

#include "handoff.h"

#include <grp.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <syslog.h>
#include <unistd.h>

#ifndef ZIRAH_KEYRING_HELPER
#define ZIRAH_KEYRING_HELPER "/usr/libexec/zirah/zirah-keyring"
#endif

static const char kData[] = "zirah_keyring_authtok";

/* Built with hidden visibility: only PAM's entry points are exported. */
#define EXPORTED __attribute__((visibility("default")))

static int debug_on(int argc, const char **argv)
{
    for (int i = 0; i < argc; ++i)
        if (strcmp(argv[i], "debug") == 0) return 1;
    return 0;
}

static void wipe_free(pam_handle_t *pamh, void *data, int status)
{
    (void)pamh;
    (void)status;
    if (!data) return;
    explicit_bzero(data, strlen(data));
    free(data);
}

/* The user's account, for anyone but root and system users. */
struct who {
    struct passwd pw;
    char buf[4096];
    gid_t groups[256];
    int ngroups;
    char runtime[256];
};

static int lookup(pam_handle_t *pamh, struct who *w)
{
    const char *user = NULL;
    struct passwd *found = NULL;
    if (pam_get_user(pamh, &user, NULL) != PAM_SUCCESS || !user || !*user) return -1;
    if (getpwnam_r(user, &w->pw, w->buf, sizeof w->buf, &found) != 0 || !found) return -1;
    if (w->pw.pw_uid == 0 || !w->pw.pw_dir || !*w->pw.pw_dir) return -1;
    w->ngroups = (int)(sizeof w->groups / sizeof w->groups[0]);
    if (getgrouplist(w->pw.pw_name, w->pw.pw_gid, w->groups, &w->ngroups) < 0) {
        w->groups[0] = w->pw.pw_gid;
        w->ngroups = 1;
    }
    const char *rt = pam_getenv(pamh, "XDG_RUNTIME_DIR");
    if (rt && *rt) snprintf(w->runtime, sizeof w->runtime, "%s", rt);
    else snprintf(w->runtime, sizeof w->runtime, "/run/user/%u", (unsigned)w->pw.pw_uid);
    return 0;
}

PAM_EXTERN EXPORTED int pam_sm_authenticate(pam_handle_t *pamh, int flags, int argc, const char **argv)
{
    (void)flags;
    const void *tok = NULL;
    if (pam_get_item(pamh, PAM_AUTHTOK, &tok) != PAM_SUCCESS || !tok || !*(const char *)tok) return PAM_IGNORE;
    char *copy = strdup(tok);
    if (!copy) return PAM_IGNORE;
    if (pam_set_data(pamh, kData, copy, wipe_free) != PAM_SUCCESS) {
        wipe_free(pamh, copy, 0);
        return PAM_IGNORE;
    }
    if (debug_on(argc, argv)) pam_syslog(pamh, LOG_DEBUG, "kept the password for the keyring");
    return PAM_IGNORE;
}

PAM_EXTERN EXPORTED int pam_sm_setcred(pam_handle_t *pamh, int flags, int argc, const char **argv)
{
    (void)pamh;
    (void)flags;
    (void)argc;
    (void)argv;
    return PAM_IGNORE;
}

PAM_EXTERN EXPORTED int pam_sm_open_session(pam_handle_t *pamh, int flags, int argc, const char **argv)
{
    (void)flags;
    const int debug = debug_on(argc, argv);
    const void *data = NULL;
    const char *password = NULL;
    if (pam_get_data(pamh, kData, &data) == PAM_SUCCESS && data) password = data;
    if (!password) {
        /* Some login managers keep the token on the handle. Autologin has none:
           the keyring then stays locked until something needs it. */
        const void *tok = NULL;
        if (pam_get_item(pamh, PAM_AUTHTOK, &tok) == PAM_SUCCESS && tok) password = tok;
    }
    if (!password || !*password) {
        if (debug) pam_syslog(pamh, LOG_DEBUG, "no password: the keyring stays locked");
        return PAM_IGNORE;
    }
    struct who w;
    if (lookup(pamh, &w) != 0) return PAM_IGNORE;
    const struct zirah_handoff h = {
        .helper = ZIRAH_KEYRING_HELPER, .mode = "unlock",
        .uid = w.pw.pw_uid, .gid = w.pw.pw_gid, .groups = w.groups, .ngroups = w.ngroups,
        .user = w.pw.pw_name, .home = w.pw.pw_dir, .runtime_dir = w.runtime,
        .secret1 = password, .len1 = strlen(password), .secret2 = NULL, .len2 = 0,
        .wait_ms = 0,
    };
    const int r = zirah_handoff_run(&h);
    if (debug) pam_syslog(pamh, LOG_DEBUG, r == 0 ? "password handed to the keyring" : "couldn't start the keyring helper");
    /* Our copy is no longer needed: replacing it runs wipe_free. */
    pam_set_data(pamh, kData, NULL, NULL);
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

PAM_EXTERN EXPORTED int pam_sm_chauthtok(pam_handle_t *pamh, int flags, int argc, const char **argv)
{
    /* Only once the new password is final, not in the preliminary check. */
    if (flags & PAM_PRELIM_CHECK) return PAM_IGNORE;
    if (!(flags & PAM_UPDATE_AUTHTOK)) return PAM_IGNORE;
    const void *oldtok = NULL, *newtok = NULL;
    pam_get_item(pamh, PAM_OLDAUTHTOK, &oldtok);
    pam_get_item(pamh, PAM_AUTHTOK, &newtok);
    /* Root setting someone's password gives no old one: that keyring stays
       on the old password and asks for it once at the next use. */
    if (!oldtok || !newtok || !*(const char *)oldtok || !*(const char *)newtok) return PAM_IGNORE;
    struct who w;
    if (lookup(pamh, &w) != 0) return PAM_IGNORE;
    const struct zirah_handoff h = {
        .helper = ZIRAH_KEYRING_HELPER, .mode = "change",
        .uid = w.pw.pw_uid, .gid = w.pw.pw_gid, .groups = w.groups, .ngroups = w.ngroups,
        .user = w.pw.pw_name, .home = w.pw.pw_dir, .runtime_dir = w.runtime,
        .secret1 = oldtok, .len1 = strlen(oldtok), .secret2 = newtok, .len2 = strlen(newtok),
        /* Wait a little so "passwd" returns after the keyring follows. */
        .wait_ms = 10000,
    };
    const int r = zirah_handoff_run(&h);
    if (debug_on(argc, argv)) pam_syslog(pamh, LOG_DEBUG, r == 0 ? "keyring follows the new password" : "keyring not updated");
    return PAM_IGNORE;
}
