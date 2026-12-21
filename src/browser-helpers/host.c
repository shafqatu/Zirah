/*
 * zirah-browser-host: Zirah's side of the browser socket. systemd starts one
 * per connection to $XDG_RUNTIME_DIR/zirah-bridges/browser.sock
 * (zirah-browser-helpers.socket, Accept=yes), with the connection as stdin and stdout.
 * The other end is zirah-browser-shim inside a Flatpak browser's sandbox.
 *
 * It lets a connection through only when, by the kernel's word and nothing
 * the caller says:
 *   - the caller runs as this user (SO_PEERCRED), pinned by a pidfd
 *     (SO_PEERPIDFD) so a PID reused after it exited can't stand in for it;
 *   - the caller is inside a Flatpak sandbox whose /.flatpak-info (read
 *     through /proc/PID/root, which the sandboxed app can't change: Flatpak's
 *     seccomp filter refuses it new mount namespaces) names one of the four
 *     browsers in browsers.h, and the systemd scope, when there is one, names
 *     the same app;
 * and the shim's first line names one of Zirah's two extensions (which the
 * browser itself enforces through the host manifest's allowed_origins).
 *
 * Then, if the person has that helper on for that browser
 * (~/.config/zirah/browser-helpers/<app id>, zirah-browser-helpers), it
 * becomes the extension's bridge (execv: same process, so the keyring and
 * Zirah Downloads see the bridge's own program), which hands this
 * connection to the keyring or Downloads to read the browser's sandbox again
 * themselves. If the helper is off, the extension is told so with one
 * message, {"v":1,"event":"off"}, and the connection ends.
 *
 * Everything refused is one line in the journal, without anything from the
 * browser in it.
 */
#define _GNU_SOURCE
#include "extension-ids.h"
#include "peer.h"

#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef ZIRAH_PASSWORDS_BRIDGE
#define ZIRAH_PASSWORDS_BRIDGE "/usr/libexec/zirah/zirah-passwords-bridge"
#endif
#ifndef ZIRAH_DOWNLOADS_BRIDGE
#define ZIRAH_DOWNLOADS_BRIDGE "/usr/libexec/zirah/zirah-downloads-bridge"
#endif

static int refuse(const char *why)
{
    fprintf(stderr, "zirah-browser-host: refused a connection: %s\n", why);
    return 2;
}

/* The shim's first line: "zirah-shim 1 chrome-extension://<id>/\n", read one byte at a
 * time so nothing after it is taken from the bridge, waiting at most 5 seconds */
static int read_hello(char *ext, size_t extlen)
{
    char line[128];
    size_t n = 0;
    for (;;) {
        struct pollfd p = {0, POLLIN, 0};
        const int r = poll(&p, 1, 5000);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return 0;
        char c;
        const ssize_t got = read(0, &c, 1);
        if (got < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (got <= 0) return 0;
        if (c == '\n') break;
        if (n + 1 >= sizeof line) return 0;
        line[n++] = c;
    }
    line[n] = '\0';
    static const char prefix[] = "zirah-shim 1 chrome-extension://";
    const size_t pl = sizeof prefix - 1;
    if (n != pl + 33 || strncmp(line, prefix, pl) != 0 || line[pl + 32] != '/') return 0;
    for (size_t i = 0; i < 32; ++i)
        if (line[pl + i] < 'a' || line[pl + i] > 'p') return 0;
    if (extlen < 33) return 0;
    memcpy(ext, line + pl, 32);
    ext[32] = '\0';
    return 1;
}

/* Whether the person has `helper` on for `app` (on unless the file says "<helper>=off") */
static int helper_on(const char *app, const char *helper)
{
    char path[PATH_MAX];
    const char *config = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    int n;
    if (config && config[0] == '/')
        n = snprintf(path, sizeof path, "%s/zirah/browser-helpers/%s", config, app);
    else if (home && home[0] == '/')
        n = snprintf(path, sizeof path, "%s/.config/zirah/browser-helpers/%s", home, app);
    else
        return 0;
    if (n < 0 || (size_t)n >= sizeof path) return 0;
    char text[4096];
    if (zirah_read_small(path, text, sizeof text - 1) < 0) return 1;
    const size_t hl = strlen(helper);
    for (const char *p = text; *p;) {
        const char *nl = strchr(p, '\n');
        const char *s = p, *e = nl ? nl : p + strlen(p);
        p = nl ? nl + 1 : e;
        zirah_trim(&s, &e);
        if ((size_t)(e - s) > hl && strncmp(s, helper, hl) == 0 && s[hl] == '=') {
            const char *v = s + hl + 1;
            return !((size_t)(e - v) == 3 && strncmp(v, "off", 3) == 0);
        }
    }
    return 1;
}

static void say_off(void)
{
    static const char json[] = "{\"v\":1,\"event\":\"off\"}";
    char frame[4 + sizeof json];
    const uint32_t len = sizeof json - 1;
    memcpy(frame, &len, 4);   /* the browser's framing: this machine's byte order */
    memcpy(frame + 4, json, len);
    size_t left = 4 + len;
    const char *p = frame;
    while (left > 0) {
        const ssize_t w = write(1, p, left);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return;
        p += w;
        left -= (size_t)w;
    }
}

static const char *bridge_for(const char *helper)
{
#ifdef ZIRAH_BROWSER_HOST_TEST
    /* Test builds only (zirah-browser-host-test, never installed): the bridges in a build folder */
    const char *test = getenv(strcmp(helper, "passwords") == 0 ? "ZIRAH_BROWSER_TEST_PASSWORDS_BRIDGE"
                                                               : "ZIRAH_BROWSER_TEST_DOWNLOADS_BRIDGE");
    if (test && test[0] == '/') return test;
#endif
    return strcmp(helper, "passwords") == 0 ? ZIRAH_PASSWORDS_BRIDGE : ZIRAH_DOWNLOADS_BRIDGE;
}

int main(void)
{
    struct stat st;
    if (fstat(0, &st) != 0 || !S_ISSOCK(st.st_mode)) {
        fputs("zirah-browser-host: systemd starts this for zirah-browser-helpers.socket; it isn't run by hand.\n", stderr);
        return 2;
    }
    const char *why = "";
    const struct zirah_browser *browser = zirah_browser_peer(0, &why);
    if (!browser) return refuse(why);

    char ext[33];
    if (!read_hello(ext, sizeof ext)) return refuse("no greeting from the shim");
    const char *helper = strcmp(ext, ZIRAH_PASSWORDS_EXTENSION_ID) == 0   ? "passwords"
                         : strcmp(ext, ZIRAH_DOWNLOADS_EXTENSION_ID) == 0 ? "downloads"
                                                                            : NULL;
    if (!helper) return refuse("not one of Zirah's extensions");

    if (!helper_on(browser->id, helper)) {
        say_off();
        return 0;
    }

    char origin[64];
    snprintf(origin, sizeof origin, "chrome-extension://%s/", ext);
    const char *bridge = bridge_for(helper);
    char *const args[] = {(char *)bridge, (char *)"--browser", (char *)browser->id, origin, NULL};
    execv(bridge, args);
    return refuse("the bridge didn't start");
}
