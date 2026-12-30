//! Zirah's signed lists of files, as `scripts/publish.sh` makes them for a
//! release of this app (remote-v<version>): a `SHA256SUMS` (sha256sum's
//! format) with two detached signatures beside it,
//!
//! - `SHA256SUMS.gpg`: GnuPG, with Zirah's release key (ed25519), and
//! - `SHA256SUMS.mldsa`: ML-DSA-65 (FIPS 204), with the context string
//!   `zirah-images` (a tool's release is signed as an image release is;
//!   Zirah's own update lists say `zirah-updates`, and never pass here).
//!
//! Both must check out, with the release keys from `keys/release`, built in:
//! lists signed with Zirah's development keys don't pass. The same reader as
//! USB Maker's (usb-maker/core/src/signed.rs), with OpenSSL 3.5 (built into
//! the app for the line) doing the maths instead of ring and fips204: only one
//! kind of GnuPG signature is ever taken (version 4, of a binary document,
//! EdDSA with Ed25519, SHA-256/384/512).
use line::ossl;

/// The ML-DSA context string of Zirah's image and tool release lists.
pub const IMAGES: &[u8] = b"zirah-images";

const ED25519_OID: &[u8] = &[0x2B, 0x06, 0x01, 0x04, 0x01, 0xDA, 0x47, 0x0F, 0x01];
const PK_ALGO_EDDSA: u8 = 22;
/// A SubjectPublicKeyInfo of an ML-DSA-65 key, up to the key itself.
const MLDSA65_SPKI: &[u8] = &[
    0x30, 0x82, 0x07, 0xB2, 0x30, 0x0B, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x03, 0x12, 0x03, 0x82, 0x07,
    0xA1, 0x00,
];

/// The public keys a list must be signed with.
#[derive(Clone, Debug)]
pub struct Keys {
    /// The Ed25519 key inside the GnuPG release key.
    pub ed25519: [u8; 32],
    /// Its GnuPG fingerprint, when known: signatures naming another key are
    /// refused with a clearer reason.
    pub fingerprint: Option<[u8; 20]>,
    pub mldsa: Vec<u8>,
}

impl Keys {
    /// Zirah's release keys (keys/release in the repository).
    pub fn release() -> Keys {
        let fpr = include_str!("../../../keys/release/FINGERPRINTS")
            .lines()
            .find_map(|l| l.strip_prefix("GPG_FPR="))
            .map(str::trim)
            .unwrap_or("");
        Keys::from_files(
            include_bytes!("../../../keys/release/import-pubring.gpg"),
            include_str!("../../../keys/release/zirah-mldsa.pem"),
            Some(fpr),
        )
        .expect("Zirah's release keys are readable")
    }

    /// Keys from a GnuPG public key ring (the first key in it) and an ML-DSA
    /// public key in PEM form.
    pub fn from_files(pubring: &[u8], mldsa_pem: &str, fingerprint_hex: Option<&str>) -> Result<Keys, String> {
        let (tag, body, _) = packet(pubring)?;
        if tag != 6 {
            return Err("the key ring doesn’t start with a public key".into());
        }
        let ed25519 = ed25519_from_key_packet(body)?;
        let fingerprint = match fingerprint_hex.filter(|h| !h.is_empty()) {
            Some(h) => Some(unhex(h).and_then(|v| v.try_into().ok()).ok_or("the GnuPG fingerprint isn’t 40 hex digits")?),
            None => None,
        };
        let der = pem_body(mldsa_pem)?;
        if der.len() != MLDSA65_SPKI.len() + ossl::MLDSA_PUBLIC || !der.starts_with(MLDSA65_SPKI) {
            return Err("the ML-DSA key isn’t an ML-DSA-65 public key".into());
        }
        Ok(Keys { ed25519, fingerprint, mldsa: der[MLDSA65_SPKI.len()..].to_vec() })
    }
}

/// Checks both signatures of a list. Err says which one failed, in words.
pub fn check(list: &[u8], gpg_sig: &[u8], mldsa_sig: &[u8], keys: &Keys, context: &[u8]) -> Result<(), String> {
    check_gpg(list, gpg_sig, keys)?;
    check_mldsa(list, mldsa_sig, keys, context)
}

pub fn check_mldsa(list: &[u8], sig: &[u8], keys: &Keys, context: &[u8]) -> Result<(), String> {
    if sig.len() != ossl::MLDSA_SIGNATURE {
        return Err("the ML-DSA signature isn’t an ML-DSA-65 one".into());
    }
    if ossl::mldsa_verify_with_context(&keys.mldsa, list, sig, context) {
        Ok(())
    } else {
        Err("the ML-DSA signature doesn’t match Zirah’s release key".into())
    }
}

pub fn check_gpg(list: &[u8], sig: &[u8], keys: &Keys) -> Result<(), String> {
    let (tag, body, _) = packet(sig)?;
    if tag != 2 {
        return Err("the GnuPG signature file holds no signature".into());
    }
    let bad = |why: &str| format!("the GnuPG signature {why}");
    if body.len() < 6 || body[0] != 4 {
        return Err(bad("isn’t a version 4 signature"));
    }
    if body[1] != 0x00 {
        return Err(bad("isn’t a signature of a file"));
    }
    if body[2] != PK_ALGO_EDDSA {
        return Err(bad("isn’t made with an Ed25519 key, as Zirah’s is"));
    }
    let hash_algo = body[3];
    let hashed_len = u16::from_be_bytes([body[4], body[5]]) as usize;
    let hashed_end = 6 + hashed_len;
    let hashed = body.get(6..hashed_end).ok_or_else(|| bad("is cut short"))?;
    let mut issuer_fpr: Option<&[u8]> = None;
    for (kind, critical, data) in subpackets(hashed).map_err(|e| bad(&e))? {
        match kind {
            // Creation time, issuer key ID, issuer fingerprint, notation, key server prefs, signer's user ID
            2 | 16 | 20 | 22 | 28 => {}
            33 => issuer_fpr = data.get(1..),
            _ if critical => return Err(bad("has a part this reader doesn’t know and mustn’t skip")),
            _ => {}
        }
    }
    let rest = &body[hashed_end..];
    let unhashed_len = u16::from_be_bytes([*rest.first().ok_or_else(|| bad("is cut short"))?, *rest.get(1).ok_or_else(|| bad("is cut short"))?]) as usize;
    let unhashed = rest.get(2..2 + unhashed_len).ok_or_else(|| bad("is cut short"))?;
    let rest = &rest[2 + unhashed_len..];
    if issuer_fpr.is_none() {
        // An issuer fingerprint outside the signed part still says which key.
        for (kind, _, data) in subpackets(unhashed).map_err(|e| bad(&e))? {
            if kind == 33 {
                issuer_fpr = data.get(1..);
            }
        }
    }
    if let (Some(want), Some(got)) = (keys.fingerprint.as_ref(), issuer_fpr) {
        if got != want {
            return Err(bad(&format!("is made with another key ({}), not Zirah’s release key", hex(got))));
        }
    }
    let left16 = rest.get(0..2).ok_or_else(|| bad("is cut short"))?;
    let mut at = 2;
    let r = mpi(rest, &mut at).map_err(|e| bad(&e))?;
    let s = mpi(rest, &mut at).map_err(|e| bad(&e))?;
    if r.len() > 32 || s.len() > 32 {
        return Err(bad("isn’t an Ed25519 signature"));
    }
    let mut sig64 = [0u8; 64];
    sig64[32 - r.len()..32].copy_from_slice(r);
    sig64[64 - s.len()..].copy_from_slice(s);

    // What was signed: the file, then the signature's own first part and a trailer.
    let hash = match hash_algo {
        8 => "SHA256",
        9 => "SHA384",
        10 => "SHA512",
        _ => return Err(bad("uses a hash Zirah doesn’t sign with")),
    };
    let mut signed = Vec::with_capacity(list.len() + hashed_end + 6);
    signed.extend_from_slice(list);
    signed.extend_from_slice(&body[..hashed_end]);
    signed.extend_from_slice(&[0x04, 0xFF]);
    signed.extend_from_slice(&(hashed_end as u32).to_be_bytes());
    let digest = ossl::sha2(hash, &signed).ok_or_else(|| bad("couldn’t be hashed"))?;
    if digest[..2] != *left16 {
        return Err("the GnuPG signature doesn’t match the list".into());
    }
    if ossl::ed25519_verify(&keys.ed25519, &digest, &sig64) {
        Ok(())
    } else {
        Err("the GnuPG signature doesn’t match Zirah’s release key".into())
    }
}

/// One OpenPGP packet: (tag, body, bytes used).
fn packet(d: &[u8]) -> Result<(u8, &[u8], usize), String> {
    let short = || "the GnuPG data is cut short".to_string();
    let b = *d.first().ok_or_else(short)?;
    if b & 0x80 == 0 {
        return Err("this isn’t GnuPG binary data".into());
    }
    let (tag, len, hl): (u8, usize, usize) = if b & 0x40 != 0 {
        let l0 = *d.get(1).ok_or_else(short)? as usize;
        match l0 {
            0..=191 => (b & 0x3F, l0, 2),
            192..=223 => ((b & 0x3F), ((l0 - 192) << 8) + *d.get(2).ok_or_else(short)? as usize + 192, 3),
            255 => (b & 0x3F, u32::from_be_bytes(d.get(2..6).ok_or_else(short)?.try_into().unwrap()) as usize, 6),
            _ => return Err("the GnuPG data uses partial lengths, which Zirah’s never does".into()),
        }
    } else {
        let tag = (b >> 2) & 0x0F;
        match b & 3 {
            0 => (tag, *d.get(1).ok_or_else(short)? as usize, 2),
            1 => (tag, u16::from_be_bytes(d.get(1..3).ok_or_else(short)?.try_into().unwrap()) as usize, 3),
            2 => (tag, u32::from_be_bytes(d.get(1..5).ok_or_else(short)?.try_into().unwrap()) as usize, 5),
            _ => return Err("the GnuPG data has no length".into()),
        }
    };
    let body = d.get(hl..hl.checked_add(len).ok_or_else(short)?).ok_or_else(short)?;
    Ok((tag, body, hl + len))
}

/// (kind, critical, data) of each signature subpacket.
fn subpackets(mut d: &[u8]) -> Result<Vec<(u8, bool, &[u8])>, String> {
    let mut out = vec![];
    while !d.is_empty() {
        let l0 = d[0] as usize;
        let (len, hl): (usize, usize) = match l0 {
            0..=191 => (l0, 1),
            192..=254 => (((l0 - 192) << 8) + *d.get(1).ok_or("is cut short")? as usize + 192, 2),
            _ => (u32::from_be_bytes(d.get(1..5).ok_or("is cut short")?.try_into().unwrap()) as usize, 5),
        };
        let end = hl.checked_add(len).ok_or("is cut short")?;
        let sp = d.get(hl..end).ok_or("is cut short")?;
        let (&kind, data) = sp.split_first().ok_or("has an empty part")?;
        out.push((kind & 0x7F, kind & 0x80 != 0, data));
        d = &d[end..];
    }
    Ok(out)
}

/// An OpenPGP multiprecision integer's bytes (without leading zeros).
fn mpi<'a>(d: &'a [u8], at: &mut usize) -> Result<&'a [u8], String> {
    let bits = u16::from_be_bytes(d.get(*at..*at + 2).ok_or("is cut short")?.try_into().unwrap()) as usize;
    let n = bits.div_ceil(8);
    let v = d.get(*at + 2..*at + 2 + n).ok_or("is cut short")?;
    *at += 2 + n;
    Ok(v)
}

fn ed25519_from_key_packet(body: &[u8]) -> Result<[u8; 32], String> {
    // version 4, created (4 bytes), algorithm, curve OID, the key as an MPI (0x40 + 32 bytes)
    if body.first() != Some(&4) || body.get(5) != Some(&PK_ALGO_EDDSA) {
        return Err("the GnuPG key isn’t a version 4 Ed25519 key".into());
    }
    let oid_len = *body.get(6).ok_or("the GnuPG key is cut short")? as usize;
    if body.get(7..7 + oid_len) != Some(ED25519_OID) {
        return Err("the GnuPG key isn’t on Curve25519".into());
    }
    let mut at = 7 + oid_len;
    let point = mpi(body, &mut at)?;
    if point.len() != 33 || point[0] != 0x40 {
        return Err("the GnuPG key’s point isn’t in the usual form".into());
    }
    Ok(point[1..].try_into().unwrap())
}

fn pem_body(pem: &str) -> Result<Vec<u8>, String> {
    let b64: String = pem.lines().filter(|l| !l.starts_with("-----")).collect::<Vec<_>>().join("");
    base64(&b64).ok_or_else(|| "the PEM key isn’t base64".to_string())
}

fn base64(s: &str) -> Option<Vec<u8>> {
    let mut out = Vec::with_capacity(s.len() * 3 / 4);
    let (mut acc, mut bits) = (0u32, 0);
    for c in s.bytes().filter(|c| !c.is_ascii_whitespace()) {
        let v = match c {
            b'A'..=b'Z' => c - b'A',
            b'a'..=b'z' => c - b'a' + 26,
            b'0'..=b'9' => c - b'0' + 52,
            b'+' => 62,
            b'/' => 63,
            b'=' => break,
            _ => return None,
        } as u32;
        acc = (acc << 6) | v;
        bits += 6;
        if bits >= 8 {
            bits -= 8;
            out.push((acc >> bits) as u8);
            acc &= (1 << bits) - 1;
        }
    }
    Some(out)
}

pub fn unhex(h: &str) -> Option<Vec<u8>> {
    let h = h.trim();
    if h.len() % 2 != 0 {
        return None;
    }
    (0..h.len()).step_by(2).map(|i| u8::from_str_radix(h.get(i..i + 2)?, 16).ok()).collect()
}

pub fn hex(b: &[u8]) -> String {
    b.iter().map(|x| format!("{x:02x}")).collect()
}

/// The lines of a SHA256SUMS: (file name, lowercase SHA-256).
pub fn parse_sums(text: &str) -> Result<Vec<(String, String)>, String> {
    let mut out = vec![];
    for line in text.lines().filter(|l| !l.trim().is_empty()) {
        let (sum, name) = line.split_once(' ').ok_or_else(|| format!("a line of the list isn’t “sum  name”: {line}"))?;
        // sha256sum writes "sum  name" (text mode) or "sum *name" (binary mode).
        let name = name.strip_prefix(' ').or_else(|| name.strip_prefix('*')).unwrap_or(name);
        if sum.len() != 64 || unhex(sum).is_none() || name.is_empty() || name.contains('/') || name.contains('\\') {
            return Err(format!("a line of the list isn’t “sum  name”: {line}"));
        }
        out.push((name.to_string(), sum.to_ascii_lowercase()));
    }
    Ok(out)
}

#[cfg(test)]
pub(crate) mod tests {
    use super::*;

    /// Signs like `gpg --detach-sign` does with an ed25519 key (version 4,
    /// EdDSA, SHA-512, a creation time and the issuer's fingerprint).
    pub fn gpg_sign(data: &[u8], seed: &[u8; 32], fpr: &[u8; 20]) -> Vec<u8> {
        let mut hashed = vec![5, 2, 0x67, 0x60, 0, 0]; // creation time
        hashed.extend([22, 33, 4]);
        hashed.extend(fpr);
        let mut head = vec![4, 0x00, PK_ALGO_EDDSA, 10];
        head.extend((hashed.len() as u16).to_be_bytes());
        head.extend(&hashed);
        let mut signed = data.to_vec();
        signed.extend(&head);
        signed.extend([0x04, 0xFF]);
        signed.extend((head.len() as u32).to_be_bytes());
        let digest = ossl::sha2("SHA512", &signed).unwrap();
        let (_, sig) = ossl::ed25519_sign(seed, &digest).unwrap();
        let mut body = head.clone();
        body.extend([0, 10, 9, 16]); // unhashed: the issuer's key ID (its fingerprint's last 8 bytes)
        body.extend(&fpr[12..]);
        body.extend(&digest[..2]);
        for half in [&sig[..32], &sig[32..]] {
            let trimmed: &[u8] = &half[half.iter().position(|&b| b != 0).unwrap_or(31)..];
            let bits = (trimmed.len() * 8 - trimmed[0].leading_zeros() as usize) as u16;
            body.extend(bits.to_be_bytes());
            body.extend(trimmed);
        }
        let mut out = vec![0xC2]; // new-format packet, tag 2
        if body.len() < 192 {
            out.push(body.len() as u8);
        } else {
            out.push(192 + ((body.len() - 192) >> 8) as u8);
            out.push(((body.len() - 192) & 0xFF) as u8);
        }
        out.extend(body);
        out
    }

    /// Test keys and a signer for lists, as a release would carry them.
    pub struct TestSigner {
        pub keys: Keys,
        seed: [u8; 32],
        mldsa: ossl::MlDsaKey,
    }

    impl TestSigner {
        pub fn new() -> TestSigner {
            let seed = [7u8; 32];
            let (ed25519, _) = ossl::ed25519_sign(&seed, b"").unwrap();
            let mldsa = ossl::MlDsaKey::generate().unwrap();
            TestSigner { keys: Keys { ed25519, fingerprint: Some([0xAB; 20]), mldsa: mldsa.public().unwrap() }, seed, mldsa }
        }
        pub fn gpg(&self, data: &[u8]) -> Vec<u8> {
            gpg_sign(data, &self.seed, &[0xAB; 20])
        }
        pub fn mldsa(&self, data: &[u8], context: &[u8]) -> Vec<u8> {
            self.mldsa.sign_with_context(data, context).unwrap()
        }
    }

    const DEV_PUBRING: &[u8] = include_bytes!("../tests/fixtures/dev-pubring.gpg");
    const DEV_MLDSA: &str = include_str!("../tests/fixtures/dev-mldsa.pem");
    const DEV_LIST: &[u8] = include_bytes!("../tests/fixtures/dev-SHA256SUMS");
    const DEV_LIST_GPG: &[u8] = include_bytes!("../tests/fixtures/dev-SHA256SUMS.gpg");
    const DEV_LIST_MLDSA: &[u8] = include_bytes!("../tests/fixtures/dev-SHA256SUMS.mldsa");

    /// Real signatures made by GnuPG and OpenSSL (a development update list
    /// of 15 Dec 2026, signed with Zirah's development keys; the same files
    /// as USB Maker's tests)
    #[test]
    fn checks_real_gnupg_and_openssl_signatures() {
        let keys = Keys::from_files(DEV_PUBRING, DEV_MLDSA, None).unwrap();
        check(DEV_LIST, DEV_LIST_GPG, DEV_LIST_MLDSA, &keys, b"zirah-updates").expect("both signatures");
        // Another context string: an update list isn't an image or tool list.
        assert!(check_mldsa(DEV_LIST, DEV_LIST_MLDSA, &keys, IMAGES).is_err());
        // One changed byte in the list.
        let mut changed = DEV_LIST.to_vec();
        changed[0] ^= 1;
        assert!(check_gpg(&changed, DEV_LIST_GPG, &keys).is_err());
        assert!(check_mldsa(&changed, DEV_LIST_MLDSA, &keys, b"zirah-updates").is_err());
        // The release keys don't take development signatures.
        let release = Keys::release();
        assert!(check_gpg(DEV_LIST, DEV_LIST_GPG, &release).unwrap_err().contains("another key"));
        assert!(check_mldsa(DEV_LIST, DEV_LIST_MLDSA, &release, b"zirah-updates").is_err());
    }

    #[test]
    fn release_keys_are_readable() {
        let k = Keys::release();
        assert!(k.fingerprint.is_some());
        assert_eq!(k.mldsa.len(), ossl::MLDSA_PUBLIC);
    }

    #[test]
    fn test_signer_matches_the_checker() {
        let s = TestSigner::new();
        let list = b"0000000000000000000000000000000000000000000000000000000000000000  Zirah-Remote-0.1.1-macos-universal.dmg\n";
        check(list, &s.gpg(list), &s.mldsa(list, IMAGES), &s.keys, IMAGES).unwrap();
        assert!(check(list, &s.gpg(list), &s.mldsa(list, b"zirah-updates"), &s.keys, IMAGES).is_err());
        // Each signature alone isn't enough
        assert!(check(list, &s.gpg(b"other"), &s.mldsa(list, IMAGES), &s.keys, IMAGES).is_err());
        assert!(check(list, &s.gpg(list), &s.mldsa(b"other", IMAGES), &s.keys, IMAGES).is_err());
        // Nor are the release keys' places taken by the test keys
        assert!(check(list, &s.gpg(list), &s.mldsa(list, IMAGES), &Keys::release(), IMAGES).is_err());
    }

    #[test]
    fn broken_signature_files_are_refused_not_panicked_on() {
        let s = TestSigner::new();
        let list = b"x";
        let good = s.gpg(list);
        for cut in 0..good.len() {
            assert!(check_gpg(list, &good[..cut], &s.keys).is_err(), "cut at {cut}");
        }
        assert!(check_gpg(list, &[0xFF; 300], &s.keys).is_err());
        assert!(check_mldsa(list, &[0u8; 10], &s.keys, IMAGES).is_err());
    }

    #[test]
    fn reads_lists_and_names() {
        let l = parse_sums(&format!("{}  a.dmg\n", "ab".repeat(32))).unwrap();
        assert_eq!(l, vec![("a.dmg".into(), "ab".repeat(32))]);
        assert_eq!(parse_sums(&format!("{} *b.exe\n", "CD".repeat(32))).unwrap()[0], ("b.exe".into(), "cd".repeat(32)));
        assert!(parse_sums(&format!("{}  ../etc/x\n", "ab".repeat(32))).is_err());
        assert!(parse_sums(&format!("{}  a\\b\n", "ab".repeat(32))).is_err());
        assert!(parse_sums("abc  short\n").is_err());
    }
}
