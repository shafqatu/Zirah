/* Zirah's firmware pass, the security chip's side (firmware-pass-tpm.c).
 *
 * A firmware pass is a one-restart way into the encrypted disk for the start
 * right after a firmware update, which changes what Secure Boot measures (PCR
 * 7) and so locks out the disk's main chip slot. Its key is sealed in the
 * chip under a policy that leaves PCR 7 out and adds a monotonic counter:
 *
 *   PolicyAuthorize  PCR 11 as Zirah's initrd PCR key signed it (the UKI's .pcrsig)
 *   PolicyPCR        PCR 12 = 0 (nothing added to the start)
 *   PolicyNV         Zirah's NV counter == the value it had when the pass was made
 *   PolicyAuthValue  the PIN, at Strict
 *
 * The first start after the pass increments the counter (zirah-pass-end in
 * the initrd), and a TPM counter never goes back, not even when its index is
 * deleted and defined again. So a copy of the disk's header taken while the
 * pass existed opens nothing afterwards.
 *
 * Plain C, no Qt: it also runs in the initrd. libtss2-esys, libtss2-mu, the
 * TCTI and libcrypto are loaded with dlopen (no -dev packages needed): the
 * TPM's structures are written here as the TPM's own wire format (TPM 2.0
 * Library Part 2) and converted to and from libtss2's structs by libtss2-mu. */
#ifndef ZIRAH_FIRMWARE_PASS_TPM_H
#define ZIRAH_FIRMWARE_PASS_TPM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Zirah's NV counter. Owner range (TCG handle registry: 0x01000000-0x013FFFFF),
 * away from systemd-pcrlock's random picks (0x01800000-0x01BFFFFF). */
#define FP_COUNTER_INDEX 0x0100FE21u
/* The storage root key systemd-tpm2-setup keeps at its well-known handle */
#define FP_SRK_HANDLE 0x81000001u

enum {
    FP_OK = 0,
    FP_REFUSED = 1,  /* the chip said no: the policy doesn't hold (PCR 11, PCR 12, the counter) */
    FP_ERROR = 2,    /* no chip, a library missing, a malformed input */
    FP_BADPIN = 3,   /* the PIN wasn't right (the chip counts it towards its lockout) */
    FP_LOCKOUT = 4   /* the chip refuses PINs for now (dictionary-attack lockout) */
};

typedef struct fp_tpm fp_tpm;

/* A sealed pass: the object's public and private areas, as the chip made them */
typedef struct {
    uint8_t pub[1024];
    size_t pub_len;
    uint8_t priv[2048];
    size_t priv_len;
} fp_blob;

/* tcti: NULL for the kernel's resource manager (device:/dev/tpmrm0), or
 * "NAME:CONFIG" for tests (swtpm:host=127.0.0.1,port=2321) */
int fp_open(fp_tpm **out, const char *tcti);
void fp_close(fp_tpm *t);
/* The last failure, for messages */
const char *fp_error(const fp_tpm *t);

/* The storage root key's name (nameAlg + digest, as the chip reports it) */
int fp_srk_name(fp_tpm *t, uint8_t *name, size_t cap, size_t *len);

/* The chip is in its dictionary-attack lockout now */
int fp_in_lockout(fp_tpm *t, int *locked);

/* Zirah's counter: is it there (and Zirah's), its value and name */
int fp_counter_read(fp_tpm *t, int *present, uint64_t *value, uint8_t *name, size_t cap, size_t *len);
/* Moves it on: defined if missing, then incremented. The new value and name */
int fp_counter_advance(fp_tpm *t, uint64_t *value, uint8_t *name, size_t cap, size_t *len);
/* The end of a pass: incremented once more and deleted. *found: it was there */
int fp_counter_end(fp_tpm *t, int *found);

/* Zirah's initrd PCR public key (RSA: its modulus and public exponent) as a
 * TPMT_PUBLIC for TPM2_LoadExternal, and its TPM name */
int fp_pcr_key(const uint8_t *modulus, size_t modulus_len, uint32_t exponent,
               uint8_t *tpmt_public, size_t cap, size_t *len, uint8_t name[34]);

/* One entry of the UKI's .pcrsig: a policy digest for PCR 11 and its signature */
typedef struct {
    uint8_t pol[32];
    uint8_t sig[512];
    size_t sig_len;
} fp_signature;

/* The policy digest, computed without the chip (TPM 2.0 Part 3's formulas) */
int fp_policy_digest(const uint8_t key_name[34], const uint8_t *nv_name, size_t nv_name_len,
                     uint64_t count, int with_pin, uint8_t out[32]);

/* Seals `secret` under the storage root key with that policy (and the PIN) */
int fp_seal(fp_tpm *t, const uint8_t policy[32], const uint8_t *secret, size_t secret_len,
            const char *pin, fp_blob *blob);

/* What unsealing needs: the pass, its expected policy digest, the counter
 * value, the key and signature from the UKI (systemd-stub's /.extra/), and
 * the PIN when the pass has one (ask_pin: called before each try, returns
 * the PIN in buf, or -1 to give up) */
typedef struct {
    const fp_blob *blob;
    uint8_t policy[32];
    uint64_t count;
    int with_pin;
    const uint8_t *key_public;  /* TPMT_PUBLIC from fp_pcr_key */
    size_t key_public_len;
    const fp_signature *sigs;   /* the .pcrsig entries for PCR 11 */
    size_t n_sigs;
    int (*ask_pin)(void *ctx, int attempt, char *buf, size_t cap);
    void *ask_ctx;
    int max_tries;
} fp_unseal_args;

int fp_unseal(fp_tpm *t, const fp_unseal_args *a, uint8_t *secret, size_t cap, size_t *len);

/* The digest a policy session reaches for these arguments, without the PIN
 * asked or anything unsealed (for tests) */
int fp_session_digest(fp_tpm *t, const fp_unseal_args *a, uint8_t out[32]);

/* SHA-256 through libcrypto (loaded on first use) */
int fp_sha256(const void *data, size_t len, uint8_t out[32]);

#ifdef __cplusplus
}
#endif

#endif
