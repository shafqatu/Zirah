/*
 * zirah-lock-auth: the lock screen's PAM conversation, in its own small
 * process (as swaylock keeps PAM in a child), so PAM's modules never load
 * into the lock screen's Qt process. Started by zirah-lock, as the person
 * who locked the screen; always for that same account (never one named on
 * the command line).
 *
 * PAM service "zirah-lock": "password or finger" (pam_zirah_finger, which
 * asks the finger broker in zirah-securityd; /etc/pam.d/zirah-finger-auth).
 * The finger broker knows this program by its file and its parent
 * (zirah-lock), so it can tell the lock screen from anything else.
 *
 * Lines on stdout:  INFO <text>       PAM's information (the finger's token)
 *                   ERROR <text>      PAM's error message
 *                   PROMPT <0|1> <text>   a question; 1 = typed text is shown
 *                   DONE OK | DONE FAIL
 * Lines on stdin:   the answer to each PROMPT (empty: the finger matched)
 */
#define _GNU_SOURCE
#include <security/pam_appl.h>

#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <unistd.h>

static void say(const char *kind, const char *text)
{
    printf("%s ", kind);
    for (const char *c = text ? text : ""; *c; ++c) putchar(*c == '\n' || *c == '\r' ? ' ' : *c);
    putchar('\n');
    fflush(stdout);
}

static int conv(int n, const struct pam_message **msg, struct pam_response **resp, void *data)
{
    (void)data;
    struct pam_response *r = calloc((size_t)n, sizeof *r);
    if (!r) return PAM_BUF_ERR;
    for (int i = 0; i < n; ++i) {
        switch (msg[i]->msg_style) {
        case PAM_PROMPT_ECHO_OFF:
        case PAM_PROMPT_ECHO_ON: {
            say(msg[i]->msg_style == PAM_PROMPT_ECHO_ON ? "PROMPT 1" : "PROMPT 0", msg[i]->msg);
            char line[1100];
            if (!fgets(line, sizeof line, stdin)) {
                explicit_bzero(line, sizeof line);
                for (int j = 0; j < i; ++j)
                    if (r[j].resp) { explicit_bzero(r[j].resp, strlen(r[j].resp)); free(r[j].resp); }
                free(r);
                return PAM_CONV_ERR;
            }
            line[strcspn(line, "\n")] = '\0';
            r[i].resp = strdup(line);
            explicit_bzero(line, sizeof line);
            break;
        }
        case PAM_TEXT_INFO:
            say("INFO", msg[i]->msg);
            break;
        case PAM_ERROR_MSG:
            say("ERROR", msg[i]->msg);
            break;
        default:
            break;
        }
    }
    *resp = r;
    return PAM_SUCCESS;
}

int main(void)
{
    /* Not readable by the person's other programs while it holds a password */
    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
    setvbuf(stdin, NULL, _IONBF, 0);
    const struct passwd *pw = getpwuid(getuid());
    if (!pw || getuid() == 0) {
        say("DONE", "FAIL");
        return 1;
    }
    const struct pam_conv c = {conv, NULL};
    pam_handle_t *h = NULL;
    /* Only authentication, as swaylock does: unlocking a session isn't a new
       login, so PAM's account step (expiry, access times) doesn't run here;
       as the person it couldn't read the account's details anyway */
    int r = pam_start("zirah-lock", pw->pw_name, &c, &h);
    if (r == PAM_SUCCESS) r = pam_authenticate(h, 0);
    if (h) pam_end(h, r);
    say("DONE", r == PAM_SUCCESS ? "OK" : "FAIL");
    return r == PAM_SUCCESS ? 0 : 1;
}
