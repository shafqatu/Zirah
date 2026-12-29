//! Downloading a Zirah release, as `scripts/publish.sh image` lays it out:
//! one GitHub release per version, marked Latest, holding for each
//! architecture `zirah_<version>_<arch>.json` and the image it describes,
//! plus one `SHA256SUMS` with its GnuPG and ML-DSA signatures. From 0.9.12
//! the image is an .iso (`zirah_<version>_<arch>.iso`, written byte for
//! byte); before, `zirah_<version>_<arch>.raw.zst` or its numbered parts.
//! An .iso is taken whenever the description has one.
//!
//! - The signed list comes first, from `releases/latest/download/`, and is
//!   checked against both release keys before anything else is fetched. It
//!   is read again every time (a second architecture added later replaces it
//!   in the same release), never kept from an earlier run.
//! - An .iso too big for a GitHub release file isn't in the release. Its
//!   signed description gives its addresses instead (`iso.urls`), tried in
//!   order.
//! - Zirah's second home is its mirror on SourceForge ([`MIRROR`]). When
//!   GitHub doesn't answer, or fails part-way, the signed list is read from
//!   the mirror's `latest/` folder and checked with both keys the same way,
//!   and the files come from its `v<version>/` folder. Every byte must still
//!   match the signed SHA-256, so a mirror can't pass off another file.
//!   [`Event::Source`] says where each file comes from.
//! - Each file comes in pieces with HTTP ranges, into `<name>.part` in
//!   Downloads/Zirah/<version>/. A stopped download (a quit, a restart, a
//!   dropped connection) carries on from what's there, from whichever
//!   address answers. A server that ignores ranges sends the whole file,
//!   which is then taken from the start.
//! - Redirects are followed here, not by the HTTP library: https only, and
//!   the range is asked for again on each hop. (SourceForge hands each
//!   download to one of its mirrors.)
//! - Each file's SHA-256 is compared with the signed description before it
//!   gets its real name. The folder then holds everything a chosen local
//!   image needs: the image, its description and the signed list.
//!
//! Which repository: [`RELEASES_REPO`], or ZIRAH_RELEASES_REPO (owner/repo)
//! when building (a fork's own); the mirror: [`MIRROR`], or
//! ZIRAH_RELEASES_MIRROR when building (empty: none). For tests,
//! ZIRAH_USB_RELEASES_URL and ZIRAH_USB_MIRROR_URL override both addresses
//! (a local server); with the first set and not the second, there's no
//! mirror. The signatures are checked the same either way. Other files in
//! the release (USB Maker itself, listed and signed in the same SHA256SUMS)
//! are passed over: images are found through the zirah_<version>_<arch>.json
//! files only.

use crate::signed::{self, ImageList, Keys};
use crate::{human_size, FailCode, Failure};
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::collections::BTreeMap;
use std::fs::{self, OpenOptions};
use std::io::{Read, Seek, SeekFrom, Write};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::{Duration, Instant};

/// Bytes asked for at a time: a stalled connection costs at most one piece,
/// and each piece is a point to carry on from. (Small in tests, so the
/// test files come in several pieces.)
#[cfg(not(test))]
const PIECE: u64 = 32 << 20;
#[cfg(test)]
const PIECE: u64 = 256 << 10;
/// How long one piece may take before it's asked for again (from where it got
/// to): slower than about 100 kB/s, a piece is retried, not lost.
const PIECE_TIME: Duration = Duration::from_secs(300);
/// Tries at the last address a file has, before giving up.
const TRIES: u32 = 6;
/// Tries at an address before the next one is asked, when there is one.
const TRIES_EACH: u32 = 3;
/// Redirects followed for one request.
const HOPS: usize = 8;
/// Lists, signatures and descriptions are small; anything bigger is wrong.
const SMALL: u64 = 1 << 20;
const STATE: &str = ".zirah-download";

/// Where Zirah is published: its releases, each marked Latest in turn.
pub const RELEASES_REPO: &str = "shafqatu/Zirah";
/// Zirah's mirror on SourceForge: `latest/` holds a copy of the newest
/// signed list, `v<version>/` each release's stick downloads. Read only when
/// GitHub doesn't answer, or doesn't carry a file.
pub const MIRROR: &str = "https://downloads.sourceforge.net/project/zirah";

/// Where releases come from.
#[derive(Debug, Clone)]
pub struct Source {
    /// `https://github.com/<owner>/<repo>/releases`
    pub base: String,
    /// The mirror's folder (holding `latest/` and `v<version>/`), if any.
    pub mirror: Option<String>,
}

impl Source {
    /// The repository this build was made for (None only when
    /// ZIRAH_RELEASES_REPO isn't owner/repo).
    pub fn configured() -> Option<Source> {
        // For tests: plain http only to this computer. Either way the files
        // must carry Zirah's signatures.
        let usable = |u: &str| u.starts_with("https://") || local(u);
        let mirror_env = std::env::var("ZIRAH_USB_MIRROR_URL").ok().filter(|u| usable(u)).map(|u| u.trim_end_matches('/').to_string());
        if let Ok(url) = std::env::var("ZIRAH_USB_RELEASES_URL") {
            if usable(&url) {
                return Some(Source { base: url.trim_end_matches('/').to_string(), mirror: mirror_env });
            }
        }
        let repo = option_env!("ZIRAH_RELEASES_REPO").map(str::trim).filter(|r| !r.is_empty()).unwrap_or(RELEASES_REPO);
        let ok = repo.split('/').count() == 2 && repo.split('/').all(|p| !p.is_empty() && p.bytes().all(|c| c.is_ascii_alphanumeric() || b"-_.".contains(&c)));
        let built_in = option_env!("ZIRAH_RELEASES_MIRROR").map(str::trim).unwrap_or(MIRROR);
        let mirror = mirror_env.or_else(|| built_in.starts_with("https://").then(|| built_in.trim_end_matches('/').to_string()));
        ok.then(|| Source { base: format!("https://github.com/{repo}/releases"), mirror })
    }
}

/// Why a list or a file comes from where it does.
#[derive(Debug, Clone, Copy, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub enum Why {
    /// Zirah's releases on GitHub, its main home.
    Release,
    /// An address Zirah's signed description gives: the file isn't on GitHub.
    Listed,
    /// The mirror, as GitHub didn't answer.
    Fallback,
}

/// Where a list or a file comes from, for the window to say.
#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct Place {
    /// "GitHub", "SourceForge", or the address's host.
    pub name: String,
    pub why: Why,
    /// In plain words: "From SourceForge, as GitHub didn’t answer".
    pub words: String,
}

impl Place {
    fn new(name: String, why: Why) -> Place {
        let words = match why {
            Why::Release => format!("From Zirah’s releases on {name}"),
            Why::Listed => format!("From {name}, where Zirah keeps this file"),
            Why::Fallback => format!("From {name}, as GitHub didn’t answer"),
        };
        Place { name, why, words }
    }
    fn github() -> Place {
        Place::new("GitHub".into(), Why::Release)
    }
    fn at(url: &str, why: Why) -> Place {
        Place::new(site_name(url), why)
    }
}

/// What a site is called in the window: SourceForge and GitHub by name
/// (whichever of their servers answers), any other by its host.
fn site_name(url: &str) -> String {
    let host = url.split_once("://").map(|(_, r)| r).unwrap_or(url).split(['/', '?', '#']).next().unwrap_or("");
    let bare = host.rsplit_once(':').filter(|(_, p)| p.bytes().all(|c| c.is_ascii_digit())).map(|(h, _)| h).unwrap_or(host).to_ascii_lowercase();
    let is = |d: &str| bare == d || bare.ends_with(&format!(".{d}"));
    if is("sourceforge.net") {
        "SourceForge".into()
    } else if is("github.com") || is("githubusercontent.com") {
        "GitHub".into()
    } else {
        host.into()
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
    /// Its tag on GitHub, `v<version>` (also the mirror's folder).
    pub tag: String,
    pub built: u64,
    pub images: Vec<ImageList>,
    /// Where its signed list came from: GitHub, or the mirror.
    pub from: Place,
    /// Where each architecture's image comes from first ("x86-64" → where).
    pub sources: BTreeMap<String, Place>,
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
    /// Where the file being downloaded comes from (again when that changes).
    Source(Place),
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
        // Followed in `get`: https only, the range asked for on every hop.
        .max_redirects(0)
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

/// Plain http only to this computer, for tests.
fn local(url: &str) -> bool {
    url.starts_with("http://127.0.0.1:") || url.starts_with("http://localhost:")
}

/// `https://host[:port]` of an address.
fn origin(url: &str) -> Option<&str> {
    let at = url.find("://")? + 3;
    let end = url[at..].find(['/', '?', '#']).map(|j| at + j).unwrap_or(url.len());
    (end > at).then(|| &url[..end])
}

/// Where a redirect from `from` to `location` leads, if it may be followed:
/// to https only (plain http only from this computer to itself, for tests).
fn follow(from: &str, location: &str) -> Option<String> {
    let loc = location.trim();
    if loc.is_empty() || loc.chars().any(|c| c.is_whitespace() || c.is_control()) {
        return None;
    }
    // Any other kind of address (ftp:, file:, data:…) isn't followed.
    let scheme = loc.split(['/', '?', '#']).next().unwrap_or("").contains(':');
    let next = if loc.starts_with("https://") || loc.starts_with("http://") {
        loc.to_string()
    } else if scheme {
        return None;
    } else if let Some(rest) = loc.strip_prefix("//") {
        format!("{}//{rest}", &from[..from.find("://")? + 1])
    } else if loc.starts_with('/') {
        format!("{}{loc}", origin(from)?)
    } else {
        // Beside the current address's last part
        let o = origin(from)?;
        let path = from[o.len()..].split(['?', '#']).next().unwrap_or("");
        let dir = &path[..path.rfind('/').map(|i| i + 1).unwrap_or(0)];
        format!("{o}{}{loc}", if dir.is_empty() { "/" } else { dir })
    };
    let ok = next.starts_with("https://") || (local(&next) && local(from));
    ok.then_some(next)
}

type Answer = ureq::http::Response<ureq::Body>;

/// GET `url`, following redirects (see [`follow`]), with the byte range
/// asked for on every hop. Returns the answer and the address that gave it.
fn get(agent: &ureq::Agent, url: &str, range: Option<(u64, u64)>, timeout: Option<Duration>) -> Result<(Answer, String), Failure> {
    let mut at = url.to_string();
    for _ in 0..=HOPS {
        let mut req = agent.get(&at);
        if let Some((a, b)) = range {
            req = req.header("Range", format!("bytes={a}-{b}"));
        }
        let resp = req.config().timeout_per_call(timeout).build().call().map_err(|e| net(&at, e))?;
        if matches!(resp.status().as_u16(), 301 | 302 | 303 | 307 | 308) {
            let loc = resp.headers().get("location").and_then(|v| v.to_str().ok()).unwrap_or("").to_string();
            at = follow(&at, &loc).ok_or_else(|| net(&at, format!("a redirect to “{loc}” wasn’t followed: only https addresses are")))?;
            continue;
        }
        return Ok((resp, at));
    }
    Err(net(url, "too many redirects"))
}

fn get_small(agent: &ureq::Agent, url: &str) -> Result<Vec<u8>, Failure> {
    get_small_or_none(agent, url)?.ok_or_else(|| net(url, "the server answered 404 Not Found"))
}

/// None when the file isn't there (404).
fn get_small_or_none(agent: &ureq::Agent, url: &str) -> Result<Option<Vec<u8>>, Failure> {
    let (resp, at) = get(agent, url, None, None)?;
    match resp.status().as_u16() {
        200 => resp.into_body().into_with_config().limit(SMALL).read_to_vec().map(Some).map_err(|e| net(&at, e)),
        404 => Ok(None),
        s => Err(net(&at, format!("the server answered {s}"))),
    }
}

/// A signature file: missing is "not signed"; not answering is a download
/// problem (so the mirror is asked).
fn get_signature(agent: &ureq::Agent, url: &str, name: &str) -> Result<Vec<u8>, Failure> {
    get_small_or_none(agent, url)?.ok_or_else(|| not_signed(format!("{name} is missing")))
}

/// The newest release, or None when none is published. Fails when its list
/// isn't signed with both keys. When GitHub doesn't answer (or fails
/// part-way), the mirror's copy is read and checked the same way.
pub fn latest(src: &Source, keys: &Keys) -> Result<Option<Release>, Failure> {
    let agent = agent();
    let github = latest_on_github(&agent, src, keys);
    // A list that isn't Zirah's is told, never passed over for another copy.
    let Err(f) = &github else { return github };
    if f.code != FailCode::Download {
        return github;
    }
    let Some(m) = src.mirror.as_deref() else { return github };
    match latest_on_mirror(&agent, src, m, keys) {
        Ok(Some(r)) => Ok(Some(r)),
        Ok(None) => github,
        Err(g) if g.code == FailCode::Download => {
            let f = github.unwrap_err();
            Err(Failure::new(FailCode::Download, f.message).detail(format!("GitHub: {}. {}: {}", f.detail.unwrap_or_default(), site_name(m), g.detail.unwrap_or_default())))
        }
        Err(g) => Err(g),
    }
}

fn latest_on_github(agent: &ureq::Agent, src: &Source, keys: &Keys) -> Result<Option<Release>, Failure> {
    // releases/latest/download/X answers with a redirect to the release's own
    // address: every file then comes from that same release, even if a newer
    // one is published meanwhile.
    let url = format!("{}/latest/download/SHA256SUMS", src.base);
    let resp = agent.get(&url).call().map_err(|e| net(&url, e))?;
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
        .filter(|t| !t.is_empty() && !t.contains(['?', '#', '\\']) && *t != "." && *t != "..")
        .ok_or_else(|| net(&url, format!("an unexpected redirect to {location}")))?
        .to_string();
    let at = |name: &str| format!("{}/download/{tag}/{name}", src.base);

    // GitHub sends the redirect whether or not the file is there: a newest
    // release without a signed list holds no Zirah image.
    let Some(list) = get_small_or_none(agent, &at("SHA256SUMS"))? else { return Ok(None) };
    let gpg = get_signature(agent, &at("SHA256SUMS.gpg"), "SHA256SUMS.gpg")?;
    let mldsa = get_signature(agent, &at("SHA256SUMS.mldsa"), "SHA256SUMS.mldsa")?;
    read_release(agent, src, keys, [list, gpg, mldsa], Some(tag.clone()), Place::github(), &|_, name| at(name))
}

/// The mirror's copy of the newest signed list (`latest/`), and the
/// descriptions it names from their release's folder (`v<version>/`).
fn latest_on_mirror(agent: &ureq::Agent, src: &Source, m: &str, keys: &Keys) -> Result<Option<Release>, Failure> {
    let at = |name: &str| format!("{m}/latest/{name}");
    let Some(list) = get_small_or_none(agent, &at("SHA256SUMS"))? else { return Ok(None) };
    let gpg = get_signature(agent, &at("SHA256SUMS.gpg"), "SHA256SUMS.gpg")?;
    let mldsa = get_signature(agent, &at("SHA256SUMS.mldsa"), "SHA256SUMS.mldsa")?;
    read_release(agent, src, keys, [list, gpg, mldsa], None, Place::at(m, Why::Fallback), &|version, name| format!("{m}/v{version}/{name}"))
}

/// Checks a signed list (list, .gpg, .mldsa), then reads the descriptions it
/// names (from `json_at(version, name)`) and checks them against it.
fn read_release(
    agent: &ureq::Agent,
    src: &Source,
    keys: &Keys,
    [list, gpg, mldsa]: [Vec<u8>; 3],
    tag: Option<String>,
    from: Place,
    json_at: &dyn Fn(&str, &str) -> String,
) -> Result<Option<Release>, Failure> {
    signed::check(&list, &gpg, &mldsa, keys, signed::IMAGES).map_err(not_signed)?;
    let lines = signed::parse_sums(&String::from_utf8_lossy(&list)).map_err(not_signed)?;

    let mut images = vec![];
    let mut jsons = vec![];
    // Other names (USB Maker's own files, anything newer) are passed over.
    for (name, sum) in lines.iter().filter(|(n, _)| ImageList::version_of(n).is_some()) {
        let (version, _) = ImageList::version_of(name).unwrap();
        let json = get_small(agent, &json_at(version, name))?;
        if signed::hex(&Sha256::digest(&json)) != *sum {
            return Err(not_signed(format!("{name} isn’t the one its signed list names")));
        }
        let img = ImageList::parse(&json).map_err(not_signed)?;
        if format!("zirah_{}_{}.json", img.version, img.arch) != *name {
            return Err(not_signed(format!("{name} describes another image")));
        }
        let downloaded = img.files();
        for e in img.named() {
            match lines.iter().find(|(n, _)| *n == e.name) {
                Some((_, s)) if *s == e.sha256 => {}
                Some(_) => return Err(not_signed(format!("{} has two different fingerprints in its lists", e.name))),
                // What comes from the release itself must be in its signed list.
                None if img.in_release(&e.name) && downloaded.iter().any(|d| d.name == e.name) => {
                    return Err(not_signed(format!("{} isn’t in the signed list as its description says", e.name)))
                }
                None => {}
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
    let tag = tag.unwrap_or_else(|| format!("v{version}"));
    let mut rel = Release { version, name, stage, tag, built, images, from, sources: BTreeMap::new(), list, gpg, mldsa, jsons };
    rel.sources = rel
        .images
        .iter()
        .filter_map(|i| {
            let first = i.files().into_iter().next()?;
            addresses(src, &rel, i, &first).into_iter().next().map(|a| (i.arch.clone(), a.place))
        })
        .collect();
    Ok(Some(rel))
}

/// An address to download a file from, and what to say about it.
#[derive(Debug, Clone, PartialEq)]
pub struct Address {
    pub url: String,
    pub place: Place,
}

/// The addresses a file of `img` is tried at, in order:
///
/// 1. the release on GitHub, when the file is in it and the signed list came
///    from there;
/// 2. the addresses the description gives, for an .iso kept elsewhere;
/// 3. the mirror's `v<version>/` folder, unless it's one of those already.
pub fn addresses(src: &Source, rel: &Release, img: &ImageList, e: &signed::Entry) -> Vec<Address> {
    let mut out: Vec<Address> = vec![];
    let in_release = img.in_release(&e.name);
    if in_release && rel.from.why == Why::Release {
        out.push(Address { url: format!("{}/download/{}/{}", src.base, rel.tag, e.name), place: Place::github() });
    }
    if !in_release {
        for u in img.iso.iter().filter(|i| i.name == e.name).flat_map(|i| &i.urls) {
            out.push(Address { url: u.clone(), place: Place::at(u, Why::Listed) });
        }
    }
    if let Some(m) = &src.mirror {
        let url = format!("{m}/v{}/{}", rel.version, e.name);
        if !out.iter().any(|a| a.url == url) {
            out.push(Address { place: Place::at(&url, if in_release { Why::Fallback } else { Why::Listed }), url });
        }
    }
    out
}

/// A piece that didn't arrive: why, and whether the address hasn't got the
/// file at all (so the next one is asked at once).
struct Missed {
    failure: Failure,
    gone: bool,
}

impl From<Failure> for Missed {
    fn from(failure: Failure) -> Missed {
        Missed { failure, gone: false }
    }
}

/// The first byte of a 206's `Content-Range: bytes A-B/N`.
fn range_start(resp: &Answer) -> Option<u64> {
    let v = resp.headers().get("content-range")?.to_str().ok()?;
    v.trim().strip_prefix("bytes ")?.split('-').next()?.trim().parse().ok()
}

fn header_u64(resp: &Answer, name: &str) -> Option<u64> {
    resp.headers().get(name)?.to_str().ok()?.trim().parse().ok()
}

/// A web page instead of the file (a download page, a sign-in page).
fn web_page(resp: &Answer) -> bool {
    resp.headers().get("content-type").and_then(|v| v.to_str().ok()).is_some_and(|t| t.trim_start().to_ascii_lowercase().starts_with("text/html"))
}

/// How long to wait before trying an address again.
fn pause(tries: u32) -> Duration {
    if cfg!(test) {
        Duration::from_millis(20 * tries as u64)
    } else {
        Duration::from_secs(2u64.pow(tries.min(5)))
    }
}

/// Downloads `arch`'s image of `rel` into `root/<version>/`, carrying on from
/// anything already there. Returns the first file of the image.
pub fn download(src: &Source, rel: &Release, arch: &str, root: &Path, cancel: &AtomicBool, emit: &mut dyn FnMut(Event)) -> Result<PathBuf, Failure> {
    let img = rel.image(arch).ok_or_else(|| Failure::new(FailCode::Download, format!("This release has no image for {arch} computers.")))?;
    let dir = root.join(&rel.version);
    let local_err = |e: std::io::Error| Failure::new(FailCode::Io, format!("{} can’t be written to", dir.display())).detail(e.to_string());
    fs::create_dir_all(&dir).map_err(local_err)?;
    // An older version's unfinished download makes way for this one.
    for p in pending(root) {
        if p.version != rel.version {
            delete(root, &p.version);
        }
    }
    fs::write(dir.join(STATE), serde_json::to_vec(&StateFile { version: rel.version.clone(), arch: arch.into() }).unwrap()).map_err(local_err)?;
    // The signed list and this image's description, beside the image.
    let json_name = format!("zirah_{}_{arch}.json", rel.version);
    let json = &rel.jsons.iter().find(|(n, _)| *n == json_name).expect("listed").1;
    for (name, data) in [("SHA256SUMS", &rel.list), ("SHA256SUMS.gpg", &rel.gpg), ("SHA256SUMS.mldsa", &rel.mldsa), (json_name.as_str(), json)] {
        fs::write(dir.join(name), data).map_err(local_err)?;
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
    // Once GitHub has failed one file, the others don't wait for it.
    let mut github_down = false;
    let mut told: Option<Place> = None;
    emit(Event::Stage { stage: Stage::Downloading });
    for (i, e) in files.iter().enumerate() {
        let path = dir.join(&e.name);
        let part = dir.join(format!("{}.part", e.name));
        if fs::metadata(&path).map(|m| m.len() == e.size).unwrap_or(false) {
            continue; // finished before; its SHA-256 is checked below with the rest
        }
        let addrs = addresses(src, rel, img, e);
        if addrs.is_empty() {
            return Err(Failure::new(FailCode::Download, format!("{} can’t be downloaded: no address is known for it.", e.name)));
        }
        let mut a = if github_down { addrs.iter().position(|x| x.place.why != Why::Release).unwrap_or(0) } else { 0 };
        // Where the last redirect led: the next piece asks there directly.
        let mut landed: Option<String> = None;
        let mut tries = 0;
        loop {
            if told.as_ref() != Some(&addrs[a].place) {
                told = Some(addrs[a].place.clone());
                emit(Event::Source(addrs[a].place.clone()));
            }
            // Opened for writing, not appending: on Windows an append-only
            // handle can't be cut back with set_len ("Access is denied").
            let mut f = OpenOptions::new().create(true).write(true).truncate(false).open(&part).map_err(local_err)?;
            let mut at = f.seek(SeekFrom::End(0)).map_err(local_err)?;
            if at > e.size {
                f.set_len(0).map_err(local_err)?;
                f.seek(SeekFrom::Start(0)).map_err(local_err)?;
                at = 0;
            }
            if at == e.size {
                break;
            }
            if cancel.load(Ordering::SeqCst) {
                return Err(stopped());
            }
            let mut end = (at + PIECE).min(e.size) - 1;
            let url = landed.clone().unwrap_or_else(|| addrs[a].url.clone());
            let from_landed = landed.is_some();
            let result = (|| -> Result<(), Missed> {
                let (resp, answered) = get(&agent, &url, Some((at, end)), Some(PIECE_TIME))?;
                let status = resp.status().as_u16();
                let fail = |why: String| Missed::from(net(&e.name, why));
                match status {
                    206 => {
                        if web_page(&resp) {
                            return Err(fail("the server sent a web page, not the file".into()));
                        }
                        if let Some(first) = range_start(&resp).filter(|&s| s != at) {
                            return Err(fail(format!("the server sent the file from byte {first}, not {at}")));
                        }
                    }
                    // A server that doesn't do ranges sends the whole file: it's
                    // taken from the start, all of it. (Checked first, so a web
                    // page in its place doesn't cost what's there.)
                    200 => {
                        if web_page(&resp) || header_u64(&resp, "content-length").is_some_and(|l| l != e.size) {
                            return Err(fail("the server sent a web page, not the file".into()));
                        }
                        f.set_len(0).map_err(local_err)?;
                        f.seek(SeekFrom::Start(0)).map_err(local_err)?;
                        done = done.saturating_sub(at);
                        at = 0;
                        end = e.size - 1;
                    }
                    404 | 410 => return Err(Missed { failure: net(&e.name, format!("the server answered {status}: it hasn’t got the file")), gone: true }),
                    _ => return Err(fail(format!("the server answered {status}"))),
                }
                landed = Some(answered);
                let mut body = resp.into_body().into_reader();
                let mut buf = vec![0u8; 256 << 10];
                let mut got = 0u64;
                let want = end + 1 - at;
                while got < want {
                    if cancel.load(Ordering::SeqCst) {
                        return Err(stopped().into());
                    }
                    let n = body.read(&mut buf).map_err(|err| net(&e.name, err))?;
                    if n == 0 {
                        break;
                    }
                    let n = (n as u64).min(want - got) as usize;
                    f.write_all(&buf[..n]).map_err(local_err)?;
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
                    return Err(fail("the connection ended early".into()));
                }
                Ok(())
            })();
            match result {
                Ok(()) => tries = 0,
                Err(m) if m.failure.code == FailCode::Cancelled || m.failure.code == FailCode::Io => return Err(m.failure),
                Err(m) => {
                    // What arrived stays; the next try carries on after it.
                    done = files[..i].iter().map(|x| x.size).sum::<u64>() + fs::metadata(&part).map(|m| m.len()).unwrap_or(0);
                    landed = None;
                    // A mirror's address that worked before may have moved on:
                    // asked afresh at once, through the address it came from.
                    if from_landed && !m.gone {
                        continue;
                    }
                    tries += 1;
                    if a + 1 < addrs.len() && (m.gone || tries >= TRIES_EACH) {
                        github_down |= addrs[a].place.why == Why::Release;
                        a += 1;
                        tries = 0;
                        continue;
                    }
                    if tries >= TRIES {
                        return Err(m.failure);
                    }
                    let until = Instant::now() + pause(tries);
                    while Instant::now() < until {
                        if cancel.load(Ordering::SeqCst) {
                            return Err(stopped());
                        }
                        std::thread::sleep(Duration::from_millis(10).min(pause(tries)));
                    }
                }
            }
        }
        emit(Event::Progress { done: done.min(total), total, rate: fresh as f64 / start.elapsed().as_secs_f64().max(0.001), part: i + 1, parts: files.len() });
        // Checked before it gets its real name.
        if sha256_of(&part).map_err(local_err)? != e.sha256 {
            fs::remove_file(&part).ok();
            return Err(Failure::new(FailCode::PartDamaged, format!("{} arrived damaged", e.name))
                .detail("Its SHA-256 isn’t the one Zirah signed, so it was deleted. Try again; it’s downloaded afresh."));
        }
        fs::rename(&part, &path).map_err(local_err)?;
    }

    // Files finished in an earlier run are checked too.
    emit(Event::Stage { stage: Stage::Checking });
    for e in &files {
        let path = dir.join(&e.name);
        if sha256_of(&path).map_err(local_err)? != e.sha256 {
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
        let files = img.files();
        let total: u64 = files.iter().map(|e| e.size).sum();
        let done: u64 = files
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

/// For tests: tiny HTTP servers laid out like GitHub's releases and like
/// SourceForge's files.
#[cfg(test)]
pub(crate) mod test_server {
    use std::collections::HashMap;
    use std::io::{BufRead, BufReader, Write};
    use std::net::TcpListener;
    use std::sync::atomic::{AtomicBool, Ordering};
    use std::sync::{Arc, Mutex};

    pub struct Server {
        pub base: String,
        /// Whether an answer was cut off.
        pub cut: Arc<AtomicBool>,
        /// The paths asked for, in order, and where each asked to start (Range).
        pub hits: Arc<Mutex<Vec<(String, Option<usize>)>>>,
        /// How many answers were parts of a file (206).
        pub ranged: Arc<Mutex<usize>>,
    }

    impl Server {
        /// Where the first request for a path holding `name` asked to start.
        pub fn first_range(&self, name: &str) -> Option<usize> {
            self.hits.lock().unwrap().iter().find(|(p, _)| p.contains(name)).and_then(|(_, r)| *r)
        }
    }

    pub struct Request {
        /// Without its query
        pub path: String,
    }

    pub enum Reply {
        NotFound,
        Status(u16),
        Redirect(String),
        /// The file: ranges answered with 206 (when `ranges`), cut off after
        /// `cut_after` bytes of the answer (when it's longer).
        File { data: Arc<Vec<u8>>, ranges: bool, cut_after: Option<usize> },
    }

    /// A server answering each request with `handler`'s reply. `prefix` is
    /// the part of `base` after the address.
    pub fn serve(prefix: &str, handler: impl Fn(&Request) -> Reply + Send + 'static) -> Server {
        let l = TcpListener::bind("127.0.0.1:0").unwrap();
        let base = format!("http://{}{prefix}", l.local_addr().unwrap());
        let cut = Arc::new(AtomicBool::new(false));
        let hits = Arc::new(Mutex::new(vec![]));
        let ranged = Arc::new(Mutex::new(0));
        let (was_cut, seen, parted) = (cut.clone(), hits.clone(), ranged.clone());
        std::thread::spawn(move || {
            for s in l.incoming().flatten() {
                let mut r = BufReader::new(s.try_clone().unwrap());
                let mut line = String::new();
                if r.read_line(&mut line).is_err() {
                    continue;
                }
                let full = line.split_whitespace().nth(1).unwrap_or("/").to_string();
                let path = full.split('?').next().unwrap_or("/").to_string();
                let mut range = None;
                loop {
                    let mut h = String::new();
                    if r.read_line(&mut h).unwrap_or(0) == 0 || h == "\r\n" {
                        break;
                    }
                    if let Some(v) = h.to_ascii_lowercase().strip_prefix("range: bytes=") {
                        let (a, b) = v.trim().split_once('-').unwrap();
                        range = Some((a.parse::<usize>().unwrap(), b.parse::<usize>().ok()));
                    }
                }
                seen.lock().unwrap().push((path.clone(), range.map(|(a, _)| a)));
                let mut s = s;
                match handler(&Request { path }) {
                    Reply::NotFound => {
                        let _ = write!(s, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                    }
                    Reply::Status(code) => {
                        let _ = write!(s, "HTTP/1.1 {code} Oops\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                    }
                    Reply::Redirect(loc) => {
                        let _ = write!(s, "HTTP/1.1 302 Found\r\nLocation: {loc}\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                    }
                    Reply::File { data, ranges, cut_after } => {
                        let (head, body) = match range.filter(|_| ranges) {
                            Some((a, b)) => {
                                let b = b.unwrap_or(data.len() - 1).min(data.len() - 1);
                                *parted.lock().unwrap() += 1;
                                (format!("206 Partial Content\r\nContent-Range: bytes {a}-{b}/{}", data.len()), &data[a..=b])
                            }
                            None => ("200 OK".to_string(), &data[..]),
                        };
                        let _ = write!(s, "HTTP/1.1 {head}\r\nContent-Type: application/octet-stream\r\nContent-Length: {}\r\nConnection: close\r\n\r\n", body.len());
                        let send = match cut_after.filter(|&c| body.len() > c) {
                            Some(c) => {
                                was_cut.store(true, Ordering::SeqCst);
                                c
                            }
                            None => body.len(),
                        };
                        let _ = s.write_all(&body[..send]);
                    }
                }
            }
        });
        Server { base, cut, hits, ranged }
    }

    /// GitHub's addresses for one release: `<base>/latest/download/X`
    /// redirects to `<base>/download/<tag>/X`. `files`: name → bytes, under
    /// tag `tag` (none: nothing published). `drop_after`: the first answer
    /// with a body longer than this is cut off there (to test carrying on).
    /// `ranges`: false answers every request with the whole file.
    pub fn start(tag: &str, files: HashMap<String, Vec<u8>>, drop_after: Option<usize>, ranges: bool) -> Server {
        let dropped = AtomicBool::new(false);
        github(tag, files, move |_, len| drop_after.filter(|&d| len > d && !dropped.swap(true, Ordering::SeqCst)), ranges)
    }

    /// As [`start`], with `cut(name, length)` saying where each answer is cut off.
    pub fn github(tag: &str, files: HashMap<String, Vec<u8>>, cut: impl Fn(&str, usize) -> Option<usize> + Send + 'static, ranges: bool) -> Server {
        let tag = tag.to_string();
        let files: HashMap<String, Arc<Vec<u8>>> = files.into_iter().map(|(k, v)| (k, Arc::new(v))).collect();
        serve("/owner/repo/releases", move |r| {
            let name = r.path.rsplit('/').next().unwrap_or("").to_string();
            if r.path.contains("/latest/download/") {
                return if files.is_empty() { Reply::NotFound } else { Reply::Redirect(format!("/owner/repo/releases/download/{tag}/{name}")) };
            }
            match files.get(&name).filter(|_| r.path.contains(&format!("/download/{tag}/"))) {
                None => Reply::NotFound,
                Some(data) => Reply::File { data: data.clone(), ranges, cut_after: cut(&name, data.len()) },
            }
        })
    }

    /// SourceForge's addresses: `<base>/latest/X` and `<base>/v<version>/X`
    /// hand over to a mirror (a redirect with a query, as SourceForge's do),
    /// which serves them. `latest`: the signed list's three files.
    pub fn mirror(version: &str, latest: HashMap<String, Vec<u8>>, files: HashMap<String, Vec<u8>>, ranges: bool) -> Server {
        let version = version.to_string();
        let latest: HashMap<String, Arc<Vec<u8>>> = latest.into_iter().map(|(k, v)| (k, Arc::new(v))).collect();
        let files: HashMap<String, Arc<Vec<u8>>> = files.into_iter().map(|(k, v)| (k, Arc::new(v))).collect();
        serve("/project/zirah", move |r| {
            let name = r.path.rsplit('/').next().unwrap_or("").to_string();
            if let Some(rest) = r.path.strip_prefix("/project/zirah/") {
                return Reply::Redirect(format!("/a-mirror/zirah/{rest}?viasf=1"));
            }
            let found = if r.path.starts_with("/a-mirror/zirah/latest/") {
                latest.get(&name)
            } else if r.path.starts_with(&format!("/a-mirror/zirah/v{version}/")) {
                files.get(&name)
            } else {
                None
            };
            match found {
                Some(data) => Reply::File { data: data.clone(), ranges, cut_after: None },
                None => Reply::NotFound,
            }
        })
    }

    /// An address where nothing answers: a port just closed.
    pub fn nobody(prefix: &str) -> String {
        let l = TcpListener::bind("127.0.0.1:0").unwrap();
        let base = format!("http://{}{prefix}", l.local_addr().unwrap());
        drop(l);
        base
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn follows_only_to_https() {
        let sf = "https://downloads.sourceforge.net/project/zirah/v0.9.12/zirah_0.9.12_x86-64.iso";
        assert_eq!(follow(sf, "https://netix.dl.sourceforge.net/project/zirah/v0.9.12/zirah_0.9.12_x86-64.iso?viasf=1").as_deref(), Some("https://netix.dl.sourceforge.net/project/zirah/v0.9.12/zirah_0.9.12_x86-64.iso?viasf=1"));
        assert_eq!(follow(sf, "/project/zirah/x.iso?use_mirror=a").as_deref(), Some("https://downloads.sourceforge.net/project/zirah/x.iso?use_mirror=a"));
        assert_eq!(follow(sf, "//m.example/x.iso").as_deref(), Some("https://m.example/x.iso"));
        assert_eq!(follow(sf, "x.iso?b=1").as_deref(), Some("https://downloads.sourceforge.net/project/zirah/v0.9.12/x.iso?b=1"));
        assert_eq!(follow("https://h.example", "x").as_deref(), Some("https://h.example/x"));
        // Never to plain http, even on the same site.
        assert_eq!(follow(sf, "http://netix.dl.sourceforge.net/x.iso"), None);
        assert_eq!(follow(sf, "ftp://x/y"), None);
        assert_eq!(follow(sf, ""), None);
        assert_eq!(follow(sf, "https://a b/"), None);
        // Tests: this computer to itself only.
        assert_eq!(follow("http://127.0.0.1:9/a/b", "/c").as_deref(), Some("http://127.0.0.1:9/c"));
        assert_eq!(follow("http://127.0.0.1:9/a/b", "http://example.com/c"), None);
        assert_eq!(follow(sf, "http://127.0.0.1:9/c"), None);
    }

    #[test]
    fn names_the_sites() {
        assert_eq!(site_name("https://downloads.sourceforge.net/project/zirah"), "SourceForge");
        assert_eq!(site_name("https://netix.dl.sourceforge.net/x"), "SourceForge");
        assert_eq!(site_name("https://github.com/shafqatu/Zirah/releases"), "GitHub");
        assert_eq!(site_name("https://release-assets.githubusercontent.com/x"), "GitHub");
        assert_eq!(site_name("https://downloads.zirah.org/v1/x.iso"), "downloads.zirah.org");
        assert_eq!(site_name("https://notsourceforge.net/x"), "notsourceforge.net");
        assert_eq!(Place::at(MIRROR, Why::Fallback).words, "From SourceForge, as GitHub didn’t answer");
        assert_eq!(Place::at(MIRROR, Why::Listed).words, "From SourceForge, where Zirah keeps this file");
    }

    fn release(images: Vec<ImageList>, from: Place) -> Release {
        Release {
            version: "0.9.12".into(),
            name: "Zirah 0.9.12".into(),
            stage: None,
            tag: "v0.9.12".into(),
            built: 0,
            images,
            from,
            sources: BTreeMap::new(),
            list: vec![],
            gpg: vec![],
            mldsa: vec![],
            jsons: vec![],
        }
    }

    fn image(arch: &str, urls: &[&str]) -> ImageList {
        let e = |name: String| signed::Entry { name, size: 1, sha256: "ab".repeat(32) };
        let stem = format!("zirah_0.9.12_{arch}");
        ImageList {
            version: "0.9.12".into(),
            arch: arch.into(),
            built: 0,
            raw: Some(e(format!("{stem}.raw"))),
            zst: Some(e(format!("{stem}.raw.zst"))),
            parts: vec![],
            iso: Some(signed::IsoEntry { name: format!("{stem}.iso"), size: 1, sha256: "ab".repeat(32), urls: urls.iter().map(|u| u.to_string()).collect() }),
            name: None,
            stage: None,
        }
    }

    #[test]
    fn tries_addresses_in_order() {
        let src = Source { base: "https://github.com/shafqatu/Zirah/releases".into(), mirror: Some(MIRROR.into()) };
        let sf_iso = format!("{MIRROR}/v0.9.12/zirah_0.9.12_x86-64.iso");
        let urls = |v: Vec<Address>| v.into_iter().map(|a| (a.url, a.place.why)).collect::<Vec<_>>();
        // arm64's .iso is in the release: GitHub first, then the mirror.
        let arm = image("arm64", &[]);
        let x86 = image("x86-64", &[&sf_iso, "https://downloads.zirah.org/v0.9.12/zirah_0.9.12_x86-64.iso"]);
        let rel = release(vec![arm.clone(), x86.clone()], Place::github());
        let iso = arm.files().remove(0);
        assert_eq!(iso.name, "zirah_0.9.12_arm64.iso");
        assert_eq!(
            urls(addresses(&src, &rel, &arm, &iso)),
            [
                ("https://github.com/shafqatu/Zirah/releases/download/v0.9.12/zirah_0.9.12_arm64.iso".to_string(), Why::Release),
                (format!("{MIRROR}/v0.9.12/zirah_0.9.12_arm64.iso"), Why::Fallback)
            ]
        );
        // x86-64's .iso isn't on GitHub: its own addresses, in order; the
        // mirror already is one of them.
        let iso = x86.files().remove(0);
        assert_eq!(
            urls(addresses(&src, &rel, &x86, &iso)),
            [(sf_iso.clone(), Why::Listed), ("https://downloads.zirah.org/v0.9.12/zirah_0.9.12_x86-64.iso".to_string(), Why::Listed)]
        );
        let elsewhere = image("x86-64", &["https://downloads.zirah.org/v0.9.12/zirah_0.9.12_x86-64.iso"]);
        assert_eq!(
            urls(addresses(&src, &rel, &elsewhere, &iso)),
            [("https://downloads.zirah.org/v0.9.12/zirah_0.9.12_x86-64.iso".to_string(), Why::Listed), (sf_iso.clone(), Why::Listed)]
        );
        // The signed list came from the mirror: everything from there.
        let rel = release(vec![arm.clone()], Place::at(MIRROR, Why::Fallback));
        let iso = arm.files().remove(0);
        assert_eq!(urls(addresses(&src, &rel, &arm, &iso)), [(format!("{MIRROR}/v0.9.12/zirah_0.9.12_arm64.iso"), Why::Fallback)]);
        // No mirror: GitHub only.
        let lone = Source { mirror: None, ..src.clone() };
        let rel = release(vec![arm.clone()], Place::github());
        assert_eq!(addresses(&lone, &rel, &arm, &iso).len(), 1);
        // An older description, without an .iso: the .zst from GitHub, then the mirror.
        let mut old = arm.clone();
        old.iso = None;
        let zst = old.files().remove(0);
        assert_eq!(zst.name, "zirah_0.9.12_arm64.raw.zst");
        assert_eq!(addresses(&src, &rel, &old, &zst)[0].place, Place::github());
    }
}
