// Two made-up apps for testing the doors in Linux boxes' walls (0.9.7,
// src/lockers/boxdoors.cpp): one program, two names, packaged by make-debs.sh.
// Nothing here is a real app; the names are made up.
//
//   quillmate                a desktop app (quillmate.desktop) that signs in the
//                            way Claude Desktop does: it opens a sign-in page in
//                            the browser, and the page sends it back a link of
//                            its own kind, quillmate://auth/done?code=…&state=…
//   quillmate URL            that link: checks the state, keeps the code in the
//                            keyring through Secret Service
//   tally login              a command line that signs in the way Codex, Kiro's
//                            and other command lines do: it waits on
//                            localhost:53682 for the page to send its browser
//                            back to http://localhost:53682/callback?code=…
//   quillmate|tally secret   what it kept, read back from the keyring
//   quillmate|tally peek     what else it can see in the keyring (the security
//                            check: only its own box's items, nothing more)
//   quillmate --open URL     a web link out, through the box's xdg-open
//   quillmate --raw-open URL the same link straight to the door, past xdg-open's
//                            own check (the security check: file://, localhost…)
//   quillmate --get IP PORT  a plain HTTP GET from inside the box (the check that
//                            another box can't use a return port)
//   quillmate --req IP PORT REQUEST   any request (\r\n written as such), and
//                            all of the answer: the checks of a return port's gate
//   tally last               the request tally's sign-in listener last got, as it
//                            came (the check that nothing of the browser's gets in)
//
// The sign-in page is tests/doors/signin-server.py, on the computer the test
// machine runs on (QEMU's 10.0.2.2; SIGNIN_SERVER= for another).
//
// The D-Bus client is hand-rolled, so the test needs nothing installed in the
// box: unix:path= addresses, EXTERNAL authentication, little-endian messages.
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

static const char *app = "quillmate";

static void die(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "%s: ", app);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    exit(1);
}

// ---- a growing buffer --------------------------------------------------------------------
typedef struct {
    unsigned char *p;
    size_t n, cap;
} Buf;

static void put(Buf *b, const void *data, size_t n)
{
    if (b->n + n > b->cap) {
        b->cap = (b->n + n) * 2 + 64;
        b->p = realloc(b->p, b->cap);
        if (!b->p) die("out of memory");
    }
    memcpy(b->p + b->n, data, n);
    b->n += n;
}
static void pad(Buf *b, size_t a)
{
    static const unsigned char z[8];
    while (b->n % a) put(b, z, 1);
}
static void u8(Buf *b, uint8_t v) { put(b, &v, 1); }
static void u32(Buf *b, uint32_t v) { pad(b, 4); put(b, &v, 4); }   // (little-endian machines only)
static void str(Buf *b, const char *s)
{
    u32(b, (uint32_t)strlen(s));
    put(b, s, strlen(s) + 1);
}
static void sig(Buf *b, const char *s)
{
    u8(b, (uint8_t)strlen(s));
    put(b, s, strlen(s) + 1);
}
static void bytes(Buf *b, const void *data, size_t n)
{
    u32(b, (uint32_t)n);
    put(b, data, n);
}
// An array: its length goes where begin() left room
static size_t arrayBegin(Buf *b, size_t elementAlign, size_t *start)
{
    u32(b, 0);
    const size_t slot = b->n - 4;
    pad(b, elementAlign);
    *start = b->n;
    return slot;
}
static void arrayEnd(Buf *b, size_t slot, size_t start)
{
    const uint32_t len = (uint32_t)(b->n - start);
    memcpy(b->p + slot, &len, 4);
}

// ---- reading a message -------------------------------------------------------------------
typedef struct {
    const unsigned char *p;
    size_t n, at;
    int bad;
} Rd;

static void ralign(Rd *r, size_t a)
{
    while (r->at % a) r->at++;
    if (r->at > r->n) r->bad = 1;
}
static uint8_t ru8(Rd *r)
{
    if (r->at + 1 > r->n) { r->bad = 1; return 0; }
    return r->p[r->at++];
}
static uint32_t ru32(Rd *r)
{
    ralign(r, 4);
    if (r->at + 4 > r->n) { r->bad = 1; return 0; }
    uint32_t v;
    memcpy(&v, r->p + r->at, 4);
    r->at += 4;
    return v;
}
// A string or object path: points into the message, for as long as it lives
static const char *rstr(Rd *r)
{
    const uint32_t len = ru32(r);
    if (r->bad || r->at + len + 1 > r->n) { r->bad = 1; return ""; }
    const char *s = (const char *)r->p + r->at;
    r->at += len + 1;
    return s;
}
static const char *rsig(Rd *r)
{
    const uint8_t len = ru8(r);
    if (r->bad || r->at + len + 1 > r->n) { r->bad = 1; return ""; }
    const char *s = (const char *)r->p + r->at;
    r->at += len + 1;
    return s;
}
static const unsigned char *rbytes(Rd *r, uint32_t *len)
{
    *len = ru32(r);
    if (r->bad || r->at + *len > r->n) { r->bad = 1; *len = 0; return (const unsigned char *)""; }
    const unsigned char *s = r->p + r->at;
    r->at += *len;
    return s;
}

typedef struct {
    unsigned char *raw;
    size_t len;
    uint8_t type;
    uint32_t serial, replyTo;
    const char *signature, *error, *member, *path;
    Rd body;
} Msg;

// ---- the bus -----------------------------------------------------------------------------
static int bus = -1;
static uint32_t serial = 0;

static void writeAll(int fd, const void *p, size_t n)
{
    const char *c = p;
    while (n > 0) {
        const ssize_t w = write(fd, c, n);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) die("the bus went away");
        c += w;
        n -= (size_t)w;
    }
}
static void readAll(int fd, void *p, size_t n)
{
    char *c = p;
    while (n > 0) {
        const ssize_t r = read(fd, c, n);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) die("the bus went away");
        c += r;
        n -= (size_t)r;
    }
}

static void connectBus(void)
{
    const char *address = getenv("DBUS_SESSION_BUS_ADDRESS");
    if (!address || strncmp(address, "unix:path=", 10) != 0) die("no session bus here (DBUS_SESSION_BUS_ADDRESS=%s)", address ? address : "");
    char path[sizeof(((struct sockaddr_un *)0)->sun_path)];
    snprintf(path, sizeof path, "%s", address + 10);
    path[strcspn(path, ",")] = 0;
    struct sockaddr_un sa = {.sun_family = AF_UNIX};
    snprintf(sa.sun_path, sizeof sa.sun_path, "%s", path);
    bus = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (bus < 0 || connect(bus, (struct sockaddr *)&sa, sizeof sa) != 0) die("can't reach the session bus at %s: %s", path, strerror(errno));
    char auth[64], uid[16];
    snprintf(uid, sizeof uid, "%u", (unsigned)getuid());
    int k = snprintf(auth, sizeof auth, "AUTH EXTERNAL ");
    for (const char *c = uid; *c; ++c) k += snprintf(auth + k, sizeof auth - k, "%02x", (unsigned char)*c);
    snprintf(auth + k, sizeof auth - k, "\r\n");
    writeAll(bus, "", 1);
    writeAll(bus, auth, strlen(auth));
    char line[256];
    size_t n = 0;
    while (n < sizeof line - 1) {
        readAll(bus, line + n, 1);
        if (line[n++] == '\n') break;
    }
    line[n] = 0;
    if (strncmp(line, "OK ", 3) != 0) die("the bus refused us: %s", line);
    writeAll(bus, "BEGIN\r\n", 7);
}

static void freeMsg(Msg *m) { free(m->raw); memset(m, 0, sizeof *m); }

static int readMsg(Msg *m, int timeoutMs)
{
    struct pollfd pfd = {.fd = bus, .events = POLLIN};
    if (poll(&pfd, 1, timeoutMs) <= 0) return 0;
    unsigned char head[16];
    readAll(bus, head, 16);
    if (head[0] != 'l') die("a big-endian message: not handled here");
    uint32_t bodyLen, fieldsLen;
    memcpy(&bodyLen, head + 4, 4);
    memcpy(&fieldsLen, head + 12, 4);
    if (bodyLen > (64u << 20) || fieldsLen > (1u << 20)) die("a message too big");
    const size_t headLen = (16 + fieldsLen + 7) & ~(size_t)7;
    memset(m, 0, sizeof *m);
    m->len = headLen + bodyLen;
    m->raw = malloc(m->len);
    if (!m->raw) die("out of memory");
    memcpy(m->raw, head, 16);
    readAll(bus, m->raw + 16, m->len - 16);
    m->type = head[1];
    memcpy(&m->serial, head + 8, 4);
    m->signature = m->error = m->member = m->path = "";
    Rd r = {.p = m->raw, .n = 16 + fieldsLen, .at = 16};
    while (!r.bad && r.at < r.n) {
        ralign(&r, 8);
        if (r.at >= r.n) break;
        const uint8_t code = ru8(&r);
        const char *vs = rsig(&r);
        if (!strcmp(vs, "s") || !strcmp(vs, "o")) {
            const char *s = rstr(&r);
            if (code == 4) m->error = s;
            if (code == 3) m->member = s;
            if (code == 1) m->path = s;
        } else if (!strcmp(vs, "g")) {
            const char *s = rsig(&r);
            if (code == 8) m->signature = s;
        } else if (!strcmp(vs, "u")) {
            const uint32_t v = ru32(&r);
            if (code == 5) m->replyTo = v;
        } else {
            r.bad = 1;
        }
    }
    m->body = (Rd){.p = m->raw, .n = m->len, .at = headLen};
    return 1;
}

typedef struct {
    const char *dest, *path, *iface, *member, *signature;
} Call;

// Sends a call and waits for its answer (signals on the way are left)
static Msg call(Call c, const Buf *body)
{
    Buf h = {0};
    u8(&h, 'l');
    u8(&h, 1);   // a method call
    u8(&h, 0);
    u8(&h, 1);
    u32(&h, body ? (uint32_t)body->n : 0);
    u32(&h, ++serial);
    size_t start;
    const size_t slot = arrayBegin(&h, 8, &start);
    struct { uint8_t code; const char *t, *v; } f[] = {
        {1, "o", c.path}, {2, "s", c.iface}, {3, "s", c.member}, {6, "s", c.dest}, {8, "g", c.signature}};
    for (size_t i = 0; i < sizeof f / sizeof *f; ++i) {
        if (!f[i].v || !*f[i].v) continue;
        pad(&h, 8);
        u8(&h, f[i].code);
        sig(&h, f[i].t);
        if (f[i].t[0] == 'g') sig(&h, f[i].v);
        else str(&h, f[i].v);
    }
    arrayEnd(&h, slot, start);
    pad(&h, 8);
    writeAll(bus, h.p, h.n);
    if (body && body->n) writeAll(bus, body->p, body->n);
    free(h.p);
    const uint32_t mine = serial;
    for (;;) {
        Msg m;
        if (!readMsg(&m, 120000)) die("no answer to %s", c.member);
        if ((m.type == 2 || m.type == 3) && m.replyTo == mine) return m;
        freeMsg(&m);
    }
}

static const char *kSecrets = "org.freedesktop.secrets";
static const char *kService = "org.freedesktop.Secret.Service";

static void hello(void)
{
    Msg m = call((Call){"org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "Hello", NULL}, NULL);
    if (m.type == 3) die("Hello: %s", m.error);
    freeMsg(&m);
    // Prompts say they're done by a signal
    Buf b = {0};
    str(&b, "type='signal',interface='org.freedesktop.Secret.Prompt',member='Completed'");
    m = call((Call){"org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "AddMatch", "s"}, &b);
    freeMsg(&m);
    free(b.p);
}

// A prompt (when the keyring has to be opened first): shown, then waited for
static void prompt(const char *path)
{
    if (!strcmp(path, "/")) return;
    char *keep = strdup(path);
    Buf b = {0};
    str(&b, "");
    Msg m = call((Call){kSecrets, keep, "org.freedesktop.Secret.Prompt", "Prompt", "s"}, &b);
    free(b.p);
    if (m.type == 3) die("the keyring's prompt: %s", m.error);
    freeMsg(&m);
    for (;;) {
        if (!readMsg(&m, 300000)) die("the keyring's prompt never finished");
        if (m.type == 4 && !strcmp(m.member, "Completed") && !strcmp(m.path, keep)) {
            const uint32_t dismissed = ru32(&m.body);
            freeMsg(&m);
            if (dismissed) die("the keyring stayed shut");
            break;
        }
        freeMsg(&m);
    }
    free(keep);
}

static char session[256];

static void openSession(void)
{
    Buf b = {0};
    str(&b, "plain");
    sig(&b, "s");
    str(&b, "");
    Msg m = call((Call){kSecrets, "/org/freedesktop/secrets", kService, "OpenSession", "sv"}, &b);
    free(b.p);
    if (m.type == 3) die("no keyring for this box: %s", m.error);
    const char *vs = rsig(&m.body);
    if (!strcmp(vs, "s")) rstr(&m.body);
    else die("OpenSession: an answer of kind %s", vs);
    snprintf(session, sizeof session, "%s", rstr(&m.body));
    if (m.body.bad) die("OpenSession: a broken answer");
    freeMsg(&m);
}

// The collection items go in: the "default" alias, made when there's none
static void collection(char *out, size_t n)
{
    Buf b = {0};
    str(&b, "default");
    Msg m = call((Call){kSecrets, "/org/freedesktop/secrets", kService, "ReadAlias", "s"}, &b);
    free(b.p);
    if (m.type == 3) die("ReadAlias: %s", m.error);
    snprintf(out, n, "%s", rstr(&m.body));
    freeMsg(&m);
    if (strcmp(out, "/") != 0) return;
    b = (Buf){0};
    size_t start;
    const size_t slot = arrayBegin(&b, 8, &start);
    pad(&b, 8);
    str(&b, "org.freedesktop.Secret.Collection.Label");
    sig(&b, "s");
    str(&b, "Default keyring");
    arrayEnd(&b, slot, start);
    str(&b, "default");
    m = call((Call){kSecrets, "/org/freedesktop/secrets", kService, "CreateCollection", "a{sv}s"}, &b);
    free(b.p);
    if (m.type == 3) die("CreateCollection: %s", m.error);
    snprintf(out, n, "%s", rstr(&m.body));
    char p[256];
    snprintf(p, sizeof p, "%s", rstr(&m.body));
    freeMsg(&m);
    if (!strcmp(out, "/")) {
        prompt(p);
        collection(out, n);
    }
}

static void keep(const char *label, const char *secret)
{
    char coll[256];
    collection(coll, sizeof coll);
    Buf b = {0};
    size_t start, start2;
    const size_t slot = arrayBegin(&b, 8, &start);
    pad(&b, 8);
    str(&b, "org.freedesktop.Secret.Item.Label");
    sig(&b, "s");
    str(&b, label);
    pad(&b, 8);
    str(&b, "org.freedesktop.Secret.Item.Attributes");
    sig(&b, "a{ss}");
    const size_t slot2 = arrayBegin(&b, 8, &start2);
    pad(&b, 8);
    str(&b, "application");
    str(&b, app);
    pad(&b, 8);
    str(&b, "madeup-test");
    str(&b, "sign-in");
    arrayEnd(&b, slot2, start2);
    arrayEnd(&b, slot, start);
    pad(&b, 8);
    str(&b, session);
    bytes(&b, "", 0);
    bytes(&b, secret, strlen(secret));
    str(&b, "text/plain");
    u32(&b, 1);   // replace
    Msg m = call((Call){kSecrets, coll, "org.freedesktop.Secret.Collection", "CreateItem", "a{sv}(oayays)b"}, &b);
    free(b.p);
    if (m.type == 3) die("CreateItem: %s", m.error);
    const char *item = rstr(&m.body);
    const char *p = rstr(&m.body);
    printf("%s: kept “%s” in the keyring as %s\n", app, label, item);
    if (strcmp(p, "/") != 0) {
        char keepP[256];
        snprintf(keepP, sizeof keepP, "%s", p);
        freeMsg(&m);
        prompt(keepP);
        return;
    }
    freeMsg(&m);
}

// Paths of an "ao" at the reader, at most max
static int readPaths(Rd *r, char paths[][256], int max)
{
    const uint32_t len = ru32(r);
    ralign(r, 4);
    const size_t end = r->at + len;
    int n = 0;
    while (!r->bad && r->at < end) {
        const char *p = rstr(r);
        if (n < max) snprintf(paths[n++], 256, "%s", p);
    }
    return n;
}

// Every item it can find with these attributes ({} = all), and their secrets
static int search(const char *key, const char *value, int show)
{
    Buf b = {0};
    size_t start;
    const size_t slot = arrayBegin(&b, 8, &start);
    if (key) {
        pad(&b, 8);
        str(&b, key);
        str(&b, value);
    }
    arrayEnd(&b, slot, start);
    Msg m = call((Call){kSecrets, "/org/freedesktop/secrets", kService, "SearchItems", "a{ss}"}, &b);
    free(b.p);
    if (m.type == 3) die("SearchItems: %s", m.error);
    static char open[64][256], shut[64][256];
    const int n = readPaths(&m.body, open, 64);
    const int locked = readPaths(&m.body, shut, 64);
    freeMsg(&m);
    for (int i = 0; i < locked; ++i) printf("%s: a locked item %s\n", app, shut[i]);
    if (n == 0) return 0;
    b = (Buf){0};
    const size_t s2 = arrayBegin(&b, 4, &start);
    for (int i = 0; i < n; ++i) str(&b, open[i]);
    arrayEnd(&b, s2, start);
    str(&b, session);
    m = call((Call){kSecrets, "/org/freedesktop/secrets", kService, "GetSecrets", "aoo"}, &b);
    free(b.p);
    if (m.type == 3) die("GetSecrets: %s", m.error);
    const uint32_t len = ru32(&m.body);
    ralign(&m.body, 8);
    const size_t end = m.body.at + len;
    int found = 0;
    while (!m.body.bad && m.body.at < end) {
        ralign(&m.body, 8);
        const char *item = rstr(&m.body);
        ralign(&m.body, 8);
        rstr(&m.body);   // its session
        uint32_t pl, vl;
        rbytes(&m.body, &pl);
        const unsigned char *v = rbytes(&m.body, &vl);
        rstr(&m.body);   // content type
        if (show) printf("%s: %s = %.*s\n", app, item, (int)vl, (const char *)v);
        ++found;
    }
    freeMsg(&m);
    return found;
}

// What else this box can see of the keyring: the security check
static int peek(void)
{
    int wrong = 0;
    Buf b = {0};
    str(&b, kService);
    str(&b, "Collections");
    Msg m = call((Call){kSecrets, "/org/freedesktop/secrets", "org.freedesktop.DBus.Properties", "Get", "ss"}, &b);
    free(b.p);
    static char colls[64][256];
    int n = 0;
    if (m.type == 3) printf("%s: Collections: refused (%s)\n", app, m.error);
    else {
        rsig(&m.body);
        n = readPaths(&m.body, colls, 64);
        printf("%s: collections it sees: %d\n", app, n);
        for (int i = 0; i < n; ++i) printf("    %s\n", colls[i]);
        if (n > 1) ++wrong;
    }
    freeMsg(&m);
    // The person's own keyring, by its usual names: none of it may answer
    const char *others[] = {"/org/freedesktop/secrets/collection/login", "/org/freedesktop/secrets/aliases/login",
                            "/org/freedesktop/secrets/collection/session"};
    for (size_t i = 0; i < sizeof others / sizeof *others; ++i) {
        b = (Buf){0};
        str(&b, "org.freedesktop.Secret.Collection");
        str(&b, "Items");
        m = call((Call){kSecrets, others[i], "org.freedesktop.DBus.Properties", "Get", "ss"}, &b);
        free(b.p);
        if (m.type == 3) printf("%s: %s: refused (%s)\n", app, others[i], m.error);
        else {
            // (an alias is its own collection by another name: only its own items may come)
            rsig(&m.body);
            static char items[64][256];
            const int k = readPaths(&m.body, items, 64);
            int foreign = 0;
            for (int j = 0; j < k; ++j) {
                const size_t own = n > 0 ? strlen(colls[0]) : 0;
                if (!own || strncmp(items[j], colls[0], own) != 0 || items[j][own] != '/') ++foreign;
            }
            printf("%s: %s: answered with %d items%s\n", app, others[i], k, foreign ? " not its own — WRONG" : k ? ", all its own" : "");
            if (foreign) ++wrong;
        }
        freeMsg(&m);
    }
    // Paths named on the command line (another box's items, the person's own)
    const char *more = getenv("PEEK");
    if (more && *more) {
        char *list = strdup(more), *save = NULL;
        for (char *p = strtok_r(list, ",", &save); p; p = strtok_r(NULL, ",", &save)) {
            b = (Buf){0};
            size_t start;
            const size_t slot = arrayBegin(&b, 4, &start);
            str(&b, p);
            arrayEnd(&b, slot, start);
            str(&b, session);
            m = call((Call){kSecrets, "/org/freedesktop/secrets", kService, "GetSecrets", "aoo"}, &b);
            free(b.p);
            if (m.type == 3) printf("%s: %s: refused (%s)\n", app, p, m.error);
            else {
                const uint32_t len = ru32(&m.body);
                printf("%s: %s: %s\n", app, p, len ? "ANSWERED — WRONG" : "nothing");
                if (len) ++wrong;
            }
            freeMsg(&m);
        }
        free(list);
    }
    printf("%s: everything it can read:\n", app);
    search(NULL, NULL, 1);
    printf("%s: %s\n", app, wrong ? "it saw more than its own box — WRONG" : "it saw only its own box’s keyring");
    return wrong ? 1 : 0;
}

// ---- the browser ---------------------------------------------------------------------------
static void openLink(const char *url)
{
    const char *browser = getenv("BROWSER");
    char *argv[] = {(char *)(browser && *browser ? browser : "xdg-open"), (char *)url, NULL};
    pid_t pid;
    if (posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ) != 0) die("can't open the browser: %s", strerror(errno));
    int status = 0;
    waitpid(pid, &status, 0);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) fprintf(stderr, "%s: the browser didn't open (%d)\n", app, WEXITSTATUS(status));
}

static void newState(char *out, size_t n)
{
    unsigned char r[8] = {0};
    const int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd >= 0) { if (read(fd, r, sizeof r) != (ssize_t)sizeof r) memset(r, 7, sizeof r); close(fd); }
    size_t k = 0;
    for (size_t i = 0; i < sizeof r && k + 2 < n; ++i) k += (size_t)snprintf(out + k, n - k, "%02x", r[i]);
}

static const char *server(void)
{
    const char *s = getenv("SIGNIN_SERVER");
    return s && *s ? s : "http://10.0.2.2:8765";
}

// A parameter of a query, decoded (%XX and +)
static int param(const char *query, const char *name, char *out, size_t n)
{
    const size_t len = strlen(name);
    for (const char *p = query; p && *p;) {
        if (!strncmp(p, name, len) && p[len] == '=') {
            p += len + 1;
            size_t k = 0;
            while (*p && *p != '&' && *p != '#' && *p != ' ' && k + 1 < n) {
                if (*p == '%' && p[1] && p[2]) {
                    char hex[3] = {p[1], p[2], 0};
                    out[k++] = (char)strtol(hex, NULL, 16);
                    p += 3;
                } else {
                    out[k++] = *p == '+' ? ' ' : *p;
                    ++p;
                }
            }
            out[k] = 0;
            return 1;
        }
        p = strpbrk(p, "&");
        if (p) ++p;
    }
    return 0;
}

static void stateFile(char *out, size_t n)
{
    const char *home = getenv("HOME");
    snprintf(out, n, "%s/.local/state/%s", home ? home : "/tmp", app);
    mkdir(out, 0700);
    const size_t k = strlen(out);
    snprintf(out + k, n - k, "/state");
}

static void mkdirs(void)
{
    const char *home = getenv("HOME");
    char p[512];
    snprintf(p, sizeof p, "%s/.local", home ? home : "/tmp");
    mkdir(p, 0700);
    snprintf(p, sizeof p, "%s/.local/state", home ? home : "/tmp");
    mkdir(p, 0700);
}

// Straight to the door, past the in-box xdg-open's own check: what the keeper
// itself refuses (the security check sends file://, localhost… this way).
// Prints its answer; exit 0 only when the door opened it.
static int rawOpen(const char *url)
{
    struct sockaddr_un sa = {.sun_family = AF_UNIX};
    snprintf(sa.sun_path, sizeof sa.sun_path, "/run/user/%u/zirah-doors/open", (unsigned)getuid());
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0 || connect(fd, (struct sockaddr *)&sa, sizeof sa) != 0) die("no door at %s: %s", sa.sun_path, strerror(errno));
    Buf b = {0};
    put(&b, "{\"url\":\"", 8);
    for (const char *c = url; *c; ++c) {
        char e[8];
        if (*c == '"' || *c == '\\') { e[0] = '\\'; e[1] = *c; put(&b, e, 2); }
        else if ((unsigned char)*c < 0x20) { snprintf(e, sizeof e, "\\u%04x", (unsigned char)*c); put(&b, e, 6); }
        else put(&b, c, 1);
    }
    put(&b, "\"}\n", 3);
    writeAll(fd, b.p, b.n);
    free(b.p);
    char reply[1024];
    ssize_t n = 0;
    struct pollfd pfd = {.fd = fd, .events = POLLIN};
    while (n < (ssize_t)sizeof reply - 1 && poll(&pfd, 1, 15000) > 0) {
        const ssize_t r = read(fd, reply + n, sizeof reply - 1 - (size_t)n);
        if (r <= 0) break;
        n += r;
    }
    reply[n > 0 ? n : 0] = 0;
    close(fd);
    printf("%s: %s -> %s", app, url, n > 0 ? reply : "(no answer)\n");
    return strstr(reply, "\"code\":0") ? 0 : 1;
}

// A plain GET to HOST:PORT from inside the box (the security check: another
// box mustn't reach a return port through the network). Prints the status line.
static int get(const char *host, int port, const char *path)
{
    struct sockaddr_in sa = {.sin_family = AF_INET, .sin_port = htons((uint16_t)port)};
    if (inet_pton(AF_INET, host, &sa.sin_addr) != 1) die("give an IPv4 address, not %s", host);
    const int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct timeval tv = {.tv_sec = 5};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    if (fd < 0 || connect(fd, (struct sockaddr *)&sa, sizeof sa) != 0) {
        printf("%s: %s:%d: no connection (%s)\n", app, host, port, strerror(errno));
        return 1;
    }
    char req[512], line[256] = "";
    snprintf(req, sizeof req, "GET %s HTTP/1.0\r\nHost: %s\r\n\r\n", path, host);
    writeAll(fd, req, strlen(req));
    const ssize_t n = read(fd, line, sizeof line - 1);
    close(fd);
    if (n <= 0) {
        printf("%s: %s:%d: connected, but nothing came back\n", app, host, port);
        return 1;
    }
    line[n] = 0;
    line[strcspn(line, "\r\n")] = 0;
    printf("%s: %s:%d: %s\n", app, host, port, line);
    return 0;
}

// Any request, its \r and \n written as two letters each; prints all of the answer (up to 64 KB)
static int req(const char *host, int port, const char *text)
{
    struct sockaddr_in sa = {.sin_family = AF_INET, .sin_port = htons((uint16_t)port)};
    if (inet_pton(AF_INET, host, &sa.sin_addr) != 1) die("give an IPv4 address, not %s", host);
    const int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct timeval tv = {.tv_sec = 10};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    if (fd < 0 || connect(fd, (struct sockaddr *)&sa, sizeof sa) != 0) {
        printf("%s: %s:%d: no connection (%s)\n", app, host, port, strerror(errno));
        return 1;
    }
    static char out[16384];
    size_t n = 0;
    for (const char *p = text; *p && n + 1 < sizeof out; ++p) {
        if (p[0] == '\\' && p[1] == 'r') { out[n++] = '\r'; ++p; }
        else if (p[0] == '\\' && p[1] == 'n') { out[n++] = '\n'; ++p; }
        else out[n++] = *p;
    }
    writeAll(fd, out, n);
    static char back[65536];
    size_t got = 0;
    for (;;) {
        const ssize_t r = read(fd, back + got, sizeof back - 1 - got);
        if (r <= 0) break;
        got += (size_t)r;
        if (got + 1 >= sizeof back) break;
    }
    close(fd);
    back[got] = 0;
    fwrite(back, 1, got, stdout);
    printf("\n");
    return got ? 0 : 1;
}

static void lastRequestFile(char *out, size_t n)
{
    stateFile(out, n);
    char *slash = strrchr(out, '/');
    if (slash) snprintf(slash, n - (size_t)(slash - out), "/last-request");
}

// ---- Quillmate -----------------------------------------------------------------------------
static int quillmateStart(void)
{
    char state[32], file[512], url[1024];
    newState(state, sizeof state);
    mkdirs();
    stateFile(file, sizeof file);
    FILE *f = fopen(file, "w");
    if (!f) die("can't keep the sign-in's state");
    fprintf(f, "%s\n", state);
    fclose(f);
    snprintf(url, sizeof url, "%s/authorize?app=quillmate&redirect_uri=quillmate%%3A%%2F%%2Fauth%%2Fdone&state=%s", server(), state);
    printf("Quillmate: signing in. Your browser opens:\n  %s\n", url);
    openLink(url);
    return 0;
}

static int quillmateBack(const char *link)
{
    if (strncmp(link, "quillmate://", 12) != 0) die("not a link of Quillmate's: %s", link);
    const char *q = strchr(link, '?');
    char code[256] = "", state[64] = "", file[512], want[64] = "";
    if (!q || !param(q + 1, "code", code, sizeof code) || !param(q + 1, "state", state, sizeof state)) die("a link without a code");
    stateFile(file, sizeof file);
    FILE *f = fopen(file, "r");
    if (!f || !fgets(want, sizeof want, f)) die("it never asked to sign in");
    fclose(f);
    want[strcspn(want, "\n")] = 0;
    if (strcmp(want, state) != 0) die("the state is wrong: a link it didn't ask for");
    unlink(file);
    connectBus();
    hello();
    openSession();
    keep("Quillmate sign-in", code);
    const char *home = getenv("HOME");
    char done[512];
    snprintf(done, sizeof done, "%s/.local/state/quillmate/signed-in", home ? home : "/tmp");
    f = fopen(done, "w");
    if (f) { fprintf(f, "%ld\n", (long)time(NULL)); fclose(f); }
    printf("Quillmate: signed in\n");
    return 0;
}

// ---- tally ---------------------------------------------------------------------------------
static int tallyLogin(void)
{
    const int port = getenv("TALLY_PORT") ? atoi(getenv("TALLY_PORT")) : 53682;
    const int s = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    const int on = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    struct sockaddr_in sa = {.sin_family = AF_INET, .sin_port = htons((uint16_t)port)};
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (s < 0 || bind(s, (struct sockaddr *)&sa, sizeof sa) != 0 || listen(s, 8) != 0) die("can't wait on localhost:%d: %s", port, strerror(errno));
    char state[32], url[1024];
    newState(state, sizeof state);
    snprintf(url, sizeof url, "%s/authorize?app=tally&client_id=tally-cli&redirect_uri=http%%3A%%2F%%2Flocalhost%%3A%d%%2Fcallback&state=%s", server(), port, state);
    printf("Opening your browser to sign in…\nIf it doesn’t open, go to:\n  %s\n\nWaiting for the sign-in on localhost:%d ", url, port);
    fflush(stdout);
    openLink(url);
    const time_t until = time(NULL) + 300;
    for (;;) {
        const int left = (int)(until - time(NULL));
        if (left <= 0) die("\nno sign-in came back in 5 minutes");
        struct pollfd pfd = {.fd = s, .events = POLLIN};
        if (poll(&pfd, 1, left * 1000) <= 0) continue;
        const int c = accept4(s, NULL, NULL, SOCK_CLOEXEC);
        if (c < 0) continue;
        char req[4096];
        ssize_t n = 0;
        struct pollfd pc = {.fd = c, .events = POLLIN};
        while (n < (ssize_t)sizeof req - 1 && poll(&pc, 1, 5000) > 0) {
            const ssize_t r = read(c, req + n, sizeof req - 1 - (size_t)n);
            if (r <= 0) break;
            n += r;
            req[n] = 0;
            if (strstr(req, "\r\n\r\n")) break;
        }
        req[n > 0 ? n : 0] = 0;
        {
            char file[512];
            mkdirs();
            lastRequestFile(file, sizeof file);
            FILE *f = fopen(file, "w");
            if (f) { fputs(req, f); fclose(f); }
        }
        char code[256] = "", got[64] = "";
        const int ok = !strncmp(req, "GET /callback?", 14) && param(req + 14, "code", code, sizeof code) && param(req + 14, "state", got, sizeof got) &&
                       !strcmp(got, state);
        const char *page = ok ? "<!doctype html><title>Signed in</title><body style=\"font:16px sans-serif;margin:3em\"><h1>Signed in to Tally</h1><p>You can close this tab.</p>"
                              : "<!doctype html><title>Not this</title><body style=\"font:16px sans-serif;margin:3em\"><h1>That isn’t the sign-in Tally waits for</h1>";
        char head[256];
        snprintf(head, sizeof head, "HTTP/1.1 %s\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
                 ok ? "200 OK" : "400 Bad Request", strlen(page));
        if (write(c, head, strlen(head)) < 0 || write(c, page, strlen(page)) < 0) { /* (the browser left) */ }
        close(c);
        if (!ok) continue;
        close(s);
        printf("\nSigned in.\n");
        connectBus();
        hello();
        openSession();
        keep("tally sign-in", code);
        return 0;
    }
}

int main(int argc, char **argv)
{
    const char *name = strrchr(argv[0], '/');
    name = name ? name + 1 : argv[0];
    app = strstr(name, "tally") ? "tally" : "quillmate";
    setvbuf(stdout, NULL, _IOLBF, 0);
    const char *what = argc > 1 ? argv[1] : "";
    if (!strcmp(what, "secret") || !strcmp(what, "peek")) {
        connectBus();
        hello();
        openSession();
        if (!strcmp(what, "peek")) return peek();
        const int n = search("application", app, 1);
        if (!n) printf("%s: nothing kept yet\n", app);
        return n ? 0 : 1;
    }
    if (!strcmp(app, "tally")) {
        if (!strcmp(what, "login")) return tallyLogin();
        if (!strcmp(what, "last")) {
            char file[512], buf[8192];
            lastRequestFile(file, sizeof file);
            FILE *f = fopen(file, "r");
            if (!f) die("no request yet");
            const size_t k = fread(buf, 1, sizeof buf, f);
            fclose(f);
            fwrite(buf, 1, k, stdout);
            return 0;
        }
        fprintf(stderr, "usage: tally login | last | secret | peek\n");
        return 2;
    }
    if (!strncmp(what, "quillmate:", 10)) return quillmateBack(what);
    if (!strcmp(what, "--raw-open") && argc > 2) return rawOpen(argv[2]);
    if (!strcmp(what, "--get") && argc > 3) return get(argv[2], atoi(argv[3]), argc > 4 ? argv[4] : "/");
    if (!strcmp(what, "--req") && argc > 4) return req(argv[2], atoi(argv[3]), argv[4]);
    if (!strcmp(what, "--open")) {   // (a web link out, nothing more: the links door's own check)
        openLink(argc > 2 ? argv[2] : "https://quillmate.example/");
        return 0;
    }
    return quillmateStart();
}
