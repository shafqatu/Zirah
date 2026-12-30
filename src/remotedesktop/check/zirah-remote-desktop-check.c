/*
 * zirah-remote-desktop-check: is this the account's own password? For remote
 * desktop's sign-in picture (src/remotedesktop): the other computer types the
 * password there, zirah-remote-desktop hands it to the shell, and the shell
 * asks this small process, so PAM's modules never load into the shell or into
 * the walled-off server (which can't run unix_chkpwd at all).
 *
 * Always for the account it runs as (never one named on the command line):
 * checking another account's password needs root, which it never has.
 * PAM service "zirah-remote-desktop" (/etc/pam.d): the password only, never
 * a finger, never an empty one.
 *
 * stdin:   the password, one line
 * stdout:  OK | FAIL
 */
#define _GNU_SOURCE
#include <security/pam_appl.h>

#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <unistd.h>

static char g_password[1100];

static int conv(int n, const struct pam_message **msg, struct pam_response **resp, void *data)
{
    (void)data;
    struct pam_response *r = calloc((size_t)n, sizeof *r);
    if (!r) return PAM_BUF_ERR;
    for (int i = 0; i < n; ++i) {
        if (msg[i]->msg_style != PAM_PROMPT_ECHO_OFF) continue;   /* the password is all it knows */
        r[i].resp = strdup(g_password);
        if (!r[i].resp) {
            for (int j = 0; j < i; ++j)
                if (r[j].resp) { explicit_bzero(r[j].resp, strlen(r[j].resp)); free(r[j].resp); }
            free(r);
            return PAM_BUF_ERR;
        }
    }
    *resp = r;
    return PAM_SUCCESS;
}

static int done(int ok)
{
    explicit_bzero(g_password, sizeof g_password);
    puts(ok ? "OK" : "FAIL");
    fflush(stdout);
    return ok ? 0 : 1;
}

int main(void)
{
    /* Not readable by the person's other programs while it holds a password */
    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
    setvbuf(stdin, NULL, _IONBF, 0);
    const struct passwd *pw = getpwuid(getuid());
    if (!pw || getuid() == 0) return done(0);
    if (!fgets(g_password, sizeof g_password, stdin)) return done(0);
    g_password[strcspn(g_password, "\n")] = '\0';
    if (!g_password[0]) return done(0);   /* never an account without a password */
    const struct pam_conv c = {conv, NULL};
    pam_handle_t *h = NULL;
    /* Authentication only, as the lock screen: the person is signed in here
       already, and as the person PAM's account step couldn't read the
       account's details anyway */
    int r = pam_start("zirah-remote-desktop", pw->pw_name, &c, &h);
    if (r == PAM_SUCCESS) r = pam_authenticate(h, PAM_DISALLOW_NULL_AUTHTOK);
    if (h) pam_end(h, r);
    return done(r == PAM_SUCCESS);
}
