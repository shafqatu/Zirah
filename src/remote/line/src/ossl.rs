//! OpenSSL 3.5's libcrypto, for the two things rustls and ring don't do:
//! the hybrid key exchange X25519MLKEM768 (TLS's group 0x11EC, OpenSSL's
//! own KEM of that name, with TLS's own encoding) and ML-DSA-65 signatures.
//! The app also checks Zirah's signed release lists with it (Ed25519, the
//! SHA-2 hashes, ML-DSA-65 with a context string; remote-app's signed.rs).
//! Only the few calls needed, declared here (no bindgen, no openssl crate).
#![allow(non_camel_case_types)]

use std::ffi::{c_char, c_int, c_uint, c_void, CStr};
use std::ptr;

#[repr(C)]
pub struct EVP_PKEY {
    _p: [u8; 0],
}
#[repr(C)]
pub struct EVP_PKEY_CTX {
    _p: [u8; 0],
}
#[repr(C)]
pub struct EVP_MD_CTX {
    _p: [u8; 0],
}
#[repr(C)]
pub struct OSSL_LIB_CTX {
    _p: [u8; 0],
}
#[repr(C)]
struct OSSL_PARAM {
    key: *const c_char,
    data_type: c_uint,
    data: *mut c_void,
    data_size: usize,
    return_size: usize,
}


extern "C" {
    fn EVP_PKEY_CTX_new_from_name(libctx: *mut OSSL_LIB_CTX, name: *const c_char, propq: *const c_char) -> *mut EVP_PKEY_CTX;
    fn EVP_PKEY_CTX_new_from_pkey(libctx: *mut OSSL_LIB_CTX, pkey: *mut EVP_PKEY, propq: *const c_char) -> *mut EVP_PKEY_CTX;
    fn EVP_PKEY_CTX_free(ctx: *mut EVP_PKEY_CTX);
    fn EVP_PKEY_keygen_init(ctx: *mut EVP_PKEY_CTX) -> c_int;
    fn EVP_PKEY_generate(ctx: *mut EVP_PKEY_CTX, ppkey: *mut *mut EVP_PKEY) -> c_int;
    fn EVP_PKEY_free(pkey: *mut EVP_PKEY);
    fn EVP_PKEY_get1_encoded_public_key(pkey: *mut EVP_PKEY, ppub: *mut *mut u8) -> usize;
    fn EVP_PKEY_paramgen_init(ctx: *mut EVP_PKEY_CTX) -> c_int;
    fn EVP_PKEY_paramgen(ctx: *mut EVP_PKEY_CTX, ppkey: *mut *mut EVP_PKEY) -> c_int;
    fn EVP_PKEY_set1_encoded_public_key(pkey: *mut EVP_PKEY, pub_: *const u8, publen: usize) -> c_int;
    fn EVP_PKEY_encapsulate_init(ctx: *mut EVP_PKEY_CTX, params: *const OSSL_PARAM) -> c_int;
    fn EVP_PKEY_encapsulate(ctx: *mut EVP_PKEY_CTX, wrapped: *mut u8, wrappedlen: *mut usize, genkey: *mut u8, genkeylen: *mut usize) -> c_int;
    fn EVP_PKEY_decapsulate_init(ctx: *mut EVP_PKEY_CTX, params: *const OSSL_PARAM) -> c_int;
    fn EVP_PKEY_decapsulate(ctx: *mut EVP_PKEY_CTX, unwrapped: *mut u8, unwrappedlen: *mut usize, wrapped: *const u8, wrappedlen: usize) -> c_int;
    fn EVP_PKEY_new_raw_private_key_ex(libctx: *mut OSSL_LIB_CTX, keytype: *const c_char, propq: *const c_char, key: *const u8, len: usize) -> *mut EVP_PKEY;
    fn EVP_PKEY_new_raw_public_key_ex(libctx: *mut OSSL_LIB_CTX, keytype: *const c_char, propq: *const c_char, key: *const u8, len: usize) -> *mut EVP_PKEY;
    fn EVP_PKEY_get_raw_private_key(pkey: *const EVP_PKEY, key: *mut u8, len: *mut usize) -> c_int;
    fn EVP_PKEY_get_raw_public_key(pkey: *const EVP_PKEY, key: *mut u8, len: *mut usize) -> c_int;
    fn EVP_MD_CTX_new() -> *mut EVP_MD_CTX;
    fn EVP_MD_CTX_free(ctx: *mut EVP_MD_CTX);
    fn EVP_DigestSignInit_ex(
        ctx: *mut EVP_MD_CTX,
        pctx: *mut *mut EVP_PKEY_CTX,
        mdname: *const c_char,
        libctx: *mut OSSL_LIB_CTX,
        props: *const c_char,
        pkey: *mut EVP_PKEY,
        params: *const OSSL_PARAM,
    ) -> c_int;
    fn EVP_DigestSign(ctx: *mut EVP_MD_CTX, sig: *mut u8, siglen: *mut usize, tbs: *const u8, tbslen: usize) -> c_int;
    fn EVP_DigestVerifyInit_ex(
        ctx: *mut EVP_MD_CTX,
        pctx: *mut *mut EVP_PKEY_CTX,
        mdname: *const c_char,
        libctx: *mut OSSL_LIB_CTX,
        props: *const c_char,
        pkey: *mut EVP_PKEY,
        params: *const OSSL_PARAM,
    ) -> c_int;
    fn EVP_DigestVerify(ctx: *mut EVP_MD_CTX, sig: *const u8, siglen: usize, tbs: *const u8, tbslen: usize) -> c_int;
    fn EVP_Q_digest(
        libctx: *mut OSSL_LIB_CTX,
        name: *const c_char,
        propq: *const c_char,
        data: *const c_void,
        datalen: usize,
        md: *mut u8,
        mdlen: *mut usize,
    ) -> c_int;
    fn CRYPTO_free(ptr: *mut c_void, file: *const c_char, line: c_int);
    fn ERR_clear_error();
    fn OpenSSL_version(t: c_int) -> *const c_char;
    fn OpenSSL_version_num() -> std::ffi::c_ulong;
}

const HYBRID: &CStr = c"X25519MLKEM768";
const MLDSA: &CStr = c"ML-DSA-65";
const ED25519: &CStr = c"ED25519";
/// OSSL_SIGNATURE_PARAM_CONTEXT_STRING, an octet string (OSSL_PARAM_OCTET_STRING)
const CONTEXT_STRING: &CStr = c"context-string";
const OSSL_PARAM_OCTET_STRING: c_uint = 5;
const OSSL_PARAM_UNMODIFIED: usize = usize::MAX;

/// Sizes of X25519MLKEM768 (draft-ietf-tls-ecdhe-mlkem): the app's share,
/// the Zirah's answer, the secret
pub const HYBRID_CLIENT_SHARE: usize = 1184 + 32;
pub const HYBRID_SERVER_SHARE: usize = 1088 + 32;
pub const HYBRID_SECRET: usize = 32 + 32;
/// ML-DSA-65 (FIPS 204)
pub const MLDSA_PUBLIC: usize = 1952;
pub const MLDSA_PRIVATE: usize = 4032;
pub const MLDSA_SIGNATURE: usize = 3309;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Error(pub &'static str);

impl std::fmt::Display for Error {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(f, "libcrypto: {}", self.0)
    }
}
impl std::error::Error for Error {}

fn fail<T>(what: &'static str) -> Result<T, Error> {
    unsafe { ERR_clear_error() };
    Err(Error(what))
}

/// libcrypto's version ("OpenSSL 3.5.10 1 Dec 2026"), and whether it's 3.5 or newer
pub fn version() -> (String, bool) {
    unsafe {
        let p = OpenSSL_version(0);
        let s = if p.is_null() { String::new() } else { CStr::from_ptr(p).to_string_lossy().into_owned() };
        (s, OpenSSL_version_num() >= 0x3050_0000)
    }
}

struct Pkey(*mut EVP_PKEY);
impl Drop for Pkey {
    fn drop(&mut self) {
        if !self.0.is_null() {
            unsafe { EVP_PKEY_free(self.0) }
        }
    }
}
// (libcrypto's keys may be used from any thread once made; each use here is its own call)
unsafe impl Send for Pkey {}
unsafe impl Sync for Pkey {}

struct Ctx(*mut EVP_PKEY_CTX);
impl Drop for Ctx {
    fn drop(&mut self) {
        if !self.0.is_null() {
            unsafe { EVP_PKEY_CTX_free(self.0) }
        }
    }
}

struct MdCtx(*mut EVP_MD_CTX);
impl Drop for MdCtx {
    fn drop(&mut self) {
        if !self.0.is_null() {
            unsafe { EVP_MD_CTX_free(self.0) }
        }
    }
}

fn generate(name: &CStr) -> Result<Pkey, Error> {
    unsafe {
        let ctx = Ctx(EVP_PKEY_CTX_new_from_name(ptr::null_mut(), name.as_ptr(), ptr::null()));
        if ctx.0.is_null() || EVP_PKEY_keygen_init(ctx.0) != 1 {
            return fail("can't make a key of that kind (is it OpenSSL 3.5?)");
        }
        let mut key = ptr::null_mut();
        if EVP_PKEY_generate(ctx.0, &mut key) != 1 || key.is_null() {
            return fail("making a key failed");
        }
        Ok(Pkey(key))
    }
}

// ---- X25519MLKEM768 ---------------------------------------------------------------

/// The app's half of the key exchange, between its share and the Zirah's answer
pub struct HybridOffer {
    key: Pkey,
    share: Vec<u8>,
}

impl HybridOffer {
    pub fn new() -> Result<Self, Error> {
        let key = generate(HYBRID)?;
        let share = unsafe {
            let mut p: *mut u8 = ptr::null_mut();
            let n = EVP_PKEY_get1_encoded_public_key(key.0, &mut p);
            if p.is_null() || n == 0 {
                return fail("no share from the new key");
            }
            let v = std::slice::from_raw_parts(p, n).to_vec();
            CRYPTO_free(p.cast(), c"ossl.rs".as_ptr(), 0);
            v
        };
        if share.len() != HYBRID_CLIENT_SHARE {
            return fail("the share isn't X25519MLKEM768's size");
        }
        Ok(Self { key, share })
    }

    pub fn share(&self) -> &[u8] {
        &self.share
    }

    /// The secret, from the Zirah's answer (ML-KEM's ciphertext and its X25519 key)
    pub fn finish(self, answer: &[u8]) -> Result<Vec<u8>, Error> {
        if answer.len() != HYBRID_SERVER_SHARE {
            return fail("the answer isn't X25519MLKEM768's size");
        }
        unsafe {
            let ctx = Ctx(EVP_PKEY_CTX_new_from_pkey(ptr::null_mut(), self.key.0, ptr::null()));
            if ctx.0.is_null() || EVP_PKEY_decapsulate_init(ctx.0, ptr::null()) != 1 {
                return fail("can't open the answer");
            }
            let mut n = 0usize;
            if EVP_PKEY_decapsulate(ctx.0, ptr::null_mut(), &mut n, answer.as_ptr(), answer.len()) != 1 || n != HYBRID_SECRET {
                return fail("the answer's secret isn't the right size");
            }
            let mut secret = vec![0u8; n];
            if EVP_PKEY_decapsulate(ctx.0, secret.as_mut_ptr(), &mut n, answer.as_ptr(), answer.len()) != 1 || n != HYBRID_SECRET {
                secret.fill(0);
                return fail("the answer doesn't open");
            }
            Ok(secret)
        }
    }
}

/// The Zirah's half: its answer to the app's share, and the secret
pub fn hybrid_answer(share: &[u8]) -> Result<(Vec<u8>, Vec<u8>), Error> {
    if share.len() != HYBRID_CLIENT_SHARE {
        return fail("the share isn't X25519MLKEM768's size");
    }
    unsafe {
        // As OpenSSL's own TLS reads a key share: an empty key of the kind, then its encoded public half
        let ctx = Ctx(EVP_PKEY_CTX_new_from_name(ptr::null_mut(), HYBRID.as_ptr(), ptr::null()));
        if ctx.0.is_null() || EVP_PKEY_paramgen_init(ctx.0) != 1 {
            return fail("can't read a share");
        }
        let mut peer = ptr::null_mut();
        if EVP_PKEY_paramgen(ctx.0, &mut peer) != 1 || peer.is_null() {
            return fail("can't read a share");
        }
        let peer = Pkey(peer);
        if EVP_PKEY_set1_encoded_public_key(peer.0, share.as_ptr(), share.len()) != 1 {
            ERR_clear_error();
            return fail("the share isn't a key");
        }
        let enc = Ctx(EVP_PKEY_CTX_new_from_pkey(ptr::null_mut(), peer.0, ptr::null()));
        if enc.0.is_null() || EVP_PKEY_encapsulate_init(enc.0, ptr::null()) != 1 {
            return fail("can't answer the share");
        }
        let (mut wl, mut sl) = (0usize, 0usize);
        if EVP_PKEY_encapsulate(enc.0, ptr::null_mut(), &mut wl, ptr::null_mut(), &mut sl) != 1 || wl != HYBRID_SERVER_SHARE || sl != HYBRID_SECRET {
            return fail("the answer isn't X25519MLKEM768's size");
        }
        let mut wrapped = vec![0u8; wl];
        let mut secret = vec![0u8; sl];
        if EVP_PKEY_encapsulate(enc.0, wrapped.as_mut_ptr(), &mut wl, secret.as_mut_ptr(), &mut sl) != 1 || wl != HYBRID_SERVER_SHARE || sl != HYBRID_SECRET {
            secret.fill(0);
            return fail("answering the share failed");
        }
        Ok((wrapped, secret))
    }
}

// ---- ML-DSA-65 --------------------------------------------------------------------

/// An ML-DSA-65 key of this computer's (the private half stays here)
pub struct MlDsaKey {
    key: Pkey,
}

impl MlDsaKey {
    pub fn generate() -> Result<Self, Error> {
        Ok(Self { key: generate(MLDSA)? })
    }

    pub fn from_private(raw: &[u8]) -> Result<Self, Error> {
        if raw.len() != MLDSA_PRIVATE {
            return fail("not an ML-DSA-65 private key");
        }
        let k = unsafe { EVP_PKEY_new_raw_private_key_ex(ptr::null_mut(), MLDSA.as_ptr(), ptr::null(), raw.as_ptr(), raw.len()) };
        if k.is_null() {
            return fail("not an ML-DSA-65 private key");
        }
        Ok(Self { key: Pkey(k) })
    }

    pub fn private(&self) -> Result<Vec<u8>, Error> {
        raw(&self.key, true, MLDSA_PRIVATE)
    }

    pub fn public(&self) -> Result<Vec<u8>, Error> {
        raw(&self.key, false, MLDSA_PUBLIC)
    }

    pub fn sign(&self, message: &[u8]) -> Result<Vec<u8>, Error> {
        self.sign_in(message, None)
    }

    /// The same with a context string (FIPS 204's ctx), as Zirah's release
    /// lists are signed ("zirah-images"): a signature for one context never
    /// passes for another
    pub fn sign_with_context(&self, message: &[u8], context: &[u8]) -> Result<Vec<u8>, Error> {
        if context.len() > 255 {
            return fail("an ML-DSA context string is 255 bytes at most");
        }
        self.sign_in(message, Some(context))
    }

    fn sign_in(&self, message: &[u8], context: Option<&[u8]>) -> Result<Vec<u8>, Error> {
        let params = context.map(context_params);
        let params_ptr = params.as_ref().map_or(ptr::null(), |p| p.as_ptr());
        unsafe {
            let md = MdCtx(EVP_MD_CTX_new());
            if md.0.is_null()
                || EVP_DigestSignInit_ex(md.0, ptr::null_mut(), ptr::null(), ptr::null_mut(), ptr::null(), self.key.0, params_ptr) != 1
            {
                return fail("can't sign with ML-DSA-65");
            }
            let mut n = 0usize;
            if EVP_DigestSign(md.0, ptr::null_mut(), &mut n, message.as_ptr(), message.len()) != 1 || n == 0 {
                return fail("can't sign with ML-DSA-65");
            }
            let mut sig = vec![0u8; n];
            if EVP_DigestSign(md.0, sig.as_mut_ptr(), &mut n, message.as_ptr(), message.len()) != 1 {
                return fail("signing failed");
            }
            sig.truncate(n);
            Ok(sig)
        }
    }
}

fn raw(key: &Pkey, private: bool, want: usize) -> Result<Vec<u8>, Error> {
    unsafe {
        let mut n = 0usize;
        let ok = if private {
            EVP_PKEY_get_raw_private_key(key.0, ptr::null_mut(), &mut n)
        } else {
            EVP_PKEY_get_raw_public_key(key.0, ptr::null_mut(), &mut n)
        };
        if ok != 1 || n != want {
            return fail("the key isn't ML-DSA-65's size");
        }
        let mut v = vec![0u8; n];
        let ok = if private {
            EVP_PKEY_get_raw_private_key(key.0, v.as_mut_ptr(), &mut n)
        } else {
            EVP_PKEY_get_raw_public_key(key.0, v.as_mut_ptr(), &mut n)
        };
        if ok != 1 {
            v.fill(0);
            return fail("can't read the key");
        }
        Ok(v)
    }
}

/// OSSL_PARAMs holding a context string: the string, then the end marker.
/// The string must outlive their use (it's borrowed, not copied).
fn context_params(context: &[u8]) -> [OSSL_PARAM; 2] {
    [
        OSSL_PARAM {
            key: CONTEXT_STRING.as_ptr(),
            data_type: OSSL_PARAM_OCTET_STRING,
            data: context.as_ptr() as *mut c_void,
            data_size: context.len(),
            return_size: OSSL_PARAM_UNMODIFIED,
        },
        OSSL_PARAM { key: ptr::null(), data_type: 0, data: ptr::null_mut(), data_size: 0, return_size: 0 },
    ]
}

/// Whether `signature` is ML-DSA-65's signature of `message` by `public`
pub fn mldsa_verify(public: &[u8], message: &[u8], signature: &[u8]) -> bool {
    verify(MLDSA, MLDSA_PUBLIC, MLDSA_SIGNATURE, public, message, signature, None)
}

/// The same for a signature made with a context string (FIPS 204's ctx,
/// 255 bytes at most): Zirah's release lists ("zirah-images")
pub fn mldsa_verify_with_context(public: &[u8], message: &[u8], signature: &[u8], context: &[u8]) -> bool {
    context.len() <= 255 && verify(MLDSA, MLDSA_PUBLIC, MLDSA_SIGNATURE, public, message, signature, Some(context))
}

/// Whether `signature` is the Ed25519 signature (RFC 8032, pure) of
/// `message` by the 32-byte key `public`
pub fn ed25519_verify(public: &[u8], message: &[u8], signature: &[u8]) -> bool {
    verify(ED25519, 32, 64, public, message, signature, None)
}

/// An Ed25519 signature of `message` by the key made from `seed`, and that
/// key's public half (for tests of signed lists: Zirah's own are made with GnuPG)
pub fn ed25519_sign(seed: &[u8; 32], message: &[u8]) -> Result<([u8; 32], [u8; 64]), Error> {
    unsafe {
        let k = EVP_PKEY_new_raw_private_key_ex(ptr::null_mut(), ED25519.as_ptr(), ptr::null(), seed.as_ptr(), seed.len());
        if k.is_null() {
            return fail("not an Ed25519 key");
        }
        let k = Pkey(k);
        let mut public = [0u8; 32];
        let mut n = public.len();
        if EVP_PKEY_get_raw_public_key(k.0, public.as_mut_ptr(), &mut n) != 1 || n != 32 {
            return fail("can't read the Ed25519 key");
        }
        let md = MdCtx(EVP_MD_CTX_new());
        if md.0.is_null() || EVP_DigestSignInit_ex(md.0, ptr::null_mut(), ptr::null(), ptr::null_mut(), ptr::null(), k.0, ptr::null()) != 1 {
            return fail("can't sign with Ed25519");
        }
        let mut sig = [0u8; 64];
        let mut n = sig.len();
        if EVP_DigestSign(md.0, sig.as_mut_ptr(), &mut n, message.as_ptr(), message.len()) != 1 || n != 64 {
            return fail("signing failed");
        }
        Ok((public, sig))
    }
}

/// A SHA-2 hash of `data`: `name` is "SHA256", "SHA384" or "SHA512"
pub fn sha2(name: &str, data: &[u8]) -> Option<Vec<u8>> {
    let (alg, len): (&CStr, usize) = match name {
        "SHA256" => (c"SHA256", 32),
        "SHA384" => (c"SHA384", 48),
        "SHA512" => (c"SHA512", 64),
        _ => return None,
    };
    let mut md = vec![0u8; 64];
    let mut n = 0usize;
    let ok = unsafe { EVP_Q_digest(ptr::null_mut(), alg.as_ptr(), ptr::null(), data.as_ptr() as *const c_void, data.len(), md.as_mut_ptr(), &mut n) };
    if ok != 1 || n != len {
        unsafe { ERR_clear_error() };
        return None;
    }
    md.truncate(n);
    Some(md)
}

/// One public-key signature check of `kind`, with its key and signature
/// sizes, and a context string where one was signed with
fn verify(kind: &CStr, public_len: usize, signature_len: usize, public: &[u8], message: &[u8], signature: &[u8], context: Option<&[u8]>) -> bool {
    if public.len() != public_len || signature.len() != signature_len {
        return false;
    }
    let params = context.map(context_params);
    let params_ptr = params.as_ref().map_or(ptr::null(), |p| p.as_ptr());
    unsafe {
        let k = EVP_PKEY_new_raw_public_key_ex(ptr::null_mut(), kind.as_ptr(), ptr::null(), public.as_ptr(), public.len());
        if k.is_null() {
            ERR_clear_error();
            return false;
        }
        let k = Pkey(k);
        let md = MdCtx(EVP_MD_CTX_new());
        if md.0.is_null() || EVP_DigestVerifyInit_ex(md.0, ptr::null_mut(), ptr::null(), ptr::null_mut(), ptr::null(), k.0, params_ptr) != 1 {
            ERR_clear_error();
            return false;
        }
        let ok = EVP_DigestVerify(md.0, signature.as_ptr(), signature.len(), message.as_ptr(), message.len()) == 1;
        ERR_clear_error();
        ok
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn hybrid_agrees() {
        let offer = HybridOffer::new().unwrap();
        let (answer, theirs) = hybrid_answer(offer.share()).unwrap();
        let ours = offer.finish(&answer).unwrap();
        assert_eq!(ours, theirs);
        assert_eq!(ours.len(), HYBRID_SECRET);
    }

    #[test]
    fn hybrid_refuses_wrong_sizes() {
        assert!(hybrid_answer(&[0u8; 32]).is_err());
        let offer = HybridOffer::new().unwrap();
        assert!(offer.finish(&[0u8; 1088]).is_err());
    }

    #[test]
    fn ed25519_signs_and_checks() {
        let (public, sig) = ed25519_sign(&[7u8; 32], b"zirah").unwrap();
        assert!(ed25519_verify(&public, b"zirah", &sig));
        assert!(!ed25519_verify(&public, b"zirax", &sig));
        let mut bent = sig;
        bent[10] ^= 1;
        assert!(!ed25519_verify(&public, b"zirah", &bent));
        assert!(!ed25519_verify(&public[..31], b"zirah", &sig));
        // RFC 8032's first test vector (an empty message)
        let seed: [u8; 32] = unhex("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60").try_into().unwrap();
        let (p, s) = ed25519_sign(&seed, b"").unwrap();
        assert_eq!(p.to_vec(), unhex("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a"));
        assert_eq!(s.to_vec(), unhex("e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"));
    }

    #[test]
    fn mldsa_context_strings_are_kept_apart() {
        let k = MlDsaKey::generate().unwrap();
        let public = k.public().unwrap();
        let sig = k.sign_with_context(b"list", b"zirah-images").unwrap();
        assert!(mldsa_verify_with_context(&public, b"list", &sig, b"zirah-images"));
        assert!(!mldsa_verify_with_context(&public, b"list", &sig, b"zirah-updates"));
        assert!(!mldsa_verify(&public, b"list", &sig));
        assert!(!mldsa_verify_with_context(&public, b"lisT", &sig, b"zirah-images"));
        // No context string is the empty one
        let plain = k.sign(b"list").unwrap();
        assert!(mldsa_verify_with_context(&public, b"list", &plain, b""));
        assert!(k.sign_with_context(b"list", &[0u8; 256]).is_err());
    }

    #[test]
    fn sha2_hashes() {
        assert_eq!(sha2("SHA256", b"abc").unwrap(), unhex("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
        assert_eq!(sha2("SHA384", b"abc").unwrap().len(), 48);
        assert_eq!(sha2("SHA512", b"abc").unwrap()[..4], unhex("ddaf35a1")[..]);
        assert!(sha2("MD5", b"abc").is_none());
    }

    fn unhex(h: &str) -> Vec<u8> {
        (0..h.len()).step_by(2).map(|i| u8::from_str_radix(&h[i..i + 2], 16).unwrap()).collect()
    }

    #[test]
    fn mldsa_signs_and_checks() {
        let k = MlDsaKey::generate().unwrap();
        let public = k.public().unwrap();
        let sig = k.sign(b"zirah").unwrap();
        assert_eq!(sig.len(), MLDSA_SIGNATURE);
        assert!(mldsa_verify(&public, b"zirah", &sig));
        assert!(!mldsa_verify(&public, b"zirax", &sig));
        let again = MlDsaKey::from_private(&k.private().unwrap()).unwrap();
        assert_eq!(again.public().unwrap(), public);
        assert!(mldsa_verify(&public, b"zirah", &again.sign(b"zirah").unwrap()));
    }
}
