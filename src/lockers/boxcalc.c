/*
 * The Calculator inside a Linux box (Lockers, 0.9.8: "Calculator for AI
 * tools"). zirah-box-doors puts this program into every running box, read
 * only, twice:
 *
 *   /usr/local/bin/zirah-calculator-mcp   the MCP server AI apps in the box are
 *                                          set up to start: it passes their
 *                                          messages through the box's door, the
 *                                          socket /run/user/UID/zirah-doors/calculator,
 *                                          to a Calculator outside the box
 *                                          (zirah-calculator --mcp, walled off:
 *                                          no network, no files), and its
 *                                          answers back, as they are
 *   /usr/local/bin/zirah-calculator       the same for a command line:
 *                                          --eval "LINE"… and --solve "EQUATION"
 *                                          (--degrees), printed as on the
 *                                          computer itself
 *
 * Built static: boxes have any Linux, with any C library.
 */
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#define MAX_LINE (4 * 1024 * 1024)
#define MAX_ARGS_TEXT (256 * 1024)

static const char *shut =
    "the Calculator's door in this box's walls is shut, so the Calculator can't be reached. "
    "It opens on the box's page in Lockers (Doors in its walls); the box may need starting again.";

static int door(void)
{
    struct sockaddr_un sa;
    memset(&sa, 0, sizeof sa);
    sa.sun_family = AF_UNIX;
    snprintf(sa.sun_path, sizeof sa.sun_path, "/run/user/%u/zirah-doors/calculator", (unsigned)getuid());
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    if (connect(fd, (struct sockaddr *)&sa, sizeof sa) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int write_all(int fd, const char *p, size_t n)
{
    while (n > 0) {
        const ssize_t w = write(fd, p, n);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return 0;
        p += w;
        n -= (size_t)w;
    }
    return 1;
}

/* ---- the MCP server: messages through, both ways, as they are ---- */
static int relay(void)
{
    const int fd = door();
    if (fd < 0) {
        fprintf(stderr, "zirah-calculator-mcp: %s\n", shut);
        return 1;
    }
    signal(SIGPIPE, SIG_IGN);
    static char buf[65536];
    int inOpen = 1;
    for (;;) {
        struct pollfd p[2] = {{fd, POLLIN, 0}, {0, POLLIN, 0}};
        const int n = poll(p, inOpen ? 2 : 1, -1);
        if (n < 0) {
            if (errno == EINTR) continue;
            return 1;
        }
        if (p[0].revents) {
            const ssize_t r = read(fd, buf, sizeof buf);
            if (r < 0 && errno == EINTR) continue;
            if (r <= 0) return 0;                 /* the Calculator ended */
            if (!write_all(1, buf, (size_t)r)) return 0;   /* the app went */
        }
        if (inOpen && p[1].revents) {
            const ssize_t r = read(0, buf, sizeof buf);
            if (r < 0 && errno == EINTR) continue;
            if (r <= 0) {
                /* The app is done asking: the Calculator finishes its answers, then ends */
                inOpen = 0;
                shutdown(fd, SHUT_WR);
                continue;
            }
            if (!write_all(fd, buf, (size_t)r)) return 1;
        }
    }
}

/* ---- the command line ---- */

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

/* JSON's string, quoted */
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

static void put_utf8(char *out, size_t *n, size_t cap, unsigned v)
{
    if (*n + 4 >= cap) return;
    if (v < 0x80) out[(*n)++] = (char)v;
    else if (v < 0x800) {
        out[(*n)++] = (char)(0xC0 | (v >> 6));
        out[(*n)++] = (char)(0x80 | (v & 0x3F));
    } else if (v < 0x10000) {
        out[(*n)++] = (char)(0xE0 | (v >> 12));
        out[(*n)++] = (char)(0x80 | ((v >> 6) & 0x3F));
        out[(*n)++] = (char)(0x80 | (v & 0x3F));
    } else {
        out[(*n)++] = (char)(0xF0 | (v >> 18));
        out[(*n)++] = (char)(0x80 | ((v >> 12) & 0x3F));
        out[(*n)++] = (char)(0x80 | ((v >> 6) & 0x3F));
        out[(*n)++] = (char)(0x80 | (v & 0x3F));
    }
}

/* Four hex digits at s */
static int hex4(const char *s, unsigned *v)
{
    *v = 0;
    for (int i = 0; i < 4; ++i) {
        const char c = s[i];
        const unsigned d = c >= '0' && c <= '9' ? (unsigned)(c - '0')
                           : c >= 'a' && c <= 'f' ? (unsigned)(c - 'a' + 10)
                           : c >= 'A' && c <= 'F' ? (unsigned)(c - 'A' + 10) : 16u;
        if (d > 15) return 0;
        *v = *v * 16 + d;
    }
    return 1;
}

/* The JSON string that starts just after the quote at s, unquoted into out; control characters but
   new lines left out (it goes to a terminal). Returns where it ends (its closing quote), or NULL. */
static const char *unquote(const char *s, char *out, size_t cap)
{
    size_t n = 0;
    for (; *s && *s != '"'; ++s) {
        if (n + 5 >= cap) {
            /* (too long to show: the rest is skipped, to find where it ends) */
            if (*s == '\\' && s[1]) ++s;
            continue;
        }
        if (*s != '\\') {
            if ((unsigned char)*s >= 0x20) out[n++] = *s;
            continue;
        }
        ++s;
        if (!*s) break;
        switch (*s) {
        case 'n': out[n++] = '\n'; break;
        case 't': out[n++] = ' '; break;
        case 'r': case 'b': case 'f': break;
        case 'u': {
            unsigned v = 0;
            if (!hex4(s + 1, &v)) break;
            s += 4;
            if (v >= 0xD800 && v < 0xDC00 && s[1] == '\\' && s[2] == 'u') {
                unsigned lo = 0;
                if (hex4(s + 3, &lo) && lo >= 0xDC00 && lo < 0xE000) {
                    v = 0x10000 + ((v - 0xD800) << 10) + (lo - 0xDC00);
                    s += 6;
                }
            }
            if (v >= 0x20 && !(v >= 0xD800 && v < 0xE000)) put_utf8(out, &n, cap, v);
            break;
        }
        default: out[n++] = *s; break;
        }
    }
    out[n] = 0;
    return *s == '"' ? s : NULL;
}

static int ask(const char *tool, int argc, char **argv, int degrees)
{
    static char req[MAX_ARGS_TEXT * 6 + 4096];
    size_t at = 0;
    int fits = put_text(req, &at, sizeof req,
                        "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\","
                        "\"capabilities\":{},\"clientInfo\":{\"name\":\"zirah-calculator (box)\",\"version\":\"0.9.8\"}}}\n"
                        "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n"
                        "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":");
    fits = fits && put_json(req, &at, sizeof req, tool) && put_text(req, &at, sizeof req, ",\"arguments\":{");
    if (strcmp(tool, "solve") == 0) {
        /* The equation: the words after --solve, as one */
        static char eq[MAX_ARGS_TEXT];
        size_t e = 0;
        eq[0] = 0;
        for (int i = 0; i < argc && fits; ++i) {
            if (e && !put_text(eq, &e, sizeof eq, " ")) fits = 0;
            if (!put_text(eq, &e, sizeof eq, argv[i])) fits = 0;
        }
        eq[e < sizeof eq ? e : sizeof eq - 1] = 0;
        fits = fits && put_text(req, &at, sizeof req, "\"equation\":") && put_json(req, &at, sizeof req, eq);
    } else {
        fits = fits && put_text(req, &at, sizeof req, "\"expressions\":[");
        for (int i = 0; i < argc && fits; ++i)
            fits = (i == 0 || put_text(req, &at, sizeof req, ",")) && put_json(req, &at, sizeof req, argv[i]);
        fits = fits && put_text(req, &at, sizeof req, "]");
    }
    fits = fits && put_text(req, &at, sizeof req, degrees ? ",\"degrees\":true}}}\n" : "}}}\n");
    if (!fits) {
        fprintf(stderr, "zirah-calculator: that's more than the Calculator takes at once\n");
        return 1;
    }
    const int fd = door();
    if (fd < 0) {
        fprintf(stderr, "zirah-calculator: %s\n", shut);
        return 1;
    }
    signal(SIGPIPE, SIG_IGN);
    alarm(30);
    /* (a door that says no answers at once and closes: what it said is read all the same) */
    const int sent = write_all(fd, req, at);
    shutdown(fd, SHUT_WR);

    /* Its answers, a line each (JSON with its names in order: error, id, jsonrpc, result); the one
       for id 2 is the answer, or the door's no (id null) */
    char *line = malloc(MAX_LINE + 1);
    if (!line) return 1;
    size_t n = 0;
    for (;;) {
        char *nl = memchr(line, '\n', n);
        if (nl) {
            *nl = 0;
            if (strncmp(line, "{\"id\":2,", 8) == 0 || strncmp(line, "{\"error\":{", 10) == 0) break;
            const size_t rest = n - (size_t)(nl + 1 - line);
            memmove(line, nl + 1, rest);
            n = rest;
            continue;
        }
        if (n >= MAX_LINE) {
            fprintf(stderr, "zirah-calculator: the Calculator's answer was too long\n");
            return 1;
        }
        const ssize_t r = read(fd, line + n, MAX_LINE - n);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) {
            fprintf(stderr, sent ? "zirah-calculator: the Calculator stopped without an answer\n" : "zirah-calculator: the Calculator didn't answer\n");
            return 1;
        }
        n += (size_t)r;
    }
    close(fd);
    static char text[MAX_LINE];
    if (strncmp(line, "{\"error\":{", 10) == 0) {
        /* {"error":{"code":N,"message":"…"},… */
        const char *m = strchr(line + 10, ',');
        if (m && strncmp(m, ",\"message\":\"", 12) == 0 && unquote(m + 12, text, sizeof text)) fprintf(stderr, "zirah-calculator: %s\n", text);
        else fprintf(stderr, "zirah-calculator: the Calculator couldn't do that\n");
        return 2;
    }
    /* {"id":2,"jsonrpc":"2.0","result":{"content":[{"text":"…","type":"text"}],"isError":B,… */
    static const char head[] = "{\"id\":2,\"jsonrpc\":\"2.0\",\"result\":{\"content\":[{\"text\":\"";
    const char *end = strncmp(line, head, sizeof head - 1) == 0 ? unquote(line + sizeof head - 1, text, sizeof text) : NULL;
    if (!end) {
        fprintf(stderr, "zirah-calculator: the Calculator's answer couldn't be read\n");
        return 1;
    }
    puts(text);
    const char *after = strstr(end, "}],\"isError\":");
    return after && strncmp(after + 14, "true", 4) == 0 ? 2 : 0;
}

int main(int argc, char **argv)
{
    const char *me = strrchr(argv[0], '/');
    me = me ? me + 1 : argv[0];
    if (strcmp(me, "zirah-calculator-mcp") == 0 || (argc == 2 && strcmp(argv[1], "--mcp") == 0)) return relay();
    int degrees = 0;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--degrees") == 0) {
            degrees = 1;
            continue;
        }
        if (strcmp(argv[i], "--eval") == 0) {
            int k = 0;
            char **rest = argv + i + 1;
            for (int j = i + 1; j < argc; ++j)
                if (strcmp(argv[j], "--degrees") == 0) degrees = 1;
                else rest[k++] = argv[j];
            if (k == 0) break;
            return ask("calculate", k, rest, degrees);
        }
        if (strcmp(argv[i], "--solve") == 0) {
            int k = 0;
            char **rest = argv + i + 1;
            for (int j = i + 1; j < argc; ++j)
                if (strcmp(argv[j], "--degrees") == 0) degrees = 1;
                else rest[k++] = argv[j];
            if (k == 0) break;
            return ask("solve", k, rest, degrees);
        }
    }
    fprintf(stderr,
            "Zirah's Calculator, through this box's door:\n"
            "  zirah-calculator --eval \"240 + 15%%\" \"f(x) = x^2\" \"f(3)\"   each line's answer\n"
            "  zirah-calculator --solve \"x^2 - 5x + 6 = 0\"               an equation, with its steps\n"
            "  zirah-calculator --degrees --eval \"sin(30)\"                angles in degrees\n"
            "  zirah-calculator-mcp                                       the MCP server for AI apps\n");
    return 1;
}
