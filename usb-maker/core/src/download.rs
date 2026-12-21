//! Downloading a Zirah release from GitHub, as `scripts/publish.sh image`
//! lays it out: one release per version, marked Latest, holding for each
//! architecture `zirah_<version>_<arch>.raw.zst` (or its numbered parts) and
//! `zirah_<version>_<arch>.json`, plus one `SHA256SUMS` with its GnuPG and
//! ML-DSA signatures.
//!
//! - The signed list comes first, from `releases/latest/download/`, and is
//!   checked against both release keys before anything else is fetched. It
//!   is read again every time (a second architecture added later replaces it
//!   in the same release), never kept from an earlier run.
//! - Each file then comes in pieces with HTTP ranges, into `<name>.part` in
//!   Downloads/Zirah/<version>/. A stopped download (a quit, a restart, a
//!   dropped connection) carries on from what's there.
//! - Each file's SHA-256 is compared with the signed description before it
//!   gets its real name. The folder then holds everything a chosen local
//!   image needs: its parts, its description and the signed list.
//!
//! Which repository: [`RELEASES_REPO`], or ZIRAH_RELEASES_REPO (owner/repo)
//! when building (a fork's own). ZIRAH_USB_RELEASES_URL overrides the whole
//! address (for tests, a local server); the signatures are checked the same
//! either way. Other files in the release (USB Maker itself, listed and
//! signed in the same SHA256SUMS) are passed over: images are found through
//! the zirah_<version>_<arch>.json files only.

use crate::signed::{self, ImageList, Keys};
use crate::{human_size, FailCode, Failure};
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::fs::{self, OpenOptions};
use std::io::{Read, Seek, SeekFrom, Write};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::{Duration, Instant};

/// Bytes asked for at a time: a stalled connection costs at most one piece,
/// and each piece is a point to carry on from. (Small in tests, so the
/// test parts come in several pieces.)
#[cfg(not(test))]
const PIECE: u64 = 32 << 20;
#[cfg(test)]
const PIECE: u64 = 256 << 10;
/// How long one piece may take before it's asked for again (from where it got
/// to): slower than about 100 kB/s, a piece is retried, not lost.
const PIECE_TIME: Duration = Duration::from_secs(300);
const TRIES: u32 = 6;
/// Lists, signatures and descriptions are small; anything bigger is wrong.
const SMALL: u64 = 1 << 20;
const STATE: &str = ".zirah-download";

/// Where Zirah is published: its releases, each marked Latest in turn.
pub const RELEASES_REPO: &str = "shafqatu/Zirah";

/// Where releases come from.
#[derive(Debug, Clone)]
pub struct Source {
    /// `https://github.com/<owner>/<repo>/releases`
    pub base: String,
}

impl Source {
    /// The repository this build was made for (None only when
    /// ZIRAH_RELEASES_REPO isn't owner/repo).
    pub fn configured() -> Option<Source> {
        // For tests: plain http only to this computer. Either way the files
        // must carry Zirah's signatures.
        if let Ok(url) = std::env::var("ZIRAH_USB_RELEASES_URL") {
            if url.starts_with("https://") || url.starts_with("http://127.0.0.1:") || url.starts_with("http://localhost:") {
                return Some(Source { base: url.trim_end_matches('/').to_string() });
            }
        }
        let repo = option_env!("ZIRAH_RELEASES_REPO").map(str::trim).filter(|r| !r.is_empty()).unwrap_or(RELEASES_REPO);
        let ok = repo.split('/').count() == 2 && repo.split('/').all(|p| !p.is_empty() && p.bytes().all(|c| c.is_ascii_alphanumeric() || b"-_.".contains(&c)));
        ok.then(|| Source { base: format!("https://github.com/{repo}/releases") })
    }
}

/// The newest release, with its signed list checked.
#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct Release {
    pub version: String,
    /// What the release calls itself ("Zirah 0.9 Beta"), or "Zirah <version>".
    pub name: String,
    /// "beta" or "rc"; none for a finished release.
    pub stage: Option<String>,
    pub tag: String,
    pub built: u64,
    pub images: Vec<ImageList>,
    #[serde(skip)]
    list: Vec<u8>,
    #[serde(skip)]
    gpg: Vec<u8>,
    #[serde(skip)]
    mldsa: Vec<u8>,
    #[serde(skip)]
    jsons: Vec<(String, Vec<u8>)>,
}

impl Release {
    pub fn image(&self, arch: &str) -> Option<&ImageList> {
        self.images.iter().find(|i| i.arch == arch)
    }
}

/// A download that was started and isn't finished, found in the Downloads folder.
#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct Pending {
    pub version: String,
    pub arch: String,
    pub done: u64,
    pub total: u64,
    pub folder: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub enum Stage {
    /// Fetching and checking the signed list.
    List,
    Downloading,
    /// Each file's SHA-256 against the signed description.
    Checking,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(tag = "type", rename_all = "camelCase")]
pub enum Event {
    Stage { stage: Stage },
    Progress { done: u64, total: u64, rate: f64, part: usize, parts: usize },
    /// The first file of the downloaded image, to inspect and write.
    Done { path: String },
    Failed(Failure),
}

#[derive(Serialize, Deserialize)]
struct StateFile {
    version: String,
    arch: String,
}

/// Downloads/Zirah
pub fn folder() -> PathBuf {
    dirs::download_dir()
        .or_else(|| dirs::home_dir().map(|h| h.join("Downloads")))
        .unwrap_or_else(std::env::temp_dir)
        .join("Zirah")
}

fn agent() -> ureq::Agent {
    use ureq::tls::{RootCerts, TlsConfig, TlsProvider};
    // ring rather than aws-lc: no C build tools needed on any system. Its TLS
    // key exchange isn't post-quantum; what proves a download is Zirah's is
    // the signed list (GnuPG and ML-DSA), not the connection.
    #[allow(deprecated)]
    let provider = Arc::new(rustls::crypto::ring::default_provider());
    ureq::Agent::config_builder()
        .tls_config(
            TlsConfig::builder()
                .provider(TlsProvider::Rustls)
                .root_certs(RootCerts::WebPki)
                .unversioned_rustls_crypto_provider(provider)
                .build(),
        )
        .http_status_as_error(false)
        .timeout_connect(Some(Duration::from_secs(20)))
        .timeout_recv_response(Some(Duration::from_secs(30)))
        .user_agent(concat!("zirah-usb-maker/", env!("CARGO_PKG_VERSION")))
        .build()
        .new_agent()
}

fn net(what: &str, e: impl std::fmt::Display) -> Failure {
    Failure::new(FailCode::Download, "Zirah couldn’t be downloaded. Check the internet connection, then try again.").detail(format!("{what}: {e}"))
}

fn not_signed(why: impl Into<String>) -> Failure {
    Failure::new(FailCode::NotSigned, "This download isn’t signed by Zirah")
        .detail(format!("{}. None of it was used and nothing was erased. Someone may be handing out a copy that isn’t Zirah’s. Try again later.", why.into()))
}

fn get_small(agent: &ureq::Agent, url: &str) -> Result<Vec<u8>, Failure> {
    get_small_or_none(agent, url)?.ok_or_else(|| net(url, "the server answered 404 Not Found"))
}

/// None when the file isn't there (404).
fn get_small_or_none(agent: &ureq::Agent, url: &str) -> Result<Option<Vec<u8>>, Failure> {
    let resp = agent.get(url).call().map_err(|e| net(url, e))?;
    match resp.status().as_u16() {
        200 => resp.into_body().into_with_config().limit(SMALL).read_to_vec().map(Some).map_err(|e| net(url, e)),
        404 => Ok(None),
        s => Err(net(url, format!("the server answered {s}"))),
    }
}

/// The newest release, or None when none is published. Fails when its list
/// isn't signed with both keys.
pub fn latest(src: &Source, keys: &Keys) -> Result<Option<Release>, Failure> {
    let agent = agent();
    // releases/latest/download/X answers with a redirect to the release's own
    // address: every file then comes from that same release, even if a newer
    // one is published meanwhile.
    let url = format!("{}/latest/download/SHA256SUMS", src.base);
    let resp = agent.get(&url).config().max_redirects(0).build().call().map_err(|e| net(&url, e))?;
    let status = resp.status().as_u16();
    if status == 404 {
        return Ok(None);
    }
    let location = resp.headers().get("location").and_then(|v| v.to_str().ok()).unwrap_or("").to_string();
    if !(300..400).contains(&status) || location.is_empty() {
        return Err(net(&url, format!("the server answered {status}")));
    }
    let marker = "/releases/download/";
    let tag = location
        .split_once(marker)
        .and_then(|(_, rest)| rest.split('/').next())
        .filter(|t| !t.is_empty())
        .ok_or_else(|| net(&url, format!("an unexpected redirect to {location}")))?
        .to_string();
    let at = |name: &str| format!("{}/download/{tag}/{name}", src.base);

    // GitHub sends the redirect whether or not the file is there: a newest
    // release without a signed list holds no Zirah image.
    let Some(list) = get_small_or_none(&agent, &at("SHA256SUMS"))? else { return Ok(None) };
    let gpg = get_small(&agent, &at("SHA256SUMS.gpg")).map_err(|_| not_signed("SHA256SUMS.gpg is missing"))?;
    let mldsa = get_small(&agent, &at("SHA256SUMS.mldsa")).map_err(|_| not_signed("SHA256SUMS.mldsa is missing"))?;
    signed::check(&list, &gpg, &mldsa, keys, signed::IMAGES).map_err(not_signed)?;
    let lines = signed::parse_sums(&String::from_utf8_lossy(&list)).map_err(not_signed)?;

    let mut images = vec![];
    let mut jsons = vec![];
    for (name, sum) in lines.iter().filter(|(n, _)| n.starts_with("zirah_") && n.ends_with(".json")) {
        let json = get_small(&agent, &at(name))?;
        if signed::hex(&Sha256::digest(&json)) != *sum {
            return Err(not_signed(format!("{name} isn’t the one its signed list names")));
        }
        let img = ImageList::parse(&json).map_err(not_signed)?;
        if format!("zirah_{}_{}.json", img.version, img.arch) != *name {
            return Err(not_signed(format!("{name} describes another image")));
        }
        for e in img.files() {
            match lines.iter().find(|(n, _)| *n == e.name) {
                Some((_, s)) if *s == e.sha256 => {}
                _ => return Err(not_signed(format!("{} isn’t in the signed list as its description says", e.name))),
            }
        }
        jsons.push((name.clone(), json));
        images.push(img);
    }
    let first = images.first().ok_or_else(|| not_signed("the signed list names no Zirah image"))?;
    let (version, built) = (first.version.clone(), images.iter().map(|i| i.built).max().unwrap_or(0));
    if images.iter().any(|i| i.version != version) {
        return Err(not_signed("the release mixes versions"));
    }
    let (name, stage) = signed::release_name(&version, first.name.as_deref(), first.stage.as_deref());
    let stage = stage.map(str::to_string);
    Ok(Some(Release { version, name, stage, tag, built, images, list, gpg, mldsa, jsons }))
}

/// Downloads `arch`'s image of `rel` into `root/<version>/`, carrying on from
/// anything already there. Returns the first file of the image.
pub fn download(src: &Source, rel: &Release, arch: &str, root: &Path, cancel: &AtomicBool, emit: &mut dyn FnMut(Event)) -> Result<PathBuf, Failure> {
    let img = rel.image(arch).ok_or_else(|| Failure::new(FailCode::Download, format!("This release has no image for {arch} computers.")))?;
    let dir = root.join(&rel.version);
    let local = |e: std::io::Error| Failure::new(FailCode::Io, format!("{} can’t be written to", dir.display())).detail(e.to_string());
    fs::create_dir_all(&dir).map_err(local)?;
    // An older version's unfinished download makes way for this one.
    for p in pending(root) {
        if p.version != rel.version {
            delete(root, &p.version);
        }
    }
    fs::write(dir.join(STATE), serde_json::to_vec(&StateFile { version: rel.version.clone(), arch: arch.into() }).unwrap()).map_err(local)?;
    // The signed list and this image's description, beside the parts.
    let json_name = format!("zirah_{}_{arch}.json", rel.version);
    let json = &rel.jsons.iter().find(|(n, _)| *n == json_name).expect("listed").1;
    for (name, data) in [("SHA256SUMS", &rel.list), ("SHA256SUMS.gpg", &rel.gpg), ("SHA256SUMS.mldsa", &rel.mldsa), (json_name.as_str(), json)] {
        fs::write(dir.join(name), data).map_err(local)?;
    }

    let files = img.files();
    let total: u64 = files.iter().map(|e| e.size).sum();
    let have = |e: &signed::Entry| -> u64 {
        let done = fs::metadata(dir.join(&e.name)).map(|m| m.len()).ok().filter(|&l| l == e.size);
        done.unwrap_or_else(|| fs::metadata(dir.join(format!("{}.part", e.name))).map(|m| m.len().min(e.size)).unwrap_or(0))
    };
    let already: u64 = files.iter().map(have).sum();
    if let Some(free) = crate::platform::free_space(&dir) {
        let need = total - already;
        if free < need + (200 << 20) {
            return Err(Failure::new(FailCode::NoRoom, format!("There isn’t room for Zirah in {}", dir.display()))
                .detail(format!("It needs {} more; {} is free.", human_size(need), human_size(free))));
        }
    }

    let agent = agent();
    let start = Instant::now();
    let mut done = already;
    let mut fresh = 0u64;
    let mut last_tick = Instant::now() - Duration::from_secs(1);
    emit(Event::Stage { stage: Stage::Downloading });
    for (i, e) in files.iter().enumerate() {
        let path = dir.join(&e.name);
        let part = dir.join(format!("{}.part", e.name));
        if fs::metadata(&path).map(|m| m.len() == e.size).unwrap_or(false) {
            continue; // finished before; its SHA-256 is checked below with the rest
        }
        let url = format!("{}/download/{}/{}", src.base, rel.tag, e.name);
        let mut tries = 0;
        loop {
            // Opened for writing, not appending: on Windows an append-only
            // handle can't be cut back with set_len ("Access is denied").
            let mut f = OpenOptions::new().create(true).write(true).truncate(false).open(&part).map_err(local)?;
            let mut at = f.seek(SeekFrom::End(0)).map_err(local)?;
            if at > e.size {
                f.set_len(0).map_err(local)?;
                f.seek(SeekFrom::Start(0)).map_err(local)?;
                at = 0;
            }
            if at == e.size {
                break;
            }
            if cancel.load(Ordering::SeqCst) {
                return Err(stopped());
            }
            let mut end = (at + PIECE).min(e.size) - 1;
            let result = (|| -> Result<(), Failure> {
                let resp = agent
                    .get(&url)
                    .header("Range", format!("bytes={at}-{end}"))
                    .config()
                    .timeout_per_call(Some(PIECE_TIME))
                    .build()
                    .call()
                    .map_err(|err| net(&e.name, err))?;
                let status = resp.status().as_u16();
                match status {
                    206 => {}
                    // A server that doesn't do ranges sends the whole file: it's
                    // taken from the start, all of it.
                    200 => {
                        f.set_len(0).map_err(local)?;
                        f.seek(SeekFrom::Start(0)).map_err(local)?;
                        done -= at;
                        at = 0;
                        end = e.size - 1;
                    }
                    _ => return Err(net(&e.name, format!("the server answered {status}"))),
                }
                let mut body = resp.into_body().into_reader();
                let mut buf = vec![0u8; 256 << 10];
                let mut got = 0u64;
                let want = end + 1 - at;
                while got < want {
                    if cancel.load(Ordering::SeqCst) {
                        return Err(stopped());
                    }
                    let n = body.read(&mut buf).map_err(|err| net(&e.name, err))?;
                    if n == 0 {
                        break;
                    }
                    let n = (n as u64).min(want - got) as usize;
                    f.write_all(&buf[..n]).map_err(local)?;
                    got += n as u64;
                    done += n as u64;
                    fresh += n as u64;
                    if last_tick.elapsed() >= Duration::from_millis(250) {
                        last_tick = Instant::now();
                        let rate = fresh as f64 / start.elapsed().as_secs_f64().max(0.001);
                        emit(Event::Progress { done: done.min(total), total, rate, part: i + 1, parts: files.len() });
                    }
                }
                if got < want {
                    return Err(net(&e.name, "the connection ended early"));
                }
                Ok(())
            })();
            match result {
                Ok(()) => tries = 0,
                Err(f) if f.code == FailCode::Cancelled || f.code == FailCode::Io => return Err(f),
                Err(f) => {
                    // What arrived stays; the next try carries on after it.
                    done = files[..i].iter().map(|x| x.size).sum::<u64>() + fs::metadata(&part).map(|m| m.len()).unwrap_or(0);
                    tries += 1;
                    if tries >= TRIES {
                        return Err(f);
                    }
                    let wait = Duration::from_secs(2u64.pow(tries.min(5)));
                    let until = Instant::now() + wait;
                    while Instant::now() < until {
                        if cancel.load(Ordering::SeqCst) {
                            return Err(stopped());
                        }
                        std::thread::sleep(Duration::from_millis(100));
                    }
                }
            }
        }
        emit(Event::Progress { done: done.min(total), total, rate: fresh as f64 / start.elapsed().as_secs_f64().max(0.001), part: i + 1, parts: files.len() });
        // Checked before it gets its real name.
        if sha256_of(&part).map_err(local)? != e.sha256 {
            fs::remove_file(&part).ok();
            return Err(Failure::new(FailCode::PartDamaged, format!("{} arrived damaged", e.name))
                .detail("Its SHA-256 isn’t the one Zirah signed, so it was deleted. Try again; it’s downloaded afresh."));
        }
        fs::rename(&part, &path).map_err(local)?;
    }

    // Files finished in an earlier run are checked too.
    emit(Event::Stage { stage: Stage::Checking });
    for e in files {
        let path = dir.join(&e.name);
        if sha256_of(&path).map_err(local)? != e.sha256 {
            fs::remove_file(&path).ok();
            return Err(Failure::new(FailCode::PartDamaged, format!("{} is damaged", e.name))
                .detail("Its SHA-256 isn’t the one Zirah signed, so it was deleted. Try again to download it afresh."));
        }
    }
    fs::remove_file(dir.join(STATE)).ok();
    Ok(dir.join(&files[0].name))
}

fn stopped() -> Failure {
    Failure::new(FailCode::Cancelled, "The download was stopped. What’s downloaded stays, and it carries on from there next time.")
}

fn sha256_of(p: &Path) -> std::io::Result<String> {
    crate::parts::sha256_file(p)
}

/// Downloads started and not finished, in `root`.
pub fn pending(root: &Path) -> Vec<Pending> {
    let mut out = vec![];
    let Ok(entries) = fs::read_dir(root) else { return out };
    for d in entries.flatten().map(|e| e.path()).filter(|p| p.join(STATE).is_file()) {
        let Ok(state) = fs::read(d.join(STATE)).map_err(|_| ()).and_then(|b| serde_json::from_slice::<StateFile>(&b).map_err(|_| ())) else { continue };
        let Ok(json) = fs::read(d.join(format!("zirah_{}_{}.json", state.version, state.arch))) else { continue };
        let Ok(img) = ImageList::parse(&json) else { continue };
        let total: u64 = img.files().iter().map(|e| e.size).sum();
        let done: u64 = img
            .files()
            .iter()
            .map(|e| {
                fs::metadata(d.join(&e.name))
                    .map(|m| m.len())
                    .ok()
                    .filter(|&l| l == e.size)
                    .unwrap_or_else(|| fs::metadata(d.join(format!("{}.part", e.name))).map(|m| m.len().min(e.size)).unwrap_or(0))
            })
            .sum();
        out.push(Pending { version: state.version, arch: state.arch, done, total, folder: d.display().to_string() });
    }
    out
}

/// Deletes a download (finished or not): only the files it made.
pub fn delete(root: &Path, version: &str) {
    if version.is_empty() || version.contains(['/', '\\']) || version.starts_with('.') {
        return;
    }
    let d = root.join(version);
    let Ok(entries) = fs::read_dir(&d) else { return };
    let prefix = format!("zirah_{version}_");
    for p in entries.flatten().map(|e| e.path()) {
        let name = p.file_name().unwrap_or_default().to_string_lossy().into_owned();
        let ours = name.starts_with(&prefix) || name == STATE || name.starts_with("SHA256SUMS");
        if ours && p.is_file() {
            fs::remove_file(&p).ok();
        }
    }
    fs::remove_dir(&d).ok();
}

/// For tests: a tiny HTTP server for one release, like GitHub's addresses
/// (`<base>/latest/download/X` redirects to `<base>/download/<tag>/X`;
/// ranges are answered with 206).
#[cfg(test)]
pub(crate) mod test_server {
    use std::collections::HashMap;
    use std::io::{BufRead, BufReader, Write};
    use std::net::TcpListener;
    use std::sync::atomic::{AtomicBool, Ordering};
    use std::sync::Arc;

    pub struct Server {
        pub base: String,
        /// Whether an answer was cut off (with `drop_after`).
        pub cut: Arc<AtomicBool>,
    }

    /// `files`: name → bytes, served under tag `tag`. `drop_after`: the first
    /// answer with a body is cut off after this many bytes (to test carrying on).
    /// `ranges`: false answers every request with the whole file.
    pub fn start(tag: &str, files: HashMap<String, Vec<u8>>, drop_after: Option<usize>, ranges: bool) -> Server {
        let dropped = Arc::new(AtomicBool::new(false));
        let cut = dropped.clone();
        let l = TcpListener::bind("127.0.0.1:0").unwrap();
        let base = format!("http://{}/owner/repo/releases", l.local_addr().unwrap());
        let tag = tag.to_string();
        std::thread::spawn(move || {
            for s in l.incoming().flatten() {
                let mut r = BufReader::new(s.try_clone().unwrap());
                let mut line = String::new();
                r.read_line(&mut line).unwrap();
                let path = line.split_whitespace().nth(1).unwrap_or("/").to_string();
                let mut range = None;
                loop {
                    let mut h = String::new();
                    if r.read_line(&mut h).unwrap() == 0 || h == "\r\n" {
                        break;
                    }
                    if let Some(v) = h.to_ascii_lowercase().strip_prefix("range: bytes=") {
                        let (a, b) = v.trim().split_once('-').unwrap();
                        range = Some((a.parse::<usize>().unwrap(), b.parse::<usize>().ok()));
                    }
                }
                let mut s = s;
                let name = path.rsplit('/').next().unwrap_or("");
                if path.contains("/latest/download/") && files.is_empty() {
                    write!(s, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n").unwrap();
                    continue;
                }
                if path.contains("/latest/download/") {
                    let loc = format!("/owner/repo/releases/download/{tag}/{name}");
                    write!(s, "HTTP/1.1 302 Found\r\nLocation: {loc}\r\nContent-Length: 0\r\nConnection: close\r\n\r\n").unwrap();
                    continue;
                }
                match files.get(name).filter(|_| path.contains(&format!("/download/{tag}/"))) {
                    None => {
                        write!(s, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n").unwrap();
                    }
                    Some(data) => {
                        let (status, body) = match range.filter(|_| ranges) {
                            Some((a, b)) => {
                                let b = b.unwrap_or(data.len() - 1).min(data.len() - 1);
                                ("206 Partial Content", &data[a..=b])
                            }
                            None => ("200 OK", &data[..]),
                        };
                        let _ = write!(s, "HTTP/1.1 {status}\r\nContent-Length: {}\r\nConnection: close\r\n\r\n", body.len());
                        let cut = drop_after.filter(|&d| body.len() > d && !dropped.swap(true, Ordering::SeqCst));
                        let send = cut.unwrap_or(body.len());
                        let _ = s.write_all(&body[..send]);
                    }
                }
            }
        });
        Server { base, cut }
    }
}
