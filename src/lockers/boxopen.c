/*
 * xdg-open inside a Linux box (Lockers, 0.9.7: "Web links go out").
 *
 * zirah-box-doors puts this program into every running box, read only, as
 * /usr/local/bin/xdg-open (ahead of the box's own in its search path) and
 * names it in $BROWSER. A web link (http, https) goes to the person's browser
 * outside the box: through the box's own door, the socket
 * /run/user/UID/zirah-doors/open, to zirah-box-doors, which checks it again
 * (doorsrules.h) and opens it with zirah-open. Anything else (a file, a
 * folder, another kind of link) is the box's own business: it goes to the
 * box's own /usr/bin/xdg-open, as if this weren't here, and never outside.
 *
 * Built static: boxes have any Linux, with any C library. One JSON line each
 * way: {"url": "...", "token": "..."} → {"code": 0} or {"code": n, "error": "..."}.
 * The exit status is xdg-open's: 0 opened, 1 wrong use, 3 nothing to open it
 * with, 4 it couldn't be opened.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#define BOX_OWN "/usr/bin/xdg-open"
#define MAX_URL (32 * 1024)

static int web(const char *url)
{
    return strncasecmp(url, "http://", 7) == 0 || strncasecmp(url, "https://", 8) == 0;
}

/* The box's own xdg-open, unless that is this very program (a box that copied it there) */
static int pass_on(char **argv)
{
    struct stat own, self;
    if (stat(BOX_OWN, &own) == 0 && stat("/proc/self/exe", &self) == 0 && !(own.st_dev == self.st_dev && own.st_ino == self.st_ino)) {
        argv[0] = (char *)BOX_OWN;
        execv(BOX_OWN, argv);
    }
    fprintf(stderr, "xdg-open: nothing in this box opens %s\n", argv[1] ? argv[1] : "that");
    return 3;
}

/* JSON's string, quoted */
/* Plain text at out[*at], never past cap; false (and nothing more written) once it doesn't fit */
static int put_text(char *out, size_t *at, size_t cap, const char *s)
{
    const size_t n = strlen(s);
    if (*at >= cap || n >= cap - *at) {
        *at = cap;
        return 0;
    }
    memcpy(out + *at, s, n);
    *at += n;
    return 1;
}

static int put_json(char *out, size_t *at, size_t cap, const char *s)
{
    if (!put_text(out, at, cap, "\"")) return 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        char one[8];
        if (*p == '"' || *p == '\\') {
            one[0] = '\\';
            one[1] = (char)*p;
            one[2] = 0;
        } else if (*p < 0x20 || *p == 0x7f) {
            snprintf(one, sizeof one, "\\u%04x", *p);
        } else {
            one[0] = (char)*p;
            one[1] = 0;
        }
        if (!put_text(out, at, cap, one)) return 0;
    }
    return put_text(out, at, cap, "\"");
}

/* "error" of the answer, unquoted (only \" \\ \n and \uXXXX below 0x80 are expected) */
static void show_error(const char *reply)
{
    const char *e = strstr(reply, "\"error\"");
    if (!e) return;
    e = strchr(e + 7, '"');
    if (!e) return;
    char text[1024];
    size_t n = 0;
    for (++e; *e && *e != '"' && n + 1 < sizeof text; ++e) {
        if (*e == '\\' && e[1]) {
            ++e;
            if (*e == 'n') text[n++] = ' ';
            else if (*e == 'u' && strlen(e) >= 5) {
                unsigned v = 0;
                sscanf(e + 1, "%4x", &v);
                text[n++] = v >= 0x20 && v < 0x7f ? (char)v : '?';
                e += 4;
            } else text[n++] = *e;
        } else {
            text[n++] = *e;
        }
    }
    text[n] = 0;
    if (n) fprintf(stderr, "xdg-open: %s\n", text);
}

int main(int argc, char **argv)
{
    if (argc != 2 || argv[1][0] == '-') {
        if (argc == 2 && (strcmp(argv[1], "--version") == 0 || strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "--manual") == 0))
            return pass_on(argv);
        fprintf(stderr, "usage: xdg-open { file | URL }\n");
        return 1;
    }
    const char *url = argv[1];
    if (!web(url)) return pass_on(argv);
    if (strlen(url) > MAX_URL) {
        fprintf(stderr, "xdg-open: that link is too long\n");
        return 1;
    }

    struct sockaddr_un sa;
    memset(&sa, 0, sizeof sa);
    sa.sun_family = AF_UNIX;
    snprintf(sa.sun_path, sizeof sa.sun_path, "/run/user/%u/zirah-doors/open", (unsigned)getuid());
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0 || connect(fd, (struct sockaddr *)&sa, sizeof sa) != 0) {
        fprintf(stderr, "xdg-open: this box's door for web links is shut, so %s didn't open outside it. "
                        "Lockers opens it on the box's page; the box may need starting again.\n", url);
        return 3;
    }

    static char req[MAX_URL * 6 + 2048];
    size_t at = 0;
    int fits = put_text(req, &at, sizeof req, "{\"url\":") && put_json(req, &at, sizeof req, url);
    const char *token = getenv("XDG_ACTIVATION_TOKEN");
    if (fits && token && strlen(token) < 256)
        fits = put_text(req, &at, sizeof req, ",\"token\":") && put_json(req, &at, sizeof req, token);
    if (!fits || !put_text(req, &at, sizeof req, "}\n")) {
        fprintf(stderr, "xdg-open: that link is too long\n");
        return 1;
    }
    for (size_t sent = 0; sent < at;) {
        const ssize_t w = write(fd, req + sent, at - sent);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) {
            fprintf(stderr, "xdg-open: the box's door for web links didn't answer\n");
            return 4;
        }
        sent += (size_t)w;
    }
    shutdown(fd, SHUT_WR);

    char reply[4096];
    size_t n = 0;
    while (n + 1 < sizeof reply) {
        const ssize_t r = read(fd, reply + n, sizeof reply - 1 - n);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        n += (size_t)r;
        if (memchr(reply, '\n', n)) break;
    }
    reply[n] = 0;
    close(fd);
    const char *c = strstr(reply, "\"code\":");
    if (!c) {
        fprintf(stderr, "xdg-open: the box's door for web links didn't answer\n");
        return 4;
    }
    const int code = atoi(c + 7);
    if (code != 0) show_error(reply);
    return code == 0 ? 0 : code == 1 || code == 3 ? code : 4;
}
