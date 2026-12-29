//! What each side proves inside the seal (CONTRACT.md, "Who's who" and
//! "Pairing"):
//!
//! - every connection: each side signs this connection (the TLS exporter and
//!   both Ed25519 keys) with its ML-DSA-65 key, so the connection holds while
//!   either Ed25519 or ML-DSA does;
//! - pairing: SPAKE2 on the six numbers, then each side's MAC over the same
//!   transcript plus both ML-DSA keys and names, under a key from SPAKE2 and
//!   the exporter: someone in the middle without the numbers can't swap keys,
//!   and four words from it are shown on both screens before Pair is pressed.
use crate::keys::Identity;
use crate::ossl;
use ring::hmac;
use spake2::{Ed25519Group, Identity as SpakeId, Password, Spake2};

const APP_ID: &[u8] = b"zirah-remote app";
const ZIRAH_ID: &[u8] = b"zirah-remote zirah";

/// This connection, as both sides see it
pub fn transcript(exporter: &[u8; 32], app_ed25519: &[u8; 32], zirah_ed25519: &[u8; 32]) -> Vec<u8> {
    let mut t = b"zirah-remote proof v1".to_vec();
    t.extend_from_slice(exporter);
    t.extend_from_slice(app_ed25519);
    t.extend_from_slice(zirah_ed25519);
    t
}

fn signed_message(transcript: &[u8], side: &[u8]) -> Vec<u8> {
    let mut m = transcript.to_vec();
    m.extend_from_slice(side);
    m
}

pub fn sign(identity: &Identity, transcript: &[u8], app_side: bool) -> Result<Vec<u8>, String> {
    identity.sign_mldsa(&signed_message(transcript, if app_side { b"app" } else { b"zirah" }))
}

pub fn check(mldsa_public: &[u8], transcript: &[u8], app_side: bool, signature: &[u8]) -> bool {
    ossl::mldsa_verify(mldsa_public, &signed_message(transcript, if app_side { b"app" } else { b"zirah" }), signature)
}

/// Only digits, six of them
pub fn good_code(code: &str) -> bool {
    code.len() == 6 && code.bytes().all(|b| b.is_ascii_digit())
}

/// One side of SPAKE2 on the six numbers
pub struct Pairing {
    spake: Option<Spake2<Ed25519Group>>,
    pub message: Vec<u8>,
}

impl Pairing {
    pub fn app(code: &str) -> Self {
        let (s, m) = Spake2::<Ed25519Group>::start_a(&Password::new(code.as_bytes()), &SpakeId::new(APP_ID), &SpakeId::new(ZIRAH_ID));
        Self { spake: Some(s), message: m }
    }

    pub fn zirah(code: &str) -> Self {
        let (s, m) = Spake2::<Ed25519Group>::start_b(&Password::new(code.as_bytes()), &SpakeId::new(APP_ID), &SpakeId::new(ZIRAH_ID));
        Self { spake: Some(s), message: m }
    }

    /// The key both sides now have, if the other's message was SPAKE2's
    /// (a wrong code still gives a key: the MACs tell)
    pub fn finish(&mut self, theirs: &[u8]) -> Option<Confirm> {
        let s = self.spake.take()?;
        let k = s.finish(theirs).ok()?;
        Some(Confirm { key: k })
    }
}

pub struct Confirm {
    key: Vec<u8>,
}

impl Drop for Confirm {
    fn drop(&mut self) {
        self.key.fill(0);
    }
}

/// What the pairing binds: this connection and both computers' keys and names
pub fn pairing_transcript(transcript: &[u8], app_mldsa: &[u8], zirah_mldsa: &[u8], app_name: &str, zirah_name: &str) -> Vec<u8> {
    let mut t = transcript.to_vec();
    t.extend_from_slice(b"pair");
    for part in [app_mldsa, zirah_mldsa, app_name.as_bytes(), zirah_name.as_bytes()] {
        t.extend_from_slice(&(part.len() as u32).to_be_bytes());
        t.extend_from_slice(part);
    }
    t
}

impl Confirm {
    fn mac_key(&self, exporter: &[u8; 32]) -> hmac::Key {
        let prk = ring::hkdf::Salt::new(ring::hkdf::HKDF_SHA256, exporter).extract(&self.key);
        let mut k = [0u8; 32];
        prk.expand(&[b"zirah-remote pair confirm v1"], ring::hkdf::HKDF_SHA256)
            .and_then(|okm| okm.fill(&mut k))
            .expect("32 bytes from HKDF");
        let key = hmac::Key::new(hmac::HMAC_SHA256, &k);
        k.fill(0);
        key
    }

    pub fn mac(&self, exporter: &[u8; 32], pair_transcript: &[u8], app_side: bool) -> Vec<u8> {
        let mut m = if app_side { b"app".to_vec() } else { b"zirah".to_vec() };
        m.extend_from_slice(pair_transcript);
        hmac::sign(&self.mac_key(exporter), &m).as_ref().to_vec()
    }

    pub fn check(&self, exporter: &[u8; 32], pair_transcript: &[u8], app_side: bool, mac: &[u8]) -> bool {
        let mut m = if app_side { b"app".to_vec() } else { b"zirah".to_vec() };
        m.extend_from_slice(pair_transcript);
        hmac::verify(&self.mac_key(exporter), &m, mac).is_ok()
    }

    /// The four words both screens show
    pub fn words(&self, exporter: &[u8; 32], pair_transcript: &[u8]) -> [&'static str; 4] {
        let mut m = b"words".to_vec();
        m.extend_from_slice(pair_transcript);
        let t = hmac::sign(&self.mac_key(exporter), &m);
        let b = t.as_ref();
        [WORDS[b[0] as usize], WORDS[b[1] as usize], WORDS[b[2] as usize], WORDS[b[3] as usize]]
    }
}

/// 256 short, plain words that don't look or sound alike
pub const WORDS: [&str; 256] = [
    "acorn", "anchor", "apple", "arrow", "badge", "bagel", "banjo", "barn", "basket", "beach", "beacon", "bell", "bench", "berry", "bicycle", "bird",
    "blanket", "boat", "bonnet", "book", "bottle", "bowl", "bracelet", "branch", "bread", "brick", "bridge", "broom", "bucket", "button", "cabin", "cactus",
    "camel", "camera", "candle", "canoe", "carpet", "carrot", "castle", "cherry", "chess", "circle", "clock", "cloud", "clover", "coconut", "comet", "compass",
    "cookie", "copper", "coral", "cotton", "crayon", "cricket", "crown", "cup", "daisy", "desert", "diamond", "dolphin", "donkey", "door", "dragon", "drum",
    "eagle", "easel", "elbow", "engine", "falcon", "feather", "fence", "fern", "fiddle", "flag", "flute", "forest", "fossil", "fountain", "fox", "garden",
    "garlic", "gate", "giraffe", "glacier", "glove", "goat", "grape", "guitar", "hammer", "harbor", "harp", "hat", "hazel", "helmet", "hill", "honey",
    "horse", "igloo", "island", "ivory", "jacket", "jaguar", "jar", "jelly", "jigsaw", "kayak", "kettle", "kite", "kiwi", "koala", "ladder", "lagoon",
    "lamp", "lantern", "lemon", "lettuce", "lighthouse", "lily", "lion", "lizard", "lobster", "magnet", "mango", "maple", "marble", "meadow", "melon", "mirror",
    "mitten", "monkey", "moon", "moose", "mountain", "mushroom", "needle", "nest", "noodle", "oak", "oar", "ocean", "olive", "onion", "orange", "orchid",
    "otter", "owl", "paddle", "panda", "parrot", "peach", "peanut", "pear", "pebble", "pelican", "pencil", "penguin", "pepper", "piano", "pillow", "pine",
    "pirate", "planet", "plum", "pocket", "pony", "popcorn", "potato", "pumpkin", "puzzle", "quilt", "rabbit", "raccoon", "radio", "rainbow", "raisin", "raven",
    "ribbon", "river", "robin", "rocket", "rope", "rose", "saddle", "sail", "salmon", "sandal", "saucer", "scarf", "seal", "shell", "ship", "shovel",
    "silver", "skate", "sled", "snail", "sock", "spider", "spoon", "squirrel", "star", "stone", "strawberry", "sugar", "sun", "swan", "sweater", "table",
    "teapot", "tiger", "toast", "tomato", "torch", "tower", "tractor", "train", "trumpet", "tulip", "turtle", "umbrella", "valley", "vase", "violin", "volcano",
    "wagon", "walnut", "walrus", "wand", "whale", "wheel", "whistle", "willow", "window", "wolf", "wool", "yacht", "yarn", "zebra", "zipper", "lake",
    "cedar", "cliff", "dune", "ember", "field", "grove", "hedge", "inlet", "jade", "knot", "ledge", "mist", "north", "orbit", "prism", "quartz",
];

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn words_unique() {
        let mut w: Vec<_> = WORDS.to_vec();
        w.sort();
        w.dedup();
        assert_eq!(w.len(), 256);
    }

    #[test]
    fn pairing_agrees_only_with_the_same_code() {
        let ex = [9u8; 32];
        let pt = pairing_transcript(b"t", b"a", b"z", "Alex's Mac", "Zirah");
        let mut a = Pairing::app("482913");
        let mut z = Pairing::zirah("482913");
        let (am, zm) = (a.message.clone(), z.message.clone());
        let ca = a.finish(&zm).unwrap();
        let cz = z.finish(&am).unwrap();
        assert!(cz.check(&ex, &pt, true, &ca.mac(&ex, &pt, true)));
        assert!(ca.check(&ex, &pt, false, &cz.mac(&ex, &pt, false)));
        assert_eq!(ca.words(&ex, &pt), cz.words(&ex, &pt));

        let mut a2 = Pairing::app("482914");
        let mut z2 = Pairing::zirah("482913");
        let (am2, zm2) = (a2.message.clone(), z2.message.clone());
        let ca2 = a2.finish(&zm2).unwrap();
        let cz2 = z2.finish(&am2).unwrap();
        assert!(!cz2.check(&ex, &pt, true, &ca2.mac(&ex, &pt, true)));
    }

    #[test]
    fn codes() {
        assert!(good_code("012345"));
        assert!(!good_code("12345"));
        assert!(!good_code("12a456"));
    }
}
