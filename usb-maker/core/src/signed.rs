//! Zirah's signed lists of files, as `scripts/publish.sh` makes them: a
//! `SHA256SUMS` (sha256sum's format) with two detached signatures beside it,
//!
//! - `SHA256SUMS.gpg`: GnuPG, with Zirah's release key (ed25519), and
//! - `SHA256SUMS.mldsa`: ML-DSA-65 (FIPS 204), with a context string that
//!   says what the list is for (`zirah-images` for stick images), so an
//!   update list never passes as an image list or the other way round.
//!
//! Both must check out. The keys are the release ones from `keys/release`,
//! built in; lists signed with Zirah's development keys don't pass.
//!
//! The GnuPG signature is read here rather than with a full OpenPGP library:
//! only one kind is ever accepted (a version 4 signature of a binary
//! document, EdDSA with Ed25519, SHA-256/384/512), checked with `ring`.

use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256, Sha384, Sha512};

/// The ML-DSA context string of stick image lists.
pub const IMAGES: &[u8] = b"zirah-images";

const ED25519_OID: &[u8] = &[0x2B, 0x06, 0x01, 0x04, 0x01, 0xDA, 0x47, 0x0F, 0x01];
const PK_ALGO_EDDSA: u8 = 22;
/// A SubjectPublicKeyInfo of an ML-DSA-65 key, up to the key itself.
const MLDSA65_SPKI: &[u8] = &[
    0x30, 0x82, 0x07, 0xB2, 0x30, 0x0B, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x03, 0x12, 0x03, 0x82, 0x07,
    0xA1, 0x00,
];
const MLDSA65_PK_LEN: usize = 1952;
const MLDSA65_SIG_LEN: usize = 3309;

/// The public keys a list must be signed with.
#[derive(Clone)]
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
        if der.len() != MLDSA65_SPKI.len() + MLDSA65_PK_LEN || !der.starts_with(MLDSA65_SPKI) {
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
    use fips204::ml_dsa_65;
    use fips204::traits::{SerDes, Verifier};
    let pk: [u8; MLDSA65_PK_LEN] = keys.mldsa.as_slice().try_into().map_err(|_| "bad ML-DSA key")?;
    let pk = ml_dsa_65::PublicKey::try_from_bytes(pk).map_err(|e| format!("bad ML-DSA key: {e}"))?;
    let sig: [u8; MLDSA65_SIG_LEN] = sig.try_into().map_err(|_| "the ML-DSA signature isn’t an ML-DSA-65 one")?;
    if pk.verify(list, &sig, context) {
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
    let rest = rest.get(2 + unhashed_len..).ok_or_else(|| bad("is cut short"))?;
    if issuer_fpr.is_none() {
        // An issuer fingerprint outside the signed part still says which key.
        for (kind, _, data) in subpackets(&body[hashed_end + 2..hashed_end + 2 + unhashed_len]).map_err(|e| bad(&e))? {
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
    let trailer_len = (hashed_end as u32).to_be_bytes();
    let digest: Vec<u8> = match hash_algo {
        8 => Sha256::new().chain_update(list).chain_update(&body[..hashed_end]).chain_update([0x04, 0xFF]).chain_update(trailer_len).finalize().to_vec(),
        9 => Sha384::new().chain_update(list).chain_update(&body[..hashed_end]).chain_update([0x04, 0xFF]).chain_update(trailer_len).finalize().to_vec(),
        10 => Sha512::new().chain_update(list).chain_update(&body[..hashed_end]).chain_update([0x04, 0xFF]).chain_update(trailer_len).finalize().to_vec(),
        _ => return Err(bad("uses a hash Zirah doesn’t sign with")),
    };
    if digest[..2] != *left16 {
        return Err("the GnuPG signature doesn’t match the list".into());
    }
    ring::signature::UnparsedPublicKey::new(&ring::signature::ED25519, &keys.ed25519)
        .verify(&digest, &sig64)
        .map_err(|_| "the GnuPG signature doesn’t match Zirah’s release key".to_string())
}

/// One OpenPGP packet: (tag, body, bytes used).
fn packet(d: &[u8]) -> Result<(u8, &[u8], usize), String> {
    let short = || "the GnuPG data is cut short".to_string();
    let b = *d.first().ok_or_else(short)?;
    if b & 0x80 == 0 {
        return Err("this isn’t GnuPG binary data".into());
    }
    let (tag, len, hl) = if b & 0x40 != 0 {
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
    let body = d.get(hl..hl + len).ok_or_else(short)?;
    Ok((tag, body, hl + len))
}

/// (kind, critical, data) of each signature subpacket.
fn subpackets(mut d: &[u8]) -> Result<Vec<(u8, bool, &[u8])>, String> {
    let mut out = vec![];
    while !d.is_empty() {
        let l0 = d[0] as usize;
        let (len, hl) = match l0 {
            0..=191 => (l0, 1),
            192..=254 => (((l0 - 192) << 8) + *d.get(1).ok_or("is cut short")? as usize + 192, 2),
            _ => (u32::from_be_bytes(d.get(1..5).ok_or("is cut short")?.try_into().unwrap()) as usize, 5),
        };
        let sp = d.get(hl..hl + len).ok_or("is cut short")?;
        let (&kind, data) = sp.split_first().ok_or("has an empty part")?;
        out.push((kind & 0x7F, kind & 0x80 != 0, data));
        d = &d[hl + len..];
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

pub(crate) fn unhex(h: &str) -> Option<Vec<u8>> {
    let h = h.trim();
    if h.len() % 2 != 0 {
        return None;
    }
    (0..h.len()).step_by(2).map(|i| u8::from_str_radix(h.get(i..i + 2)?, 16).ok()).collect()
}

pub(crate) fn hex(b: &[u8]) -> String {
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

/// `zirah_<version>_<arch>.json`: the stick image of a release, as
/// `scripts/image-pack.py` and `scripts/iso-pack.py` describe it.
///
/// From 0.9.12 a release's image is an .iso (`iso`), written byte for byte.
/// While older USB Makers are still served, the same description also
/// carries `raw`, `zst` and `parts` as before (`raw` is then the .iso's own
/// bytes, `zst` the .iso packed with zstd); later ones may carry only `iso`.
/// Unknown keys are passed over, so a newer description still reads.
#[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
pub struct ImageList {
    pub version: String,
    pub arch: String,
    /// When it was built, in seconds since 1970.
    pub built: u64,
    /// The image itself, as it goes on the stick.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub raw: Option<Entry>,
    /// The image packed with zstd.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub zst: Option<Entry>,
    /// The .zst split into parts, when it's too big for one release file
    /// (empty when it isn't split).
    #[serde(default)]
    pub parts: Vec<Entry>,
    /// The image as an .iso: what this USB Maker downloads and writes
    /// whenever there is one.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub iso: Option<IsoEntry>,
    /// What the release calls itself ("Zirah 0.9 Beta"); older
    /// descriptions have none. Shown through [`release_name`].
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub name: Option<String>,
    /// "beta" or "rc"; none for a finished release.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub stage: Option<String>,
}

/// The name to show for a release, and its stage ("beta", "rc" or none).
///
/// A description's `name` is shown only when it's what Zirah's releases
/// call themselves: "Zirah", this version's number (x.y.0 may be x.y), and
/// " Beta" or " RC" matching `stage`, so a description beside a local image
/// can't put other words in the window. Otherwise: "Zirah <version>".
pub fn release_name(version: &str, name: Option<&str>, stage: Option<&str>) -> (String, Option<&'static str>) {
    let fallback = (format!("Zirah {version}"), None);
    let Some(rest) = name.and_then(|n| n.strip_prefix("Zirah ")) else { return fallback };
    let (number, shown) = if let Some(n) = rest.strip_suffix(" Beta") {
        (n, Some("beta"))
    } else if let Some(n) = rest.strip_suffix(" RC") {
        (n, Some("rc"))
    } else {
        (rest, None)
    };
    let digits = !number.is_empty() && number.starts_with(|c: char| c.is_ascii_digit()) && number.chars().all(|c| c.is_ascii_digit() || c == '.');
    let same = number == version || version.strip_suffix(".0") == Some(number);
    if !digits || !same || stage.filter(|s| !s.is_empty()) != shown {
        return fallback;
    }
    (name.unwrap().to_string(), shown)
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
pub struct Entry {
    pub name: String,
    pub size: u64,
    pub sha256: String,
}

/// The .iso of a release.
#[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
pub struct IsoEntry {
    pub name: String,
    pub size: u64,
    pub sha256: String,
    /// Empty: the .iso is in the release itself, beside the other files.
    /// Otherwise it isn't there (too big for a GitHub release file), and
    /// these are its addresses, to try in order (https only).
    #[serde(default)]
    pub urls: Vec<String>,
}

impl IsoEntry {
    pub fn entry(&self) -> Entry {
        Entry { name: self.name.clone(), size: self.size, sha256: self.sha256.clone() }
    }
}

/// An address a signed description may name for a file: https, or plain
/// http only to this computer (for tests, as `ZIRAH_USB_RELEASES_URL`).
pub fn ok_url(u: &str) -> bool {
    let rest = if let Some(r) = u.strip_prefix("https://") {
        r
    } else if let Some(r) = u.strip_prefix("http://127.0.0.1:").or_else(|| u.strip_prefix("http://localhost:")) {
        r
    } else {
        return false;
    };
    let host = rest.split(['/', '?', '#']).next().unwrap_or("");
    u.len() <= 2048 && !host.is_empty() && !host.contains('@') && !u.contains('\\') && !u.chars().any(|c| c.is_whitespace() || c.is_control())
}

/// A version as release names carry it ("0.9.12"): safe in file names and
/// addresses.
pub fn ok_version(v: &str) -> bool {
    !v.is_empty() && v.len() <= 64 && !v.starts_with('.') && !v.contains("..") && v.bytes().all(|c| c.is_ascii_alphanumeric() || b".-+~".contains(&c))
}

impl ImageList {
    /// The files this USB Maker downloads and reads for the image: the .iso
    /// when there is one, else the .zst's parts, else the whole .zst.
    pub fn files(&self) -> Vec<Entry> {
        if let Some(i) = &self.iso {
            vec![i.entry()]
        } else if !self.parts.is_empty() {
            self.parts.clone()
        } else {
            self.zst.iter().cloned().collect()
        }
    }

    /// Every file the description names that a release may carry (the .iso,
    /// the .zst and its parts), to compare with a signed list.
    pub fn named(&self) -> Vec<Entry> {
        self.iso.iter().map(IsoEntry::entry).chain(self.zst.iter().cloned()).chain(self.parts.iter().cloned()).collect()
    }

    /// The bytes that go on the stick: the .iso's, else the unpacked image's.
    pub fn image_size(&self) -> u64 {
        self.iso.as_ref().map(|i| i.size).or(self.raw.as_ref().map(|r| r.size)).unwrap_or(0)
    }

    /// Whether `name` is a file of the release itself (not an .iso kept
    /// elsewhere, at its own addresses).
    pub fn in_release(&self, name: &str) -> bool {
        !self.iso.as_ref().is_some_and(|i| i.name == name && !i.urls.is_empty())
    }

    pub fn parse(text: &[u8]) -> Result<ImageList, String> {
        let j: ImageList = serde_json::from_slice(text).map_err(|e| format!("the image description can’t be read: {e}"))?;
        let wrong = || "the image description names files it shouldn’t".to_string();
        if !ok_version(&j.version) || !matches!(j.arch.as_str(), "x86-64" | "arm64") {
            return Err(wrong());
        }
        let stem = format!("zirah_{}_{}", j.version, j.arch);
        let base = format!("{stem}.raw");
        let ok_name = |n: &str| !n.is_empty() && !n.contains('/') && !n.contains('\\') && n.starts_with("zirah_");
        let ok_sum = |s: &str| s.len() == 64 && unhex(s).is_some();
        match (&j.raw, &j.zst) {
            (Some(raw), Some(zst)) => {
                if raw.name != base || zst.name != format!("{base}.zst") || !ok_sum(&raw.sha256) || !ok_sum(&zst.sha256) {
                    return Err(wrong());
                }
                if !j.parts.is_empty() && j.parts.iter().map(|p| p.size).sum::<u64>() != zst.size {
                    return Err("the image description’s parts don’t add up".into());
                }
            }
            // Only an .iso: nothing packed, nothing in parts.
            (None, None) if j.iso.is_some() && j.parts.is_empty() => {}
            _ => return Err(wrong()),
        }
        for (i, p) in j.parts.iter().enumerate() {
            if p.name != format!("{base}.zst.{:03}", i + 1) || !ok_name(&p.name) || !ok_sum(&p.sha256) || p.size == 0 {
                return Err(wrong());
            }
        }
        if let Some(iso) = &j.iso {
            if iso.name != format!("{stem}.iso") || !ok_sum(&iso.sha256) || iso.size == 0 {
                return Err(wrong());
            }
            if let Some(u) = iso.urls.iter().find(|u| !ok_url(u)) {
                return Err(format!("the image description gives an address that isn’t https: {u}"));
            }
        }
        Ok(j)
    }

    /// `zirah_<version>_<arch>.json`, the file that describes an image file
    /// of this name (the .iso, the .zst or one of its parts), if it's a
    /// Zirah one.
    pub fn name_for(image_file: &str) -> Option<String> {
        let stem = image_file.strip_prefix("zirah_")?;
        let stem = match (stem.strip_suffix(".iso"), stem.rsplit_once(".raw.zst")) {
            (Some(s), _) => s,
            (None, Some((s, tail))) if tail.is_empty() || (tail.len() == 4 && tail.starts_with('.') && tail[1..].bytes().all(|c| c.is_ascii_digit())) => s,
            _ => return None,
        };
        let (version, arch) = stem.rsplit_once('_')?;
        (matches!(arch, "x86-64" | "arm64") && ok_version(version)).then(|| format!("zirah_{version}_{arch}.json"))
    }

    /// (version, arch) from a description's name, `zirah_<version>_<arch>.json`.
    pub fn version_of(json_name: &str) -> Option<(&str, &str)> {
        let (version, arch) = json_name.strip_prefix("zirah_")?.strip_suffix(".json")?.rsplit_once('_')?;
        (matches!(arch, "x86-64" | "arm64") && ok_version(version)).then_some((version, arch))
    }
}

#[cfg(test)]
pub(crate) mod tests {
    use super::*;

    /// Signs like `gpg --detach-sign` does with an ed25519 key (version 4,
    /// EdDSA, SHA-512, a creation time and the issuer's fingerprint).
    pub fn gpg_sign(data: &[u8], seed: &[u8; 32], fpr: &[u8; 20]) -> Vec<u8> {
        let kp = ring::signature::Ed25519KeyPair::from_seed_unchecked(seed).unwrap();
        let mut hashed = vec![5, 2, 0x67, 0x60, 0, 0]; // creation time
        hashed.extend([22, 33, 4]);
        hashed.extend(fpr);
        let mut head = vec![4, 0x00, PK_ALGO_EDDSA, 10];
        head.extend((hashed.len() as u16).to_be_bytes());
        head.extend(&hashed);
        let digest = Sha512::new().chain_update(data).chain_update(&head).chain_update([0x04, 0xFF]).chain_update((head.len() as u32).to_be_bytes()).finalize();
        let sig = kp.sign(&digest);
        let sig = sig.as_ref();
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

    /// A deterministic source of "random" bytes, for test signatures only.
    pub struct TestRng(pub u64);
    impl rand_core::RngCore for TestRng {
        fn next_u32(&mut self) -> u32 {
            self.next_u64() as u32
        }
        fn next_u64(&mut self) -> u64 {
            self.0 = self.0.wrapping_mul(6364136223846793005).wrapping_add(1442695040888963407);
            self.0
        }
        fn fill_bytes(&mut self, dest: &mut [u8]) {
            for b in dest {
                *b = (self.next_u64() >> 33) as u8;
            }
        }
        fn try_fill_bytes(&mut self, dest: &mut [u8]) -> Result<(), rand_core::Error> {
            self.fill_bytes(dest);
            Ok(())
        }
    }
    impl rand_core::CryptoRng for TestRng {}

    /// Test keys and a signer for lists, as a release would carry them.
    pub struct TestSigner {
        pub keys: Keys,
        seed: [u8; 32],
        mldsa: fips204::ml_dsa_65::PrivateKey,
    }

    impl TestSigner {
        pub fn new() -> TestSigner {
            use fips204::traits::{KeyGen, SerDes};
            let seed = [7u8; 32];
            let kp = ring::signature::Ed25519KeyPair::from_seed_unchecked(&seed).unwrap();
            use ring::signature::KeyPair;
            let ed25519: [u8; 32] = kp.public_key().as_ref().try_into().unwrap();
            let (pk, sk) = fips204::ml_dsa_65::KG::keygen_from_seed(&[9u8; 32]);
            TestSigner { keys: Keys { ed25519, fingerprint: Some([0xAB; 20]), mldsa: pk.into_bytes().to_vec() }, seed, mldsa: sk }
        }
        pub fn gpg(&self, data: &[u8]) -> Vec<u8> {
            gpg_sign(data, &self.seed, &[0xAB; 20])
        }
        pub fn mldsa(&self, data: &[u8], context: &[u8]) -> Vec<u8> {
            use fips204::traits::Signer;
            self.mldsa.try_sign_with_rng(&mut TestRng(42), data, context).unwrap().to_vec()
        }
    }

    fn fixture(name: &str) -> Vec<u8> {
        std::fs::read(std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("tests/fixtures").join(name)).unwrap()
    }

    /// Real signatures made by GnuPG and OpenSSL (a development update list
    /// of 15 Dec 2026, signed with Zirah's development keys).
    #[test]
    fn checks_real_gnupg_and_openssl_signatures() {
        let pem = String::from_utf8(fixture("dev-mldsa.pem")).unwrap();
        let keys = Keys::from_files(&fixture("dev-pubring.gpg"), &pem, None).unwrap();
        let list = fixture("dev-SHA256SUMS");
        let gpg = fixture("dev-SHA256SUMS.gpg");
        let ml = fixture("dev-SHA256SUMS.mldsa");
        check(&list, &gpg, &ml, &keys, b"zirah-updates").expect("both signatures");
        // Another context string: an update list isn't an image list.
        assert!(check_mldsa(&list, &ml, &keys, IMAGES).is_err());
        // One changed byte in the list.
        let mut changed = list.clone();
        changed[0] ^= 1;
        assert!(check_gpg(&changed, &gpg, &keys).is_err());
        assert!(check_mldsa(&changed, &ml, &keys, b"zirah-updates").is_err());
        // The release keys don't take development signatures.
        let release = Keys::release();
        assert!(check_gpg(&list, &gpg, &release).unwrap_err().contains("another key"));
        assert!(check_mldsa(&list, &ml, &release, b"zirah-updates").is_err());
    }

    #[test]
    fn release_keys_are_readable() {
        let k = Keys::release();
        assert!(k.fingerprint.is_some());
        assert_eq!(k.mldsa.len(), MLDSA65_PK_LEN);
    }

    #[test]
    fn test_signer_matches_the_checker() {
        let s = TestSigner::new();
        let list = b"0000000000000000000000000000000000000000000000000000000000000000  zirah_1_x86-64.json\n";
        check(list, &s.gpg(list), &s.mldsa(list, IMAGES), &s.keys, IMAGES).unwrap();
        assert!(check(list, &s.gpg(list), &s.mldsa(list, b"zirah-updates"), &s.keys, IMAGES).is_err());
    }

    #[test]
    fn release_names() {
        let n = |v, name, stage| release_name(v, name, stage);
        assert_eq!(n("0.9.0", Some("Zirah 0.9 Beta"), Some("beta")), ("Zirah 0.9 Beta".into(), Some("beta")));
        assert_eq!(n("0.9.2", Some("Zirah 0.9.2 Beta"), Some("beta")), ("Zirah 0.9.2 Beta".into(), Some("beta")));
        assert_eq!(n("1.0.0", Some("Zirah 1.0 RC"), Some("rc")), ("Zirah 1.0 RC".into(), Some("rc")));
        assert_eq!(n("1.0.0", Some("Zirah 1.0"), None), ("Zirah 1.0".into(), None));
        assert_eq!(n("1.0.0", Some("Zirah 1.0"), Some("")), ("Zirah 1.0".into(), None));
        // Missing, another number, other words, or a stage the name doesn't say: the version.
        assert_eq!(n("0.22.0", None, None), ("Zirah 0.22.0".into(), None));
        assert_eq!(n("0.9.0", Some("Zirah 1.0"), None), ("Zirah 0.9.0".into(), None));
        assert_eq!(n("0.9.0", Some("Zirah 0.9 — signed by someone"), None), ("Zirah 0.9.0".into(), None));
        assert_eq!(n("0.9.0", Some("Zirah 0.9 Beta"), None), ("Zirah 0.9.0".into(), None));
        assert_eq!(n("0.9.0", Some("Zirah 0.9"), Some("beta")), ("Zirah 0.9.0".into(), None));
        assert_eq!(n("0.9.0", Some("Other 0.9 Beta"), Some("beta")), ("Zirah 0.9.0".into(), None));
    }

    #[test]
    fn reads_lists_and_names() {
        let l = parse_sums(&format!("{}  a.json\n", "ab".repeat(32))).unwrap();
        assert_eq!(l, vec![("a.json".into(), "ab".repeat(32))]);
        assert_eq!(parse_sums(&format!("{} *b.zst.001\n", "CD".repeat(32))).unwrap()[0], ("b.zst.001".into(), "cd".repeat(32)));
        assert!(parse_sums(&format!("{}  ../etc/x\n", "ab".repeat(32))).is_err());
        assert_eq!(ImageList::name_for("zirah_0.22.0_x86-64.raw.zst.002").as_deref(), Some("zirah_0.22.0_x86-64.json"));
        assert_eq!(ImageList::name_for("zirah_0.22.0_arm64.raw.zst").as_deref(), Some("zirah_0.22.0_arm64.json"));
        assert_eq!(ImageList::name_for("zirah_0.22.0_x86-64.raw"), None);
        assert_eq!(ImageList::name_for("other.raw.zst"), None);
        // .iso files, as 0.9.12 publishes them
        assert_eq!(ImageList::name_for("zirah_0.9.12_x86-64.iso").as_deref(), Some("zirah_0.9.12_x86-64.json"));
        assert_eq!(ImageList::name_for("zirah_0.9.12_arm64.iso").as_deref(), Some("zirah_0.9.12_arm64.json"));
        assert_eq!(ImageList::name_for("zirah_0.9.12_x86-64.iso.zst"), None);
        assert_eq!(ImageList::name_for("zirah_0.9.12_riscv.iso"), None);
        assert_eq!(ImageList::name_for("zirah_../x_arm64.iso"), None);
        assert_eq!(ImageList::version_of("zirah_0.9.12_arm64.json"), Some(("0.9.12", "arm64")));
        assert_eq!(ImageList::version_of("zirah_0.9/12_arm64.json"), None);
    }

    const SUM: &str = "abababababababababababababababababababababababababababababababab";

    /// A 0.9.12 description: the .iso, and the .raw/.zst/parts older USB
    /// Makers read, `raw` being the .iso's own bytes.
    fn description_0912(urls: &str, extra: &str) -> String {
        format!(
            r#"{{"version": "0.9.12", "arch": "x86-64", "built": 1798000000, "name": "Zirah 0.9.12 Beta", "stage": "beta",
              "raw": {{"name": "zirah_0.9.12_x86-64.raw", "size": 2148500000, "sha256": "{SUM}"}},
              "zst": {{"name": "zirah_0.9.12_x86-64.raw.zst", "size": 1900000000, "sha256": "{SUM}"}},
              "parts": [],
              "iso": {{"name": "zirah_0.9.12_x86-64.iso", "size": 2148500000, "sha256": "{SUM}", "urls": [{urls}]}}{extra}}}"#
        )
    }

    #[test]
    fn reads_an_iso_in_the_description() {
        let sf = r#""https://downloads.sourceforge.net/project/zirah/v0.9.12/zirah_0.9.12_x86-64.iso""#;
        let j = ImageList::parse(description_0912(sf, r#", "something": {"new": true}"#).as_bytes()).expect("a 0.9.12 description, with a key it doesn't know");
        let iso = j.iso.as_ref().unwrap();
        assert_eq!(iso.urls, vec!["https://downloads.sourceforge.net/project/zirah/v0.9.12/zirah_0.9.12_x86-64.iso".to_string()]);
        // The .iso is what's downloaded and written, and it isn't on GitHub.
        assert_eq!(j.files(), vec![iso.entry()]);
        assert_eq!(j.image_size(), 2148500000);
        assert!(!j.in_release("zirah_0.9.12_x86-64.iso"));
        assert!(j.in_release("zirah_0.9.12_x86-64.raw.zst"));
        assert_eq!(j.named().iter().map(|e| e.name.as_str()).collect::<Vec<_>>(), ["zirah_0.9.12_x86-64.iso", "zirah_0.9.12_x86-64.raw.zst"]);

        // urls empty (or left out): the .iso is in the release itself.
        let j = ImageList::parse(description_0912("", "").as_bytes()).unwrap();
        assert!(j.in_release("zirah_0.9.12_x86-64.iso"));
        let no_urls = description_0912("", "").replace(r#", "urls": []"#, "");
        assert!(ImageList::parse(no_urls.as_bytes()).unwrap().iso.unwrap().urls.is_empty());

        // Only the .iso, as later releases may describe it.
        let only = format!(r#"{{"version": "0.9.13", "arch": "arm64", "built": 1, "iso": {{"name": "zirah_0.9.13_arm64.iso", "size": 5, "sha256": "{SUM}"}}}}"#);
        let j = ImageList::parse(only.as_bytes()).expect("only an .iso");
        assert!(j.raw.is_none() && j.zst.is_none() && j.parts.is_empty());
        assert_eq!(j.files().len(), 1);
        assert_eq!(j.image_size(), 5);
        // Written back the same way: no empty raw or zst.
        let back = serde_json::to_string(&j).unwrap();
        assert!(!back.contains("\"raw\"") && !back.contains("\"zst\""), "{back}");

        // Refused: an address that isn't https, a wrong name, no image at all,
        // parts without the .zst they're cut from, half of raw/zst.
        let http = r#""http://downloads.sourceforge.net/project/zirah/v0.9.12/zirah_0.9.12_x86-64.iso""#;
        assert!(ImageList::parse(description_0912(http, "").as_bytes()).unwrap_err().contains("isn’t https"));
        assert!(ImageList::parse(description_0912(r#""https://user@example.com/x.iso""#, "").as_bytes()).is_err());
        assert!(ImageList::parse(description_0912("", "").replace("x86-64.iso\"", "x86-64.img\"").as_bytes()).is_err());
        let none = r#"{"version": "0.9.13", "arch": "arm64", "built": 1}"#;
        assert!(ImageList::parse(none.as_bytes()).is_err());
        let parts = only.replace(r#""built": 1,"#, &format!(r#""built": 1, "parts": [{{"name": "zirah_0.9.13_arm64.raw.zst.001", "size": 5, "sha256": "{SUM}"}}],"#));
        assert!(ImageList::parse(parts.as_bytes()).is_err());
        let half = description_0912("", "").replace(r#""zst": {"name": "zirah_0.9.12_x86-64.raw.zst", "size": 1900000000, "sha256": ""#, r#""zstx": {"name": "x", "size": 1, "sha256": ""#);
        assert!(ImageList::parse(half.as_bytes()).is_err());
        // A version that would leave its folder
        assert!(ImageList::parse(only.replace("0.9.13", "../13").as_bytes()).is_err());
    }

    #[test]
    fn local_and_https_addresses() {
        assert!(ok_url("https://downloads.sourceforge.net/project/zirah/v1/zirah_1_x86-64.iso"));
        assert!(ok_url("http://127.0.0.1:8080/x.iso"));
        assert!(!ok_url("http://example.com/x.iso"));
        assert!(!ok_url("ftp://example.com/x.iso"));
        assert!(!ok_url("https:///x.iso"));
        assert!(!ok_url("https://a b/x.iso"));
        assert!(!ok_url("https://evil.example@github.com/x.iso"));
    }
}
