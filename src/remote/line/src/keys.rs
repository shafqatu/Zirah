//! Who a computer is: an Ed25519 key (checked in TLS's handshake, as a raw
//! public key, RFC 7250) and an ML-DSA-65 key (signs each connection inside
//! the seal), made once and kept for years; and what the other side saved
//! of it at pairing.
use crate::ossl::{self, MlDsaKey};
use ring::rand::SystemRandom;
use ring::signature::{Ed25519KeyPair, KeyPair};
use serde::{Deserialize, Serialize};

pub const ED25519_PUBLIC: usize = 32;

/// SubjectPublicKeyInfo of an Ed25519 key (RFC 8410): this prefix, then the 32 bytes
const ED25519_SPKI_PREFIX: [u8; 12] = [0x30, 0x2a, 0x30, 0x05, 0x06, 0x03, 0x2b, 0x65, 0x70, 0x03, 0x21, 0x00];

pub fn spki_of(ed25519: &[u8; 32]) -> Vec<u8> {
    let mut v = ED25519_SPKI_PREFIX.to_vec();
    v.extend_from_slice(ed25519);
    v
}

pub fn ed25519_of_spki(spki: &[u8]) -> Option<[u8; 32]> {
    if spki.len() != 44 || spki[..12] != ED25519_SPKI_PREFIX {
        return None;
    }
    let mut k = [0u8; 32];
    k.copy_from_slice(&spki[12..]);
    Some(k)
}

/// The same bytes? In time that doesn't depend on where they differ
pub fn same(a: &[u8], b: &[u8]) -> bool {
    if a.len() != b.len() {
        return false;
    }
    let mut d = 0u8;
    for (x, y) in a.iter().zip(b) {
        d |= x ^ y;
    }
    std::hint::black_box(d) == 0
}

pub fn hex(bytes: &[u8]) -> String {
    const D: &[u8; 16] = b"0123456789abcdef";
    let mut s = String::with_capacity(bytes.len() * 2);
    for b in bytes {
        s.push(D[(b >> 4) as usize] as char);
        s.push(D[(b & 15) as usize] as char);
    }
    s
}

pub fn unhex(s: &str) -> Option<Vec<u8>> {
    let b = s.as_bytes();
    if b.len() % 2 != 0 {
        return None;
    }
    let v = |c: u8| match c {
        b'0'..=b'9' => Some(c - b'0'),
        b'a'..=b'f' => Some(c - b'a' + 10),
        b'A'..=b'F' => Some(c - b'A' + 10),
        _ => None,
    };
    b.chunks(2).map(|p| Some(v(p[0])? << 4 | v(p[1])?)).collect()
}

pub fn unhex32(s: &str) -> Option<[u8; 32]> {
    let v = unhex(s)?;
    v.try_into().ok()
}

/// An Ed25519 public key nobody should take (as the security service's
/// weakKey): a point of small order (1, 2, 4 or 8, for which anyone can make
/// signatures that check), or one not written the one way (y ≥ p). The sign
/// bit is left out, so both ways of writing each are caught.
pub fn weak_ed25519(k: &[u8; 32]) -> bool {
    const SMALL: [&str; 5] = [
        "0000000000000000000000000000000000000000000000000000000000000000", // 0 (order 4)
        "0100000000000000000000000000000000000000000000000000000000000000", // 1 (order 1)
        "26e8958fc2b227b045c3f489f2ef98f0d5dfac05d3c63339b13802886d53fc05", // order 8
        "c7176a703d4dd84fba3c0b760d10670f2a2053fa2c39ccc64ec7fd7792ac037a", // order 8
        "ecffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f", // p-1 (order 2)
    ];
    let mut plain = *k;
    plain[31] &= 0x7f;
    if SMALL.iter().any(|s| unhex32(s).is_some_and(|w| w == plain)) {
        return true;
    }
    // y >= p = 2^255 - 19: ed..ff ff…ff 7f
    plain[0] >= 0xed && plain[31] == 0x7f && plain[1..31].iter().all(|b| *b == 0xff)
}

/// A short name for a key: the first 8 bytes of SHA-256 of its Ed25519 half
/// (what mDNS shows, and what the shell's list is keyed by)
pub fn key_id(ed25519: &[u8; 32]) -> String {
    let d = ring::digest::digest(&ring::digest::SHA256, ed25519);
    hex(&d.as_ref()[..8])
}

/// The key's print as people compare it: 4 groups of 4 from SHA-256 of both halves
pub fn print_of(ed25519: &[u8; 32], mldsa: &[u8]) -> String {
    let mut c = ring::digest::Context::new(&ring::digest::SHA256);
    c.update(b"zirah-remote print v1");
    c.update(ed25519);
    c.update(mldsa);
    let h = hex(&c.finish().as_ref()[..8]).to_uppercase();
    format!("{} {} {} {}", &h[0..4], &h[4..8], &h[8..12], &h[12..16])
}

/// This computer's own keys
pub struct Identity {
    pkcs8: Vec<u8>,
    pub ed25519: [u8; 32],
    pub mldsa: MlDsaKey,
    pub mldsa_public: Vec<u8>,
}

#[derive(Serialize, Deserialize)]
struct Stored {
    v: u32,
    ed25519_pkcs8: String,
    mldsa_private: String,
}

impl Identity {
    pub fn generate() -> Result<Self, String> {
        let rng = SystemRandom::new();
        let pkcs8 = Ed25519KeyPair::generate_pkcs8(&rng).map_err(|_| "can't make an Ed25519 key".to_string())?;
        let mldsa = MlDsaKey::generate().map_err(|e| e.to_string())?;
        Self::from_parts(pkcs8.as_ref().to_vec(), mldsa)
    }

    fn from_parts(pkcs8: Vec<u8>, mldsa: MlDsaKey) -> Result<Self, String> {
        let pair = Ed25519KeyPair::from_pkcs8(&pkcs8).map_err(|_| "not an Ed25519 key".to_string())?;
        let mut ed25519 = [0u8; 32];
        ed25519.copy_from_slice(pair.public_key().as_ref());
        let mldsa_public = mldsa.public().map_err(|e| e.to_string())?;
        Ok(Self { pkcs8, ed25519, mldsa, mldsa_public })
    }

    /// As kept on disk (JSON; only its owner may read the file)
    pub fn to_json(&self) -> Result<String, String> {
        let mut private = self.mldsa.private().map_err(|e| e.to_string())?;
        let s = serde_json::to_string(&Stored { v: 1, ed25519_pkcs8: hex(&self.pkcs8), mldsa_private: hex(&private) }).map_err(|e| e.to_string());
        private.fill(0);
        s
    }

    pub fn from_json(text: &str) -> Result<Self, String> {
        let s: Stored = serde_json::from_str(text).map_err(|e| e.to_string())?;
        if s.v != 1 {
            return Err("keys of another version".into());
        }
        let pkcs8 = unhex(&s.ed25519_pkcs8).ok_or("bad key")?;
        let mut private = unhex(&s.mldsa_private).ok_or("bad key")?;
        let mldsa = MlDsaKey::from_private(&private).map_err(|e| e.to_string());
        private.fill(0);
        Self::from_parts(pkcs8, mldsa?)
    }

    pub fn pkcs8(&self) -> &[u8] {
        &self.pkcs8
    }

    pub fn id(&self) -> String {
        key_id(&self.ed25519)
    }

    pub fn print(&self) -> String {
        print_of(&self.ed25519, &self.mldsa_public)
    }

    pub fn sign_mldsa(&self, message: &[u8]) -> Result<Vec<u8>, String> {
        self.mldsa.sign(message).map_err(|e| e.to_string())
    }
}

impl Drop for Identity {
    fn drop(&mut self) {
        self.pkcs8.fill(0);
    }
}

/// The other side, as saved at pairing
#[derive(Serialize, Deserialize, Clone, Debug, PartialEq, Default)]
pub struct Peer {
    pub ed25519: String,   // hex
    pub mldsa: String,     // hex
    pub name: String,
    #[serde(default)]
    pub system: String,
    /// The pairing's knock secret (0.1.2, CONTRACT.md "A knock of its own"):
    /// on the app, the one its Zirah gave it; on the Zirah, the one the
    /// security service keeps for that app. Empty until there is one.
    #[serde(default, rename = "knockSecret", skip_serializing_if = "KnockSecret::is_empty")]
    pub knock: KnockSecret,
}

/// A pairing's knock secret: 32 random bytes in hex, made by the security
/// service on the Zirah and given to the app over the sealed line. Wiped when
/// it goes, never in a Debug.
#[derive(Clone, Default, PartialEq, Serialize, Deserialize)]
#[serde(transparent)]
pub struct KnockSecret(pub String);

impl KnockSecret {
    pub fn is_empty(&self) -> bool {
        self.0.is_empty()
    }

    /// Its 32 bytes, if it's one (the caller wipes them)
    pub fn bytes(&self) -> Option<[u8; 32]> {
        let mut v = unhex(&self.0)?;
        let b = <[u8; 32]>::try_from(&v[..]).ok();
        crate::wipe::bytes(&mut v);
        b
    }

    /// From its 32 bytes (wiped here)
    pub fn of(bytes: &mut [u8; 32]) -> Self {
        let s = Self(hex(bytes));
        crate::wipe::bytes(bytes);
        s
    }
}

impl Drop for KnockSecret {
    fn drop(&mut self) {
        crate::wipe::string(&mut self.0);
    }
}

impl std::fmt::Debug for KnockSecret {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str(if self.0.is_empty() { "KnockSecret(none)" } else { "KnockSecret(…)" })
    }
}

impl Peer {
    pub fn ed25519_key(&self) -> Option<[u8; 32]> {
        unhex32(&self.ed25519)
    }
    pub fn mldsa_key(&self) -> Option<Vec<u8>> {
        unhex(&self.mldsa).filter(|k| k.len() == ossl::MLDSA_PUBLIC)
    }
    pub fn id(&self) -> String {
        self.ed25519_key().map(|k| key_id(&k)).unwrap_or_default()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn identity_round_trip() {
        let a = Identity::generate().unwrap();
        let b = Identity::from_json(&a.to_json().unwrap()).unwrap();
        assert_eq!(a.ed25519, b.ed25519);
        assert_eq!(a.mldsa_public, b.mldsa_public);
        assert_eq!(a.print(), b.print());
        assert_eq!(ed25519_of_spki(&spki_of(&a.ed25519)), Some(a.ed25519));
        assert_eq!(unhex(&hex(&[0, 1, 0xab, 0xff])).unwrap(), vec![0, 1, 0xab, 0xff]);
    }

    #[test]
    fn weak_keys() {
        let k = |s: &str| unhex32(s).unwrap();
        // The security service's list (src/securityd/remote.cpp, weakKey), each with the sign bit too
        for s in [
            "0000000000000000000000000000000000000000000000000000000000000000",
            "0100000000000000000000000000000000000000000000000000000000000000",
            "26e8958fc2b227b045c3f489f2ef98f0d5dfac05d3c63339b13802886d53fc05",
            "c7176a703d4dd84fba3c0b760d10670f2a2053fa2c39ccc64ec7fd7792ac037a",
            "ecffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",
        ] {
            let mut w = k(s);
            assert!(weak_ed25519(&w), "{s}");
            w[31] ^= 0x80;
            assert!(weak_ed25519(&w), "{s} with the sign bit");
        }
        // y ≥ p, written another way
        assert!(weak_ed25519(&k("edffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f")));
        assert!(weak_ed25519(&k("eeffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff")));
        assert!(weak_ed25519(&k("ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f")));
        // Real keys, and p-2 (y < p, not of small order)
        for _ in 0..8 {
            assert!(!weak_ed25519(&Identity::generate().unwrap().ed25519));
        }
        assert!(!weak_ed25519(&k("ebffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f")));
        assert!(!weak_ed25519(&k("edfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe7f")));
    }
}
