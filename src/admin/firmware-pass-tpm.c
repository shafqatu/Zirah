/* Zirah's firmware pass, the security chip's side: the policy, sealing,
 * unsealing and the counter. See firmware-pass-tpm.h for what a pass is.
 *
 * References are to the TPM 2.0 Library specification (TCG, Family "2.0",
 * Level 00, Revision 01.59): "Part 2" (Structures) for the wire formats
 * written below, "Part 3" (Commands) for what each command does to a policy
 * session's digest. Each policy step here is written twice on purpose: once
 * as the formula (fp_policy_digest, used when the pass is made) and once as
 * the command the chip runs (run_policy, used when the pass is opened). The
 * chip only releases the key when both agree, and the unit tests
 * (tests/firmware-pass-test.sh) check that they do on a software TPM.
 *
 * Nothing here is compiled against libtss2's headers: the structures go to
 * libtss2-esys as TPM wire bytes, turned into its structs by libtss2-mu's
 * Unmarshal functions, and its results come back the same way (Marshal). */
#define _GNU_SOURCE
#include "firmware-pass-tpm.h"

#include <dlfcn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---- libtss2's ABI, as much as is used --------------------------------------------- */

typedef uint32_t TSS2_RC;
typedef uint32_t ESYS_TR;
typedef struct ESYS_CONTEXT ESYS_CONTEXT;
typedef struct TSS2_TCTI_CONTEXT TSS2_TCTI_CONTEXT;

/* tss2_tcti.h: TSS2_TCTI_INFO and the start of TSS2_TCTI_CONTEXT_COMMON_V1 */
typedef TSS2_RC (*tcti_init_fn)(TSS2_TCTI_CONTEXT *ctx, size_t *size, const char *config);
typedef struct {
    uint32_t version;
    const char *name;
    const char *description;
    const char *config_help;
    tcti_init_fn init;
} tcti_info;
typedef struct {
    uint64_t magic;
    uint32_t version;
    void *transmit;
    void *receive;
    void (*finalize)(TSS2_TCTI_CONTEXT *ctx);
} tcti_common;

/* tss2_esys.h */
#define ESYS_TR_NONE 0xfffu
#define ESYS_TR_PASSWORD 0x0ffu
#define ESYS_TR_RH_OWNER 0x101u

/* Part 2 constants */
#define TPM_ALG_RSA 0x0001
#define TPM_ALG_AES 0x0006
#define TPM_ALG_KEYEDHASH 0x0008
#define TPM_ALG_SHA256 0x000B
#define TPM_ALG_NULL 0x0010
#define TPM_ALG_RSASSA 0x0014
#define TPM_ALG_CFB 0x0043
#define TPM_CC_PolicyNV 0x00000149u
#define TPM_CC_PolicyAuthorize 0x0000016Au
#define TPM_CC_PolicyAuthValue 0x0000016Bu
#define TPM_CC_PolicyPCR 0x0000017Fu
#define TPM_SE_HMAC 0x00
#define TPM_SE_POLICY 0x01
#define TPMA_SESSION_CONTINUESESSION 0x01
#define TPMA_SESSION_DECRYPT 0x20
#define TPMA_SESSION_ENCRYPT 0x40
#define TPMA_OBJECT_FIXEDTPM 0x00000002u
#define TPMA_OBJECT_FIXEDPARENT 0x00000010u
#define TPMA_OBJECT_USERWITHAUTH 0x00000040u
#define TPMA_OBJECT_NODA 0x00000400u
#define TPMA_OBJECT_DECRYPT 0x00020000u
#define TPMA_OBJECT_SIGN_ENCRYPT 0x00040000u
#define TPMA_NV_AUTHWRITE 0x00000004u
#define TPMA_NV_COUNTER 0x00000010u /* TPM_NT_COUNTER (1) in TPMA_NV's bits 7:4 */
#define TPMA_NV_AUTHREAD 0x00040000u
#define TPMA_NV_NO_DA 0x02000000u
#define TPMA_NV_WRITTEN 0x20000000u
#define TPM_EO_EQ 0x0000
#define TPM_CAP_HANDLES 0x00000001u
#define TPM_CAP_TPM_PROPERTIES 0x00000006u
#define TPM_PT_PERMANENT 0x00000200u
#define TPMA_PERMANENT_INLOCKOUT 0x00000200u

/* The counter: Zirah's NV index, a counter that only its (empty) auth value
 * reads and increments, outside the chip's dictionary-attack counting. Its
 * authPolicy is never used for authorisation (no POLICYREAD/POLICYWRITE): it
 * marks the index as Zirah's (SHA-256 of kCounterMark), so an index someone
 * else defined at this handle is never moved on or deleted. */
#define COUNTER_ATTRS (TPMA_NV_COUNTER | TPMA_NV_AUTHWRITE | TPMA_NV_AUTHREAD | TPMA_NV_NO_DA)
static const char kCounterMark[] = "Zirah firmware pass counter";

/* libtss2-mu's types used here, by name (Tss2_MU_<name>_Marshal/_Unmarshal) */
enum {
    W_PUBLIC, W_PRIVATE, W_SENS_CREATE, W_DIGEST, W_NONCE, W_PCRSEL, W_SYMDEF, W_SIGNATURE,
    W_OPERAND, W_AUTH, W_NV_PUBLIC, W_DATA, W_SENS_DATA, W_MAX_NV, W_CAPDATA, W_NAME, W_COUNT
};
static const char *const kWireNames[W_COUNT] = {
    "TPM2B_PUBLIC", "TPM2B_PRIVATE", "TPM2B_SENSITIVE_CREATE", "TPM2B_DIGEST", "TPM2B_NONCE",
    "TPML_PCR_SELECTION", "TPMT_SYM_DEF", "TPMT_SIGNATURE", "TPM2B_OPERAND", "TPM2B_AUTH",
    "TPM2B_NV_PUBLIC", "TPM2B_DATA", "TPM2B_SENSITIVE_DATA", "TPM2B_MAX_NV_BUFFER",
    "TPMS_CAPABILITY_DATA", "TPM2B_NAME"};
typedef TSS2_RC (*mu_in_fn)(const uint8_t *buf, size_t size, size_t *offset, void *dest);
typedef TSS2_RC (*mu_out_fn)(const void *src, uint8_t *buf, size_t size, size_t *offset);
/* Room for any of those structs (the largest, TPM2B_PRIVATE, is under 2 KiB) */
#define STRUCT_ROOM 16384

struct fp_tpm {
    void *esys_lib, *mu_lib, *tcti_lib;
    TSS2_TCTI_CONTEXT *tcti;
    ESYS_CONTEXT *ctx;
    char err[300];
    mu_in_fn in[W_COUNT];
    mu_out_fn out[W_COUNT];
    TSS2_RC (*Initialize)(ESYS_CONTEXT **, TSS2_TCTI_CONTEXT *, void *);
    void (*Finalize)(ESYS_CONTEXT **);
    void (*Free)(void *);
    TSS2_RC (*TR_FromTPMPublic)(ESYS_CONTEXT *, uint32_t, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR *);
    TSS2_RC (*TR_GetName)(ESYS_CONTEXT *, ESYS_TR, void **);
    TSS2_RC (*TR_SetAuth)(ESYS_CONTEXT *, ESYS_TR, const void *);
    TSS2_RC (*TR_Close)(ESYS_CONTEXT *, ESYS_TR *);
    TSS2_RC (*TRSess_SetAttributes)(ESYS_CONTEXT *, ESYS_TR, uint8_t, uint8_t);
    TSS2_RC (*StartAuthSession)(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR, const void *,
                                uint8_t, const void *, uint16_t, ESYS_TR *);
    TSS2_RC (*FlushContext)(ESYS_CONTEXT *, ESYS_TR);
    TSS2_RC (*PolicyPCR)(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR, const void *, const void *);
    TSS2_RC (*PolicyGetDigest)(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR, void **);
    TSS2_RC (*PolicyAuthorize)(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR, const void *, const void *,
                               const void *, const void *);
    TSS2_RC (*PolicyNV)(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR, const void *,
                        uint16_t, uint16_t);
    TSS2_RC (*PolicyAuthValue)(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR);
    TSS2_RC (*LoadExternal)(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, const void *, const void *, ESYS_TR,
                            ESYS_TR *);
    TSS2_RC (*VerifySignature)(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR, const void *, const void *,
                               void **);
    TSS2_RC (*Create)(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR, const void *, const void *,
                      const void *, const void *, void **, void **, void **, void **, void **);
    TSS2_RC (*Load)(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR, const void *, const void *, ESYS_TR *);
    TSS2_RC (*Unseal)(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR, void **);
    TSS2_RC (*NV_DefineSpace)(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR, const void *, const void *,
                              ESYS_TR *);
    TSS2_RC (*NV_Increment)(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR);
    TSS2_RC (*NV_Read)(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR, uint16_t, uint16_t,
                       void **);
    TSS2_RC (*NV_ReadPublic)(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR, void **, void **);
    TSS2_RC (*NV_UndefineSpace)(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR);
    TSS2_RC (*GetCapability)(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, uint32_t, uint32_t, uint32_t,
                             uint8_t *, void **);
};

/* TPM_RC_PCR_CHANGED (Part 2, 6.6.3): a PCR was extended after the session's
 * PolicyPCR (Part 3, 23.7: the session keeps the chip's pcrUpdateCounter and
 * the chip refuses once it moved). Not a refusal: while the initrd runs, the
 * kernel's IMA policy (with Secure Boot on) measures each module udev loads
 * into PCR 10, and any extend moves that counter. The policy is run again in
 * a new session, as systemd does for its own slots: the same checks of the
 * same PCRs every time, at most kRaceTries times, kRacePauseMs apart. Only for
 * this code; anything else fails closed at once. Internal to this file. */
#define FP_RETRY 5
static const int kRaceTries = 30;
static const int kRacePauseMs = 200;

static int fail(fp_tpm *t, int code, const char *fmt, ...)
{
    if (t) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(t->err, sizeof t->err, fmt, ap);
        va_end(ap);
    }
    return code;
}

const char *fp_error(const fp_tpm *t) { return t && t->err[0] ? t->err : "unknown error"; }

/* What a response code means for a pass (Part 2, 6.6: TPM_RC). Only codes
 * from the chip itself (layer 0) are told apart; anything from libtss2 or
 * the TCTI is an error. */
static int rc_class(TSS2_RC rc)
{
    if (rc == 0) return FP_OK;
    if (rc >> 16) return FP_ERROR;
    if ((rc & 0xFFFu) == 0x921u) return FP_LOCKOUT;      /* TPM_RC_LOCKOUT (warning) */
    if (rc & 0x80u) {                                    /* format one: error in bits 5:0 */
        switch (rc & 0x3Fu) {
        case 0x0E: /* TPM_RC_AUTH_FAIL */
        case 0x22: /* TPM_RC_BAD_AUTH */
            return FP_BADPIN;
        case 0x1D: /* TPM_RC_POLICY_FAIL */
        case 0x24: /* TPM_RC_POLICY_CC */
        case 0x20: /* TPM_RC_TICKET */
        case 0x1B: /* TPM_RC_SIGNATURE */
            return FP_REFUSED;
        }
        return FP_ERROR;
    }
    if ((rc & 0xFFFu) == 0x126u) return FP_REFUSED;     /* TPM_RC_POLICY */
    if ((rc & 0xFFFu) == 0x128u) return FP_RETRY;       /* TPM_RC_PCR_CHANGED (format zero: never qualified) */
    return FP_ERROR;
}

static int tpm_fail(fp_tpm *t, TSS2_RC rc, const char *what)
{
    const int c = rc_class(rc);
    return fail(t, c == FP_OK ? FP_ERROR : c, "%s: TPM response 0x%x", what, rc);
}

/* ---- SHA-256 (libcrypto, which libtss2-esys itself needs) ------------------------- */

int fp_sha256(const void *data, size_t len, uint8_t out[32])
{
    static unsigned char *(*sha)(const unsigned char *, size_t, unsigned char *);
    if (!sha) {
        void *lib = dlopen("libcrypto.so.3", RTLD_NOW | RTLD_LOCAL);
        if (!lib) return -1;
        *(void **)&sha = dlsym(lib, "SHA256");
        if (!sha) return -1;
    }
    return sha((const unsigned char *)data, len, out) ? 0 : -1;
}

/* ---- the TPM's wire format (Part 2: big-endian, TPM2B = 16-bit size + bytes) ------- */

typedef struct {
    uint8_t b[3072];
    size_t n;
    int bad;
} wbuf;

static void put(wbuf *w, const void *p, size_t n)
{
    if (w->bad || n > sizeof w->b - w->n) { w->bad = 1; return; }
    memcpy(w->b + w->n, p, n);
    w->n += n;
}
static void put8(wbuf *w, uint8_t v) { put(w, &v, 1); }
static void put16(wbuf *w, uint16_t v) { uint8_t b[2] = {(uint8_t)(v >> 8), (uint8_t)v}; put(w, b, 2); }
static void put32(wbuf *w, uint32_t v)
{
    uint8_t b[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
    put(w, b, 4);
}
static void put64(wbuf *w, uint64_t v) { put32(w, (uint32_t)(v >> 32)); put32(w, (uint32_t)v); }
static void put2b(wbuf *w, const void *p, size_t n) { if (n > 0xFFFF) { w->bad = 1; return; } put16(w, (uint16_t)n); put(w, p, n); }
static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static int H(const wbuf *w, uint8_t out[32]) { return w->bad ? -1 : fp_sha256(w->b, w->n, out); }

/* Wire bytes into a libtss2 struct (freed by the caller with free()); every byte must be used */
static void *wire_in(fp_tpm *t, int type, const uint8_t *b, size_t n)
{
    void *s = calloc(1, STRUCT_ROOM);
    size_t off = 0;
    if (!s) return NULL;
    if (t->in[type](b, n, &off, s) != 0 || off != n) {
        free(s);
        fail(t, FP_ERROR, "%s: malformed", kWireNames[type]);
        return NULL;
    }
    return s;
}
static void *wire_in_w(fp_tpm *t, int type, const wbuf *w) { return w->bad ? NULL : wire_in(t, type, w->b, w->n); }

/* A libtss2 struct back to wire bytes */
static int wire_out(fp_tpm *t, int type, const void *s, uint8_t *b, size_t cap, size_t *n)
{
    size_t off = 0;
    if (!s || t->out[type](s, b, cap, &off) != 0) return fail(t, FP_ERROR, "%s: can't be written out", kWireNames[type]);
    *n = off;
    return FP_OK;
}

static void pause_ms(int ms)
{
    struct timespec ts = {ms / 1000, (long)(ms % 1000) * 1000000L};
    while (nanosleep(&ts, &ts) != 0) {}
}

#ifdef ZIRAH_PASS_TEST_RACE
/* Tests only (tests/firmware-pass-test.sh builds a copy with this): imitates
 * IMA extending PCR 10 in the middle of a session. ZIRAH_PASS_TEST_RACE=N,STAGE
 * extends it at STAGE ("policy": after PolicyPCR 11; "unseal": before the
 * unseal) the first N times. Never in Zirah's own builds. */
static void test_race(fp_tpm *t, const char *stage)
{
    static int left = -1;
    static char where[16];
    if (left < 0) {
        const char *e = getenv("ZIRAH_PASS_TEST_RACE");
        left = 0;
        if (e && sscanf(e, "%d,%15s", &left, where) != 2) left = 0;
    }
    if (left <= 0 || strcmp(stage, where) != 0) return;
    left--;
    TSS2_RC (*extend)(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR, const void *);
    mu_in_fn digests_in;
    *(void **)&extend = dlsym(t->esys_lib, "Esys_PCR_Extend");
    *(void **)&digests_in = dlsym(t->mu_lib, "Tss2_MU_TPML_DIGEST_VALUES_Unmarshal");
    if (!extend || !digests_in) return;
    wbuf w = {0};
    uint8_t d[32];
    memset(d, left & 0xff, sizeof d);
    put32(&w, 1);                 /* TPML_DIGEST_VALUES: one TPMT_HA */
    put16(&w, TPM_ALG_SHA256);
    put(&w, d, 32);
    void *v = calloc(1, STRUCT_ROOM);
    size_t off = 0;
    if (v && digests_in(w.b, w.n, &off, v) == 0)
        extend(t->ctx, 10 /* ESYS_TR_PCR10 */, ESYS_TR_PASSWORD, ESYS_TR_NONE, ESYS_TR_NONE, v);
    free(v);
}
#else
static void test_race(fp_tpm *t, const char *stage) { (void)t; (void)stage; }
#endif

/* Frees a struct that held a secret */
static void free_secret(void *s)
{
    if (s) { explicit_bzero(s, STRUCT_ROOM); free(s); }
}

/* TPML_PCR_SELECTION (Part 2, 10.6.2) for one SHA-256 PCR, 3 bytes of selection
 * bits (PCR_SELECT_MIN), as systemd writes it */
static void put_pcr_selection(wbuf *w, unsigned pcr)
{
    uint8_t sel[3] = {0, 0, 0};
    sel[pcr / 8] = (uint8_t)(1u << (pcr % 8));
    put32(w, 1);
    put16(w, TPM_ALG_SHA256);
    put8(w, 3);
    put(w, sel, 3);
}

/* The session's parameter encryption: AES-128 in CFB mode (TPMT_SYM_DEF, Part 2, 11.1.6) */
static void put_aes128cfb(wbuf *w)
{
    put16(w, TPM_ALG_AES);
    put16(w, 128);
    put16(w, TPM_ALG_CFB);
}

/* The PIN's auth value: SHA-256 of the digits, with trailing zero bytes left
 * off (the chip drops them from auth values, Part 1, 19.6.5) */
static int pin_auth(const char *pin, uint8_t out[32], size_t *len)
{
    if (fp_sha256(pin, strlen(pin), out) != 0) return -1;
    size_t n = 32;
    while (n > 0 && out[n - 1] == 0) n--;
    *len = n;
    return 0;
}

/* ---- opening the chip -------------------------------------------------------------- */

static int load_syms(fp_tpm *t)
{
#define SYM(lib, field, name) \
    do { *(void **)&t->field = dlsym(lib, name); if (!t->field) return fail(t, FP_ERROR, "libtss2: %s missing", name); } while (0)
    SYM(t->esys_lib, Initialize, "Esys_Initialize");
    SYM(t->esys_lib, Finalize, "Esys_Finalize");
    SYM(t->esys_lib, Free, "Esys_Free");
    SYM(t->esys_lib, TR_FromTPMPublic, "Esys_TR_FromTPMPublic");
    SYM(t->esys_lib, TR_GetName, "Esys_TR_GetName");
    SYM(t->esys_lib, TR_SetAuth, "Esys_TR_SetAuth");
    SYM(t->esys_lib, TR_Close, "Esys_TR_Close");
    SYM(t->esys_lib, TRSess_SetAttributes, "Esys_TRSess_SetAttributes");
    SYM(t->esys_lib, StartAuthSession, "Esys_StartAuthSession");
    SYM(t->esys_lib, FlushContext, "Esys_FlushContext");
    SYM(t->esys_lib, PolicyPCR, "Esys_PolicyPCR");
    SYM(t->esys_lib, PolicyGetDigest, "Esys_PolicyGetDigest");
    SYM(t->esys_lib, PolicyAuthorize, "Esys_PolicyAuthorize");
    SYM(t->esys_lib, PolicyNV, "Esys_PolicyNV");
    SYM(t->esys_lib, PolicyAuthValue, "Esys_PolicyAuthValue");
    SYM(t->esys_lib, LoadExternal, "Esys_LoadExternal");
    SYM(t->esys_lib, VerifySignature, "Esys_VerifySignature");
    SYM(t->esys_lib, Create, "Esys_Create");
    SYM(t->esys_lib, Load, "Esys_Load");
    SYM(t->esys_lib, Unseal, "Esys_Unseal");
    SYM(t->esys_lib, NV_DefineSpace, "Esys_NV_DefineSpace");
    SYM(t->esys_lib, NV_Increment, "Esys_NV_Increment");
    SYM(t->esys_lib, NV_Read, "Esys_NV_Read");
    SYM(t->esys_lib, NV_ReadPublic, "Esys_NV_ReadPublic");
    SYM(t->esys_lib, NV_UndefineSpace, "Esys_NV_UndefineSpace");
    SYM(t->esys_lib, GetCapability, "Esys_GetCapability");
#undef SYM
    for (int i = 0; i < W_COUNT; i++) {
        char name[96];
        snprintf(name, sizeof name, "Tss2_MU_%s_Unmarshal", kWireNames[i]);
        *(void **)&t->in[i] = dlsym(t->mu_lib, name);
        snprintf(name, sizeof name, "Tss2_MU_%s_Marshal", kWireNames[i]);
        *(void **)&t->out[i] = dlsym(t->mu_lib, name);
        if (!t->in[i] || !t->out[i]) return fail(t, FP_ERROR, "libtss2-mu: %s missing", kWireNames[i]);
    }
    return FP_OK;
}

int fp_open(fp_tpm **out, const char *tcti)
{
    fp_tpm *t = calloc(1, sizeof *t);
    *out = t;
    if (!t) return FP_ERROR;
    /* libtss2 logs every failed command to stderr; the callers say what failed */
    if (!getenv("ZIRAH_PASS_DEBUG")) setenv("TSS2_LOG", "all+NONE", 1);
    char name[64] = "device", conf[256] = "/dev/tpmrm0";
    if (tcti) {
        const char *colon = strchr(tcti, ':');
        const size_t n = colon ? (size_t)(colon - tcti) : strlen(tcti);
        if (n == 0 || n >= sizeof name || strspn(tcti, "abcdefghijklmnopqrstuvwxyz") < n)
            return fail(t, FP_ERROR, "TCTI name not understood");
        memcpy(name, tcti, n);
        name[n] = 0;
        snprintf(conf, sizeof conf, "%s", colon ? colon + 1 : "");
    }
    char lib[96];
    snprintf(lib, sizeof lib, "libtss2-tcti-%s.so.0", name);
    t->tcti_lib = dlopen(lib, RTLD_NOW | RTLD_LOCAL);
    t->esys_lib = dlopen("libtss2-esys.so.0", RTLD_NOW | RTLD_LOCAL);
    t->mu_lib = dlopen("libtss2-mu.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!t->tcti_lib || !t->esys_lib || !t->mu_lib) return fail(t, FP_ERROR, "libtss2 (%s, esys, mu) isn't installed", lib);
    if (load_syms(t) != FP_OK) return FP_ERROR;
    const tcti_info *(*info)(void);
    *(void **)&info = dlsym(t->tcti_lib, "Tss2_Tcti_Info");
    const tcti_info *ti = info ? info() : NULL;
    size_t size = 0;
    if (!ti || !ti->init || ti->init(NULL, &size, conf) != 0 || size == 0)
        return fail(t, FP_ERROR, "the TPM connection (%s) can't be set up", name);
    t->tcti = calloc(1, size);
    if (!t->tcti) return FP_ERROR;
    if (ti->init(t->tcti, &size, conf) != 0) {
        free(t->tcti);
        t->tcti = NULL;
        return fail(t, FP_ERROR, "no security chip (%s %s)", name, conf);
    }
    const TSS2_RC rc = t->Initialize(&t->ctx, t->tcti, NULL);
    if (rc != 0) return fail(t, FP_ERROR, "libtss2-esys didn't start: 0x%x", rc);
    return FP_OK;
}

void fp_close(fp_tpm *t)
{
    if (!t) return;
    if (t->ctx) t->Finalize(&t->ctx);
    if (t->tcti) {
        tcti_common *c = (tcti_common *)t->tcti;
        if (c->finalize) c->finalize(t->tcti);
        free(t->tcti);
    }
    if (t->tcti_lib) dlclose(t->tcti_lib);
    if (t->esys_lib) dlclose(t->esys_lib);
    if (t->mu_lib) dlclose(t->mu_lib);
    explicit_bzero(t, sizeof *t);
    free(t);
}

/* ---- small queries --------------------------------------------------------------- */

/* TPM2_GetCapability (Part 3, 30.2), written out as TPMS_CAPABILITY_DATA */
static int capability(fp_tpm *t, uint32_t cap, uint32_t property, uint8_t *b, size_t room, size_t *n)
{
    uint8_t more = 0;
    void *data = NULL;
    const TSS2_RC rc = t->GetCapability(t->ctx, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE, cap, property, 1, &more, &data);
    if (rc != 0) return tpm_fail(t, rc, "GetCapability");
    const int r = wire_out(t, W_CAPDATA, data, b, room, n);
    t->Free(data);
    return r;
}

int fp_in_lockout(fp_tpm *t, int *locked)
{
    uint8_t b[512];
    size_t n = 0;
    *locked = 0;
    if (capability(t, TPM_CAP_TPM_PROPERTIES, TPM_PT_PERMANENT, b, sizeof b, &n) != FP_OK) return FP_ERROR;
    /* capability (4), TPML_TAGGED_TPM_PROPERTY: count (4), then property (4) and value (4) */
    if (n >= 16 && get32(b + 4) >= 1 && get32(b + 8) == TPM_PT_PERMANENT)
        *locked = (get32(b + 12) & TPMA_PERMANENT_INLOCKOUT) != 0;
    return FP_OK;
}

static int handle_exists(fp_tpm *t, uint32_t handle, int *present)
{
    uint8_t b[512];
    size_t n = 0;
    *present = 0;
    if (capability(t, TPM_CAP_HANDLES, handle, b, sizeof b, &n) != FP_OK) return FP_ERROR;
    /* capability (4), TPML_HANDLE: count (4), handles (4 each) from `handle` up */
    *present = n >= 12 && get32(b + 4) >= 1 && get32(b + 8) == handle;
    return FP_OK;
}

static int name_of(fp_tpm *t, ESYS_TR h, uint8_t *name, size_t cap, size_t *len)
{
    void *nm = NULL;
    uint8_t b[128];
    size_t n = 0;
    const TSS2_RC rc = t->TR_GetName(t->ctx, h, &nm);
    if (rc != 0) return tpm_fail(t, rc, "TR_GetName");
    const int r = wire_out(t, W_NAME, nm, b, sizeof b, &n);
    t->Free(nm);
    if (r != FP_OK) return r;
    if (n < 2 || n - 2 > cap) return fail(t, FP_ERROR, "a name too long");
    memcpy(name, b + 2, n - 2); /* without TPM2B_NAME's size */
    *len = n - 2;
    return FP_OK;
}

static int srk_handle(fp_tpm *t, ESYS_TR *srk)
{
    int present = 0;
    if (handle_exists(t, FP_SRK_HANDLE, &present) != FP_OK) return FP_ERROR;
    if (!present) return fail(t, FP_ERROR, "the chip has no storage root key at 0x%x", FP_SRK_HANDLE);
    const TSS2_RC rc = t->TR_FromTPMPublic(t->ctx, FP_SRK_HANDLE, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE, srk);
    return rc ? tpm_fail(t, rc, "the storage root key") : FP_OK;
}

int fp_srk_name(fp_tpm *t, uint8_t *name, size_t cap, size_t *len)
{
    ESYS_TR srk = ESYS_TR_NONE;
    if (srk_handle(t, &srk) != FP_OK) return FP_ERROR;
    const int r = name_of(t, srk, name, cap, len);
    t->TR_Close(t->ctx, &srk);
    return r;
}

/* ---- the counter ------------------------------------------------------------------ */

/* TPMS_NV_PUBLIC (Part 2, 13.5) of Zirah's counter */
static void put_counter_public(wbuf *w, uint32_t attrs)
{
    uint8_t mark[32];
    wbuf inner = {0};
    if (fp_sha256(kCounterMark, strlen(kCounterMark), mark) != 0) { w->bad = 1; return; }
    put32(&inner, FP_COUNTER_INDEX);
    put16(&inner, TPM_ALG_SHA256);   /* nameAlg */
    put32(&inner, attrs);
    put2b(&inner, mark, 32);         /* authPolicy: Zirah's mark, see COUNTER_ATTRS */
    put16(&inner, 8);                /* dataSize: a counter is 8 bytes */
    if (inner.bad) { w->bad = 1; return; }
    put2b(w, inner.b, inner.n);      /* TPM2B_NV_PUBLIC */
}

/* Opens the counter's handle when it's there, and checks it's Zirah's: its
 * public area must be ours exactly (WRITTEN aside) */
static int counter_open(fp_tpm *t, int *present, ESYS_TR *nv, int *written, uint8_t *name, size_t cap, size_t *len)
{
    *present = 0;
    *nv = ESYS_TR_NONE;
    if (handle_exists(t, FP_COUNTER_INDEX, present) != FP_OK) return FP_ERROR;
    if (!*present) return FP_OK;
    TSS2_RC rc = t->TR_FromTPMPublic(t->ctx, FP_COUNTER_INDEX, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE, nv);
    if (rc != 0) return tpm_fail(t, rc, "the counter");
    void *pub = NULL, *nm = NULL;
    rc = t->NV_ReadPublic(t->ctx, *nv, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE, &pub, &nm);
    if (rc != 0) return tpm_fail(t, rc, "NV_ReadPublic");
    uint8_t got[256], namebuf[128];
    size_t got_n = 0, name_n = 0;
    int r = wire_out(t, W_NV_PUBLIC, pub, got, sizeof got, &got_n);
    if (r == FP_OK) r = wire_out(t, W_NAME, nm, namebuf, sizeof namebuf, &name_n);
    t->Free(pub);
    t->Free(nm);
    if (r != FP_OK) return r;
    wbuf plain = {0}, done = {0};
    put_counter_public(&plain, COUNTER_ATTRS);
    put_counter_public(&done, COUNTER_ATTRS | TPMA_NV_WRITTEN);
    if (plain.bad || done.bad) return FP_ERROR;
    *written = got_n == done.n && memcmp(got, done.b, got_n) == 0;
    if (!*written && !(got_n == plain.n && memcmp(got, plain.b, got_n) == 0))
        return fail(t, FP_ERROR, "NV index 0x%x is in use by something else", FP_COUNTER_INDEX);
    if (name) {
        if (name_n < 2 || name_n - 2 > cap) return fail(t, FP_ERROR, "the counter's name");
        memcpy(name, namebuf + 2, name_n - 2);
        *len = name_n - 2;
    }
    return FP_OK;
}

static int counter_value(fp_tpm *t, ESYS_TR nv, uint64_t *value)
{
    void *data = NULL;
    uint8_t b[64];
    size_t n = 0;
    const TSS2_RC rc = t->NV_Read(t->ctx, nv, nv, ESYS_TR_PASSWORD, ESYS_TR_NONE, ESYS_TR_NONE, 8, 0, &data);
    if (rc != 0) return tpm_fail(t, rc, "NV_Read");
    const int r = wire_out(t, W_MAX_NV, data, b, sizeof b, &n);
    t->Free(data);
    if (r != FP_OK) return r;
    if (n != 10) return fail(t, FP_ERROR, "the counter isn't 8 bytes");
    *value = (uint64_t)get32(b + 2) << 32 | get32(b + 6);
    return FP_OK;
}

int fp_counter_read(fp_tpm *t, int *present, uint64_t *value, uint8_t *name, size_t cap, size_t *len)
{
    ESYS_TR nv = ESYS_TR_NONE;
    int written = 0;
    *value = 0;
    int r = counter_open(t, present, &nv, &written, name, cap, len);
    if (r == FP_OK && *present && written) r = counter_value(t, nv, value);
    if (nv != ESYS_TR_NONE) t->TR_Close(t->ctx, &nv);
    return r;
}

static int counter_increment(fp_tpm *t, ESYS_TR nv)
{
    /* TPM2_NV_Increment (Part 3, 31.8): a counter never written starts at the
     * highest value any counter on this chip has had, so it never repeats one */
    const TSS2_RC rc = t->NV_Increment(t->ctx, nv, nv, ESYS_TR_PASSWORD, ESYS_TR_NONE, ESYS_TR_NONE);
    return rc ? tpm_fail(t, rc, "NV_Increment") : FP_OK;
}

int fp_counter_advance(fp_tpm *t, uint64_t *value, uint8_t *name, size_t cap, size_t *len)
{
    ESYS_TR nv = ESYS_TR_NONE;
    int present = 0, written = 0;
    int r = counter_open(t, &present, &nv, &written, NULL, 0, NULL);
    if (r == FP_OK && !present) {
        /* TPM2_NV_DefineSpace (Part 3, 31.3), under the owner hierarchy (its auth: empty) */
        wbuf pub = {0}, auth = {0};
        put_counter_public(&pub, COUNTER_ATTRS);
        put16(&auth, 0);
        void *p = wire_in_w(t, W_NV_PUBLIC, &pub), *a = wire_in_w(t, W_AUTH, &auth);
        if (!p || !a) r = FP_ERROR;
        else {
            const TSS2_RC rc = t->NV_DefineSpace(t->ctx, ESYS_TR_RH_OWNER, ESYS_TR_PASSWORD, ESYS_TR_NONE,
                                                 ESYS_TR_NONE, a, p, &nv);
            if (rc != 0) r = tpm_fail(t, rc, "NV_DefineSpace (the owner hierarchy's password may be set)");
        }
        free(p);
        free(a);
    }
    if (r == FP_OK) r = counter_increment(t, nv);
    if (nv != ESYS_TR_NONE) t->TR_Close(t->ctx, &nv);
    if (r != FP_OK) return r;
    /* Read back: written now, so its name (which covers TPMA_NV_WRITTEN) is final */
    r = fp_counter_read(t, &present, value, name, cap, len);
    if (r == FP_OK && !present) r = fail(t, FP_ERROR, "the counter went away");
    return r;
}

int fp_counter_end(fp_tpm *t, int *found)
{
    ESYS_TR nv = ESYS_TR_NONE;
    int written = 0;
    int r = counter_open(t, found, &nv, &written, NULL, 0, NULL);
    if (r != FP_OK || !*found) return r;
    /* Moved on first: should the deletion fail, the value the pass needs is gone all the same */
    const int inc = counter_increment(t, nv);
    /* TPM2_NV_UndefineSpace (Part 3, 31.4): the chip keeps the counter's last
     * value as its highest, so the index defined again starts above it */
    const TSS2_RC rc = t->NV_UndefineSpace(t->ctx, ESYS_TR_RH_OWNER, nv, ESYS_TR_PASSWORD, ESYS_TR_NONE, ESYS_TR_NONE);
    if (rc != 0) {
        t->TR_Close(t->ctx, &nv);
        r = tpm_fail(t, rc, "NV_UndefineSpace");
        return inc == FP_OK ? fail(t, FP_ERROR, "the counter moved on but stays defined (%s)", fp_error(t)) : r;
    }
    return inc;
}

/* ---- the PCR key ------------------------------------------------------------------- */

int fp_pcr_key(const uint8_t *modulus, size_t modulus_len, uint32_t exponent,
               uint8_t *tpmt_public, size_t cap, size_t *len, uint8_t name[34])
{
    if (modulus_len != 256 && modulus_len != 384 && modulus_len != 512) return FP_ERROR;
    /* TPMT_PUBLIC (Part 2, 12.2.4) of an RSA public key for TPM2_LoadExternal,
     * as systemd writes it: restricted to nothing, no scheme (the signature
     * names its own), exponent 0 meaning the default 65537 */
    wbuf w = {0};
    put16(&w, TPM_ALG_RSA);
    put16(&w, TPM_ALG_SHA256);
    put32(&w, TPMA_OBJECT_DECRYPT | TPMA_OBJECT_SIGN_ENCRYPT | TPMA_OBJECT_USERWITHAUTH);
    put16(&w, 0);                               /* authPolicy: none */
    put16(&w, TPM_ALG_NULL);                    /* TPMS_RSA_PARMS: symmetric */
    put16(&w, TPM_ALG_NULL);                    /*                 scheme */
    put16(&w, (uint16_t)(modulus_len * 8));     /*                 keyBits */
    put32(&w, exponent == 65537 ? 0 : exponent);/*                 exponent */
    put2b(&w, modulus, modulus_len);            /* unique: the modulus */
    if (w.bad || w.n > cap) return FP_ERROR;
    memcpy(tpmt_public, w.b, w.n);
    *len = w.n;
    /* Its name (Part 1, 16): nameAlg, then the nameAlg digest of TPMT_PUBLIC */
    name[0] = 0x00;
    name[1] = 0x0B;
    return fp_sha256(w.b, w.n, name + 2) == 0 ? FP_OK : FP_ERROR;
}

/* ---- the policy, as formulas ------------------------------------------------------- */

int fp_policy_digest(const uint8_t key_name[34], const uint8_t *nv_name, size_t nv_name_len,
                     uint64_t count, int with_pin, uint8_t out[32])
{
    uint8_t d[32] = {0}, zero_pcr[32] = {0}, h[32];
    wbuf w;

    /* 1. TPM2_PolicyAuthorize (Part 3, 23.16). The session's digest has
     *    reached a PCR 11 policy that Zirah's key signed; the chip then resets
     *    it and continues from the key's name, so every signed PCR 11 value
     *    leads to the same digest from here on:
     *      d = H(0...0 || TPM_CC_PolicyAuthorize || keySign.name)
     *      d = H(d || policyRef)           policyRef: empty */
    memset(&w, 0, sizeof w);
    put(&w, d, 32);
    put32(&w, TPM_CC_PolicyAuthorize);
    put(&w, key_name, 34);
    if (H(&w, d) != 0) return FP_ERROR;
    memset(&w, 0, sizeof w);
    put(&w, d, 32);
    if (H(&w, d) != 0) return FP_ERROR;

    /* 2. TPM2_PolicyPCR (Part 3, 23.7) for PCR 12 at all zeros, nothing
     *    added to the start (the command line, SMBIOS, credentials, add-ons):
     *      d = H(d || TPM_CC_PolicyPCR || pcrs || H(PCR 12)) */
    if (fp_sha256(zero_pcr, 32, h) != 0) return FP_ERROR;
    memset(&w, 0, sizeof w);
    put(&w, d, 32);
    put32(&w, TPM_CC_PolicyPCR);
    put_pcr_selection(&w, 12);
    put(&w, h, 32);
    if (H(&w, d) != 0) return FP_ERROR;

    /* 3. TPM2_PolicyNV (Part 3, 23.9): Zirah's counter equal to `count`:
     *      args = H(operandB || offset || operation)
     *      d = H(d || TPM_CC_PolicyNV || args || nvIndex.name) */
    memset(&w, 0, sizeof w);
    put64(&w, count);              /* operandB: the counter's 8 bytes */
    put16(&w, 0);                  /* offset */
    put16(&w, TPM_EO_EQ);          /* operation */
    if (H(&w, h) != 0) return FP_ERROR;
    memset(&w, 0, sizeof w);
    put(&w, d, 32);
    put32(&w, TPM_CC_PolicyNV);
    put(&w, h, 32);
    put(&w, nv_name, nv_name_len);
    if (H(&w, d) != 0) return FP_ERROR;

    /* 4. TPM2_PolicyAuthValue (Part 3, 23.17), at Strict: the object's auth
     *    value (from the PIN) goes into the session's HMAC:
     *      d = H(d || TPM_CC_PolicyAuthValue) */
    if (with_pin) {
        memset(&w, 0, sizeof w);
        put(&w, d, 32);
        put32(&w, TPM_CC_PolicyAuthValue);
        if (H(&w, d) != 0) return FP_ERROR;
    }
    memcpy(out, d, 32);
    return FP_OK;
}

/* ---- sealing ---------------------------------------------------------------------- */

int fp_seal(fp_tpm *t, const uint8_t policy[32], const uint8_t *secret, size_t secret_len,
            const char *pin, fp_blob *blob)
{
    ESYS_TR srk = ESYS_TR_NONE, session = ESYS_TR_NONE;
    void *sym = NULL, *sens = NULL, *pub = NULL, *outside = NULL, *creation_pcrs = NULL;
    void *out_priv = NULL, *out_pub = NULL, *cdata = NULL, *chash = NULL, *cticket = NULL;
    wbuf w = {0};
    uint8_t auth[32];
    size_t auth_len = 0;
    int r = FP_ERROR;
    TSS2_RC rc;

    const int with_pin = pin && *pin;
    if (secret_len == 0 || secret_len > 128) return fail(t, FP_ERROR, "the key to seal");
    if (with_pin && pin_auth(pin, auth, &auth_len) != 0) return FP_ERROR;
    if (srk_handle(t, &srk) != FP_OK) return FP_ERROR;

    /* A session salted with the storage root key, encrypting the first
     * parameter (the key and PIN in TPM2B_SENSITIVE_CREATE) on its way in */
    put_aes128cfb(&w);
    sym = wire_in_w(t, W_SYMDEF, &w);
    if (!sym) goto out;
    rc = t->StartAuthSession(t->ctx, srk, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE, NULL, TPM_SE_HMAC,
                             sym, TPM_ALG_SHA256, &session);
    if (rc != 0) { r = tpm_fail(t, rc, "StartAuthSession"); goto out; }
    rc = t->TRSess_SetAttributes(t->ctx, session, TPMA_SESSION_DECRYPT | TPMA_SESSION_CONTINUESESSION, 0xff);
    if (rc != 0) { r = tpm_fail(t, rc, "TRSess_SetAttributes"); goto out; }

    /* TPM2B_SENSITIVE_CREATE (Part 2, 11.1.15): userAuth (the PIN's auth value), data (the key) */
    {
        wbuf inner = {0};
        memset(&w, 0, sizeof w);
        put2b(&inner, auth, auth_len);
        put2b(&inner, secret, secret_len);
        put2b(&w, inner.b, inner.n);
        if (inner.bad) w.bad = 1;
        sens = wire_in_w(t, W_SENS_CREATE, &w);
        explicit_bzero(&inner, sizeof inner);
        explicit_bzero(&w, sizeof w);
        if (!sens) goto out;
    }
    /* TPM2B_PUBLIC (Part 2, 12.2.5) of a sealed data object: KEYEDHASH with no
     * scheme, bound to this chip and parent, used only through its policy (no
     * USERWITHAUTH). Without a PIN, outside the dictionary-attack counting
     * (a wrong policy isn't a guess); with one, inside it. */
    {
        wbuf inner = {0};
        uint32_t attrs = TPMA_OBJECT_FIXEDTPM | TPMA_OBJECT_FIXEDPARENT;
        if (!with_pin) attrs |= TPMA_OBJECT_NODA;
        put16(&inner, TPM_ALG_KEYEDHASH);
        put16(&inner, TPM_ALG_SHA256);
        put32(&inner, attrs);
        put2b(&inner, policy, 32);   /* authPolicy */
        put16(&inner, TPM_ALG_NULL); /* TPMS_KEYEDHASH_PARMS: scheme */
        put16(&inner, 0);            /* unique: empty */
        memset(&w, 0, sizeof w);
        put2b(&w, inner.b, inner.n);
        if (inner.bad) w.bad = 1;
        pub = wire_in_w(t, W_PUBLIC, &w);
        if (!pub) goto out;
    }
    memset(&w, 0, sizeof w);
    put16(&w, 0);
    outside = wire_in_w(t, W_DATA, &w);
    memset(&w, 0, sizeof w);
    put32(&w, 0);
    creation_pcrs = wire_in_w(t, W_PCRSEL, &w);
    if (!outside || !creation_pcrs) goto out;

    /* TPM2_Create (Part 3, 12.1) under the storage root key (its auth: empty) */
    rc = t->Create(t->ctx, srk, session, ESYS_TR_NONE, ESYS_TR_NONE, sens, pub, outside, creation_pcrs,
                   &out_priv, &out_pub, &cdata, &chash, &cticket);
    if (rc != 0) { r = tpm_fail(t, rc, "Create"); goto out; }
    if (wire_out(t, W_PRIVATE, out_priv, blob->priv, sizeof blob->priv, &blob->priv_len) != FP_OK) goto out;
    if (wire_out(t, W_PUBLIC, out_pub, blob->pub, sizeof blob->pub, &blob->pub_len) != FP_OK) goto out;
    r = FP_OK;
out:
    explicit_bzero(auth, sizeof auth);
    free_secret(sens);
    free(sym);
    free(pub);
    free(outside);
    free(creation_pcrs);
    if (out_priv) t->Free(out_priv);
    if (out_pub) t->Free(out_pub);
    if (cdata) t->Free(cdata);
    if (chash) t->Free(chash);
    if (cticket) t->Free(cticket);
    if (session != ESYS_TR_NONE) t->FlushContext(t->ctx, session);
    if (srk != ESYS_TR_NONE) t->TR_Close(t->ctx, &srk);
    return r;
}

/* ---- the policy, as commands ----------------------------------------------------- */

static int policy_digest_now(fp_tpm *t, ESYS_TR session, uint8_t out[32])
{
    void *dg = NULL;
    uint8_t b[64];
    size_t n = 0;
    const TSS2_RC rc = t->PolicyGetDigest(t->ctx, session, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE, &dg);
    if (rc != 0) return tpm_fail(t, rc, "PolicyGetDigest");
    const int r = wire_out(t, W_DIGEST, dg, b, sizeof b, &n);
    t->Free(dg);
    if (r != FP_OK) return r;
    if (n != 34) return fail(t, FP_ERROR, "a policy digest that isn't SHA-256");
    memcpy(out, b + 2, 32);
    return FP_OK;
}

/* TPM2_PolicyPCR for one PCR at its current value (pcrDigest empty: the chip uses what it has) */
static int policy_pcr(fp_tpm *t, ESYS_TR session, unsigned pcr)
{
    wbuf sel = {0}, empty = {0};
    put_pcr_selection(&sel, pcr);
    put16(&empty, 0);
    void *s = wire_in_w(t, W_PCRSEL, &sel), *e = wire_in_w(t, W_DIGEST, &empty);
    int r = FP_ERROR;
    if (s && e) {
        const TSS2_RC rc = t->PolicyPCR(t->ctx, session, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE, e, s);
        r = rc ? tpm_fail(t, rc, "PolicyPCR") : FP_OK;
    }
    free(s);
    free(e);
    return r;
}

/* Steps 1 to 4 of fp_policy_digest, run by the chip in a policy session
 * salted with the storage root key. The session is left open for the unseal. */
static int run_policy(fp_tpm *t, const fp_unseal_args *a, ESYS_TR srk, ESYS_TR *session_out, uint8_t digest[32])
{
    ESYS_TR session = ESYS_TR_NONE, key = ESYS_TR_NONE, nv = ESYS_TR_NONE;
    void *sym = NULL, *keypub = NULL, *ahash = NULL, *sig = NULL, *approved = NULL, *ref = NULL;
    void *keyname = NULL, *ticket = NULL, *operand = NULL;
    uint8_t pcr11[32], h[32];
    const fp_signature *found = NULL;
    wbuf w = {0};
    int r = FP_ERROR;
    TSS2_RC rc;

    put_aes128cfb(&w);
    sym = wire_in_w(t, W_SYMDEF, &w);
    if (!sym) goto out;
    rc = t->StartAuthSession(t->ctx, srk, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE, NULL, TPM_SE_POLICY,
                             sym, TPM_ALG_SHA256, &session);
    if (rc != 0) { r = tpm_fail(t, rc, "StartAuthSession"); goto out; }

    /* 1a. TPM2_PolicyPCR for PCR 11 as it is now: the digest this reaches is
     *     what Zirah's key signed for the UKI's "enter-initrd" phase, if this
     *     is a Zirah start file in its initrd */
    if ((r = policy_pcr(t, session, 11)) != FP_OK) goto out;
    test_race(t, "policy");
    if ((r = policy_digest_now(t, session, pcr11)) != FP_OK) goto out;
    for (size_t i = 0; i < a->n_sigs; i++)
        if (memcmp(a->sigs[i].pol, pcr11, 32) == 0) { found = &a->sigs[i]; break; }
    if (!found) { r = fail(t, FP_REFUSED, "PCR 11 isn't a value Zirah's key signed (not a Zirah start, or after the disk was opened)"); goto out; }

    /* 1b. TPM2_LoadExternal (Part 3, 12.3) of the key's public half, in the
     *     owner hierarchy (a key in the null hierarchy gets no usable ticket),
     *     and TPM2_VerifySignature (Part 3, 20.1) of the signature over
     *     H(approvedPolicy || policyRef): a ticket for PolicyAuthorize */
    memset(&w, 0, sizeof w);
    put2b(&w, a->key_public, a->key_public_len);
    keypub = wire_in_w(t, W_PUBLIC, &w);
    if (!keypub) goto out;
    rc = t->LoadExternal(t->ctx, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE, NULL, keypub, ESYS_TR_RH_OWNER, &key);
    if (rc != 0) { r = tpm_fail(t, rc, "LoadExternal"); goto out; }
    if (fp_sha256(pcr11, 32, h) != 0) goto out;
    memset(&w, 0, sizeof w);
    put2b(&w, h, 32);
    ahash = wire_in_w(t, W_DIGEST, &w);
    memset(&w, 0, sizeof w);
    put16(&w, TPM_ALG_RSASSA);             /* TPMT_SIGNATURE (Part 2, 11.3.4): RSASSA-PKCS1-v1_5 */
    put16(&w, TPM_ALG_SHA256);             /*   its hash */
    put2b(&w, found->sig, found->sig_len); /*   the signature */
    sig = wire_in_w(t, W_SIGNATURE, &w);
    if (!ahash || !sig) goto out;
    rc = t->VerifySignature(t->ctx, key, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE, ahash, sig, &ticket);
    if (rc != 0) { r = fail(t, FP_REFUSED, "the PCR 11 signature doesn't verify (TPM response 0x%x)", rc); goto out; }

    /* 1c. TPM2_PolicyAuthorize (Part 3, 23.16): approvedPolicy = the PCR 11
     *     digest, policyRef empty, keySign = the key's name */
    {
        void *nm = NULL;
        rc = t->TR_GetName(t->ctx, key, &nm);
        if (rc != 0) { r = tpm_fail(t, rc, "TR_GetName"); goto out; }
        keyname = nm;
    }
    memset(&w, 0, sizeof w);
    put2b(&w, pcr11, 32);
    approved = wire_in_w(t, W_DIGEST, &w);
    memset(&w, 0, sizeof w);
    put16(&w, 0);
    ref = wire_in_w(t, W_NONCE, &w);
    if (!approved || !ref) { r = FP_ERROR; goto out; }
    rc = t->PolicyAuthorize(t->ctx, session, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE, approved, ref, keyname, ticket);
    if (rc != 0) { r = tpm_fail(t, rc, "PolicyAuthorize"); goto out; }

    /* 2. TPM2_PolicyPCR for PCR 12 as it is now: the sealed policy has it at zero */
    if ((r = policy_pcr(t, session, 12)) != FP_OK) goto out;

    /* 3. TPM2_PolicyNV (Part 3, 23.9): Zirah's counter equal to the pass's
     *    value, read with the counter's own (empty) auth value. A counter
     *    moved on (or deleted and defined again) fails here. */
    {
        int present = 0, written = 0;
        if ((r = counter_open(t, &present, &nv, &written, NULL, 0, NULL)) != FP_OK) goto out;
        if (!present || !written) { r = fail(t, FP_REFUSED, "the pass's counter is gone: the pass ended"); goto out; }
    }
    memset(&w, 0, sizeof w);
    put16(&w, 8);
    put32(&w, (uint32_t)(a->count >> 32));
    put32(&w, (uint32_t)a->count);
    operand = wire_in_w(t, W_OPERAND, &w);
    if (!operand) { r = FP_ERROR; goto out; }
    rc = t->PolicyNV(t->ctx, nv, nv, session, ESYS_TR_PASSWORD, ESYS_TR_NONE, ESYS_TR_NONE, operand, 0, TPM_EO_EQ);
    if (rc != 0) {
        const int c = rc_class(rc);
        r = c == FP_RETRY ? tpm_fail(t, rc, "PolicyNV")
                          : fail(t, c == FP_ERROR ? FP_ERROR : FP_REFUSED, "the counter has moved on: the pass ended (TPM response 0x%x)", rc);
        goto out;
    }

    /* 4. TPM2_PolicyAuthValue (Part 3, 23.17), at Strict */
    if (a->with_pin) {
        rc = t->PolicyAuthValue(t->ctx, session, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE);
        if (rc != 0) { r = tpm_fail(t, rc, "PolicyAuthValue"); goto out; }
    }
    if ((r = policy_digest_now(t, session, digest)) != FP_OK) goto out;
    *session_out = session;
    session = ESYS_TR_NONE;
    r = FP_OK;
out:
    free(sym);
    free(keypub);
    free(ahash);
    free(sig);
    free(approved);
    free(ref);
    free(operand);
    if (keyname) t->Free(keyname);
    if (ticket) t->Free(ticket);
    if (key != ESYS_TR_NONE) t->FlushContext(t->ctx, key);
    if (nv != ESYS_TR_NONE) t->TR_Close(t->ctx, &nv);
    if (session != ESYS_TR_NONE) t->FlushContext(t->ctx, session);
    return r;
}

int fp_session_digest(fp_tpm *t, const fp_unseal_args *a, uint8_t out[32])
{
    ESYS_TR srk = ESYS_TR_NONE, session = ESYS_TR_NONE;
    int r = FP_ERROR;
    if (srk_handle(t, &srk) != FP_OK) return FP_ERROR;
    for (int race = 0; race < kRaceTries; race++) {
        r = run_policy(t, a, srk, &session, out);
        if (session != ESYS_TR_NONE) { t->FlushContext(t->ctx, session); session = ESYS_TR_NONE; }
        if (r != FP_RETRY) break;
        pause_ms(kRacePauseMs);
    }
    t->TR_Close(t->ctx, &srk);
    return r == FP_RETRY ? fail(t, FP_REFUSED, "PCRs kept changing during the policy session") : r;
}

/* ---- unsealing -------------------------------------------------------------------- */

int fp_unseal(fp_tpm *t, const fp_unseal_args *a, uint8_t *secret, size_t cap, size_t *len)
{
    ESYS_TR srk = ESYS_TR_NONE;
    void *priv = NULL, *pub = NULL;
    int r = FP_ERROR, pin_tries = 0, races = 0, have_pin = 0;
    char pin[64];
    uint8_t auth[34];        /* the PIN's TPM2B_AUTH, kept across PCR-change retries only */
    size_t auth_len = 0;

    if (srk_handle(t, &srk) != FP_OK) return FP_ERROR;
    priv = wire_in(t, W_PRIVATE, a->blob->priv, a->blob->priv_len);
    pub = wire_in(t, W_PUBLIC, a->blob->pub, a->blob->pub_len);
    if (!priv || !pub) goto out;

    for (;;) {
        ESYS_TR session = ESYS_TR_NONE, obj = ESYS_TR_NONE;
        uint8_t digest[32];
        void *out_data = NULL;
        TSS2_RC rc;

        /* The policy first: if the chip's digest isn't the pass's, unsealing
         * can't work, and no PIN is asked for nothing */
        r = run_policy(t, a, srk, &session, digest);
        if (r == FP_RETRY) goto race;
        if (r != FP_OK) goto out;
        if (memcmp(digest, a->policy, 32) != 0) {
            t->FlushContext(t->ctx, session);
            r = fail(t, FP_REFUSED, "this start doesn't fit the pass (PCR 12 isn't zero, or another policy)");
            goto out;
        }
        if (a->with_pin && !have_pin) {
            int locked = 0;
            if (fp_in_lockout(t, &locked) == FP_OK && locked) {
                t->FlushContext(t->ctx, session);
                r = fail(t, FP_LOCKOUT, "the chip is locked out after too many wrong PINs");
                goto out;
            }
            if (!a->ask_pin || a->ask_pin(a->ask_ctx, pin_tries, pin, sizeof pin) != 0) {
                t->FlushContext(t->ctx, session);
                r = fail(t, FP_BADPIN, pin_tries ? "the PIN wasn't right" : "no PIN was typed");
                goto out;
            }
            /* TPM2B_AUTH for the object (its size, then the auth value) */
            uint8_t raw[32];
            size_t n = 0;
            const int pr = pin_auth(pin, raw, &n);
            explicit_bzero(pin, sizeof pin);
            if (pr != 0) { t->FlushContext(t->ctx, session); r = FP_ERROR; goto out; }
            auth[0] = 0;
            auth[1] = (uint8_t)n;
            memcpy(auth + 2, raw, n);
            auth_len = n + 2;
            explicit_bzero(raw, sizeof raw);
            have_pin = 1;
            /* Asking took the person's time, and PCRs may have moved meanwhile:
             * a fresh session for the unseal, the PIN kept */
            t->FlushContext(t->ctx, session);
            continue;
        }

        /* TPM2_Load (Part 3, 12.2) under the storage root key (its auth: empty) */
        rc = t->Load(t->ctx, srk, ESYS_TR_PASSWORD, ESYS_TR_NONE, ESYS_TR_NONE, priv, pub, &obj);
        if (rc != 0) {
            t->FlushContext(t->ctx, session);
            r = fail(t, rc_class(rc) == FP_ERROR ? FP_ERROR : FP_REFUSED, "the pass can't be loaded on this chip (TPM response 0x%x)", rc);
            goto out;
        }
        if (a->with_pin) {
            void *ta = wire_in(t, W_AUTH, auth, auth_len);
            rc = ta ? t->TR_SetAuth(t->ctx, obj, ta) : 1;
            free_secret(ta);
            if (rc != 0) { t->FlushContext(t->ctx, obj); t->FlushContext(t->ctx, session); r = FP_ERROR; goto out; }
        }
        test_race(t, "unseal");
        /* TPM2_Unseal (Part 3, 12.7) in the policy session, the response
         * encrypted with the session's key (salted: only this chip and this
         * program know it); the session ends with it */
        rc = t->TRSess_SetAttributes(t->ctx, session, TPMA_SESSION_ENCRYPT, 0xff);
        if (rc == 0) rc = t->Unseal(t->ctx, obj, session, ESYS_TR_NONE, ESYS_TR_NONE, &out_data);
        t->FlushContext(t->ctx, obj);
        if (rc == 0) {
            uint8_t b[256];
            size_t n = 0;
            r = wire_out(t, W_SENS_DATA, out_data, b, sizeof b, &n);
            explicit_bzero(out_data, n);   /* (the struct holds at least what was written out) */
            t->Free(out_data);
            if (r == FP_OK && (n < 3 || n - 2 > cap)) r = fail(t, FP_ERROR, "the sealed key's size");
            if (r == FP_OK) {
                memcpy(secret, b + 2, n - 2);
                *len = n - 2;
            }
            explicit_bzero(b, sizeof b);
            goto out;
        }
        t->FlushContext(t->ctx, session);   /* (a failed command leaves the session open) */
        r = tpm_fail(t, rc, "Unseal");
        if (r == FP_RETRY) goto race;       /* checked before the PIN: not a wrong PIN, not counted */
        if (r == FP_BADPIN) {
            explicit_bzero(auth, sizeof auth);
            have_pin = 0;
            if (++pin_tries < a->max_tries) continue;
        }
        goto out;
race:
        /* A PCR moved during the session (see FP_RETRY): the same policy again in a new session */
        if (++races >= kRaceTries) {
            r = fail(t, FP_REFUSED, "PCRs kept changing during the policy session (%d tries)", races);
            goto out;
        }
        fprintf(stderr, "zirah-pass-tpm: a PCR changed during the policy session; trying again (%d of %d)\n", races, kRaceTries - 1);
        pause_ms(kRacePauseMs);
    }
out:
    explicit_bzero(pin, sizeof pin);
    explicit_bzero(auth, sizeof auth);
    free(priv);
    free(pub);
    t->TR_Close(t->ctx, &srk);
    return r;
}
