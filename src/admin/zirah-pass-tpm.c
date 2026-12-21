/* zirah-pass-tpm: Zirah's firmware pass on the disk (see firmware-pass-tpm.h).
 *
 *   zirah-pass-tpm make DEVICE --unlock-key-file FILE
 *       Run by zirah-disk-helper firmware-pass before a firmware restart: a
 *       random key in a new LUKS2 key slot, sealed in the chip under the
 *       pass's policy, its counter moved on, a "zirah-firmware-pass" token
 *       with the sealed key. The PIN (Strict) comes as the credential
 *       "pass-pin" ($CREDENTIALS_DIRECTORY), or as stdin's first line; none
 *       without one. Undone completely if anything fails.
 *   zirah-pass-tpm unlock DEVICE KEYFILE
 *       Run by the initrd's zirah-unlock before systemd-cryptsetup: unseals
 *       the key (asking for the PIN at Strict) and writes it to KEYFILE, which
 *       must be in /run (tmpfs); prints the key slot it opens. Fails closed:
 *       any refusal leaves no file, and the disk asks for its recovery key.
 *   zirah-pass-tpm end [DEVICE]
 *       The pass's end (the initrd's zirah-pass-end, and Zirah at start-up
 *       for anything left): the counter is moved on and deleted, so no copy of
 *       the pass opens anything again, then its key slots and tokens go.
 *   zirah-pass-tpm digest DEVICE
 *       For the tests: the pass's policy digest as stored, as computed again,
 *       and as the chip reaches it now.
 *
 * Options: --tcti NAME:CONFIG (tests: swtpm:host=127.0.0.1,port=2321),
 * --pcr-key PEM, --pcr-sig JSON, --pin-stdin (tests: PINs on stdin instead
 * of systemd-ask-password).
 *
 * Exit codes: 0 done; 1 refused or nothing to do (no pass, the pass ended,
 * not this start); 2 an error; 3 the PIN wasn't right; 4 the chip is locked
 * out after too many wrong PINs. */
#define _GNU_SOURCE
#include "firmware-pass-tpm.h"

#include <ctype.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define TOKEN_TYPE "zirah-firmware-pass"
#define MAX_SIGS 16

static const char *g_tcti, *g_pcr_key, *g_pcr_sig, *g_unlock_key;
static int g_pin_stdin;

static void say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fputs("zirah-pass-tpm: ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}

static int exit_code(int fp)
{
    switch (fp) {
    case FP_OK: return 0;
    case FP_REFUSED: return 1;
    case FP_BADPIN: return 3;
    case FP_LOCKOUT: return 4;
    default: return 2;
    }
}

/* ---- text: hex, base64, a small JSON reader --------------------------------------- */

static void hex(const uint8_t *b, size_t n, char *out)
{
    static const char d[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) { out[2 * i] = d[b[i] >> 4]; out[2 * i + 1] = d[b[i] & 15]; }
    out[2 * n] = 0;
}

static int unhex(const char *s, size_t n, uint8_t *out, size_t cap, size_t *len)
{
    if (n % 2 || n / 2 > cap) return -1;
    for (size_t i = 0; i < n; i += 2) {
        int v = 0;
        for (int k = 0; k < 2; k++) {
            const char c = s[i + k];
            const int x = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                        : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (x < 0) return -1;
            v = v * 16 + x;
        }
        out[i / 2] = (uint8_t)v;
    }
    *len = n / 2;
    return 0;
}

static const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static size_t b64enc(const uint8_t *b, size_t n, char *out)
{
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        const uint32_t v = (uint32_t)b[i] << 16 | (i + 1 < n ? (uint32_t)b[i + 1] << 8 : 0) | (i + 2 < n ? b[i + 2] : 0);
        out[o++] = kB64[v >> 18 & 63];
        out[o++] = kB64[v >> 12 & 63];
        out[o++] = i + 1 < n ? kB64[v >> 6 & 63] : '=';
        out[o++] = i + 2 < n ? kB64[v & 63] : '=';
    }
    out[o] = 0;
    return o;
}

/* Whitespace is skipped (PEM's line breaks); anything else not base64 fails */
static int b64dec(const char *s, size_t n, uint8_t *out, size_t cap, size_t *len)
{
    uint32_t v = 0;
    int bits = 0, pad = 0;
    size_t o = 0;
    for (size_t i = 0; i < n; i++) {
        const char c = s[i];
        if (c == ' ' || c == '\n' || c == '\r' || c == '\t') continue;
        if (c == '=') { pad++; continue; }
        const char *p = c ? strchr(kB64, c) : NULL;
        if (!p || pad) return -1;
        v = v << 6 | (uint32_t)(p - kB64);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (o >= cap) return -1;
            out[o++] = (uint8_t)(v >> bits);
        }
    }
    if (pad > 2) return -1;
    *len = o;
    return 0;
}

typedef struct { const char *p, *e; } jcur;

static void jws(jcur *c) { while (c->p < c->e && strchr(" \t\r\n", *c->p) && *c->p) c->p++; }
static int jlit(jcur *c, char ch)
{
    jws(c);
    if (c->p < c->e && *c->p == ch) { c->p++; return 1; }
    return 0;
}
/* A string's raw bytes; 1 if it had escapes (none of the values read here has any) */
static int jstr(jcur *c, const char **s, size_t *n)
{
    int esc = 0;
    jws(c);
    if (c->p >= c->e || *c->p != '"') return -1;
    const char *start = ++c->p;
    while (c->p < c->e && *c->p != '"') {
        if (*c->p == '\\') { esc = 1; if (++c->p >= c->e) return -1; }
        c->p++;
    }
    if (c->p >= c->e) return -1;
    if (s) { *s = start; *n = (size_t)(c->p - start); }
    c->p++;
    return esc;
}
static int jskip(jcur *c, int depth)
{
    jws(c);
    if (depth > 16 || c->p >= c->e) return -1;
    if (*c->p == '"') return jstr(c, NULL, NULL) < 0 ? -1 : 0;
    if (*c->p == '{' || *c->p == '[') {
        const char close = *c->p == '{' ? '}' : ']';
        const int obj = *c->p == '{';
        c->p++;
        if (jlit(c, close)) return 0;
        do {
            if (obj && (jstr(c, NULL, NULL) < 0 || !jlit(c, ':'))) return -1;
            if (jskip(c, depth + 1) < 0) return -1;
        } while (jlit(c, ','));
        return jlit(c, close) ? 0 : -1;
    }
    const char *start = c->p;
    while (c->p < c->e && (isalnum((unsigned char)*c->p) || *c->p == '-' || *c->p == '+' || *c->p == '.')) c->p++;
    return c->p > start ? 0 : -1;
}
/* The value of `key` in the object starting at p */
static int jget(const char *p, const char *e, const char *key, jcur *v)
{
    jcur c = {p, e};
    if (!jlit(&c, '{') || jlit(&c, '}')) return -1;
    do {
        const char *k;
        size_t kn;
        if (jstr(&c, &k, &kn) != 0 || !jlit(&c, ':')) return -1;
        jws(&c);
        if (kn == strlen(key) && memcmp(k, key, kn) == 0) { *v = c; return 0; }
        if (jskip(&c, 0) < 0) return -1;
    } while (jlit(&c, ','));
    return -1;
}
static int jget_str(const char *p, const char *e, const char *key, char *out, size_t cap)
{
    jcur v;
    const char *s;
    size_t n;
    if (jget(p, e, key, &v) < 0 || jstr(&v, &s, &n) != 0 || n >= cap) return -1;
    memcpy(out, s, n);
    out[n] = 0;
    return 0;
}

/* ---- files ------------------------------------------------------------------------- */

static char *read_file(const char *path, size_t max, size_t *len)
{
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return NULL;
    char *b = malloc(max + 1);
    size_t n = 0;
    ssize_t r;
    while (b && n < max && (r = read(fd, b + n, max - n)) > 0) n += (size_t)r;
    close(fd);
    if (!b) return NULL;
    b[n] = 0;
    if (len) *len = n;
    return b;
}

static void free_secret(char *s, size_t n)
{
    if (s) { explicit_bzero(s, n); free(s); }
}

/* ---- the PCR key and its signatures (from the UKI, systemd-stub's /.extra/) ------- */

static int der(const uint8_t **p, const uint8_t *end, uint8_t tag, const uint8_t **val, size_t *len)
{
    if (*p >= end || **p != tag) return -1;
    (*p)++;
    if (*p >= end) return -1;
    size_t l = *(*p)++;
    if (l & 0x80) {
        int k = (int)(l & 0x7f);
        if (k < 1 || k > 3) return -1;
        l = 0;
        while (k--) { if (*p >= end) return -1; l = l << 8 | *(*p)++; }
    }
    if ((size_t)(end - *p) < l) return -1;
    *val = *p;
    *len = l;
    *p += l;
    return 0;
}

/* An RSA public key (PEM SubjectPublicKeyInfo) as the chip loads it */
static int load_pcr_key(const char *path, uint8_t *pub, size_t cap, size_t *len, uint8_t name[34])
{
    static const uint8_t rsa_oid[] = {0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x01, 0x01};
    size_t n = 0, dn = 0;
    char *pem = read_file(path, 16384, &n);
    if (!pem) { say("the PCR key %s can't be read", path); return FP_ERROR; }
    const char *b = strstr(pem, "-----BEGIN PUBLIC KEY-----"), *e = b ? strstr(b, "-----END PUBLIC KEY-----") : NULL;
    uint8_t d[4096];
    int r = FP_ERROR;
    if (b && e && b64dec(b + 26, (size_t)(e - b - 26), d, sizeof d, &dn) == 0) {
        const uint8_t *p = d, *end = d + dn, *spki, *alg, *oid, *bits, *rsa, *mod, *ex;
        size_t spki_n, alg_n, oid_n, bits_n, rsa_n, mod_n, ex_n;
        if (der(&p, end, 0x30, &spki, &spki_n) == 0) {
            const uint8_t *q = spki, *qe = spki + spki_n;
            if (der(&q, qe, 0x30, &alg, &alg_n) == 0 && der(&(const uint8_t *){alg}, alg + alg_n, 0x06, &oid, &oid_n) == 0
                && oid_n == sizeof rsa_oid && memcmp(oid, rsa_oid, oid_n) == 0
                && der(&q, qe, 0x03, &bits, &bits_n) == 0 && bits_n > 1 && bits[0] == 0) {
                const uint8_t *s = bits + 1, *se = bits + bits_n;
                if (der(&s, se, 0x30, &rsa, &rsa_n) == 0) {
                    const uint8_t *t = rsa, *te = rsa + rsa_n;
                    if (der(&t, te, 0x02, &mod, &mod_n) == 0 && der(&t, te, 0x02, &ex, &ex_n) == 0 && ex_n >= 1 && ex_n <= 4) {
                        while (mod_n > 0 && mod[0] == 0) { mod++; mod_n--; }
                        uint32_t exponent = 0;
                        for (size_t i = 0; i < ex_n; i++) exponent = exponent << 8 | ex[i];
                        r = fp_pcr_key(mod, mod_n, exponent, pub, cap, len, name);
                    }
                }
            }
        }
    }
    free(pem);
    if (r != FP_OK) say("the PCR key %s isn't an RSA public key Zirah can use", path);
    return r;
}

/* The .pcrsig JSON: {"sha256":[{"pcrs":[11],"pkfp":…,"pol":"<hex>","sig":"<base64>"}, …]} */
static int load_pcr_sigs(const char *path, fp_signature *sigs, size_t *count)
{
    size_t n = 0;
    *count = 0;
    char *json = read_file(path, 65536, &n);
    if (!json) { say("the PCR signature %s can't be read", path); return FP_ERROR; }
    jcur arr;
    if (jget(json, json + n, "sha256", &arr) == 0 && jlit(&arr, '[') && !jlit(&arr, ']')) {
        do {
            jws(&arr);
            const char *obj = arr.p;
            if (jskip(&arr, 0) < 0) break;
            jcur pcrs;
            char pol[80], sig[1024];
            fp_signature *s = &sigs[*count];
            size_t len = 0;
            if (*count < MAX_SIGS && jget(obj, arr.p, "pcrs", &pcrs) == 0 && jlit(&pcrs, '[')) {
                jws(&pcrs);
                const int eleven = pcrs.e - pcrs.p > 2 && pcrs.p[0] == '1' && pcrs.p[1] == '1';
                pcrs.p += eleven ? 2 : 0;
                if (eleven && jlit(&pcrs, ']') && jget_str(obj, arr.p, "pol", pol, sizeof pol) == 0
                    && jget_str(obj, arr.p, "sig", sig, sizeof sig) == 0
                    && unhex(pol, strlen(pol), s->pol, 32, &len) == 0 && len == 32
                    && b64dec(sig, strlen(sig), s->sig, sizeof s->sig, &s->sig_len) == 0 && s->sig_len > 0)
                    (*count)++;
            }
        } while (jlit(&arr, ','));
    }
    free(json);
    if (*count == 0) { say("no PCR 11 signature in %s", path); return FP_REFUSED; }
    return FP_OK;
}

/* ---- the disk's LUKS2 header (libcryptsetup, loaded with dlopen) ------------------- */

struct crypt_pbkdf_type {   /* libcryptsetup.h */
    const char *type, *hash;
    uint32_t time_ms, iterations, max_memory_kb, parallel_threads, flags;
};
#define CRYPT_PBKDF_NO_BENCHMARK (1u << 1)
#define CRYPT_ANY_SLOT (-1)
#define CRYPT_ANY_TOKEN (-1)
#define CRYPT_SLOT_PRIORITY_IGNORE 0
#define LUKS2_TOKENS_MAX 32

typedef struct {
    void *lib, *cd;
    int (*init)(void **, const char *);
    int (*load)(void *, const char *, void *);
    void (*release)(void *);
    int (*token_get)(void *, int, const char **);
    int (*token_set)(void *, int, const char *);
    int (*add)(void *, int, const char *, size_t, const char *, size_t);
    int (*destroy)(void *, int);
    int (*pbkdf)(void *, const struct crypt_pbkdf_type *);
    int (*priority)(void *, int, int);
} luks;

static int luks_open(luks *l, const char *device)
{
    memset(l, 0, sizeof *l);
    l->lib = dlopen("libcryptsetup.so.12", RTLD_NOW | RTLD_LOCAL);
    if (!l->lib) { say("libcryptsetup isn't installed"); return -1; }
    *(void **)&l->init = dlsym(l->lib, "crypt_init");
    *(void **)&l->load = dlsym(l->lib, "crypt_load");
    *(void **)&l->release = dlsym(l->lib, "crypt_free");
    *(void **)&l->token_get = dlsym(l->lib, "crypt_token_json_get");
    *(void **)&l->token_set = dlsym(l->lib, "crypt_token_json_set");
    *(void **)&l->add = dlsym(l->lib, "crypt_keyslot_add_by_passphrase");
    *(void **)&l->destroy = dlsym(l->lib, "crypt_keyslot_destroy");
    *(void **)&l->pbkdf = dlsym(l->lib, "crypt_set_pbkdf_type");
    *(void **)&l->priority = dlsym(l->lib, "crypt_keyslot_set_priority");
    if (!l->init || !l->load || !l->release || !l->token_get || !l->token_set || !l->add || !l->destroy || !l->pbkdf
        || !l->priority) { say("libcryptsetup is too old"); return -1; }
    if (l->init(&l->cd, device) < 0) { l->cd = NULL; say("%s can't be opened", device); return -1; }
    if (l->load(l->cd, "LUKS2", NULL) < 0) { say("%s has no LUKS2 header", device); return -1; }
    return 0;
}

static void luks_close(luks *l)
{
    if (l->cd) l->release(l->cd);
    if (l->lib) dlclose(l->lib);
    memset(l, 0, sizeof *l);
}

/* The pass's token (the first, there is never more than one made): its id
 * and a copy of its JSON (freed by the caller), or -1 */
static int pass_token(luks *l, int from, char **json)
{
    for (int id = from; id < LUKS2_TOKENS_MAX; id++) {
        const char *j = NULL;
        char type[64];
        if (l->token_get(l->cd, id, &j) < 0 || !j) continue;
        if (jget_str(j, j + strlen(j), "type", type, sizeof type) == 0 && strcmp(type, TOKEN_TYPE) == 0) {
            *json = strdup(j);
            return *json ? id : -1;
        }
    }
    return -1;
}

/* Its key slots ("keyslots":["3"]) */
static int token_slots(const char *json, int *slots, int cap)
{
    jcur v;
    int n = 0;
    if (jget(json, json + strlen(json), "keyslots", &v) < 0 || !jlit(&v, '[')) return -1;
    if (jlit(&v, ']')) return 0;
    do {
        const char *s;
        size_t len;
        if (jstr(&v, &s, &len) != 0 || len == 0 || len > 2 || n >= cap) return -1;
        int slot = 0;
        for (size_t i = 0; i < len; i++) {
            if (!isdigit((unsigned char)s[i])) return -1;
            slot = slot * 10 + (s[i] - '0');
        }
        slots[n++] = slot;
    } while (jlit(&v, ','));
    return jlit(&v, ']') ? n : -1;
}

/* ---- the pass as its token keeps it ---------------------------------------------- */

typedef struct {
    int slot;
    uint64_t count;
    uint8_t srk[66], policy[32];
    size_t srk_len;
    int with_pin;
    fp_blob blob;
} pass;

static int parse_pass(const char *json, pass *p)
{
    const char *e = json + strlen(json);
    char counter[16], count[24], srk[160], policy[80], pin[8], pub[1500], priv[2800];
    size_t n = 0;
    int slots[4];
    memset(p, 0, sizeof *p);
    char want[16];
    snprintf(want, sizeof want, "0x%08x", FP_COUNTER_INDEX);
    if (token_slots(json, slots, 4) != 1 || jget_str(json, e, "counter", counter, sizeof counter) < 0
        || strcmp(counter, want) != 0 || jget_str(json, e, "count", count, sizeof count) < 0
        || jget_str(json, e, "srk", srk, sizeof srk) < 0 || jget_str(json, e, "policy", policy, sizeof policy) < 0
        || jget_str(json, e, "pin", pin, sizeof pin) < 0 || jget_str(json, e, "public", pub, sizeof pub) < 0
        || jget_str(json, e, "private", priv, sizeof priv) < 0)
        return -1;
    p->slot = slots[0];
    if (!count[0] || strspn(count, "0123456789") != strlen(count) || strlen(count) > 20) return -1;
    errno = 0;
    p->count = strtoull(count, NULL, 10);
    if (errno) return -1;
    if (unhex(srk, strlen(srk), p->srk, sizeof p->srk, &p->srk_len) < 0 || p->srk_len < 4) return -1;
    if (unhex(policy, strlen(policy), p->policy, 32, &n) < 0 || n != 32) return -1;
    if (strcmp(pin, "yes") != 0 && strcmp(pin, "no") != 0) return -1;
    p->with_pin = strcmp(pin, "yes") == 0;
    if (b64dec(pub, strlen(pub), p->blob.pub, sizeof p->blob.pub, &p->blob.pub_len) < 0 || p->blob.pub_len < 8) return -1;
    if (b64dec(priv, strlen(priv), p->blob.priv, sizeof p->blob.priv, &p->blob.priv_len) < 0 || p->blob.priv_len < 8) return -1;
    return 0;
}

/* ---- the PIN ---------------------------------------------------------------------- */

static int pin_ok(const char *pin)
{
    const size_t n = strlen(pin);
    return n >= 6 && n <= 32 && strspn(pin, "0123456789") == n;
}

static int read_line(int fd, char *buf, size_t cap)
{
    size_t n = 0;
    char c;
    while (n + 1 < cap && read(fd, &c, 1) == 1 && c != '\n') buf[n++] = c;
    buf[n] = 0;
    while (n > 0 && buf[n - 1] == '\r') buf[--n] = 0;
    return (int)n;
}

/* systemd-ask-password, through the start-up screen's agent (Plymouth): the
 * same question as systemd-cryptsetup's for the PIN, so the screen shows its
 * PIN boxes ("Enter your PIN to start Zirah") and, asked again, "That
 * wasn't right" (zirah.script) */
static int ask_pin(void *ctx, int attempt, char *buf, size_t cap)
{
    (void)ctx;
    (void)attempt;
    if (g_pin_stdin) return read_line(0, buf, cap) > 0 ? 0 : -1;
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) < 0) return -1;
    const pid_t pid = fork();
    if (pid < 0) { close(fds[0]); close(fds[1]); return -1; }
    if (pid == 0) {
        dup2(fds[1], 1);
        execl("/usr/bin/systemd-ask-password", "systemd-ask-password", "--timeout=0", "--no-tty",
              "--id=cryptsetup:zirah-firmware-pass", "--icon=drive-harddisk", "Please enter TPM2 PIN:", (char *)NULL);
        _exit(127);
    }
    close(fds[1]);
    read_line(fds[0], buf, cap);
    close(fds[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) { explicit_bzero(buf, cap); return -1; }
    return 0;
}

/* ---- make --------------------------------------------------------------------------- */

static int cmd_make(const char *device)
{
    char pin[64] = "", *mgmt = NULL, *json = NULL;
    size_t mgmt_len = 0;
    uint8_t secret[32], nv_name[68], srk[68], key_pub[1024], key_name[34], policy[32];
    size_t nv_len = 0, srk_len = 0, key_len = 0;
    char passphrase[64];
    uint64_t count = 0;
    luks l;
    fp_tpm *t = NULL;
    fp_blob blob;
    int rc = 2, slot = -1, counter_moved = 0, existing = -1;
    /* The key slot: PBKDF2 at its minimum (the key is 256 random bits, as
     * systemd does for its chip slots), never tried for a typed passphrase
     * (priority "ignore": only opened by number, as zirah-unlock does) */
    const struct crypt_pbkdf_type kdf = {"pbkdf2", "sha512", 0, 1000, 0, 0, CRYPT_PBKDF_NO_BENCHMARK};

    /* The PIN: a credential from zirah-disk-helper (a file only root reads), else stdin's first line */
    const char *creds = getenv("CREDENTIALS_DIRECTORY");
    char path[512];
    if (creds && snprintf(path, sizeof path, "%s/pass-pin", creds) < (int)sizeof path && access(path, F_OK) == 0) {
        const int fd = open(path, O_RDONLY | O_CLOEXEC);
        if (fd < 0) { say("the PIN can't be read"); goto out; }
        read_line(fd, pin, sizeof pin);
        close(fd);
    } else {
        read_line(0, pin, sizeof pin);
    }
    if (pin[0] && !pin_ok(pin)) { say("the PIN must be 6 to 32 digits"); goto out; }
    if (!g_unlock_key) { say("--unlock-key-file is needed"); goto out; }
    mgmt = read_file(g_unlock_key, 4096, &mgmt_len);
    while (mgmt && mgmt_len > 0 && (mgmt[mgmt_len - 1] == '\n' || mgmt[mgmt_len - 1] == '\r')) mgmt[--mgmt_len] = 0;
    if (!mgmt || mgmt_len < 32) { say("the management key can't be read"); goto out; }
    if (luks_open(&l, device) < 0) goto out_luks;
    if ((existing = pass_token(&l, 0, &json)) >= 0) {
        say("a firmware pass is there already");
        rc = 1;
        goto out_luks;
    }

    /* The chip: its storage root key, the counter moved on, the policy */
    if (fp_open(&t, g_tcti) != FP_OK) { say("%s", fp_error(t)); goto out_luks; }
    if (fp_srk_name(t, srk, sizeof srk, &srk_len) != FP_OK) { say("%s", fp_error(t)); goto out_luks; }
    if (load_pcr_key(g_pcr_key, key_pub, sizeof key_pub, &key_len, key_name) != FP_OK) goto out_luks;
    if (fp_counter_advance(t, &count, nv_name, sizeof nv_name, &nv_len) != FP_OK) { say("%s", fp_error(t)); goto out_luks; }
    counter_moved = 1;
    if (fp_policy_digest(key_name, nv_name, nv_len, count, pin[0] != 0, policy) != FP_OK) { say("the policy can't be computed"); goto out_luks; }

    /* The key: 32 random bytes, sealed; the key slot's passphrase is their base64 */
    if (getrandom(secret, sizeof secret, 0) != (ssize_t)sizeof secret) { say("no random numbers"); goto out_luks; }
    b64enc(secret, sizeof secret, passphrase);
    if (fp_seal(t, policy, secret, sizeof secret, pin, &blob) != FP_OK) { say("%s", fp_error(t)); goto out_luks; }

    /* The key slot (see kdf above) */
    if (l.pbkdf(l.cd, &kdf) < 0) { say("the key slot's PBKDF can't be set"); goto out_luks; }
    slot = l.add(l.cd, CRYPT_ANY_SLOT, mgmt, mgmt_len, passphrase, strlen(passphrase));
    if (slot < 0) { say("the key slot wasn't added (%d): is the management key right?", slot); slot = -1; goto out_luks; }
    l.priority(l.cd, slot, CRYPT_SLOT_PRIORITY_IGNORE);

    /* Its token */
    {
        char srk_hex[140], pol_hex[70], pub_b64[1500], priv_b64[2800], boot[64] = "";
        char *b = read_file("/proc/sys/kernel/random/boot_id", 63, NULL);
        if (b) { snprintf(boot, sizeof boot, "%.36s", b); free(b); }
        hex(srk, srk_len, srk_hex);
        hex(policy, 32, pol_hex);
        b64enc(blob.pub, blob.pub_len, pub_b64);
        b64enc(blob.priv, blob.priv_len, priv_b64);
        size_t cap = 8192;
        char *tok = malloc(cap);
        if (!tok) goto out_luks;
        snprintf(tok, cap,
                 "{\"type\":\"" TOKEN_TYPE "\",\"keyslots\":[\"%d\"],\"made\":\"%lld\",\"boot\":\"%s\","
                 "\"counter\":\"0x%08x\",\"count\":\"%llu\",\"srk\":\"%s\",\"policy\":\"%s\",\"pin\":\"%s\","
                 "\"public\":\"%s\",\"private\":\"%s\"}",
                 slot, (long long)time(NULL), boot, FP_COUNTER_INDEX, (unsigned long long)count, srk_hex, pol_hex,
                 pin[0] ? "yes" : "no", pub_b64, priv_b64);
        const int id = l.token_set(l.cd, CRYPT_ANY_TOKEN, tok);
        free(tok);
        if (id < 0) { say("the pass's token wasn't added (%d)", id); goto out_luks; }
    }
    printf("made: key slot %d, counter %llu\n", slot, (unsigned long long)count);
    rc = 0;
out_luks:
    /* Anything after the counter moved on and the pass isn't complete: undone */
    if (rc != 0 && existing < 0) {
        if (slot >= 0 && l.destroy(l.cd, slot) < 0) say("key slot %d couldn't be removed again", slot);
        int found = 0;
        if (counter_moved && t && fp_counter_end(t, &found) != FP_OK) say("%s", fp_error(t));
    }
    luks_close(&l);
out:
    explicit_bzero(secret, sizeof secret);
    explicit_bzero(passphrase, sizeof passphrase);
    explicit_bzero(pin, sizeof pin);
    free_secret(mgmt, mgmt_len);
    free(json);
    fp_close(t);
    return rc;
}

/* ---- unlock ------------------------------------------------------------------------- */

/* The key file: only in a tmpfs under /run (the initrd's), root's alone, new */
static int write_key(const char *path, const char *data, size_t n)
{
    struct statfs fs;
    char dir[256];
    if (strncmp(path, "/run/", 5) != 0 || strstr(path, "/../") || strlen(path) >= sizeof dir) return -1;
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    *slash = 0;
    mkdir(dir, 0700);
    if (statfs(dir, &fs) < 0 || (fs.f_type != 0x01021994 /* TMPFS_MAGIC */ && fs.f_type != (typeof(fs.f_type))0x858458f6 /* RAMFS_MAGIC */)) {
        say("%s isn't in memory (tmpfs)", dir);
        return -1;
    }
    const int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0400);
    if (fd < 0) { say("%s: %s", path, strerror(errno)); return -1; }
    const ssize_t w = write(fd, data, n);
    close(fd);
    if (w != (ssize_t)n) { unlink(path); return -1; }
    return 0;
}

static int load_unseal_args(fp_unseal_args *a, const pass *p, uint8_t *key_pub, size_t cap, fp_signature *sigs)
{
    uint8_t key_name[34];
    size_t key_len = 0, n_sigs = 0;
    memset(a, 0, sizeof *a);
    if (load_pcr_key(g_pcr_key, key_pub, cap, &key_len, key_name) != FP_OK) return FP_ERROR;
    const int r = load_pcr_sigs(g_pcr_sig, sigs, &n_sigs);
    if (r != FP_OK) return r;
    a->blob = &p->blob;
    memcpy(a->policy, p->policy, 32);
    a->count = p->count;
    a->with_pin = p->with_pin;
    a->key_public = key_pub;
    a->key_public_len = key_len;
    a->sigs = sigs;
    a->n_sigs = n_sigs;
    a->ask_pin = ask_pin;
    a->max_tries = 3;
    return FP_OK;
}

static int cmd_unlock(const char *device, const char *keyfile)
{
    luks l;
    char *json = NULL;
    pass p;
    fp_tpm *t = NULL;
    int rc = 2;
    static fp_signature sigs[MAX_SIGS];
    uint8_t key_pub[1024], secret[64], srk[68];
    size_t secret_len = 0, srk_len = 0;
    char passphrase[128];
    fp_unseal_args a;

    if (luks_open(&l, device) < 0) goto out;
    if (pass_token(&l, 0, &json) < 0) { rc = 1; goto out; }   /* no pass: nothing to say */
    if (parse_pass(json, &p) < 0) {
        jcur v;
        if (jget(json, json + strlen(json), "counter", &v) < 0) {
            /* A marker from Zirah before the counter (its key in a systemd-tpm2 slot of its own,
             * which systemd-cryptsetup tries by itself): nothing for this program */
            say("an older firmware pass (a systemd-tpm2 slot): left to systemd-cryptsetup");
            rc = 1;
        } else {
            say("the firmware pass's token is damaged; not used");
        }
        goto out;
    }
    if (fp_open(&t, g_tcti) != FP_OK) { say("%s", fp_error(t)); goto out; }

    /* Cheap refusals first, before anything is asked */
    if (fp_srk_name(t, srk, sizeof srk, &srk_len) != FP_OK) { say("%s", fp_error(t)); goto out; }
    if (srk_len != p.srk_len || memcmp(srk, p.srk, srk_len) != 0) { say("the firmware pass was made with another security chip; not used"); rc = 1; goto out; }
    {
        int present = 0;
        uint64_t now = 0;
        uint8_t nv[68];
        size_t nv_len = 0;
        if (fp_counter_read(t, &present, &now, nv, sizeof nv, &nv_len) != FP_OK) { say("%s", fp_error(t)); goto out; }
        if (!present || now != p.count) { say("the firmware pass has ended (its counter moved on); not used"); rc = 1; goto out; }
    }
    if ((rc = exit_code(load_unseal_args(&a, &p, key_pub, sizeof key_pub, sigs))) != 0) goto out;
    rc = exit_code(fp_unseal(t, &a, secret, sizeof secret, &secret_len));
    if (rc != 0) { say("%s", fp_error(t)); goto out; }
    if (secret_len != 32) { say("the sealed key isn't the pass's"); rc = 2; goto out; }
    b64enc(secret, secret_len, passphrase);
    if (write_key(keyfile, passphrase, strlen(passphrase)) < 0) { rc = 2; goto out; }
    printf("%d\n", p.slot);
    say("the firmware pass opens key slot %d at this start", p.slot);
    rc = 0;
out:
    explicit_bzero(secret, sizeof secret);
    explicit_bzero(passphrase, sizeof passphrase);
    explicit_bzero(&p, sizeof p);
    free(json);
    fp_close(t);
    luks_close(&l);
    return rc;
}

/* ---- end ---------------------------------------------------------------------------- */

static int cmd_end(const char *device)
{
    fp_tpm *t = NULL;
    int rc = 0, found = 0, wiped = 1, any = 0;
    char slots_said[128] = "";

    /* The counter first: once it moved on, no copy of the pass opens anything */
    if (fp_open(&t, g_tcti) != FP_OK) {
        printf("counter=nochip\n");
    } else if (fp_counter_end(t, &found) != FP_OK) {
        say("%s", fp_error(t));
        printf("counter=failed\n");
        rc = 2;
    } else {
        printf("counter=%s\n", found ? "ended" : "none");
    }
    fp_close(t);

    /* Then its key slots and tokens */
    if (device) {
        luks l;
        if (luks_open(&l, device) < 0) {
            rc = 2;
            wiped = 0;
        } else {
            char *json = NULL;
            int id, from = 0;
            while ((id = pass_token(&l, from, &json)) >= 0) {
                int slots[8];
                const int n = token_slots(json, slots, 8);
                any = 1;
                for (int i = 0; i < n; i++) {
                    if (l.destroy(l.cd, slots[i]) < 0) { wiped = 0; say("key slot %d wasn't removed", slots[i]); }
                    const size_t len = strlen(slots_said);
                    snprintf(slots_said + len, sizeof slots_said - len, "%s%d", len ? "," : "", slots[i]);
                }
                if (l.token_set(l.cd, id, NULL) < 0) { wiped = 0; say("token %d wasn't removed", id); }
                free(json);
                json = NULL;
                from = id + 1;
            }
            luks_close(&l);
        }
    }
    printf("present=%s\nslots=%s\nwiped=%s\n", found || any ? "yes" : "no", slots_said, wiped ? "yes" : "no");
    return wiped ? rc : 2;
}

/* ---- digest (tests) ----------------------------------------------------------------- */

static int cmd_digest(const char *device)
{
    luks l;
    char *json = NULL;
    pass p;
    fp_tpm *t = NULL;
    int rc = 2, present = 0;
    static fp_signature sigs[MAX_SIGS];
    uint8_t key_pub[1024], key_name[34], nv[68], formula[32], session[32];
    size_t key_len = 0, nv_len = 0;
    uint64_t now = 0;
    char h1[65], h2[65], h3[65];
    fp_unseal_args a;

    if (luks_open(&l, device) < 0) goto out;
    if (pass_token(&l, 0, &json) < 0 || parse_pass(json, &p) < 0) { say("no pass"); rc = 1; goto out; }
    if (fp_open(&t, g_tcti) != FP_OK) { say("%s", fp_error(t)); goto out; }
    if (load_pcr_key(g_pcr_key, key_pub, sizeof key_pub, &key_len, key_name) != FP_OK) goto out;
    if (fp_counter_read(t, &present, &now, nv, sizeof nv, &nv_len) != FP_OK || !present) { say("no counter"); rc = 1; goto out; }
    if (fp_policy_digest(key_name, nv, nv_len, p.count, p.with_pin, formula) != FP_OK) goto out;
    hex(p.policy, 32, h1);
    hex(formula, 32, h2);
    printf("stored=%s\nformula=%s\n", h1, h2);
    if (load_unseal_args(&a, &p, key_pub, sizeof key_pub, sigs) != FP_OK) goto out;
    rc = exit_code(fp_session_digest(t, &a, session));
    if (rc != 0) { say("%s", fp_error(t)); printf("session=refused\n"); goto out; }
    hex(session, 32, h3);
    printf("session=%s\n", h3);
    rc = strcmp(h1, h2) == 0 && strcmp(h1, h3) == 0 ? 0 : 1;
out:
    free(json);
    fp_close(t);
    luks_close(&l);
    return rc;
}

int main(int argc, char **argv)
{
    const char *args[3] = {NULL, NULL, NULL};
    int n = 0;
    g_pcr_key = NULL;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--tcti") && i + 1 < argc) g_tcti = argv[++i];
        else if (!strcmp(a, "--pcr-key") && i + 1 < argc) g_pcr_key = argv[++i];
        else if (!strcmp(a, "--pcr-sig") && i + 1 < argc) g_pcr_sig = argv[++i];
        else if (!strcmp(a, "--unlock-key-file") && i + 1 < argc) g_unlock_key = argv[++i];
        else if (!strcmp(a, "--pin-stdin")) g_pin_stdin = 1;
        else if (a[0] == '-' || n == 3) { say("usage: make DEVICE --unlock-key-file FILE | unlock DEVICE KEYFILE | end [DEVICE] | digest DEVICE"); return 2; }
        else args[n++] = a;
    }
    /* In the initrd, systemd-stub's copies from the UKI; on a running Zirah, the image's */
    const int initrd = access("/etc/initrd-release", F_OK) == 0;
    if (!g_pcr_key) g_pcr_key = initrd ? "/.extra/tpm2-pcr-public-key.pem" : "/usr/lib/systemd/tpm2-pcr-public-key.pem";
    if (!g_pcr_sig) g_pcr_sig = "/.extra/tpm2-pcr-signature.json";
    if (n == 2 && !strcmp(args[0], "make")) return cmd_make(args[1]);
    if (n == 3 && !strcmp(args[0], "unlock")) return cmd_unlock(args[1], args[2]);
    if ((n == 1 || n == 2) && !strcmp(args[0], "end")) return cmd_end(n == 2 ? args[1] : NULL);
    if (n == 2 && !strcmp(args[0], "digest")) return cmd_digest(args[1]);
    say("usage: make DEVICE --unlock-key-file FILE | unlock DEVICE KEYFILE | end [DEVICE] | digest DEVICE");
    return 2;
}
