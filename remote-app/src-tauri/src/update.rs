//! Newer versions of this app (design pick 10, "like USB Maker"): Zirah
//! Remote's own releases on GitHub, `remote-v<version>`, made by
//! `scripts/publish.sh remote` with a SHA256SUMS that Zirah's release keys
//! sign twice (GnuPG and ML-DSA-65, context `zirah-images`; signed.rs).
//!
//! The app asks GitHub at most once a day whether a newer one is out: its
//! list of `remote-v` tags (a few hundred bytes, where the whole release list
//! is megabytes), then the newest's release, to see it's published, and its
//! signed SHA256SUMS; the page shows it. Only when the person presses Update is the file for this
//! computer downloaded, and it's used only if both signatures check out with
//! the built-in release keys and its SHA-256 is the one they sign:
//!
//! - macOS: the .app.zip is unpacked and put in place of this app (when its
//!   folder can be written, and it doesn't run from a translocated copy), and
//!   the new one started; otherwise the .dmg goes to Downloads and opens.
//! - Windows: the -setup.exe (NSIS) starts, and this app closes so it can be
//!   replaced.
//! - Linux: a running AppImage is replaced by the new one, which starts; a
//!   .deb install gets the new .deb in Downloads, opened in the system's
//!   software installer.
//!
//! The downloads go through the system's own curl (/usr/bin/curl on a Mac,
//! System32's curl.exe on Windows 10 and 11, curl on Linux), https only: the
//! app has no HTTP client of its own, and the signatures, not the
//! connection, are what's trusted.
use crate::signed::{self, Keys};
use line::ossl;
use serde::{Deserialize, Serialize};
use std::path::{Path, PathBuf};
use std::process::Command;

pub const REPO: &str = "shafqatu/Zirah";
/// GitHub's answers (the tags, one release: about 20 KB) and the signed
/// list are small; bigger than these is wrong
const MAX_LIST: u64 = 1 << 20;
const MAX_SMALL: u64 = 64 << 10;
/// How many tags newer than this app are tried, newest first, when the
/// newest has no published release (yet)
const TRIED: usize = 3;
/// The app itself: about 16 MB on a Mac, under 100 MB anywhere
const MAX_APP: u64 = 400 << 20;

/// Where releases are asked for and fetched from, and the keys they must be
/// signed with: GitHub and the release keys, or a test server and test keys
#[derive(Clone)]
pub struct Source {
    /// GitHub's API: the `remote-v` tags (GET …/git/matching-refs/tags/remote-v)
    pub tags: String,
    /// GitHub's API: the release of a tag is `{release}/{tag}` (GET …/releases/tags/<tag>)
    pub release: String,
    /// Release files are at `{download}/{tag}/{name}`
    pub download: String,
    pub keys: Keys,
    pub https_only: bool,
}

impl Source {
    pub fn github() -> Source {
        Source {
            tags: format!("https://api.github.com/repos/{REPO}/git/matching-refs/tags/remote-v"),
            release: format!("https://api.github.com/repos/{REPO}/releases/tags"),
            download: format!("https://github.com/{REPO}/releases/download"),
            keys: Keys::release(),
            https_only: true,
        }
    }
}

/// How a downloaded update is put to use on this computer
#[derive(Serialize, Deserialize, Clone, Copy, Debug, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub enum Way {
    /// Put in place of this app, then started (macOS .app.zip, an AppImage)
    Replace,
    /// Its installer starts; this app closes (Windows)
    Installer,
    /// Saved in Downloads and opened (a Mac's .dmg, a .deb)
    Open,
}

/// A newer version, read from its signed list
#[derive(Serialize, Deserialize, Clone, Debug, PartialEq)]
#[serde(rename_all = "camelCase")]
pub struct Offer {
    pub version: String,
    pub tag: String,
    /// The file for this computer, and its SHA-256 from the signed list
    pub file: String,
    pub sha256: String,
    pub way: Way,
}

/// What this computer runs, for picking its file: (system part of the file
/// name, the ways it can take in the order tried)
#[derive(Clone, Debug)]
pub struct Here {
    pub system: String,
    pub ways: Vec<(String, Way)>,
}

impl Here {
    /// This computer, as the running app sees itself
    pub fn now() -> Here {
        let arch = std::env::consts::ARCH;
        if cfg!(target_os = "macos") {
            let ways = if mac_bundle().is_some() {
                vec![("app.zip".into(), Way::Replace), ("dmg".into(), Way::Open)]
            } else {
                vec![("dmg".into(), Way::Open)]
            };
            Here { system: "macos-universal".into(), ways }
        } else if cfg!(windows) {
            let a = if arch == "aarch64" { "arm64" } else { "x64" };
            Here { system: format!("windows-{a}"), ways: vec![("setup.exe".into(), Way::Installer)] }
        } else {
            let a = if arch == "aarch64" { "aarch64" } else { "x86_64" };
            let ways = if appimage().is_some() {
                vec![("AppImage".into(), Way::Replace)]
            } else {
                vec![("deb".into(), Way::Open)]
            };
            Here { system: format!("linux-{a}"), ways }
        }
    }

    /// The release's file for this computer: `Zirah-Remote-<v>-<system>.<ext>`
    /// (the Windows installer: `-<system>-setup.exe`)
    fn file(&self, version: &str, ext: &str) -> String {
        match ext.strip_prefix("setup.") {
            Some(e) => format!("Zirah-Remote-{version}-{}-setup.{e}", self.system),
            None => format!("Zirah-Remote-{version}-{}.{ext}", self.system),
        }
    }
}

/// A version's numbers ("0.1.10" → [0, 1, 10]); digits and dots only
pub fn numbers(v: &str) -> Option<Vec<u64>> {
    if v.is_empty() || v.len() > 32 || !v.bytes().all(|b| b.is_ascii_digit() || b == b'.') {
        return None;
    }
    v.split('.').map(|p| if p.is_empty() || p.len() > 9 { None } else { p.parse().ok() }).collect()
}

/// Two versions in order (a missing number is 0: "0.1" is "0.1.0"); one
/// that isn't digits and dots is below every version
fn order(a: &str, b: &str) -> std::cmp::Ordering {
    match (numbers(a), numbers(b)) {
        (Some(mut x), Some(mut y)) => {
            let n = x.len().max(y.len());
            x.resize(n, 0);
            y.resize(n, 0);
            x.cmp(&y)
        }
        (x, y) => x.is_some().cmp(&y.is_some()),
    }
}

/// Whether version `a` is newer than `b`
pub fn newer(a: &str, b: &str) -> bool {
    numbers(a).is_some() && numbers(b).is_some() && order(a, b).is_gt()
}

/// The remote-v tags in GitHub's list of matching refs (JSON), newest
/// first: (tag, version)
pub fn remote_tags(json: &[u8]) -> Result<Vec<(String, String)>, String> {
    let list: serde_json::Value = serde_json::from_slice(json).map_err(|e| format!("GitHub’s list of tags isn’t readable: {e}"))?;
    let list = list.as_array().ok_or("GitHub’s list of tags isn’t a list")?;
    let mut tags: Vec<(String, String)> = list
        .iter()
        .filter_map(|r| r.get("ref")?.as_str()?.strip_prefix("refs/tags/"))
        .filter_map(|t| {
            let v = t.strip_prefix("remote-v").filter(|v| numbers(v).is_some())?;
            Some((t.to_string(), v.to_string()))
        })
        .collect();
    tags.sort_by(|a, b| order(&b.1, &a.1));
    tags.dedup();
    Ok(tags)
}

/// Whether GitHub's release (JSON) is `tag`'s, published: not a draft, not
/// a pre-release
pub fn published(json: &[u8], tag: &str) -> Result<bool, String> {
    let r: serde_json::Value = serde_json::from_slice(json).map_err(|e| format!("GitHub’s release {tag} isn’t readable: {e}"))?;
    if r.get("tag_name").and_then(|t| t.as_str()) != Some(tag) {
        return Err(format!("GitHub’s answer for {tag} is another release"));
    }
    let flag = |k: &str| r.get(k).and_then(|d| d.as_bool()).unwrap_or(true);
    Ok(!flag("draft") && !flag("prerelease"))
}

/// Asks for the remote-v tags; for the newest that's newer than `mine` and
/// published, reads its signed list and finds this computer's file in it.
/// None: up to date, or no build for this computer in it.
pub fn check(src: &Source, mine: &str, here: &Here) -> Result<Option<Offer>, String> {
    let json = fetch(src, &src.tags, None, MAX_LIST, true)?.unwrap_or_else(|| b"[]".to_vec());
    for (tag, version) in remote_tags(&json)?.into_iter().take_while(|(_, v)| newer(v, mine)).take(TRIED) {
        // Tagged but not released (yet: GitHub doesn't show drafts), or a
        // pre-release: the next one down
        let Some(r) = fetch(src, &format!("{}/{tag}", src.release), None, MAX_LIST, true)? else { continue };
        if !published(&r, &tag)? {
            continue;
        }
        let need = |name: &str| -> Result<Vec<u8>, String> {
            fetch(src, &format!("{}/{tag}/{name}", src.download), None, MAX_SMALL, false)?
                .ok_or_else(|| format!("Zirah Remote {version} has no {name}, so it isn’t offered"))
        };
        let (list, gpg, mldsa) = (need("SHA256SUMS")?, need("SHA256SUMS.gpg")?, need("SHA256SUMS.mldsa")?);
        return offer_from(&list, &gpg, &mldsa, &src.keys, &tag, &version, here).map(Some).or_else(|e| if e.is_empty() { Ok(None) } else { Err(e) });
    }
    Ok(None)
}

/// The offer a signed list makes. Err(""): signed, but no file for this computer.
pub fn offer_from(list: &[u8], gpg: &[u8], mldsa: &[u8], keys: &Keys, tag: &str, version: &str, here: &Here) -> Result<Offer, String> {
    signed::check(list, gpg, mldsa, keys, signed::IMAGES).map_err(|e| format!("Zirah Remote {version} isn’t signed by Zirah ({e}), so it isn’t offered"))?;
    let text = std::str::from_utf8(list).map_err(|_| "the signed list isn’t text".to_string())?;
    let sums = signed::parse_sums(text)?;
    // Every Zirah Remote file the list names is this version's: a list
    // moved to another release's tag isn't taken
    for (name, _) in &sums {
        if let Some(rest) = name.strip_prefix("Zirah-Remote-") {
            if !rest.starts_with(&format!("{version}-")) {
                return Err(format!("the signed list of {tag} names {name}, of another version"));
            }
        }
    }
    for (ext, way) in &here.ways {
        let file = here.file(version, ext);
        if let Some((_, sum)) = sums.iter().find(|(n, _)| *n == file) {
            return Ok(Offer { version: version.into(), tag: tag.into(), file, sha256: sum.clone(), way: *way });
        }
    }
    Err(String::new())
}

/// Downloads the offered file into `dir` and checks it against the signed
/// SHA-256. Returns its path.
pub fn download(src: &Source, offer: &Offer, dir: &Path) -> Result<PathBuf, String> {
    std::fs::create_dir_all(dir).map_err(|e| format!("can’t make {}: {e}", dir.display()))?;
    let path = dir.join(&offer.file);
    let part = dir.join(format!("{}.part", offer.file));
    let _ = std::fs::remove_file(&part);
    let url = format!("{}/{}/{}", src.download, offer.tag, offer.file);
    fetch(src, &url, Some(&part), MAX_APP, false)?.ok_or_else(|| format!("{} isn’t in Zirah Remote {}’s release any more", offer.file, offer.version))?;
    let bytes = std::fs::read(&part).map_err(|e| format!("the download can’t be read: {e}"))?;
    let sum = ossl::sha2("SHA256", &bytes).map(|s| signed::hex(&s)).ok_or("the download couldn’t be hashed")?;
    if sum != offer.sha256 {
        let _ = std::fs::remove_file(&part);
        return Err(format!("{} isn’t the file Zirah signed (its SHA-256 is {sum}), so it isn’t used", offer.file));
    }
    std::fs::rename(&part, &path).map_err(|e| format!("can’t keep the download: {e}"))?;
    Ok(path)
}

/// The system's curl: GET `url` into `to` (or return the body), at most
/// `max` bytes, https only for GitHub. `api`: GitHub's API wants its own
/// Accept header. Ok(None): not there (404). curl's exit code for that
/// differs between versions (22, 56), so the status it writes is read.
fn fetch(src: &Source, url: &str, to: Option<&Path>, max: u64, api: bool) -> Result<Option<Vec<u8>>, String> {
    if src.https_only && !url.starts_with("https://") {
        return Err(format!("not an https address: {url}"));
    }
    let curl = curl().ok_or("this computer has no curl to download with")?;
    let mut c = Command::new(&curl);
    // -q first: no ~/.curlrc
    c.arg("-q").args(["--fail", "--silent", "--show-error", "--location", "--max-redirs", "5"]);
    c.args(["--connect-timeout", "20", "--max-time", if to.is_some() { "1800" } else { "60" }]);
    c.args(["--max-filesize", &max.to_string()]);
    c.args(["--user-agent", concat!("zirah-remote/", env!("CARGO_PKG_VERSION"))]);
    if src.https_only {
        c.args(["--proto", "=https", "--proto-redir", "=https"]);
    }
    if api {
        c.args(["--header", "Accept: application/vnd.github+json", "--header", "X-GitHub-Api-Version: 2022-11-28"]);
    }
    if let Some(p) = to {
        c.arg("--output").arg(p);
    }
    // the status last, on a line of its own after the body
    c.args(["--write-out", "\n%{http_code}"]);
    c.arg("--").arg(url);
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        c.creation_flags(0x0800_0000); // CREATE_NO_WINDOW
    }
    let out = c.output().map_err(|e| format!("{} didn’t start: {e}", curl.display()))?;
    let mut body = out.stdout;
    let cut = body.iter().rposition(|&b| b == b'\n');
    let status = cut.map(|i| String::from_utf8_lossy(&body[i + 1..]).trim().to_string()).unwrap_or_default();
    body.truncate(cut.unwrap_or(0));
    if status == "404" {
        if let Some(p) = to {
            let _ = std::fs::remove_file(p);
        }
        return Ok(None);
    }
    if !out.status.success() || status != "200" {
        if let Some(p) = to {
            let _ = std::fs::remove_file(p);
        }
        let why = String::from_utf8_lossy(&out.stderr).trim().chars().take(300).collect::<String>();
        return Err(format!("{url}: {}", if !why.is_empty() { why } else if status.is_empty() || status == "000" { format!("curl ended with {}", out.status) } else { format!("the answer was {status}") }));
    }
    match to {
        Some(p) => {
            let n = std::fs::metadata(p).map(|m| m.len()).unwrap_or(u64::MAX);
            if n > max {
                let _ = std::fs::remove_file(p);
                return Err(format!("{url}: bigger than it can be"));
            }
            Ok(Some(vec![]))
        }
        None if body.len() as u64 > max => Err(format!("{url}: bigger than it can be")),
        None => Ok(Some(body)),
    }
}

fn curl() -> Option<PathBuf> {
    #[cfg(windows)]
    {
        let root = std::env::var_os("SystemRoot").map(PathBuf::from).unwrap_or_else(|| PathBuf::from(r"C:\Windows"));
        let p = root.join("System32").join("curl.exe");
        return p.is_file().then_some(p);
    }
    #[cfg(not(windows))]
    {
        ["/usr/bin/curl", "/bin/curl", "/usr/local/bin/curl"].iter().map(PathBuf::from).find(|p| p.is_file())
    }
}

/// This app's own bundle (…/Zirah Remote.app), when it can be replaced: its
/// folder can be written, and it isn't a translocated copy (macOS runs an
/// app opened from Downloads straight after downloading from a read-only
/// copy elsewhere, until it's moved)
pub fn mac_bundle() -> Option<PathBuf> {
    if !cfg!(target_os = "macos") {
        return None;
    }
    let exe = std::env::current_exe().ok()?.canonicalize().ok()?;
    let bundle = exe.parent()?.parent()?.parent()?.to_path_buf();
    if bundle.extension().is_none_or(|e| e != "app") || bundle.to_string_lossy().contains("/AppTranslocation/") {
        return None;
    }
    writable(bundle.parent()?).then_some(bundle)
}

/// The running AppImage (its runtime sets APPIMAGE), when its folder can be written
pub fn appimage() -> Option<PathBuf> {
    if cfg!(any(windows, target_os = "macos")) {
        return None;
    }
    let p = PathBuf::from(std::env::var_os("APPIMAGE")?);
    (p.is_absolute() && p.is_file() && writable(p.parent()?)).then_some(p)
}

fn writable(dir: &Path) -> bool {
    let probe = dir.join(format!(".zirah-remote-write-{}", std::process::id()));
    let ok = std::fs::write(&probe, b"").is_ok();
    let _ = std::fs::remove_file(&probe);
    ok
}

/// The person's Downloads folder, made if it isn't there (never their home instead)
pub fn downloads() -> Option<PathBuf> {
    let home = std::env::var_os(if cfg!(windows) { "USERPROFILE" } else { "HOME" }).map(PathBuf::from)?;
    downloads_in(&home)
}

fn downloads_in(home: &Path) -> Option<PathBuf> {
    if !home.is_absolute() || !home.is_dir() {
        return None;
    }
    let d = home.join("Downloads");
    if !d.is_dir() {
        // (as the system makes a new folder; one made meanwhile is as good)
        let _ = std::fs::create_dir(&d);
    }
    d.is_dir().then_some(d)
}

/// Puts a new Zirah Remote.app (unpacked from `zip` into `work`) in place of
/// `bundle`. It must be an app of the same id and the offered version. The
/// old one is taken away only once the new one is there.
pub fn mac_replace(zip: &Path, work: &Path, bundle: &Path, version: &str) -> Result<(), String> {
    let unpacked = work.join("unpacked");
    if unpacked.exists() {
        std::fs::remove_dir_all(&unpacked).map_err(|e| format!("can’t clear {}: {e}", unpacked.display()))?;
    }
    std::fs::create_dir_all(&unpacked).map_err(|e| format!("can’t make {}: {e}", unpacked.display()))?;
    let ok = Command::new("/usr/bin/ditto").args(["-x", "-k"]).arg(zip).arg(&unpacked).status().map_err(|e| format!("ditto didn’t start: {e}"))?;
    if !ok.success() {
        return Err("the new app couldn’t be unpacked".into());
    }
    let name = bundle.file_name().ok_or("this app’s own folder has no name")?;
    let new = unpacked.join("Zirah Remote.app");
    if !new.join("Contents/Info.plist").is_file() {
        return Err("the download holds no Zirah Remote.app".into());
    }
    let read = |app: &Path, key: &str| -> Option<String> {
        let o = Command::new("/usr/bin/plutil").args(["-extract", key, "raw", "-o", "-"]).arg(app.join("Contents/Info.plist")).output().ok()?;
        o.status.success().then(|| String::from_utf8_lossy(&o.stdout).trim().to_string())
    };
    let theirs = read(&new, "CFBundleIdentifier");
    if theirs.is_none() || theirs != read(bundle, "CFBundleIdentifier") {
        return Err("the download isn’t Zirah Remote".into());
    }
    if read(&new, "CFBundleShortVersionString").as_deref() != Some(version) {
        return Err(format!("the download isn’t Zirah Remote {version}"));
    }
    // Beside the old one (the same disk, so the moves are renames), then swapped
    let parent = bundle.parent().ok_or("this app’s own folder has no parent")?;
    let staged = parent.join(format!(".{}.new-{}", name.to_string_lossy(), std::process::id()));
    let old = parent.join(format!(".{}.old-{}", name.to_string_lossy(), std::process::id()));
    for p in [&staged, &old] {
        if p.exists() {
            std::fs::remove_dir_all(p).map_err(|e| format!("can’t clear {}: {e}", p.display()))?;
        }
    }
    let ok = Command::new("/usr/bin/ditto").arg(&new).arg(&staged).status().map_err(|e| format!("ditto didn’t start: {e}"))?;
    if !ok.success() {
        let _ = std::fs::remove_dir_all(&staged);
        return Err(format!("the new app couldn’t be put in {}", parent.display()));
    }
    std::fs::rename(bundle, &old).map_err(|e| {
        let _ = std::fs::remove_dir_all(&staged);
        format!("this app couldn’t be moved aside: {e}")
    })?;
    if let Err(e) = std::fs::rename(&staged, bundle) {
        let _ = std::fs::rename(&old, bundle);
        let _ = std::fs::remove_dir_all(&staged);
        return Err(format!("the new app couldn’t take this one’s place: {e}"));
    }
    let _ = std::fs::remove_dir_all(&old);
    let _ = std::fs::remove_dir_all(&unpacked);
    Ok(())
}

/// Puts the downloaded AppImage in place of the running one (written beside
/// it, made runnable, then renamed over it)
pub fn appimage_replace(download: &Path, target: &Path) -> Result<(), String> {
    let parent = target.parent().ok_or("the AppImage has no folder")?;
    let staged = parent.join(format!(".{}.new-{}", target.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default(), std::process::id()));
    std::fs::copy(download, &staged).map_err(|e| format!("the new AppImage couldn’t be put in {}: {e}", parent.display()))?;
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        std::fs::set_permissions(&staged, std::fs::Permissions::from_mode(0o755)).map_err(|e| {
            let _ = std::fs::remove_file(&staged);
            format!("the new AppImage couldn’t be made runnable: {e}")
        })?;
    }
    std::fs::rename(&staged, target).map_err(|e| {
        let _ = std::fs::remove_file(&staged);
        format!("the new AppImage couldn’t take this one’s place: {e}")
    })
}

/// The settings an AppImage's runtime gave this app that point into its own
/// mount (gone once it quits), to change for the new one it starts: lists
/// keep their other parts (Some), the rest are taken away (None). The new
/// one's runtime sets its own.
fn without_mount(appdir: Option<&str>, vars: impl Iterator<Item = (std::ffi::OsString, std::ffi::OsString)>) -> Vec<(std::ffi::OsString, Option<String>)> {
    let mut out: Vec<(std::ffi::OsString, Option<String>)> = ["APPIMAGE", "APPDIR", "ARGV0", "OWD"].iter().map(|k| (k.into(), None)).collect();
    let Some(dir) = appdir.filter(|d| d.len() > 1 && d.starts_with('/')) else { return out };
    for (k, v) in vars {
        let v = v.to_string_lossy();
        if !v.contains(dir) || out.iter().any(|(o, _)| *o == k) {
            continue;
        }
        let kept: Vec<&str> = v.split(':').filter(|p| !p.contains(dir)).collect();
        out.push((k, (!kept.is_empty() && v.contains(':')).then(|| kept.join(":"))));
    }
    out
}

/// What install() did, for the page
#[derive(Serialize, Clone, Debug)]
#[serde(rename_all = "camelCase")]
pub struct Done {
    pub way: Way,
    pub version: String,
    /// Where the file went, for Open
    pub saved: Option<String>,
}

/// Fetches the signed list again, downloads this computer's file, checks
/// it, and puts it to use. After Replace and Installer the caller quits (and
/// for Replace, starts the new app first: `restart`).
pub fn install(src: &Source, mine: &str, here: &Here, work: &Path) -> Result<(Done, Option<Command>), String> {
    let offer = check(src, mine, here)?.ok_or("there’s no newer Zirah Remote for this computer now")?;
    let file = download(src, &offer, work)?;
    let done = |saved: Option<String>| Done { way: offer.way, version: offer.version.clone(), saved };
    match offer.way {
        Way::Replace if cfg!(target_os = "macos") => {
            let bundle = mac_bundle().ok_or("this app’s folder can’t be written now")?;
            mac_replace(&file, work, &bundle, &offer.version)?;
            let _ = std::fs::remove_file(&file);
            let mut again = Command::new("/usr/bin/open");
            again.arg("-n").arg(&bundle);
            Ok((done(None), Some(again)))
        }
        Way::Replace => {
            let target = appimage().ok_or("the AppImage’s folder can’t be written now")?;
            appimage_replace(&file, &target)?;
            let _ = std::fs::remove_file(&file);
            let mut again = Command::new(&target);
            for (k, v) in without_mount(std::env::var("APPDIR").ok().as_deref(), std::env::vars_os()) {
                match v {
                    Some(v) => again.env(k, v),
                    None => again.env_remove(k),
                };
            }
            Ok((done(None), Some(again)))
        }
        Way::Installer => {
            let mut c = Command::new(&file);
            #[cfg(windows)]
            {
                use std::os::windows::process::CommandExt;
                c.creation_flags(0x0000_0008); // DETACHED_PROCESS: it outlives this app
            }
            c.spawn().map_err(|e| format!("the installer didn’t start: {e}"))?;
            Ok((done(Some(file.display().to_string())), None))
        }
        Way::Open => {
            let to = downloads().ok_or("there’s no Downloads folder")?.join(&offer.file);
            std::fs::copy(&file, &to).map_err(|e| format!("it couldn’t be saved in {}: {e}", to.display()))?;
            let _ = std::fs::remove_file(&file);
            let opener = if cfg!(target_os = "macos") { "/usr/bin/open" } else { "xdg-open" };
            let _ = Command::new(opener).arg(&to).spawn();
            Ok((done(Some(to.display().to_string())), None))
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::signed::tests::TestSigner;
    use std::collections::HashMap;
    use std::io::{BufRead, BufReader, Write};
    use std::net::TcpListener;
    use std::sync::{Arc, Mutex};

    /// A tiny web server: GET path → body (404 for anything else); counts hits
    struct Server {
        base: String,
        files: Arc<Mutex<HashMap<String, Vec<u8>>>>,
        hits: Arc<Mutex<Vec<String>>>,
    }

    impl Server {
        fn start() -> Server {
            let l = TcpListener::bind("127.0.0.1:0").unwrap();
            let base = format!("http://{}", l.local_addr().unwrap());
            let files: Arc<Mutex<HashMap<String, Vec<u8>>>> = Arc::default();
            let hits: Arc<Mutex<Vec<String>>> = Arc::default();
            let (f, h) = (files.clone(), hits.clone());
            std::thread::spawn(move || {
                for s in l.incoming().flatten() {
                    let mut r = BufReader::new(s.try_clone().unwrap());
                    let mut line = String::new();
                    if r.read_line(&mut line).is_err() {
                        continue;
                    }
                    loop {
                        let mut hdr = String::new();
                        if r.read_line(&mut hdr).is_err() || hdr.trim().is_empty() {
                            break;
                        }
                    }
                    let path = line.split_whitespace().nth(1).unwrap_or("").to_string();
                    h.lock().unwrap().push(path.clone());
                    let mut s = s;
                    match f.lock().unwrap().get(&path) {
                        Some(body) => {
                            let _ = write!(s, "HTTP/1.1 200 OK\r\nContent-Length: {}\r\nConnection: close\r\n\r\n", body.len());
                            let _ = s.write_all(body);
                        }
                        None => {
                            let _ = write!(s, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                        }
                    }
                }
            });
            Server { base, files, hits }
        }
        fn put(&self, path: &str, body: impl Into<Vec<u8>>) {
            self.files.lock().unwrap().insert(path.into(), body.into());
        }
        fn source(&self, keys: &Keys) -> Source {
            Source { tags: format!("{}/tags", self.base), release: format!("{}/release", self.base), download: format!("{}/dl", self.base), keys: keys.clone(), https_only: false }
        }
    }

    fn mac() -> Here {
        Here { system: "macos-universal".into(), ways: vec![("app.zip".into(), Way::Replace), ("dmg".into(), Way::Open)] }
    }
    fn windows() -> Here {
        Here { system: "windows-arm64".into(), ways: vec![("setup.exe".into(), Way::Installer)] }
    }

    fn sha(b: &[u8]) -> String {
        signed::hex(&ossl::sha2("SHA256", b).unwrap())
    }

    /// A release on the server: its files, a signed SHA256SUMS naming them
    fn release(srv: &Server, s: &TestSigner, version: &str, files: &[(&str, &[u8])], context: &[u8]) {
        let tag = format!("remote-v{version}");
        let mut sums = String::new();
        for (name, body) in files {
            srv.put(&format!("/dl/{tag}/{name}"), body.to_vec());
            sums += &format!("{}  {name}\n", sha(body));
        }
        srv.put(&format!("/dl/{tag}/SHA256SUMS"), sums.clone());
        srv.put(&format!("/dl/{tag}/SHA256SUMS.gpg"), s.gpg(sums.as_bytes()));
        srv.put(&format!("/dl/{tag}/SHA256SUMS.mldsa"), s.mldsa(sums.as_bytes(), context));
    }

    /// GitHub as the app sees it: (tag, draft, pre-release). Every tag is in
    /// the list of tags; a draft's release isn't shown (404), as GitHub
    /// hides drafts from everyone but the repository's own people.
    fn releases(srv: &Server, list: &[(&str, bool, bool)]) {
        let refs: Vec<_> = list.iter().map(|(t, _, _)| serde_json::json!({"ref": format!("refs/tags/{t}"), "object": {"type": "tag"}})).collect();
        srv.put("/tags", serde_json::to_vec(&refs).unwrap());
        for (t, d, p) in list {
            if !*d {
                srv.put(&format!("/release/{t}"), serde_json::to_vec(&serde_json::json!({"tag_name": t, "draft": false, "prerelease": p})).unwrap());
            }
        }
    }

    fn tmp(name: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("zirah-remote-update-{name}-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        d
    }

    #[test]
    fn downloads_is_made_never_home() {
        let home = std::env::temp_dir().join(format!("zirah-remote-home-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&home);
        std::fs::create_dir_all(&home).unwrap();
        let d = downloads_in(&home).expect("made");
        assert_eq!(d, home.join("Downloads"));
        assert!(d.is_dir());
        assert_eq!(downloads_in(&home), Some(d.clone()), "there already");
        // A file where it would be: none, not the home folder
        std::fs::remove_dir(&d).unwrap();
        std::fs::write(&d, b"x").unwrap();
        assert_eq!(downloads_in(&home), None);
        assert_eq!(downloads_in(Path::new("relative")), None);
        let _ = std::fs::remove_dir_all(&home);
    }

    #[test]
    fn versions() {
        assert!(newer("0.1.1", "0.1.0"));
        assert!(newer("0.10.0", "0.9.9"));
        assert!(newer("1.0", "0.99.99"));
        assert!(!newer("0.1.0", "0.1.0"));
        assert!(!newer("0.1", "0.1.0"));
        assert!(!newer("0.1.0-rc1", "0.0.1"));
        assert!(!newer("", "0.0.1"));
        assert_eq!(numbers("1..2"), None);
    }

    #[test]
    fn remote_tags_newest_first() {
        let refs = |tags: &[&str]| serde_json::to_vec(&tags.iter().map(|t| serde_json::json!({"ref": format!("refs/tags/{t}")})).collect::<Vec<_>>()).unwrap();
        let got = remote_tags(&refs(&["remote-v0.1.9", "remote-v0.1.10", "remote-vX", "remote-v0.2", "remote-v0.1.10-rc1", "usb-maker-v9.0.0", "v0.9.12"])).unwrap();
        let tags: Vec<_> = got.iter().map(|(t, _)| t.as_str()).collect();
        assert_eq!(tags, ["remote-v0.2", "remote-v0.1.10", "remote-v0.1.9"]);
        assert_eq!(got[1].1, "0.1.10");
        assert!(remote_tags(b"[]").unwrap().is_empty());
        assert!(remote_tags(b"{\"message\": \"API rate limit exceeded\"}").is_err());
        let rel = |t: &str, d: bool, p: bool| serde_json::to_vec(&serde_json::json!({"tag_name": t, "draft": d, "prerelease": p})).unwrap();
        assert!(published(&rel("remote-v0.2", false, false), "remote-v0.2").unwrap());
        assert!(!published(&rel("remote-v0.2", false, true), "remote-v0.2").unwrap());
        assert!(!published(&rel("remote-v0.2", true, false), "remote-v0.2").unwrap());
        assert!(!published(b"{\"tag_name\": \"remote-v0.2\"}", "remote-v0.2").unwrap());
        assert!(published(&rel("remote-v0.1", false, false), "remote-v0.2").is_err());
    }

    #[test]
    fn a_tag_without_a_published_release_is_passed_over() {
        let s = TestSigner::new();
        let srv = Server::start();
        let zip = |v: &str| (format!("Zirah-Remote-{v}-macos-universal.app.zip"), format!("zip {v}").into_bytes());
        for v in ["0.1.9", "0.1.10", "0.2.5", "0.3.0"] {
            let (n, b) = zip(v);
            release(&srv, &s, v, &[(&n, &b)], signed::IMAGES);
        }
        // 0.3.0 a draft (or tagged, not released yet), 0.2.5 a pre-release
        releases(&srv, &[("remote-v0.3.0", true, false), ("remote-v0.2.5", false, true), ("remote-v0.1.10", false, false), ("remote-v0.1.9", false, false), ("v0.9.12", false, false)]);
        let src = srv.source(&s.keys);
        let o = check(&src, "0.1.0", &mac()).unwrap().unwrap();
        assert_eq!((o.version.as_str(), o.tag.as_str()), ("0.1.10", "remote-v0.1.10"));
        // Only tags newer than this app are looked at
        assert_eq!(check(&src, "0.1.10", &mac()).unwrap(), None);
        // No remote-v tag at all (GitHub: an empty list)
        srv.put("/tags", b"[]".to_vec());
        assert_eq!(check(&src, "0.1.0", &mac()).unwrap(), None);
        // GitHub busy: said so, nothing offered
        srv.files.lock().unwrap().remove("/tags");
        srv.put("/tags", b"{\"message\": \"API rate limit exceeded\"}".to_vec());
        assert!(check(&src, "0.1.0", &mac()).is_err());
    }

    #[test]
    fn offers_a_newer_signed_version_for_this_computer() {
        let s = TestSigner::new();
        let srv = Server::start();
        let zip = b"new app zip".as_slice();
        let dmg = b"new app dmg".as_slice();
        let exe = b"new installer".as_slice();
        release(&srv, &s, "0.1.1", &[("Zirah-Remote-0.1.1-macos-universal.app.zip", zip), ("Zirah-Remote-0.1.1-macos-universal.dmg", dmg), ("Zirah-Remote-0.1.1-windows-arm64-setup.exe", exe)], signed::IMAGES);
        releases(&srv, &[("v0.9.12", false, false), ("remote-v0.1.1", false, false), ("remote-v0.1.0", false, false)]);
        let src = srv.source(&s.keys);
        let o = check(&src, "0.1.0", &mac()).unwrap().unwrap();
        assert_eq!((o.version.as_str(), o.file.as_str(), o.way), ("0.1.1", "Zirah-Remote-0.1.1-macos-universal.app.zip", Way::Replace));
        assert_eq!(o.sha256, sha(zip));
        // A Mac whose app can't be replaced gets the .dmg
        let dmg_only = Here { system: "macos-universal".into(), ways: vec![("dmg".into(), Way::Open)] };
        assert_eq!(check(&src, "0.1.0", &dmg_only).unwrap().unwrap().file, "Zirah-Remote-0.1.1-macos-universal.dmg");
        let w = check(&src, "0.1.0", &windows()).unwrap().unwrap();
        assert_eq!((w.file.as_str(), w.way), ("Zirah-Remote-0.1.1-windows-arm64-setup.exe", Way::Installer));
        // Up to date, or newer already: nothing, and only the tags are asked for
        let before = srv.hits.lock().unwrap().len();
        assert_eq!(check(&src, "0.1.1", &mac()).unwrap(), None);
        assert_eq!(check(&src, "0.2.0", &mac()).unwrap(), None);
        assert!(srv.hits.lock().unwrap()[before..].iter().all(|p| p == "/tags"));
        // No build for this computer: nothing offered
        let linux = Here { system: "linux-x86_64".into(), ways: vec![("deb".into(), Way::Open)] };
        assert_eq!(check(&src, "0.1.0", &linux).unwrap(), None);
    }

    #[test]
    fn refuses_what_zirah_did_not_sign() {
        let s = TestSigner::new();
        let srv = Server::start();
        let files: &[(&str, &[u8])] = &[("Zirah-Remote-0.1.1-macos-universal.app.zip", b"zip")];
        releases(&srv, &[("remote-v0.1.1", false, false)]);
        // Another context string (an update list's): refused
        release(&srv, &s, "0.1.1", files, b"zirah-updates");
        assert!(check(&srv.source(&s.keys), "0.1.0", &mac()).unwrap_err().contains("isn’t signed by Zirah"));
        // Signed by keys that aren't the ones asked for: refused
        release(&srv, &s, "0.1.1", files, signed::IMAGES);
        assert!(check(&srv.source(&Keys::release()), "0.1.0", &mac()).unwrap_err().contains("isn’t signed by Zirah"));
        // The list changed after signing: refused
        srv.put("/dl/remote-v0.1.1/SHA256SUMS", format!("{}  Zirah-Remote-0.1.1-macos-universal.app.zip\n", sha(b"evil")));
        assert!(check(&srv.source(&s.keys), "0.1.0", &mac()).is_err());
        // A signature missing: refused
        release(&srv, &s, "0.1.1", files, signed::IMAGES);
        srv.files.lock().unwrap().remove("/dl/remote-v0.1.1/SHA256SUMS.mldsa");
        assert!(check(&srv.source(&s.keys), "0.1.0", &mac()).is_err());
        // An older version's signed list under a newer tag: refused
        release(&srv, &s, "0.1.0", &[("Zirah-Remote-0.1.0-macos-universal.app.zip", b"old")], signed::IMAGES);
        for name in ["SHA256SUMS", "SHA256SUMS.gpg", "SHA256SUMS.mldsa"] {
            let body = srv.files.lock().unwrap()[&format!("/dl/remote-v0.1.0/{name}")].clone();
            srv.put(&format!("/dl/remote-v0.1.1/{name}"), body);
        }
        assert!(check(&srv.source(&s.keys), "0.0.9", &mac()).unwrap_err().contains("another version"));
        // GitHub only over https
        let gh = Source { https_only: true, ..srv.source(&s.keys) };
        assert!(check(&gh, "0.1.0", &mac()).unwrap_err().contains("https"));
    }

    #[test]
    fn a_download_must_be_the_signed_file() {
        let s = TestSigner::new();
        let srv = Server::start();
        release(&srv, &s, "0.1.1", &[("Zirah-Remote-0.1.1-windows-arm64-setup.exe", b"the installer")], signed::IMAGES);
        releases(&srv, &[("remote-v0.1.1", false, false)]);
        let src = srv.source(&s.keys);
        let offer = check(&src, "0.1.0", &windows()).unwrap().unwrap();
        let dir = tmp("download");
        let p = download(&src, &offer, &dir).unwrap();
        assert_eq!(std::fs::read(&p).unwrap(), b"the installer");
        // The file changed on the server after the list was signed
        srv.put("/dl/remote-v0.1.1/Zirah-Remote-0.1.1-windows-arm64-setup.exe", b"something else".to_vec());
        let _ = std::fs::remove_file(&p);
        assert!(download(&src, &offer, &dir).unwrap_err().contains("isn’t the file Zirah signed"));
        assert!(!p.exists() && !dir.join(format!("{}.part", offer.file)).exists());
        let _ = std::fs::remove_dir_all(&dir);
    }

    /// A Mac app bundle with an id and a version (no program: only replaced, never run)
    #[cfg(target_os = "macos")]
    fn fake_app(at: &Path, id: &str, version: &str, marker: &str) {
        std::fs::create_dir_all(at.join("Contents/MacOS")).unwrap();
        std::fs::write(at.join("Contents/MacOS/zirah-remote"), marker).unwrap();
        std::fs::write(
            at.join("Contents/Info.plist"),
            format!(
                "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n<plist version=\"1.0\"><dict><key>CFBundleIdentifier</key><string>{id}</string><key>CFBundleShortVersionString</key><string>{version}</string></dict></plist>\n"
            ),
        )
        .unwrap();
    }

    #[cfg(target_os = "macos")]
    fn zip_app(dir: &Path, id: &str, version: &str, marker: &str) -> PathBuf {
        let src = dir.join("src");
        let _ = std::fs::remove_dir_all(&src);
        fake_app(&src.join("Zirah Remote.app"), id, version, marker);
        let zip = dir.join(format!("new-{version}-{marker}.zip"));
        assert!(Command::new("/usr/bin/ditto").args(["-c", "-k", "--keepParent"]).arg(src.join("Zirah Remote.app")).arg(&zip).status().unwrap().success());
        zip
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn a_mac_app_is_replaced_only_by_itself_at_the_offered_version() {
        let dir = tmp("mac");
        let apps = dir.join("Applications");
        let bundle = apps.join("Zirah Remote.app");
        fake_app(&bundle, "org.zirah.remote", "0.1.0", "old");
        let work = dir.join("work");
        std::fs::create_dir_all(&work).unwrap();
        // Another app's id: refused, the old one stays
        let z = zip_app(&dir, "org.example.other", "0.1.1", "x");
        assert!(mac_replace(&z, &work, &bundle, "0.1.1").unwrap_err().contains("isn’t Zirah Remote"));
        // Another version than offered: refused
        let z = zip_app(&dir, "org.zirah.remote", "0.1.2", "x");
        assert!(mac_replace(&z, &work, &bundle, "0.1.1").unwrap_err().contains("isn’t Zirah Remote 0.1.1"));
        assert_eq!(std::fs::read_to_string(bundle.join("Contents/MacOS/zirah-remote")).unwrap(), "old");
        // The right one: in place, and nothing left beside it
        let z = zip_app(&dir, "org.zirah.remote", "0.1.1", "new");
        mac_replace(&z, &work, &bundle, "0.1.1").unwrap();
        assert_eq!(std::fs::read_to_string(bundle.join("Contents/MacOS/zirah-remote")).unwrap(), "new");
        let left: Vec<_> = std::fs::read_dir(&apps).unwrap().flatten().map(|e| e.file_name().to_string_lossy().into_owned()).collect();
        assert_eq!(left, vec!["Zirah Remote.app".to_string()]);
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[cfg(unix)]
    #[test]
    fn an_appimage_is_replaced_runnable() {
        use std::os::unix::fs::PermissionsExt;
        let dir = tmp("appimage");
        let target = dir.join("Zirah-Remote.AppImage");
        std::fs::write(&target, b"old").unwrap();
        let new = dir.join("download");
        std::fs::write(&new, b"new").unwrap();
        appimage_replace(&new, &target).unwrap();
        assert_eq!(std::fs::read(&target).unwrap(), b"new");
        assert_eq!(std::fs::metadata(&target).unwrap().permissions().mode() & 0o777, 0o755);
        assert_eq!(std::fs::read_dir(&dir).unwrap().count(), 2);
        let _ = std::fs::remove_dir_all(&dir);
    }

    /// Against GitHub itself (cargo test -- --ignored): the check answers,
    /// and USB Maker's newest release list, signed the same way, checks out
    /// with the release keys built into this app
    #[test]
    #[ignore]
    fn github_itself() {
        let src = Source::github();
        check(&src, env!("CARGO_PKG_VERSION"), &Here::now()).unwrap();
        let tags = fetch(&src, &format!("https://api.github.com/repos/{REPO}/git/matching-refs/tags/usb-maker-v"), None, MAX_LIST, true).unwrap().unwrap();
        let list: serde_json::Value = serde_json::from_slice(&tags).unwrap();
        let mut found: Vec<String> = list.as_array().unwrap().iter().filter_map(|r| r["ref"].as_str()?.strip_prefix("refs/tags/usb-maker-v").map(String::from)).filter(|v| numbers(v).is_some()).collect();
        found.sort_by(|a, b| order(b, a));
        let tag = format!("usb-maker-v{}", found.first().expect("a USB Maker release"));
        let at = |n: &str| fetch(&src, &format!("{}/{tag}/{n}", src.download), None, MAX_SMALL, false).unwrap().unwrap();
        let (sums, gpg, mldsa) = (at("SHA256SUMS"), at("SHA256SUMS.gpg"), at("SHA256SUMS.mldsa"));
        signed::check(&sums, &gpg, &mldsa, &Keys::release(), signed::IMAGES).unwrap();
        assert!(signed::check(&sums, &gpg, &mldsa, &Keys::release(), b"zirah-updates").is_err());
        let mut changed = sums.clone();
        changed[0] ^= 1;
        assert!(signed::check(&changed, &gpg, &mldsa, &Keys::release(), signed::IMAGES).is_err());
        eprintln!("{tag}: {} files, both signatures good", signed::parse_sums(std::str::from_utf8(&sums).unwrap()).unwrap().len());
        // A file that isn't there is "not there", not an error
        assert_eq!(fetch(&src, &format!("{}/{tag}/no-such-file", src.download), None, MAX_SMALL, false).unwrap(), None);
    }

    #[test]
    fn a_new_appimage_gets_none_of_the_old_ones_mount() {
        let os = |k: &str, v: &str| (std::ffi::OsString::from(k), std::ffi::OsString::from(v));
        let vars = vec![
            os("XDG_DATA_DIRS", "/tmp/.mount_ZirahX/usr/share:/usr/local/share:/usr/share"),
            os("GDK_PIXBUF_MODULE_FILE", "/tmp/.mount_ZirahX/usr/lib/loaders.cache"),
            os("LD_LIBRARY_PATH", "/tmp/.mount_ZirahX/usr/lib"),
            os("HOME", "/home/alex"),
            os("APPDIR", "/tmp/.mount_ZirahX"),
        ];
        let got = without_mount(Some("/tmp/.mount_ZirahX"), vars.clone().into_iter());
        let find = |k: &str| got.iter().find(|(o, _)| o == k).map(|(_, v)| v.clone());
        assert_eq!(find("XDG_DATA_DIRS"), Some(Some("/usr/local/share:/usr/share".into())));
        assert_eq!(find("GDK_PIXBUF_MODULE_FILE"), Some(None));
        assert_eq!(find("LD_LIBRARY_PATH"), Some(None));
        assert_eq!(find("APPDIR"), Some(None));
        assert_eq!(find("HOME"), None);
        // Not from an AppImage: only its own names are taken away
        assert_eq!(without_mount(None, vars.into_iter()).len(), 4);
    }

    #[test]
    fn file_names_are_the_workflows() {
        let h = Here { system: "linux-aarch64".into(), ways: vec![] };
        assert_eq!(h.file("0.1.1", "AppImage"), "Zirah-Remote-0.1.1-linux-aarch64.AppImage");
        assert_eq!(windows().file("0.1.1", "setup.exe"), "Zirah-Remote-0.1.1-windows-arm64-setup.exe");
        assert_eq!(mac().file("0.1.1", "app.zip"), "Zirah-Remote-0.1.1-macos-universal.app.zip");
    }
}
