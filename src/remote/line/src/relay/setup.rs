//! zirah-relay's files (src/remote/relay/README.md): its settings
//! (/etc/zirah-relay/relay.json), the Zirahs it takes
//! (/etc/zirah-relay/allowed.json, written by `zirah-relay allow`: the
//! SHA-256 of each one's key, never the key) and its own keys
//! (/var/lib/zirah-relay/key.json, only its owner may read it).
use super::serve::Limits;
use crate::keys::{hex, unhex32, Identity};
use serde_json::json;
use std::io::Write;
use std::net::{IpAddr, Ipv6Addr};
use std::path::{Path, PathBuf};
use std::time::Duration;

pub const CONFIG: &str = "/etc/zirah-relay/relay.json";
pub const ALLOWED: &str = "/etc/zirah-relay/allowed.json";
pub const KEY: &str = "/var/lib/zirah-relay/key.json";

/// relay.json: every field may be left out (CONTRACT.md's numbers then)
#[derive(Clone, Debug, PartialEq)]
pub struct Config {
    /// Where it listens ("::": every address, IPv6 and IPv4)
    pub listen: IpAddr,
    /// Its UDP port (443), and TCP's (443; 0: no TCP)
    pub port: u16,
    pub tcp_port: u16,
    pub limits: Limits,
    pub key_file: PathBuf,
    pub allow_file: PathBuf,
}

impl Default for Config {
    fn default() -> Self {
        Config {
            listen: IpAddr::V6(Ipv6Addr::UNSPECIFIED),
            port: 443,
            tcp_port: 443,
            limits: Limits::default(),
            key_file: KEY.into(),
            allow_file: ALLOWED.into(),
        }
    }
}

impl Config {
    /// The file's settings; none at all when there's no file
    pub fn load(path: &Path) -> Result<Config, String> {
        match std::fs::read(path) {
            Ok(b) => Self::from_json(&b).map_err(|e| format!("{}: {e}", path.display())),
            Err(e) if e.kind() == std::io::ErrorKind::NotFound => Ok(Config::default()),
            Err(e) => Err(format!("{}: {e}", path.display())),
        }
    }

    pub fn from_json(b: &[u8]) -> Result<Config, String> {
        let v: serde_json::Value = serde_json::from_slice(b).map_err(|e| format!("not JSON: {e}"))?;
        if !v.is_object() {
            return Err("not a JSON object".into());
        }
        let mut c = Config::default();
        let known = ["listen", "port", "tcpPort", "links", "flowsPerZirah", "fromOnePlace", "newAMinute", "flowMbits", "idleSeconds", "keyFile", "allowFile"];
        if let Some(k) = v.as_object().unwrap().keys().find(|k| !known.contains(&k.as_str())) {
            return Err(format!("\"{k}\" isn't a setting of zirah-relay"));
        }
        let number = |name: &str, lo: u64, hi: u64| -> Result<Option<u64>, String> {
            match v.get(name) {
                None => Ok(None),
                Some(n) => match n.as_u64() {
                    Some(n) if (lo..=hi).contains(&n) => Ok(Some(n)),
                    _ => Err(format!("\"{name}\" is a whole number from {lo} to {hi}")),
                },
            }
        };
        if let Some(l) = v.get("listen") {
            c.listen = l.as_str().and_then(|s| s.parse().ok()).ok_or("\"listen\" is an address, like \"::\" or \"203.0.113.5\"")?;
        }
        if let Some(p) = number("port", 1, 65535)? {
            c.port = p as u16;
        }
        if let Some(p) = number("tcpPort", 0, 65535)? {
            c.tcp_port = p as u16;
        }
        if let Some(n) = number("links", 1, 100_000)? {
            c.limits.links = n as usize;
        }
        if let Some(n) = number("flowsPerZirah", 1, 4096)? {
            c.limits.flows_per_zirah = n as usize;
        }
        if let Some(n) = number("fromOnePlace", 1, 4096)? {
            c.limits.from_one_place = n as usize;
        }
        if let Some(n) = number("newAMinute", 1, 10_000)? {
            c.limits.new_a_minute = n as u32;
        }
        if let Some(n) = number("flowMbits", 1, 10_000)? {
            c.limits.flow_kbps = n * 1000;
        }
        if let Some(n) = number("idleSeconds", 5, 3600)? {
            c.limits.idle = Duration::from_secs(n);
        }
        for (name, at) in [("keyFile", &mut c.key_file), ("allowFile", &mut c.allow_file)] {
            if let Some(p) = v.get(name) {
                let p = p.as_str().filter(|p| p.starts_with('/')).ok_or(format!("\"{name}\" is a whole path, from /"))?;
                *at = p.into();
            }
        }
        Ok(c)
    }
}

/// One Zirah it takes: the SHA-256 of its Ed25519 key (a file that's read
/// by others, or kept in a backup, gives nobody a Zirah's key), a name the
/// administrator gave it, when
#[derive(Clone, Debug, PartialEq)]
pub struct Allowed {
    pub hash: [u8; 32],
    pub name: String,
    /// Seconds since 1970
    pub added: u64,
}

impl Allowed {
    pub fn of(key: &[u8; 32], name: String, added: u64) -> Self {
        Allowed { hash: super::sha256(key), name, added }
    }

    /// Its id, as `list` and the log show it (zirah_id of its key)
    pub fn id(&self) -> String {
        hex(&self.hash[..super::ID])
    }
}

/// The Zirahs it takes. A file that isn't there: none.
pub fn load_allowed(path: &Path) -> Result<Vec<Allowed>, String> {
    let b = match std::fs::read(path) {
        Ok(b) => b,
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => return Ok(Vec::new()),
        Err(e) => return Err(format!("{}: {e}", path.display())),
    };
    let v: serde_json::Value = serde_json::from_slice(&b).map_err(|e| format!("{}: not JSON: {e}", path.display()))?;
    if v["v"].as_u64() != Some(1) {
        return Err(format!("{}: not a list of zirah-relay's (\"v\": 1)", path.display()));
    }
    let mut out: Vec<Allowed> = Vec::new();
    for z in v["zirahs"].as_array().ok_or(format!("{}: no \"zirahs\"", path.display()))? {
        let hash = z["sha256"].as_str().and_then(unhex32).ok_or(format!("{}: a \"sha256\" that isn't 64 hex digits", path.display()))?;
        if !out.iter().any(|a| a.hash == hash) {
            out.push(Allowed { hash, name: plain(z["name"].as_str().unwrap_or("")), added: z["added"].as_u64().unwrap_or(0) });
        }
    }
    Ok(out)
}

pub fn save_allowed(path: &Path, list: &[Allowed]) -> Result<(), String> {
    let zirahs: Vec<serde_json::Value> = list.iter().map(|a| json!({"sha256": hex(&a.hash), "name": a.name, "added": a.added})).collect();
    let text = serde_json::to_string_pretty(&json!({"v": 1, "zirahs": zirahs})).unwrap_or_default() + "\n";
    // (hashes and names only: the relay, another user, reads it)
    write_file(path, text.as_bytes(), 0o644).map_err(|e| format!("{}: {e}", path.display()))
}

/// A name as it may be kept and logged: one line, printable, 64 characters at most
pub fn plain(name: &str) -> String {
    name.chars().filter(|c| !c.is_control()).take(64).collect::<String>().trim().to_string()
}

/// A Zirah by its key in full, or by its id (16 hex, as `list` shows)
pub fn find(list: &[Allowed], what: &str) -> Option<usize> {
    let what = what.trim().to_ascii_lowercase();
    if let Some(k) = unhex32(&what) {
        let h = super::sha256(&k);
        return list.iter().position(|a| a.hash == h);
    }
    if what.len() == 16 {
        return list.iter().position(|a| a.id() == what);
    }
    None
}

/// Its keys, made the first time (only its owner may read the file)
pub fn load_or_make_key(path: &Path) -> Result<(Identity, bool), String> {
    match std::fs::read_to_string(path) {
        Ok(text) => Identity::from_json(&text).map(|i| (i, false)).map_err(|e| format!("{}: {e}", path.display())),
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => {
            let i = Identity::generate()?;
            let mut text = i.to_json()?;
            let written = write_file(path, text.as_bytes(), 0o600);
            crate::wipe::string(&mut text);
            written.map_err(|e| format!("{}: {e}", path.display()))?;
            Ok((i, true))
        }
        Err(e) => Err(format!("{}: {e}", path.display())),
    }
}

/// Written whole or not at all (a new file, then renamed over the old)
fn write_file(path: &Path, bytes: &[u8], mode: u32) -> std::io::Result<()> {
    use std::os::unix::fs::OpenOptionsExt;
    if let Some(dir) = path.parent() {
        std::fs::create_dir_all(dir)?;
    }
    let tmp = path.with_extension("new");
    let _ = std::fs::remove_file(&tmp);
    let mut f = std::fs::OpenOptions::new().write(true).create_new(true).mode(mode).open(&tmp)?;
    f.write_all(bytes)?;
    f.sync_all()?;
    drop(f);
    std::fs::rename(&tmp, path)
}

/// What says a file changed: its inode, size and time (each 2 s, `run`)
pub fn stamp(path: &Path) -> Option<(u64, u64, i64, i64)> {
    use std::os::unix::fs::MetadataExt;
    let m = std::fs::metadata(path).ok()?;
    Some((m.ino(), m.size(), m.mtime(), m.mtime_nsec()))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn settings() {
        assert_eq!(Config::from_json(b"{}").unwrap(), Config::default());
        let c = Config::from_json(br#"{"port": 4443, "tcpPort": 0, "links": 10, "flowsPerZirah": 4, "fromOnePlace": 2, "newAMinute": 3, "flowMbits": 20, "idleSeconds": 10, "listen": "127.0.0.1", "keyFile": "/tmp/k.json", "allowFile": "/tmp/a.json"}"#).unwrap();
        assert_eq!((c.port, c.tcp_port, c.listen), (4443, 0, "127.0.0.1".parse().unwrap()));
        assert_eq!(c.limits, Limits { links: 10, flows_per_zirah: 4, from_one_place: 2, new_a_minute: 3, flow_kbps: 20_000, idle: Duration::from_secs(10) });
        assert_eq!(c.key_file, PathBuf::from("/tmp/k.json"));
        // Wrong is said, never taken as something else
        for bad in [&br#"{"prot": 443}"#[..], br#"{"port": 0}"#, br#"{"port": "443"}"#, br#"{"idleSeconds": 1}"#, br#"{"keyFile": "key.json"}"#, b"[]", b"no"] {
            assert!(Config::from_json(bad).is_err(), "{}", String::from_utf8_lossy(bad));
        }
        let d = Config::default();
        assert_eq!((d.port, d.tcp_port, d.limits.links, d.limits.flows_per_zirah, d.limits.from_one_place, d.limits.new_a_minute, d.limits.flow_kbps), (443, 443, 1000, 64, 8, 10, 60_000));
        assert_eq!(d.limits.idle, Duration::from_secs(30));
    }

    #[test]
    fn the_list_and_the_key() {
        let dir = std::env::temp_dir().join(format!("zirah-relay-test-{}", std::process::id()));
        let _ = std::fs::create_dir_all(&dir);
        let list = dir.join("allowed.json");
        let _ = std::fs::remove_file(&list);
        assert_eq!(load_allowed(&list).unwrap(), vec![]);
        let a = Allowed::of(&[1u8; 32], plain("Office\n PC \u{7}"), 5);
        assert_eq!(a.name, "Office PC");
        save_allowed(&list, &[a.clone(), Allowed::of(&[2u8; 32], String::new(), 6)]).unwrap();
        let back = load_allowed(&list).unwrap();
        assert_eq!(back.len(), 2);
        assert_eq!(back[0], a);
        assert_eq!(find(&back, &hex(&[2u8; 32])), Some(1));
        assert_eq!(find(&back, &hex(&super::super::zirah_id(&[1u8; 32]))), Some(0));
        assert_eq!(a.id(), hex(&super::super::zirah_id(&[1u8; 32])));
        assert_eq!(find(&back, "abcd"), None);
        // The file holds no key: only its SHA-256
        let text = std::fs::read_to_string(&list).unwrap();
        assert!(!text.contains(&hex(&[1u8; 32])) && text.contains(&hex(&super::super::sha256(&[1u8; 32]))));
        std::fs::write(&list, br#"{"v": 1, "zirahs": [{"sha256": "short"}]}"#).unwrap();
        assert!(load_allowed(&list).is_err(), "a broken list is said, never taken as empty");
        let key = dir.join("state").join("key.json");
        let _ = std::fs::remove_file(&key);
        let (made, new) = load_or_make_key(&key).unwrap();
        assert!(new);
        let (again, new) = load_or_make_key(&key).unwrap();
        assert!(!new);
        assert_eq!(made.ed25519, again.ed25519);
        use std::os::unix::fs::PermissionsExt;
        assert_eq!(std::fs::metadata(&key).unwrap().permissions().mode() & 0o777, 0o600);
        assert_eq!(std::fs::metadata(&list).unwrap().permissions().mode() & 0o777, 0o644);
        let s1 = stamp(&key);
        assert!(s1.is_some());
        let _ = std::fs::remove_dir_all(&dir);
    }
}
