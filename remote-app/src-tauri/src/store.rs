//! What the app keeps, in its own config folder (macOS: ~/Library/Application
//! Support/org.zirah.remote, Windows: %APPDATA%\org.zirah.remote, Linux:
//! ~/.config/org.zirah.remote), each file readable by its owner only where
//! the system allows it:
//!   identity.json  this computer's keys (Ed25519 + ML-DSA-65), made once
//!   zirahs.json    the Zirahs paired with it: their public keys (pinned at
//!                  pairing), name, look, where they were last reached, the
//!                  relay each says it has and the way the last line went,
//!                  and each pairing's knock secret (CONTRACT.md "A knock of
//!                  its own"), so it's kept as identity.json is
//!   knocks.json    the knock secrets again, each with its pairing (the
//!                  Zirah and when it was paired): an app of 0.1.1 or
//!                  older saves zirahs.json without what it doesn't know, so
//!                  after going back to one and forward again they come from here
//!   settings.json  the look the window is in
use line::app::Zirah;
use line::keys::{print_of, Identity};
use serde::{Deserialize, Serialize};
use std::io::Write;
use std::path::{Path, PathBuf};
use std::time::{SystemTime, UNIX_EPOCH};

pub fn now() -> u64 {
    SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_secs()).unwrap_or(0)
}

/// A paired Zirah as kept: what the line returned at pairing, and when it was last reached
#[derive(Serialize, Deserialize, Clone, Debug)]
pub struct Saved {
    #[serde(flatten)]
    pub zirah: Zirah,
    #[serde(default, rename = "pairedAt")]
    pub paired_at: u64,
    #[serde(default, rename = "lastSeen")]
    pub last_seen: u64,
    /// Its relay, "host:port", as the Zirah said it (HELLO_BACK), if it has one
    #[serde(default, skip_serializing_if = "String::is_empty")]
    pub relay: String,
    /// How the last line went: udp, tcp, relay, relay-tcp (through the relay
    /// at once next time, when it went through it)
    #[serde(default, rename = "lastPath", skip_serializing_if = "String::is_empty")]
    pub last_path: String,
}

impl Saved {
    pub fn id(&self) -> String {
        self.zirah.peer.id()
    }

    /// What the page is shown (no keys, only their print)
    pub fn view(&self) -> serde_json::Value {
        let print = match (self.zirah.peer.ed25519_key(), self.zirah.peer.mldsa_key()) {
            (Some(e), Some(m)) => print_of(&e, &m),
            _ => String::new(),
        };
        serde_json::json!({
            "id": self.id(),
            "name": self.zirah.peer.name,
            "system": self.zirah.peer.system,
            "look": self.zirah.look,
            "address": self.zirah.addresses.first().cloned().unwrap_or_default(),
            "may": self.zirah.may,
            "pairedAt": self.paired_at,
            "lastSeen": self.last_seen,
            "print": print,
        })
    }
}

#[derive(Serialize, Deserialize, Default)]
struct ZirahsFile {
    v: u32,
    zirahs: Vec<Saved>,
}

/// A pairing's knock secret as knocks.json keeps it: for that Zirah (its id)
/// as paired then (pairedAt), never for the same Zirah paired again
#[derive(Serialize, Deserialize)]
struct Knock {
    zirah: String,
    #[serde(rename = "pairedAt")]
    paired_at: u64,
    secret: line::keys::KnockSecret,
}

#[derive(Serialize, Deserialize, Default)]
struct KnocksFile {
    v: u32,
    knocks: Vec<Knock>,
}

#[derive(Serialize, Deserialize, Default, Clone)]
pub struct Settings {
    #[serde(default)]
    pub theme: String,
}

/// When newer versions of this app were last asked for, by which version,
/// and what was found (update.rs; asked at most once a day)
#[derive(Serialize, Deserialize, Default, Clone)]
pub struct UpdateSeen {
    #[serde(default)]
    pub checked: u64,
    #[serde(default)]
    pub by: String,
    #[serde(default)]
    pub offer: Option<crate::update::Offer>,
}

pub struct Store {
    dir: PathBuf,
}

impl Store {
    pub fn new(dir: PathBuf) -> Self {
        Self { dir }
    }

    fn path(&self, name: &str) -> PathBuf {
        self.dir.join(name)
    }

    /// This computer's keys: the ones made the first time, or new ones now
    pub fn identity(&self) -> Result<Identity, String> {
        let path = self.path("identity.json");
        match std::fs::read_to_string(&path) {
            Ok(text) => Identity::from_json(&text).map_err(|e| format!("this computer's keys can't be read ({e}): {}", path.display())),
            Err(e) if e.kind() == std::io::ErrorKind::NotFound => {
                let id = Identity::generate()?;
                let mut json = id.to_json()?;
                let written = write_private(&path, json.as_bytes());
                // (the JSON holds the private keys: don't leave a copy about)
                unsafe { json.as_bytes_mut().fill(0) };
                written.map_err(|e| format!("this computer's keys can't be saved: {e}"))?;
                Ok(id)
            }
            Err(e) => Err(format!("this computer's keys can't be read: {e}")),
        }
    }

    pub fn zirahs(&self) -> Vec<Saved> {
        let mut all = read_wiped(&self.path("zirahs.json"), |t| serde_json::from_str::<ZirahsFile>(t).ok()).map(|f| f.zirahs).unwrap_or_default();
        // A secret missing from zirahs.json (saved since by an app of 0.1.1 or
        // older): the one knocks.json keeps for that same pairing
        if all.iter().any(|s| s.zirah.peer.knock.is_empty()) {
            let kept = read_wiped(&self.path("knocks.json"), |t| serde_json::from_str::<KnocksFile>(t).ok()).map(|f| f.knocks).unwrap_or_default();
            for s in all.iter_mut().filter(|s| s.zirah.peer.knock.is_empty()) {
                if let Some(k) = kept.iter().find(|k| k.zirah == s.id() && k.paired_at == s.paired_at) {
                    s.zirah.peer.knock = k.secret.clone();
                }
            }
        }
        all
    }

    /// knocks.json first (a secret is never only in zirahs.json, which an app
    /// of 0.1.1 or older saves without it), then zirahs.json; either not saved:
    /// an error, so a secret just given isn't said to be kept
    pub fn save_zirahs(&self, zirahs: &[Saved]) -> Result<(), String> {
        self.save_knocks(zirahs).map_err(|e| format!("the paired Zirahs can't be saved: {e}"))?;
        let mut text = serde_json::to_vec_pretty(&ZirahsFile { v: 1, zirahs: zirahs.to_vec() }).map_err(|e| e.to_string())?;
        let written = write_private(&self.path("zirahs.json"), &text);
        // (it holds the knock secrets: no copy left about)
        line::wipe::bytes(&mut text);
        written.map_err(|e| format!("the paired Zirahs can't be saved: {e}"))
    }

    /// The knock secrets of these pairings, and no other (one forgotten, by
    /// this app or one of 0.1.1 or older, goes the next time); not written
    /// again when it says the same
    fn save_knocks(&self, zirahs: &[Saved]) -> std::io::Result<()> {
        let path = self.path("knocks.json");
        let knocks: Vec<Knock> = zirahs
            .iter()
            .filter(|s| !s.zirah.peer.knock.is_empty())
            .map(|s| Knock { zirah: s.id(), paired_at: s.paired_at, secret: s.zirah.peer.knock.clone() })
            .collect();
        if knocks.is_empty() && !path.exists() {
            return Ok(());
        }
        let mut text = serde_json::to_vec_pretty(&KnocksFile { v: 1, knocks }).map_err(std::io::Error::other)?;
        let same = std::fs::read(&path).map(|mut was| {
            let same = was == text;
            line::wipe::bytes(&mut was);
            same
        });
        let written = if same.unwrap_or(false) { Ok(()) } else { write_private(&path, &text) };
        line::wipe::bytes(&mut text);
        written
    }

    /// A Zirah just paired: kept by its keys (pairing again replaces the old entry)
    pub fn add(&self, zirah: Zirah) -> Result<Saved, String> {
        let mut all = self.zirahs();
        let id = zirah.peer.id();
        all.retain(|s| s.id() != id);
        let saved = Saved { zirah, paired_at: now(), last_seen: now(), relay: String::new(), last_path: String::new() };
        all.insert(0, saved.clone());
        self.save_zirahs(&all)?;
        Ok(saved)
    }

    /// Reached again: where (None: through its relay, whose address isn't
    /// the Zirah's), its name, look and relay now, and the way the line went
    /// (the keys never change here)
    pub fn seen(&self, id: &str, address: Option<&str>, name: &str, look: &str, relay: Option<&str>, path: &str) {
        let mut all = self.zirahs();
        if let Some(s) = all.iter_mut().find(|s| s.id() == id) {
            if let Some(address) = address {
                s.zirah.addresses.retain(|a| a != address);
                s.zirah.addresses.insert(0, address.to_string());
                s.zirah.addresses.truncate(4);
            }
            // (the Zirah says it each time: none now, none kept)
            s.relay = relay.unwrap_or("").to_string();
            s.last_path = path.to_string();
            if !name.is_empty() {
                s.zirah.peer.name = name.to_string();
            }
            if !look.is_empty() {
                s.zirah.look = look.to_string();
            }
            s.last_seen = now();
            let _ = self.save_zirahs(&all);
        }
    }

    /// The knock secret this Zirah gave (KNOCK), kept with its pairing; Ok(false)
    /// when it isn't saved here (forgotten meanwhile): then it isn't said to be kept
    pub fn keep_knock(&self, id: &str, secret: &line::keys::KnockSecret) -> Result<bool, String> {
        let mut all = self.zirahs();
        let Some(s) = all.iter_mut().find(|s| s.id() == id) else { return Ok(false) };
        s.zirah.peer.knock = secret.clone();
        self.save_zirahs(&all).map(|_| true)
    }

    pub fn forget(&self, id: &str) -> Result<(), String> {
        let mut all = self.zirahs();
        all.retain(|s| s.id() != id);
        self.save_zirahs(&all)
    }

    pub fn settings(&self) -> Settings {
        std::fs::read_to_string(self.path("settings.json")).ok().and_then(|t| serde_json::from_str(&t).ok()).unwrap_or_default()
    }

    pub fn save_settings(&self, s: &Settings) -> Result<(), String> {
        let text = serde_json::to_vec_pretty(s).map_err(|e| e.to_string())?;
        write_private(&self.path("settings.json"), &text).map_err(|e| e.to_string())
    }

    pub fn update_seen(&self) -> UpdateSeen {
        std::fs::read_to_string(self.path("update.json")).ok().and_then(|t| serde_json::from_str(&t).ok()).unwrap_or_default()
    }

    pub fn save_update_seen(&self, u: &UpdateSeen) -> Result<(), String> {
        let text = serde_json::to_vec_pretty(u).map_err(|e| e.to_string())?;
        write_private(&self.path("update.json"), &text).map_err(|e| e.to_string())
    }

    /// Where an update is downloaded and unpacked (emptied after each)
    pub fn update_folder(&self) -> PathBuf {
        self.path("update")
    }
}

/// A file that holds knock secrets, read and parsed, its text wiped after
fn read_wiped<T>(path: &Path, parse: impl FnOnce(&str) -> Option<T>) -> Option<T> {
    let mut text = std::fs::read_to_string(path).ok()?;
    let out = parse(&text);
    line::wipe::string(&mut text);
    out
}

/// Written whole or not at all (a new file, then renamed over the old one),
/// readable by its owner only on macOS and Linux. On Windows the app's
/// folder in the person's own profile is theirs already.
fn write_private(path: &Path, bytes: &[u8]) -> std::io::Result<()> {
    if let Some(dir) = path.parent() {
        std::fs::create_dir_all(dir)?;
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            let _ = std::fs::set_permissions(dir, std::fs::Permissions::from_mode(0o700));
        }
    }
    let tmp = path.with_extension("json.new");
    let _ = std::fs::remove_file(&tmp);
    let mut options = std::fs::OpenOptions::new();
    options.write(true).create_new(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        options.mode(0o600);
    }
    let mut f = options.open(&tmp)?;
    f.write_all(bytes)?;
    f.sync_all()?;
    drop(f);
    std::fs::rename(&tmp, path)
}

#[cfg(test)]
mod tests {
    use super::*;
    use line::keys::{hex, Peer};

    fn scratch(name: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("zirah-remote-test-{}-{name}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        d
    }

    #[test]
    fn keys_are_made_once_and_kept_private() {
        let dir = scratch("keys");
        let store = Store::new(dir.clone());
        let a = store.identity().unwrap();
        let b = store.identity().unwrap();
        assert_eq!(a.ed25519, b.ed25519);
        assert_eq!(a.mldsa_public, b.mldsa_public);
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            let mode = std::fs::metadata(dir.join("identity.json")).unwrap().permissions().mode();
            assert_eq!(mode & 0o777, 0o600);
        }
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn zirahs_are_kept_by_their_keys() {
        let dir = scratch("zirahs");
        let store = Store::new(dir.clone());
        let z = Identity::generate().unwrap();
        let zirah = Zirah {
            peer: Peer { ed25519: hex(&z.ed25519), mldsa: hex(&z.mldsa_public), name: "Alex's Zirah".into(), system: "zirah".into(), ..Default::default() },
            look: "Glass".into(),
            addresses: vec!["192.168.1.20:4741".into()],
            may: "use".into(),
        };
        let saved = store.add(zirah.clone()).unwrap();
        store.add(zirah).unwrap();
        assert_eq!(store.zirahs().len(), 1);
        store.seen(&saved.id(), Some("192.168.1.31:4741"), "Study", "Gel", Some("relay.example.com:443"), "udp");
        let back = &store.zirahs()[0];
        assert_eq!(back.zirah.addresses, vec!["192.168.1.31:4741".to_string(), "192.168.1.20:4741".to_string()]);
        assert_eq!(back.zirah.peer.name, "Study");
        assert_eq!((back.relay.as_str(), back.last_path.as_str()), ("relay.example.com:443", "udp"));
        // Through its relay: the relay's address is never kept as the Zirah's
        store.seen(&saved.id(), None, "Study", "Gel", Some("relay.example.com:443"), "relay");
        let back = &store.zirahs()[0];
        assert_eq!(back.zirah.addresses.len(), 2);
        assert_eq!(back.last_path, "relay");
        // No relay any more: none kept
        store.seen(&saved.id(), Some("192.168.1.31:4741"), "Study", "Gel", None, "tcp");
        assert_eq!(store.zirahs()[0].relay, "");
        assert_eq!(back.zirah.peer.ed25519, hex(&z.ed25519));
        assert_eq!(back.view()["print"], print_of(&z.ed25519, &z.mldsa_public));
        store.forget(&saved.id()).unwrap();
        assert!(store.zirahs().is_empty());
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn a_knock_secret_is_kept_with_its_pairing() {
        let dir = scratch("knock");
        let store = Store::new(dir.clone());
        let z = Identity::generate().unwrap();
        let mut zirah = Zirah {
            peer: Peer { ed25519: hex(&z.ed25519), mldsa: hex(&z.mldsa_public), name: "Office".into(), system: "zirah".into(), ..Default::default() },
            look: "Glass".into(),
            addresses: vec!["10.0.0.5:4741".into()],
            may: "use".into(),
        };
        // Given at pairing: kept with it; given later (at a sign-in): kept the same
        zirah.peer.knock = line::keys::KnockSecret("ab".repeat(32));
        let saved = store.add(zirah).unwrap();
        assert_eq!(store.zirahs()[0].zirah.peer.knock.0, "ab".repeat(32));
        assert!(store.keep_knock(&saved.id(), &line::keys::KnockSecret("cd".repeat(32))).unwrap());
        store.seen(&saved.id(), Some("10.0.0.6:4741"), "Office", "Glass", None, "udp");
        assert_eq!(store.zirahs()[0].zirah.peer.knock.0, "cd".repeat(32));
        // Only in zirahs.json, readable by its owner alone; never in what the page is shown
        let text = std::fs::read_to_string(dir.join("zirahs.json")).unwrap();
        assert!(text.contains(&"cd".repeat(32)));
        assert!(!store.zirahs()[0].view().to_string().contains(&"cd".repeat(32)));
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            assert_eq!(std::fs::metadata(dir.join("zirahs.json")).unwrap().permissions().mode() & 0o777, 0o600);
        }
        // A Zirah forgotten meanwhile: not kept, and not said to be
        store.forget(&saved.id()).unwrap();
        assert!(!store.keep_knock(&saved.id(), &line::keys::KnockSecret("ef".repeat(32))).unwrap());
        let _ = std::fs::remove_dir_all(&dir);
    }
    /// The app as 0.1.1 is (remote-v0.1.1, the same at 8548c1f6): what it keeps
    /// of a paired Zirah and how it saves it, copied as they were from
    /// line/src/keys.rs (Peer, its id), line/src/app.rs (Zirah) and this file
    /// (Saved, ZirahsFile, zirahs, save_zirahs, add, seen, forget; only the
    /// view and the keys' checks left out)
    mod v011 {
        use super::super::{now, write_private};
        use serde::{Deserialize, Serialize};
        use std::path::PathBuf;

        #[derive(Serialize, Deserialize, Clone, Debug, PartialEq)]
        pub struct Peer {
            pub ed25519: String, // hex
            pub mldsa: String,   // hex
            pub name: String,
            #[serde(default)]
            pub system: String,
        }

        impl Peer {
            pub fn id(&self) -> String {
                line::keys::unhex32(&self.ed25519).map(|k| line::keys::key_id(&k)).unwrap_or_default()
            }
        }

        #[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
        pub struct Zirah {
            #[serde(flatten)]
            pub peer: Peer,
            #[serde(default)]
            pub look: String,
            #[serde(default)]
            pub addresses: Vec<String>,
            #[serde(default)]
            pub may: String,
        }

        #[derive(Serialize, Deserialize, Clone, Debug)]
        pub struct Saved {
            #[serde(flatten)]
            pub zirah: Zirah,
            #[serde(default, rename = "pairedAt")]
            pub paired_at: u64,
            #[serde(default, rename = "lastSeen")]
            pub last_seen: u64,
            #[serde(default, skip_serializing_if = "String::is_empty")]
            pub relay: String,
            #[serde(default, rename = "lastPath", skip_serializing_if = "String::is_empty")]
            pub last_path: String,
        }

        impl Saved {
            pub fn id(&self) -> String {
                self.zirah.peer.id()
            }
        }

        #[derive(Serialize, Deserialize, Default)]
        struct ZirahsFile {
            v: u32,
            zirahs: Vec<Saved>,
        }

        pub struct Store {
            pub dir: PathBuf,
        }

        impl Store {
            fn path(&self, name: &str) -> PathBuf {
                self.dir.join(name)
            }

            pub fn zirahs(&self) -> Vec<Saved> {
                std::fs::read_to_string(self.path("zirahs.json"))
                    .ok()
                    .and_then(|t| serde_json::from_str::<ZirahsFile>(&t).ok())
                    .map(|f| f.zirahs)
                    .unwrap_or_default()
            }

            pub fn save_zirahs(&self, zirahs: &[Saved]) -> Result<(), String> {
                let text = serde_json::to_vec_pretty(&ZirahsFile { v: 1, zirahs: zirahs.to_vec() }).map_err(|e| e.to_string())?;
                write_private(&self.path("zirahs.json"), &text).map_err(|e| format!("the paired Zirahs can't be saved: {e}"))
            }

            pub fn add(&self, zirah: Zirah) -> Result<Saved, String> {
                let mut all = self.zirahs();
                let id = zirah.peer.id();
                all.retain(|s| s.id() != id);
                let saved = Saved { zirah, paired_at: now(), last_seen: now(), relay: String::new(), last_path: String::new() };
                all.insert(0, saved.clone());
                self.save_zirahs(&all)?;
                Ok(saved)
            }

            pub fn seen(&self, id: &str, address: Option<&str>, name: &str, look: &str, relay: Option<&str>, path: &str) {
                let mut all = self.zirahs();
                if let Some(s) = all.iter_mut().find(|s| s.id() == id) {
                    if let Some(address) = address {
                        s.zirah.addresses.retain(|a| a != address);
                        s.zirah.addresses.insert(0, address.to_string());
                        s.zirah.addresses.truncate(4);
                    }
                    s.relay = relay.unwrap_or("").to_string();
                    s.last_path = path.to_string();
                    if !name.is_empty() {
                        s.zirah.peer.name = name.to_string();
                    }
                    if !look.is_empty() {
                        s.zirah.look = look.to_string();
                    }
                    s.last_seen = now();
                    let _ = self.save_zirahs(&all);
                }
            }

            pub fn forget(&self, id: &str) -> Result<(), String> {
                let mut all = self.zirahs();
                all.retain(|s| s.id() != id);
                self.save_zirahs(&all)
            }
        }
    }

    #[test]
    fn going_back_to_app_0_1_1_loses_no_knock_secret() {
        let dir = scratch("back");
        let store = Store::new(dir.clone());
        let old = v011::Store { dir: dir.clone() };
        let zirah = |name: &str| {
            let z = Identity::generate().unwrap();
            Zirah {
                peer: Peer { ed25519: hex(&z.ed25519), mldsa: hex(&z.mldsa_public), name: name.into(), system: "zirah".into(), ..Default::default() },
                look: "Glass".into(),
                addresses: vec!["10.0.0.5:4741".into()],
                may: "use".into(),
            }
        };
        let secret = "ab".repeat(32);
        // Two Zirahs: one gave its secret, one (a 0.9.13) gave none
        let mut office = zirah("Office");
        office.peer.knock = line::keys::KnockSecret(secret.clone());
        let office = store.add(office).unwrap();
        let home = store.add(zirah("Home")).unwrap();
        let knocks = || std::fs::read_to_string(dir.join("knocks.json")).unwrap_or_default();
        assert!(knocks().contains(&secret));
        assert!(!knocks().contains(&home.id()));
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            assert_eq!(std::fs::metadata(dir.join("knocks.json")).unwrap().permissions().mode() & 0o777, 0o600);
        }
        // App 0.1.1 reads both and saves after reaching the other
        // one: zirahs.json without the secret (what it doesn't know, it drops)
        assert_eq!(old.zirahs().len(), 2);
        old.seen(&home.id(), Some("10.0.0.9:4741"), "Home", "Glass", None, "udp");
        assert!(!std::fs::read_to_string(dir.join("zirahs.json")).unwrap().contains(&secret));
        // Forward again: the secret back from knocks.json, and saved with it again
        let back = store.zirahs();
        assert_eq!(back.iter().find(|s| s.id() == office.id()).unwrap().zirah.peer.knock.0, secret);
        assert!(back.iter().find(|s| s.id() == home.id()).unwrap().zirah.peer.knock.is_empty());
        assert_eq!(back.iter().find(|s| s.id() == home.id()).unwrap().zirah.addresses[0], "10.0.0.9:4741");
        store.seen(&office.id(), Some("10.0.0.6:4741"), "Office", "Glass", None, "udp");
        assert!(std::fs::read_to_string(dir.join("zirahs.json")).unwrap().contains(&secret));
        // Paired again by 0.1.1 (so, when it was paired, later):
        // a new pairing, whose Zirah gives it a secret on its way in; the one
        // before isn't taken for it, and goes with the next save
        let mut all = store.zirahs();
        all.iter_mut().find(|s| s.id() == office.id()).unwrap().paired_at -= 100;
        store.save_zirahs(&all).unwrap();
        let again = office.zirah.clone();
        old.add(v011::Zirah {
            peer: v011::Peer { ed25519: again.peer.ed25519.clone(), mldsa: again.peer.mldsa.clone(), name: "Office".into(), system: "zirah".into() },
            look: again.look.clone(),
            addresses: again.addresses.clone(),
            may: again.may.clone(),
        })
        .unwrap();
        assert!(store.zirahs().iter().find(|s| s.id() == office.id()).unwrap().zirah.peer.knock.is_empty());
        assert!(knocks().contains(&secret));
        store.seen(&home.id(), None, "Home", "Glass", None, "relay");
        assert!(!knocks().contains(&secret));
        // Forgotten by 0.1.1: its secret goes with the next save too
        store.keep_knock(&office.id(), &line::keys::KnockSecret("cd".repeat(32))).unwrap();
        old.forget(&office.id()).unwrap();
        assert!(knocks().contains(&"cd".repeat(32)));
        assert!(store.zirahs().iter().all(|s| s.id() != office.id()));
        store.seen(&home.id(), None, "Home", "Glass", None, "relay");
        assert!(!knocks().contains(&"cd".repeat(32)));
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn a_pairing_kept_by_0_9_14_is_read_by_0_9_13s_line() {
        // 0.9.13's security service gives its line each pairing as kept, and
        // 0.9.14 keeps how it knocks there ("knock": "own"); 0.9.13's line
        // reads it with its own Peer (zirah-remote-line.rs peers_of)
        let p = serde_json::json!({"ed25519": "07".repeat(32), "mldsa": "09".repeat(1952), "name": "Laptop", "system": "macos",
                                   "may": "use", "since": 2000000000u64, "knock": "own"});
        let peer = serde_json::from_value::<v011::Peer>(p).unwrap();
        assert_eq!(peer.name, "Laptop");
    }
}
