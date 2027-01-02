//! What the app keeps, in its own config folder (macOS: ~/Library/Application
//! Support/org.zirah.remote, Windows: %APPDATA%\org.zirah.remote, Linux:
//! ~/.config/org.zirah.remote), each file readable by its owner only where
//! the system allows it:
//!   identity.json  this computer's keys (Ed25519 + ML-DSA-65), made once
//!   zirahs.json    the Zirahs paired with it: their public keys (pinned at
//!                  pairing), name, look, where they were last reached, the
//!                  relay each says it has and the way the last line went,
//!                  each pairing's knock secret (CONTRACT.md "A knock of
//!                  its own"), so it's kept as identity.json is, whether
//!                  files and pages from it are asked about, taken or
//!                  never taken, and what its rules kept off when last seen
//!   knocks.json    the knock secrets again, each with its pairing (the
//!                  Zirah and when it was paired): an app of 0.1.1 or
//!                  older saves zirahs.json without what it doesn't know, so
//!                  after going back to one and forward again they come from here
//!   never.json     the Zirahs files and pages are never taken from, again
//!                  (an older app writes zirahs.json back without that)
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
    /// Files and pages from this Zirah (the board A13, the person's own
    /// choice under the Zirah's rules): "ask", "always" or "never"; none
    /// kept (or one this doesn't know) is Ask
    #[serde(default, rename = "fromZirah", skip_serializing_if = "String::is_empty")]
    pub from_zirah: String,
    /// What the Zirah's rules kept off, as the line names them, when it was
    /// last reached (its card says so before connecting)
    #[serde(default, rename = "rulesOff", skip_serializing_if = "Vec::is_empty")]
    pub rules_off: Vec<String>,
}

/// Files and pages from a Zirah, the person's choice for it
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Takes {
    /// Each file waits for Accept or Decline; pages for Print…
    Ask,
    /// Files go straight into Downloads; pages still wait for Print…
    Always,
    /// Neither: print and send aren't offered it, and what comes is refused
    Never,
}

impl Takes {
    pub fn of(s: &str) -> Takes {
        match s {
            "always" => Takes::Always,
            "never" => Takes::Never,
            _ => Takes::Ask,
        }
    }
    pub fn word(self) -> &'static str {
        match self {
            Takes::Ask => "ask",
            Takes::Always => "always",
            Takes::Never => "never",
        }
    }
}

impl Saved {
    pub fn id(&self) -> String {
        self.zirah.peer.id()
    }

    pub fn from_zirah(&self) -> Takes {
        Takes::of(&self.from_zirah)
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
            "fromZirah": self.from_zirah().word(),
            "rulesOff": self.rules_off,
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

/// never.json: the Zirahs Never is chosen for (their key ids). An older app
/// (remote-v0.1.0, v0.1.1) reads zirahs.json and writes it back without
/// `fromZirah`, but never opens this file, so a Never outlives going back to
/// it and forward again (the coordinator's check, 2 Jan). Ask and Always
/// need nothing of it: none kept is Ask, and Always turning into Ask only
/// asks more
#[derive(Serialize, Deserialize, Default)]
struct NeverFile {
    v: u32,
    #[serde(default)]
    never: Vec<String>,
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
    /// Held for each change to zirahs.json, read to written: the Zirah can
    /// make them come often (TURNED_OFF, coming back), and none is lost to
    /// another at the same moment (the review's L2)
    zirahs_lock: std::sync::Mutex<()>,
}

impl Store {
    pub fn new(dir: PathBuf) -> Self {
        Self { dir, zirahs_lock: std::sync::Mutex::new(()) }
    }

    /// One change to the paired Zirahs: read, changed by `f` (Ok(false): no
    /// change, nothing written), written, with no other change between
    fn change<T>(&self, f: impl FnOnce(&mut Vec<Saved>) -> Result<(T, bool), String>) -> Result<T, String> {
        let _held = self.zirahs_lock.lock().unwrap_or_else(|e| e.into_inner());
        let mut all = self.zirahs();
        let (out, changed) = f(&mut all)?;
        if changed {
            self.write_zirahs(&all)?;
        }
        Ok(out)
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
        // (Never in either file is Never: off wins)
        let never = std::fs::read_to_string(self.path("never.json"))
            .ok()
            .and_then(|t| serde_json::from_str::<NeverFile>(&t).ok())
            .map(|f| f.never)
            .unwrap_or_default();
        for s in all.iter_mut().filter(|s| never.contains(&s.id())) {
            s.from_zirah = Takes::Never.word().to_string();
        }
        all
    }

    /// knocks.json first (a secret is never only in zirahs.json, which an app
    /// of 0.1.1 or older saves without it), then never.json, then zirahs.json;
    /// one not saved: an error, so a secret just given isn't said to be kept.
    /// One change at a time with the others (`change`, which the app itself
    /// uses; this whole-list save is the tests')
    #[cfg(test)]
    pub fn save_zirahs(&self, zirahs: &[Saved]) -> Result<(), String> {
        let _held = self.zirahs_lock.lock().unwrap_or_else(|e| e.into_inner());
        self.write_zirahs(zirahs)
    }

    fn write_zirahs(&self, zirahs: &[Saved]) -> Result<(), String> {
        self.save_knocks(zirahs).map_err(|e| format!("the paired Zirahs can't be saved: {e}"))?;
        // never.json first: stopped between the two, a Never is still in one
        // of them. (One an older app forgot goes from it here; one it paired
        // again stays Never: off wins)
        let never = NeverFile { v: 1, never: zirahs.iter().filter(|s| s.from_zirah() == Takes::Never).map(|s| s.id()).collect() };
        if !never.never.is_empty() || self.path("never.json").exists() {
            let text = serde_json::to_vec_pretty(&never).map_err(|e| e.to_string())?;
            write_private(&self.path("never.json"), &text).map_err(|e| format!("the paired Zirahs can't be saved: {e}"))?;
        }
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
        self.change(|all| {
            let id = zirah.peer.id();
            all.retain(|s| s.id() != id);
            // (paired anew: Ask again, and its rules not seen yet)
            let saved = Saved { zirah, paired_at: now(), last_seen: now(), relay: String::new(), last_path: String::new(), from_zirah: String::new(), rules_off: Vec::new() };
            all.insert(0, saved.clone());
            Ok((saved, true))
        })
    }

    /// Reached again: where (None: through its relay, whose address isn't
    /// the Zirah's), its name, look and relay now, and the way the line went
    /// (the keys never change here)
    pub fn seen(&self, id: &str, address: Option<&str>, name: &str, look: &str, relay: Option<&str>, path: &str) {
        let _ = self.change(|all| {
            let Some(s) = all.iter_mut().find(|s| s.id() == id) else { return Ok(((), false)) };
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
            Ok(((), true))
        });
    }

    /// Files and pages from this Zirah: Ask, Always or Never
    pub fn set_from_zirah(&self, id: &str, choice: Takes) -> Result<(), String> {
        self.change(|all| {
            let s = all.iter_mut().find(|s| s.id() == id).ok_or_else(|| "That Zirah isn’t paired with this computer.".to_string())?;
            s.from_zirah = choice.word().to_string();
            Ok(((), true))
        })
    }

    /// The Zirahs files and pages are never taken from (their key ids)
    pub fn never_back(&self) -> Vec<String> {
        self.zirahs().iter().filter(|s| s.from_zirah() == Takes::Never).map(|s| s.id()).collect()
    }

    /// What its rules keep off now, as it said (RULED's names only, each once)
    pub fn rules_seen(&self, id: &str, off: &[String]) {
        let mut off: Vec<String> = off.iter().filter(|n| line::desk::RULED.contains(&n.as_str())).cloned().collect();
        off.dedup();
        let _ = self.change(|all| {
            let Some(s) = all.iter_mut().find(|s| s.id() == id) else { return Ok(((), false)) };
            if s.rules_off == off {
                return Ok(((), false));
            }
            s.rules_off = off;
            Ok(((), true))
        });
    }

    /// The knock secret this Zirah gave (KNOCK), kept with its pairing; Ok(false)
    /// when it isn't saved here (forgotten meanwhile): then it isn't said to be kept
    pub fn keep_knock(&self, id: &str, secret: &line::keys::KnockSecret) -> Result<bool, String> {
        self.change(|all| {
            let Some(s) = all.iter_mut().find(|s| s.id() == id) else { return Ok((false, false)) };
            s.zirah.peer.knock = secret.clone();
            Ok((true, true))
        })
    }

    pub fn forget(&self, id: &str) -> Result<(), String> {
        self.change(|all| {
            all.retain(|s| s.id() != id);
            Ok(((), true))
        })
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
    // (a name of its own each time: two writes at once never share one; the review's L2)
    static NEXT: std::sync::atomic::AtomicU64 = std::sync::atomic::AtomicU64::new(0);
    let stamp = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.as_nanos()).unwrap_or(0);
    let tmp = path.with_extension(format!("json.{}-{}-{stamp}.new", std::process::id(), NEXT.fetch_add(1, std::sync::atomic::Ordering::Relaxed)));
    let written = write_then_rename(&tmp, path, bytes);
    if written.is_err() {
        let _ = std::fs::remove_file(&tmp);
    }
    written
}

fn write_then_rename(tmp: &Path, path: &Path, bytes: &[u8]) -> std::io::Result<()> {
    let mut options = std::fs::OpenOptions::new();
    options.write(true).create_new(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        options.mode(0o600);
    }
    let mut f = options.open(tmp)?;
    f.write_all(bytes)?;
    f.sync_all()?;
    drop(f);
    std::fs::rename(tmp, path)
}

#[cfg(test)]
mod tests {
    use super::*;
    use line::keys::{hex, Peer};
    use std::sync::Arc;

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

    // Changes at the same moment from several threads (the Zirah's
    // TURNED_OFF and come-backs beside a click on Never): none is lost, the
    // file always reads whole, and no temp file is left (the review's L2)
    #[test]
    fn changes_at_once_are_all_kept() {
        let dir = scratch("at-once");
        let store = Arc::new(Store::new(dir.clone()));
        let make = |name: &str| {
            let z = Identity::generate().unwrap();
            Zirah {
                peer: Peer { ed25519: hex(&z.ed25519), mldsa: hex(&z.mldsa_public), name: name.into(), system: "zirah".into(), ..Default::default() },
                look: "Glass".into(),
                addresses: vec!["192.168.1.20:4741".into()],
                may: "use".into(),
            }
        };
        let a = store.add(make("A")).unwrap().id();
        let b = store.add(make("B")).unwrap().id();
        let done = Arc::new(std::sync::atomic::AtomicBool::new(false));
        let reader = std::thread::spawn({
            let (dir, done) = (dir.clone(), done.clone());
            move || {
                let mut reads = 0;
                while !done.load(std::sync::atomic::Ordering::SeqCst) {
                    let t = std::fs::read_to_string(dir.join("zirahs.json")).unwrap();
                    assert_eq!(serde_json::from_str::<ZirahsFile>(&t).unwrap().zirahs.len(), 2, "read whole");
                    reads += 1;
                }
                reads
            }
        });
        let threads: Vec<_> = (0..4)
            .map(|t| {
                let (store, a, b) = (store.clone(), a.clone(), b.clone());
                std::thread::spawn(move || {
                    for i in 0..60 {
                        match t {
                            0 => store.seen(&a, Some(&format!("192.168.1.{}:4741", i % 200)), "A", "Glass", None, "udp"),
                            1 => store.rules_seen(&a, &[if i % 2 == 0 { "print" } else { "send" }.to_string()]),
                            2 => store.set_from_zirah(&b, if i % 2 == 0 { Takes::Always } else { Takes::Never }).unwrap(),
                            _ => store.seen(&b, None, "B", "Glass", Some("relay.example.com:443"), "relay"),
                        }
                    }
                })
            })
            .collect();
        for t in threads {
            t.join().unwrap();
        }
        done.store(true, std::sync::atomic::Ordering::SeqCst);
        assert!(reader.join().unwrap() > 0);
        let all = store.zirahs();
        let (za, zb) = (all.iter().find(|s| s.id() == a).unwrap(), all.iter().find(|s| s.id() == b).unwrap());
        // (each thread's last word is there)
        assert_eq!(za.zirah.addresses[0], "192.168.1.59:4741");
        assert_eq!(za.rules_off, vec!["send".to_string()]);
        assert_eq!(zb.from_zirah(), Takes::Never);
        assert_eq!(zb.last_path, "relay");
        let left: Vec<String> = std::fs::read_dir(&dir).unwrap().flatten().map(|e| e.file_name().to_string_lossy().into_owned()).filter(|n| n.ends_with(".new")).collect();
        assert!(left.is_empty(), "{left:?}");
        let _ = std::fs::remove_dir_all(&dir);
    }

    // Going back to an older app (remote-v0.1.1, 8548c1f6) and forward
    // again: it reads zirahs.json with its own Saved (below, as it is there)
    // and, at its next connection, writes back only what that knows
    #[test]
    fn an_older_app_keeps_a_never() {
        #[derive(Serialize, Deserialize)]
        struct OlderSaved {
            #[serde(flatten)]
            zirah: Zirah,
            #[serde(default, rename = "pairedAt")]
            paired_at: u64,
            #[serde(default, rename = "lastSeen")]
            last_seen: u64,
            #[serde(default, skip_serializing_if = "String::is_empty")]
            relay: String,
            #[serde(default, rename = "lastPath", skip_serializing_if = "String::is_empty")]
            last_path: String,
        }
        #[derive(Serialize, Deserialize)]
        struct OlderFile {
            v: u32,
            zirahs: Vec<OlderSaved>,
        }
        let older_app_connects = |dir: &Path| {
            let f: OlderFile = serde_json::from_str(&std::fs::read_to_string(dir.join("zirahs.json")).unwrap()).expect("the older app reads it");
            std::fs::write(dir.join("zirahs.json"), serde_json::to_vec_pretty(&f).unwrap()).unwrap();
            f.zirahs.len()
        };
        let dir = scratch("older-app");
        let store = Store::new(dir.clone());
        let make = |name: &str| {
            let z = Identity::generate().unwrap();
            Zirah {
                peer: Peer { ed25519: hex(&z.ed25519), mldsa: hex(&z.mldsa_public), name: name.into(), system: "zirah".into(), ..Default::default() },
                look: "Glass".into(),
                addresses: vec!["192.168.1.20:4741".into()],
                may: "use".into(),
            }
        };
        let (never, always, ask) = (store.add(make("Work")).unwrap().id(), store.add(make("Home")).unwrap().id(), store.add(make("Lab")).unwrap().id());
        store.set_from_zirah(&never, Takes::Never).unwrap();
        store.set_from_zirah(&always, Takes::Always).unwrap();
        store.rules_seen(&never, &["print".into()]);
        assert_eq!(older_app_connects(&dir), 3, "every Zirah still there for it");
        assert!(!std::fs::read_to_string(dir.join("zirahs.json")).unwrap().contains("fromZirah"), "it wrote back without the choices");
        let of = |id: &str| store.zirahs().into_iter().find(|s| s.id() == id).unwrap();
        assert_eq!(of(&never).from_zirah(), Takes::Never, "Never outlives it");
        assert_eq!(store.never_back(), vec![never.clone()]);
        assert_eq!(of(&always).from_zirah(), Takes::Ask, "Always asks again: more, never less");
        assert_eq!(of(&ask).from_zirah(), Takes::Ask);
        assert!(of(&never).rules_off.is_empty(), "what its rules kept off: seen again at the next connection");
        // Changed again here: both files say so; Never taken back, none kept
        store.set_from_zirah(&never, Takes::Ask).unwrap();
        older_app_connects(&dir);
        assert!(store.never_back().is_empty());
        store.set_from_zirah(&ask, Takes::Never).unwrap();
        store.forget(&ask).unwrap();
        let kept: NeverFile = serde_json::from_str(&std::fs::read_to_string(dir.join("never.json")).unwrap()).unwrap();
        assert!(kept.never.is_empty(), "a forgotten Zirah's Never goes with it");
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
        // Files and pages from it: Ask until the person says otherwise
        assert_eq!(store.zirahs()[0].from_zirah(), Takes::Ask);
        assert_eq!(store.zirahs()[0].view()["fromZirah"], "ask");
        store.set_from_zirah(&saved.id(), Takes::Never).unwrap();
        assert_eq!(store.zirahs()[0].from_zirah(), Takes::Never);
        assert_eq!(store.never_back(), vec![saved.id()]);
        store.set_from_zirah(&saved.id(), Takes::Always).unwrap();
        assert!(store.never_back().is_empty());
        assert!(store.set_from_zirah("0000000000000000", Takes::Never).is_err());
        assert_eq!(Takes::of("sometimes"), Takes::Ask);
        // What its rules kept off, as it said last
        store.rules_seen(&saved.id(), &["print".into(), "send".into(), "webcam".into()]);
        assert_eq!(store.zirahs()[0].rules_off, vec!["print".to_string(), "send".to_string()]);
        assert_eq!(store.zirahs()[0].view()["rulesOff"], serde_json::json!(["print", "send"]));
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
