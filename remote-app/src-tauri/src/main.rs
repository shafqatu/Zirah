// Zirah Remote: the window (ui/) and its commands. The line itself (QUIC
// sealed with TLS 1.3 and X25519MLKEM768, the knock, pairing, the picture)
// is src/remote/line, the same crate the Zirah's door is built from; its
// app.rs is what this file drives. src/remote/CONTRACT.md has the design.
#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod clip;
mod signed;
mod store;
mod update;
mod words;

use line::app::{Event, Input, Session};
use line::discover;
use line::keys::{hex, Identity};
use serde::{Deserialize, Serialize};
use serde_json::json;
use std::net::{IpAddr, Ipv4Addr, Ipv6Addr, SocketAddr};
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, Mutex as StdMutex};
use std::time::{Duration, Instant, SystemTime};
use store::{Saved, Settings, Store};
use tauri::ipc::{Channel, InvokeResponseBody};
use tauri::{AppHandle, Manager, State};
use tokio::sync::{mpsc, Mutex, Notify};
use words::Failure;

const THEMES: &[&str] = &["Frosted", "Glass", "Gel", "Unix Classic", "Gray Classic", "Mono"];

/// What reaches the page on a connection's channel: one kind byte, then
///   FRAME  u32 frame number, u8 key, then the frame as the line gives it
///          (u16 count, that many u16 x, y, w, h that changed, then H.264, Annex B)
///   TILES  the tiles message (u32 after, u16 count, each u16 x, y, w, h, u32 length, PNG)
///   JSON   UTF-8 JSON {"type": …}: signIn, waiting, go, screen, stats, clipboard, ended;
///          and coming back after a drop: away, trying, back, backRefused
/// All of it as raw bytes (InvokeResponseBody::Raw), in order: Tauri numbers
/// a channel's messages and the page's Channel hands them on in that order.
mod to_page {
    pub const FRAME: u8 = 1;
    pub const TILES: u8 = 2;
    pub const JSON: u8 = 16;
}

struct App {
    store: Store,
    identity: StdMutex<Option<Arc<Identity>>>,
    /// Between pair_start and pair_wait: the pairing connection
    pairing: Mutex<Option<Session>>,
    /// The Zirah this window is connected to (one at a time)
    live: Mutex<Option<Live>>,
    generation: AtomicU64,
}

struct Live {
    generation: u64,
    session: Arc<Session>,
    events: Channel<InvokeResponseBody>,
    /// The line's input, once it runs (after the first password)
    input: Option<mpsc::Sender<Input>>,
    can_use: bool,
    /// The saved Zirah's id (for coming back)
    zirah: String,
    /// The one-time key for coming back after a drop, once the Zirah gave one
    back: Option<BackKey>,
    /// The line dropped: coming back with the key (come_back), until then
    away: Option<SystemTime>,
    /// Try now (the page's button), or this computer woke up
    wake: Arc<Notify>,
}

/// The Zirah's one-time key for coming back after a drop (CONTRACT.md
/// "Coming back"): in memory only, wiped when it goes
struct BackKey {
    /// (wiped when it goes)
    key: line::wipe::Secret,
    /// How long the Zirah keeps the session once the line drops
    seconds: u32,
}

/// Why a line ended that the app may come back from: dropped, not ended by anyone
fn dropped(why: &str) -> bool {
    why.starts_with("lost") || why == "app-gone"
}

impl App {
    fn identity(&self) -> Result<Arc<Identity>, Failure> {
        let mut slot = self.identity.lock().unwrap();
        if let Some(id) = slot.as_ref() {
            return Ok(id.clone());
        }
        let id = Arc::new(self.store.identity().map_err(|e| Failure::new("keys", "This computer’s keys aren’t there", e))?);
        *slot = Some(id.clone());
        Ok(id)
    }
}

fn computer() -> &'static str {
    if cfg!(windows) {
        "Windows"
    } else if cfg!(target_os = "macos") {
        "macOS"
    } else {
        "Linux"
    }
}

/// What the Zirah is told this computer runs
fn system() -> &'static str {
    if cfg!(windows) {
        "windows"
    } else if cfg!(target_os = "macos") {
        "macos"
    } else {
        "linux"
    }
}

/// This computer's name, as the Zirah shows it ("Pair with Alex's MacBook?")
fn my_name() -> String {
    let mut name = String::new();
    #[cfg(target_os = "macos")]
    if let Ok(o) = std::process::Command::new("/usr/sbin/scutil").args(["--get", "ComputerName"]).output() {
        name = String::from_utf8_lossy(&o.stdout).trim().to_string();
    }
    #[cfg(windows)]
    {
        name = std::env::var("COMPUTERNAME").unwrap_or_default();
    }
    #[cfg(all(unix, not(target_os = "macos")))]
    {
        name = std::fs::read_to_string("/etc/hostname").unwrap_or_default().trim().to_string();
    }
    let name: String = name.chars().filter(|c| !c.is_control()).take(40).collect();
    if name.trim().is_empty() {
        "This computer".into()
    } else {
        name.trim().to_string()
    }
}

/// ZIRAH_THEME, the look chosen in this window, the Zirah desktop's own look
/// when running on Zirah (~/.config/zirah/shell.json), else Frosted
fn theme(store: &Store) -> String {
    if let Ok(t) = std::env::var("ZIRAH_THEME") {
        if THEMES.contains(&t.as_str()) {
            return t;
        }
    }
    let chosen = store.settings().theme;
    if THEMES.contains(&chosen.as_str()) {
        return chosen;
    }
    let config = std::env::var_os("XDG_CONFIG_HOME")
        .map(std::path::PathBuf::from)
        .or_else(|| std::env::var_os("HOME").map(|h| std::path::PathBuf::from(h).join(".config")));
    if let Some(dir) = config {
        if let Ok(text) = std::fs::read_to_string(dir.join("zirah/shell.json")) {
            if let Ok(v) = serde_json::from_str::<serde_json::Value>(&text) {
                if let Some(t) = v.get("theme").and_then(|t| t.as_str()).filter(|t| THEMES.contains(t)) {
                    return t.to_string();
                }
            }
        }
    }
    "Frosted".into()
}

// ---------------------------------------------------------------- addresses

/// "host", "host:port", "192.168.1.20", "[fe80::1%en0]:4741": where to try, IPv4 first
async fn resolve(text: &str) -> Result<Vec<SocketAddr>, Failure> {
    let t = text.trim().trim_start_matches("zirah-remote://").trim_end_matches('/');
    if t.is_empty() {
        return Err(Failure::new("address", "Type the Zirah’s address", "Its name or IP address, as Control Panel › Sharing on the Zirah shows it."));
    }
    if let Ok(a) = t.parse::<SocketAddr>() {
        return Ok(vec![a]);
    }
    if let Ok(ip) = t.trim_start_matches('[').trim_end_matches(']').parse::<IpAddr>() {
        return Ok(vec![SocketAddr::new(ip, line::PORT)]);
    }
    let (host, port) = match t.rsplit_once(':') {
        Some((h, p)) if !h.contains(':') => {
            let port = p.parse::<u16>().ok().filter(|p| *p > 0).ok_or_else(|| {
                Failure::new("address", "That port isn’t a number", format!("After the colon comes the port, {} unless the Zirah says another.", line::PORT))
            })?;
            (h.to_string(), port)
        }
        _ => (t.to_string(), line::PORT),
    };
    let found = tokio::time::timeout(Duration::from_secs(6), tokio::net::lookup_host((host.as_str(), port)))
        .await
        .map_err(|_| Failure::new("address", "That name didn’t resolve in time", host.clone()))?
        .map_err(|e| Failure::new("address", format!("No computer is called “{host}”"), e.to_string()))?;
    let mut all: Vec<SocketAddr> = found.collect();
    all.sort_by_key(|a| !a.is_ipv4());
    all.dedup();
    if all.is_empty() {
        return Err(Failure::new("address", format!("No computer is called “{host}”"), String::new()));
    }
    Ok(all)
}

/// mDNS answers' addresses as places to try: IPv4 first, link-local IPv6 last
fn places(found: &discover::Found) -> Vec<SocketAddr> {
    let mut v: Vec<SocketAddr> = found.addresses.iter().filter_map(|a| a.parse::<IpAddr>().ok()).map(|ip| SocketAddr::new(ip, found.port)).collect();
    v.sort_by_key(|a| match a.ip() {
        IpAddr::V4(_) => 0,
        IpAddr::V6(v6) if (v6.segments()[0] & 0xffc0) == 0xfe80 => 2,
        IpAddr::V6(_) => 1,
    });
    v
}

// ---------------------------------------------------------------- commands

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct AppInfo {
    version: String,
    computer: &'static str,
    theme: String,
    /// This computer's name, as the Zirah shows it
    name: String,
    /// This computer's key print (4 groups of 4), as the Zirah's Sharing page lists it
    print: String,
    /// The line's version (both ends must have the same)
    protocol: u32,
    /// libcrypto built into the app ("OpenSSL 3.5.5 27 Jan 2026")
    crypto: String,
    /// ZIRAH_REMOTE_MOCK: the page uses its stand-in (ui/mock.js) with these
    /// options, to look at every page without a Zirah
    mock: Option<String>,
}

#[tauri::command]
fn app_info(app: AppHandle, st: State<'_, App>) -> AppInfo {
    let print = st.identity().map(|i| i.print()).unwrap_or_default();
    AppInfo {
        version: app.package_info().version.to_string(),
        computer: computer(),
        theme: theme(&st.store),
        name: my_name(),
        print,
        protocol: line::PROTOCOL,
        crypto: line::ossl::version().0,
        mock: std::env::var("ZIRAH_REMOTE_MOCK").ok(),
    }
}

/// A newer Zirah Remote for this computer, signed by Zirah (update.rs): GitHub
/// is asked at most once a day, unless `again`. None: up to date.
#[tauri::command]
async fn update_check(app: AppHandle, st: State<'_, App>, again: bool) -> Result<Option<update::Offer>, Failure> {
    let mine = app.package_info().version.to_string();
    let seen = st.store.update_seen();
    let now = store::now();
    if !again && seen.by == mine && now >= seen.checked && now - seen.checked < 20 * 3600 {
        return Ok(seen.offer.filter(|o| update::newer(&o.version, &mine)));
    }
    let asked = mine.clone();
    let found = tauri::async_runtime::spawn_blocking(move || update::check(&update::Source::github(), &asked, &update::Here::now()))
        .await
        .map_err(|e| Failure::new("update", "Newer versions couldn’t be asked for", e.to_string()))?
        .map_err(|e| Failure::new("update", "Newer versions couldn’t be asked for", e))?;
    let _ = st.store.save_update_seen(&store::UpdateSeen { checked: now, by: mine, offer: found.clone() });
    Ok(found)
}

/// Downloads this computer's file of the newer version, checks both of
/// Zirah's signatures and its SHA-256, and puts it to use (update.rs). After
/// Replace the new app starts and this one quits; after Installer this one
/// quits so the installer can replace it.
#[tauri::command]
async fn update_install(app: AppHandle, st: State<'_, App>) -> Result<update::Done, Failure> {
    if st.live.lock().await.is_some() || st.pairing.lock().await.is_some() {
        return Err(Failure::new("update-busy", "Disconnect first", "Zirah Remote updates itself while it isn’t connected to a Zirah."));
    }
    // one at a time (a second press waits for nothing: it's refused)
    static UPDATING: std::sync::atomic::AtomicBool = std::sync::atomic::AtomicBool::new(false);
    if UPDATING.swap(true, std::sync::atomic::Ordering::SeqCst) {
        return Err(Failure::new("update-busy", "It’s being updated already", ""));
    }
    struct Done(());
    impl Drop for Done {
        fn drop(&mut self) {
            UPDATING.store(false, std::sync::atomic::Ordering::SeqCst);
        }
    }
    let _done = Done(());
    let mine = app.package_info().version.to_string();
    let work = st.store.update_folder();
    let (done, again) = tauri::async_runtime::spawn_blocking(move || {
        let r = update::install(&update::Source::github(), &mine, &update::Here::now(), &work);
        // What's left of the download (an Open's file went to Downloads),
        // but not the installer that runs from it now
        if !matches!(&r, Ok((d, _)) if d.way == update::Way::Installer) {
            let _ = std::fs::remove_dir_all(&work);
        }
        r
    })
    .await
    .map_err(|e| Failure::new("update", "The update wasn’t installed", e.to_string()))?
    .map_err(|e| Failure::new("update", "The update wasn’t installed", e))?;
    if done.way != update::Way::Open {
        let app = app.clone();
        tauri::async_runtime::spawn(async move {
            // the page shows what happens first
            tokio::time::sleep(Duration::from_millis(1500)).await;
            if let Some(mut c) = again {
                let _ = c.spawn();
            }
            app.exit(0);
        });
    }
    Ok(done)
}

#[tauri::command]
fn set_theme(st: State<'_, App>, theme: String) -> Result<(), Failure> {
    if !THEMES.contains(&theme.as_str()) {
        return Ok(());
    }
    st.store.save_settings(&Settings { theme }).map_err(|e| Failure::new("settings", "The look couldn’t be kept", e))
}

#[tauri::command]
fn list_zirahs(st: State<'_, App>) -> Vec<serde_json::Value> {
    let mut all = st.store.zirahs();
    all.sort_by(|a, b| b.last_seen.cmp(&a.last_seen));
    all.iter().map(|s| s.view()).collect()
}

#[tauri::command]
fn forget(st: State<'_, App>, id: String) -> Result<(), Failure> {
    st.store.forget(&id).map_err(|e| Failure::new("forget", "It couldn’t be forgotten", e))
}

/// Zirahs saying so on this network (mDNS), for about 1.5 seconds
#[tauri::command]
async fn find_zirahs(st: State<'_, App>) -> Result<Vec<serde_json::Value>, Failure> {
    let found = tauri::async_runtime::spawn_blocking(|| discover::browse(Duration::from_millis(1500)))
        .await
        .map_err(|e| Failure::new("find", "Looking on this network failed", e.to_string()))?;
    let saved = st.store.zirahs();
    Ok(found
        .iter()
        .map(|f| {
            let mine = saved.iter().find(|s| s.id() == f.id);
            let first = places(f).first().map(|a| a.to_string()).unwrap_or_default();
            json!({"name": f.name, "id": f.id, "port": f.port, "address": first, "addresses": f.addresses,
                   "saved": mine.map(|s| s.id()), "savedName": mine.map(|s| s.zirah.peer.name.clone())})
        })
        .collect())
}

/// Pairing, part one: reach the Zirah while its pairing is open, SPAKE2 on
/// the six numbers, and the four words both sides show
#[tauri::command]
async fn pair_start(st: State<'_, App>, address: String, code: String) -> Result<serde_json::Value, Failure> {
    let code: String = code.chars().filter(|c| !c.is_whitespace()).collect();
    if code.len() != 6 || !code.chars().all(|c| c.is_ascii_digit()) {
        return Err(Failure::new("numbers", "Type the six numbers the Zirah shows", String::new()));
    }
    *st.pairing.lock().await = None;
    let identity = st.identity()?;
    let mut last = None;
    let mut session = None;
    for addr in resolve(&address).await? {
        match Session::open(&identity, addr, None, &my_name(), system()).await {
            Ok(s) => {
                session = Some(s);
                break;
            }
            Err(r) => {
                let stop = r != line::app::Refused::NoAnswer;
                last = Some(r);
                if stop {
                    break;
                }
            }
        }
    }
    let Some(session) = session else {
        return Err(words::refused(last.unwrap_or(line::app::Refused::NoAnswer), true));
    };
    let found = match session.pair(&code).await {
        Ok(w) => w,
        Err(e) => return Err(words::pairing(&e)),
    };
    let out = json!({"words": found, "name": session.zirah_name, "system": session.zirah_system, "look": session.zirah_look,
                     "address": session.address.to_string(), "group": session.group, "cipher": session.cipher,
                     "print": line::keys::print_of(&session.zirah_ed25519, &session.zirah_mldsa)});
    *st.pairing.lock().await = Some(session);
    Ok(out)
}

/// Pairing, part two: waits for Pair (or Don't pair) on the Zirah, then keeps its keys
#[tauri::command]
async fn pair_wait(st: State<'_, App>) -> Result<serde_json::Value, Failure> {
    let Some(session) = st.pairing.lock().await.take() else {
        return Err(Failure::new("pairing", "Pairing was stopped", String::new()));
    };
    let done = tokio::time::timeout(Duration::from_secs(60), session.pair_done()).await;
    let (relay, address, path) = (session.relay.clone(), session.address.to_string(), session.path.name());
    drop(session);
    match done {
        Err(_) => Err(words::pairing("turned-away")),
        Ok(Err(e)) => Err(words::pairing(&e)),
        Ok(Ok(zirah)) => {
            let saved = st.store.add(zirah).map_err(|e| Failure::new("save", "Paired, but it couldn’t be kept", e))?;
            // (its relay, if it has one, for when it can't be reached directly)
            st.store.seen(&saved.id(), Some(&address), "", "", relay.as_deref(), path);
            Ok(saved.view())
        }
    }
}

#[tauri::command]
async fn pair_cancel(st: State<'_, App>) -> Result<(), ()> {
    *st.pairing.lock().await = None;
    Ok(())
}

/// Reach a saved Zirah by the keys saved at pairing: where it was last, where
/// this network says it is now, or where the page says (an address it found)
#[tauri::command]
async fn connect(st: State<'_, App>, id: String, address: Option<String>, events: Channel<InvokeResponseBody>) -> Result<serde_json::Value, Failure> {
    disconnect_now(&st).await;
    let Some(saved) = st.store.zirahs().into_iter().find(|s| s.id() == id) else {
        return Err(Failure::new("forgotten", "That Zirah isn’t saved here any more", String::new()));
    };
    let identity = st.identity()?;
    let mut first: Vec<SocketAddr> = Vec::new();
    if let Some(a) = address.filter(|a| !a.trim().is_empty()) {
        if let Ok(v) = resolve(&a).await {
            first.extend(v);
        }
    }
    let session = reach(&identity, &saved, first, None).await.map_err(|n| words::not_reached(n.why, n.relay.as_deref()))?;
    if !session.paired {
        return Err(words::refused(line::app::Refused::NotPaired, false));
    }
    let through = session.path.through_relay();
    let address = session.address.to_string();
    st.store.seen(&id, (!through).then_some(address.as_str()), &session.zirah_name, &session.zirah_look, session.relay.as_deref(), session.path.name());
    let info = json!({"id": id, "name": session.zirah_name, "system": session.zirah_system, "look": session.zirah_look,
                      "address": address, "group": session.group, "cipher": session.cipher, "signature": "ML-DSA-65", "path": session.path.name(),
                      "relay": relay_of(&session),
                      "print": line::keys::print_of(&session.zirah_ed25519, &session.zirah_mldsa),
                      "key": hex(&session.zirah_ed25519[..4])});
    let generation = st.generation.fetch_add(1, Ordering::SeqCst) + 1;
    *st.live.lock().await = Some(Live { generation, session: Arc::new(session), events, input: None, can_use: false, zirah: id, back: None, away: None,
                                        wake: Arc::new(Notify::new()) });
    Ok(info)
}

/// The relay a line goes through, as the page names it ("relay.example.com"):
/// "" for a line straight to the Zirah
fn relay_of(session: &Session) -> String {
    if !session.path.through_relay() {
        return String::new();
    }
    relay_name(session.relay.as_deref().unwrap_or(""))
}

/// "relay.example.com:443" as people read it: the host alone
fn relay_name(r: &str) -> String {
    let host = match r.rsplit_once(':') {
        Some((h, p)) if p.parse::<u16>().is_ok() && (!h.contains(':') || h.starts_with('[')) => h,
        _ => r,
    };
    host.trim_start_matches('[').trim_end_matches(']').to_string()
}

/// Where a relay a Zirah names may be: not this computer, nor an address
/// that's never one computer's (unspecified, multicast, link-local)
fn may_be_a_relay(ip: IpAddr) -> bool {
    match ip {
        IpAddr::V4(v4) => !(v4.is_loopback() || v4.is_unspecified() || v4.is_multicast() || v4.is_broadcast() || v4.is_link_local()),
        IpAddr::V6(v6) => match v6.to_ipv4_mapped() {
            Some(v4) => may_be_a_relay(IpAddr::V4(v4)),
            None => !(v6.is_loopback() || v6.is_unspecified() || v6.is_multicast() || (v6.segments()[0] & 0xffc0) == 0xfe80),
        },
    }
}

/// This computer's own addresses, its interfaces' (getifaddrs)
#[cfg(unix)]
fn own_addresses() -> Vec<IpAddr> {
    let mut out = Vec::new();
    let mut list: *mut libc::ifaddrs = std::ptr::null_mut();
    // SAFETY: getifaddrs makes a list that freeifaddrs frees, read in
    // between; an entry's address may be null, and is read as the family says
    unsafe {
        if libc::getifaddrs(&mut list) != 0 {
            return out;
        }
        let mut p = list;
        while !p.is_null() {
            let a = (*p).ifa_addr;
            if !a.is_null() {
                match i32::from((*a).sa_family) {
                    libc::AF_INET => out.push(IpAddr::V4(Ipv4Addr::from(u32::from_be((*(a as *const libc::sockaddr_in)).sin_addr.s_addr)))),
                    libc::AF_INET6 => out.push(IpAddr::V6(Ipv6Addr::from((*(a as *const libc::sockaddr_in6)).sin6_addr.s6_addr))),
                    _ => {}
                }
            }
            p = (*p).ifa_next;
        }
        libc::freeifaddrs(list);
    }
    out
}

#[cfg(not(unix))]
fn own_addresses() -> Vec<IpAddr> {
    Vec::new()
}

/// Whether `ip` is this computer's own: one of its interfaces' (`own`), or
/// one it would send to from that same address (a UDP socket "connected"
/// there, which sends nothing, takes it as its own: Windows too)
fn is_own(ip: IpAddr, own: &[IpAddr]) -> bool {
    let ip = match ip {
        IpAddr::V6(v6) => v6.to_ipv4_mapped().map(IpAddr::V4).unwrap_or(ip),
        v4 => v4,
    };
    if own.contains(&ip) {
        return true;
    }
    let bind: SocketAddr = if ip.is_ipv4() { (Ipv4Addr::UNSPECIFIED, 0).into() } else { (Ipv6Addr::UNSPECIFIED, 0).into() };
    std::net::UdpSocket::bind(bind)
        .and_then(|s| {
            s.connect((ip, 9))?;
            s.local_addr()
        })
        .is_ok_and(|at| at.ip() == ip)
}

/// Why a saved Zirah wasn't reached, and the relay tried (that didn't answer either)
struct NotReached {
    why: line::app::Refused,
    relay: Option<String>,
}

/// Through a relay this long after starting on the Zirah's own addresses (at
/// once when the last line went through it: CONTRACT.md "Through a relay")
const RELAY_AFTER: Duration = Duration::from_secs(2);

/// Reach a saved Zirah: its own addresses (reach_direct), and its relay if it
/// has one, 2 s later (at once if the last line went through it, or when the
/// direct way has given up). The first handshake done is the line; else the
/// clearest answer of the two.
async fn reach(identity: &Identity, saved: &Saved, first: Vec<SocketAddr>, each: Option<Duration>) -> Result<Session, NotReached> {
    use line::app::Refused;
    let direct = reach_direct(identity, saved, first, each);
    let Some(relay) = Some(saved.relay.clone()).filter(|r| !r.is_empty()) else {
        return direct.await.map_err(|why| NotReached { why, relay: None });
    };
    let through = async {
        let mut said = Refused::NoAnswer;
        // (the app looks the relay's name up itself: the Zirah gave a name, not
        // an address; never this computer's own, nor one no relay can be at)
        let found = resolve(&relay).await.unwrap_or_default();
        let own = own_addresses();
        for a in found.into_iter().filter(|a| may_be_a_relay(a.ip()) && !is_own(a.ip(), &own)).take(2) {
            let me = my_name();
            let open = Session::open_via(identity, a, &saved.zirah.peer, &me, system());
            let r = match each {
                Some(d) => tokio::time::timeout(d, open).await.unwrap_or(Err(Refused::NoAnswer)),
                None => open.await,
            };
            match r {
                Ok(s) => return Ok(s),
                Err(Refused::NoAnswer) | Err(Refused::Failed { .. }) => {}
                Err(r) => {
                    said = r;
                    break;
                }
            }
        }
        Err(said)
    };
    let soon = if saved.last_path.starts_with("relay") { Duration::ZERO } else { RELAY_AFTER };
    tokio::pin!(direct);
    tokio::pin!(through);
    let later = tokio::time::sleep(soon);
    tokio::pin!(later);
    let (mut started, mut direct_said, mut relay_said) = (soon.is_zero(), None, None);
    loop {
        tokio::select! {
            r = &mut direct, if direct_said.is_none() => match r {
                Ok(s) => return Ok(s),
                Err(e) => {
                    direct_said = Some(e);
                    started = true;
                }
            },
            _ = &mut later, if !started => started = true,
            r = &mut through, if started && relay_said.is_none() => match r {
                Ok(s) => return Ok(s),
                Err(e) => relay_said = Some(e),
            },
        }
        if let (Some(d), Some(r)) = (&direct_said, &relay_said) {
            // A clear answer (a changed key, not paired, another version) over nothing
            return Err(match (d, r) {
                (_, r) if *r != Refused::NoAnswer => NotReached { why: r.clone(), relay: None },
                (d, _) if *d != Refused::NoAnswer => NotReached { why: d.clone(), relay: None },
                _ => NotReached { why: Refused::NoAnswer, relay: Some(relay_name(&relay)) },
            });
        }
    }
}

/// Reach a saved Zirah by the keys saved at pairing: these places first, then
/// where it was last, then where this network says it is. each: how long to
/// give one place (coming back tries again soon, so it doesn't wait long)
async fn reach_direct(identity: &Identity, saved: &Saved, mut first: Vec<SocketAddr>, each: Option<Duration>) -> Result<Session, line::app::Refused> {
    use line::app::Refused;
    let id = saved.id();
    // This network is asked at once, for if the saved places don't answer
    let mut browse = Some(tauri::async_runtime::spawn_blocking(|| discover::browse(Duration::from_millis(1500))));
    for a in saved.zirah.addresses.iter().take(3) {
        if let Ok(v) = resolve(a).await {
            first.extend(v.into_iter().take(2));
        }
    }
    let mut tried: Vec<SocketAddr> = Vec::new();
    let mut refused = None;
    for round in 0..2 {
        let places_now = if round == 0 {
            first.clone()
        } else {
            let found = match browse.take() {
                Some(b) => b.await.unwrap_or_default(),
                None => Vec::new(),
            };
            found.iter().filter(|f| f.id == id).flat_map(places).collect()
        };
        for addr in places_now {
            if tried.contains(&addr) {
                continue;
            }
            tried.push(addr);
            let me = my_name();
            let open = Session::open(identity, addr, Some(&saved.zirah.peer), &me, system());
            let r = match each {
                Some(d) => tokio::time::timeout(d, open).await.unwrap_or(Err(Refused::NoAnswer)),
                None => open.await,
            };
            match r {
                Ok(s) => return Ok(s),
                Err(Refused::NoAnswer) => refused = Some(Refused::NoAnswer),
                // A changed key, not paired, another version: said at once, not tried elsewhere
                Err(r) => return Err(r),
            }
        }
    }
    Err(refused.unwrap_or(Refused::NoAnswer))
}

/// The account's password on the Zirah, sealed; the Zirah checks it (PAM) and
/// answers on the channel (signIn, then maybe waiting, then go)
#[tauri::command]
async fn sign_in(app: AppHandle, st: State<'_, App>, mut password: String) -> Result<(), Failure> {
    let (session, running, events, generation) = {
        let live = st.live.lock().await;
        let Some(l) = live.as_ref() else {
            return Err(Failure::new("gone", "The connection is closed", "Connect again."));
        };
        (l.session.clone(), l.input.is_some(), l.events.clone(), l.generation)
    };
    let sent = session.sign_in(&password).await;
    // (the page's copy is gone with its field; this one goes now)
    unsafe { password.as_bytes_mut().fill(0) };
    drop(password);
    sent.map_err(|e| Failure::new("lost", "The line to the Zirah was lost", e))?;
    if !running {
        let (rx, tx) = session.clone().run().await;
        if let Some(l) = st.live.lock().await.as_mut().filter(|l| l.generation == generation) {
            l.input = Some(tx);
        }
        tauri::async_runtime::spawn(pump(app, rx, events, session, generation));
    }
    Ok(())
}

/// The second step's six numbers, from an authenticator app on the person's
/// phone, after the Zirah asked for them (signIn with next "code")
#[tauri::command]
async fn send_code(st: State<'_, App>, mut code: String) -> Result<(), Failure> {
    let session = {
        let live = st.live.lock().await;
        let Some(l) = live.as_ref() else {
            return Err(Failure::new("gone", "The connection is closed", "Connect again."));
        };
        l.session.clone()
    };
    let sent = session.code(&code).await;
    unsafe { code.as_bytes_mut().fill(0) };
    drop(code);
    sent.map_err(|e| if e == "six numbers" { Failure::new("numbers", "That isn’t six numbers", "Type the six numbers your phone shows.") }
                     else { Failure::new("lost", "The line to the Zirah was lost", e) })
}

fn json_msg(v: serde_json::Value) -> InvokeResponseBody {
    let mut b = vec![to_page::JSON];
    b.extend_from_slice(v.to_string().as_bytes());
    InvokeResponseBody::Raw(b)
}

/// The line's events to the page, as they come
async fn pump(app: AppHandle, mut rx: mpsc::Receiver<Event>, events: Channel<InvokeResponseBody>, session: Arc<Session>, generation: u64) {
    let st = app.state::<App>();
    let mut ended = false;
    tauri::async_runtime::spawn(watch_sleep(app.clone(), generation, session.clone()));
    while let Some(ev) = rx.recv().await {
        let msg = match ev {
            Event::Frame { number, key, data } => {
                let mut b = Vec::with_capacity(6 + data.len());
                b.push(to_page::FRAME);
                b.extend_from_slice(&number.to_be_bytes());
                b.push(key as u8);
                b.extend_from_slice(&data);
                InvokeResponseBody::Raw(b)
            }
            Event::Tiles(body) => {
                let mut b = Vec::with_capacity(1 + body.len());
                b.push(to_page::TILES);
                b.extend_from_slice(&body);
                InvokeResponseBody::Raw(b)
            }
            Event::SignIn { ok, left, why, next } => json_msg(json!({"type": "signIn", "ok": ok, "left": left, "why": why, "next": next})),
            Event::Waiting { seconds } => json_msg(json!({"type": "waiting", "seconds": seconds})),
            Event::Go { can, width, height, codec, encoder } => {
                if let Some(l) = st.live.lock().await.as_mut().filter(|l| l.generation == generation) {
                    l.can_use = can == "use";
                }
                json_msg(json!({"type": "go", "can": can, "width": width, "height": height, "codec": codec, "encoder": encoder}))
            }
            Event::Screen { width, height } => json_msg(json!({"type": "screen", "width": width, "height": height})),
            Event::Clipboard(text) => {
                // Copied on the Zirah: on this computer's clipboard too
                let n = text.chars().count();
                tauri::async_runtime::spawn_blocking(move || clip::write(&text));
                json_msg(json!({"type": "clipboard", "chars": n}))
            }
            Event::Stats(mut v) => {
                if let Some(o) = v.as_object_mut() {
                    o.insert("appRttMs".into(), json!(session.rtt().as_millis() as u64));
                }
                json_msg(json!({"type": "stats", "stats": v}))
            }
            Event::ComeBackKey { key, seconds } => {
                let kept = match st.live.lock().await.as_mut().filter(|l| l.generation == generation) {
                    Some(l) => {
                        l.back = Some(BackKey { key, seconds });
                        true
                    }
                    None => false,
                };
                // Kept: the Zirah is told, and takes only this one from now on
                // (until then the one before, if a drop comes first)
                if kept {
                    let _ = session.got_back_key().await;
                }
                json_msg(json!({"type": "comeBackKey", "seconds": seconds}))
            }
            Event::ComeBack { ok, why } => json_msg(json!({"type": if ok { "back" } else { "backRefused" }, "why": why})),
            Event::Ended { why } => {
                // The line dropped and the Zirah keeps the session: come back with its key
                if dropped(&why) {
                    let mut live = st.live.lock().await;
                    if let Some(l) = live.as_mut().filter(|l| l.generation == generation && l.back.is_some() && l.away.is_none()) {
                        let seconds = l.back.as_ref().map_or(0, |b| b.seconds);
                        let until = SystemTime::now() + Duration::from_secs(seconds as u64);
                        l.away = Some(until);
                        l.input = None;
                        l.can_use = false;
                        drop(live);
                        let _ = events.send(json_msg(json!({"type": "away", "why": why, "seconds": seconds, "until": unix_ms(until)})));
                        tauri::async_runtime::spawn(come_back(app.clone(), generation));
                        return;
                    }
                }
                ended = true;
                let (title, detail) = words::ended(&why);
                json_msg(json!({"type": "ended", "why": why, "title": title, "detail": detail}))
            }
        };
        if events.send(msg).is_err() || ended {
            break;
        }
    }
    if !ended {
        let (title, detail) = words::ended("ended");
        let _ = events.send(json_msg(json!({"type": "ended", "why": "ended", "title": title, "detail": detail})));
    }
    let mut live = st.live.lock().await;
    if live.as_ref().is_some_and(|l| l.generation == generation) {
        *live = None;
    }
}

fn unix_ms(t: SystemTime) -> u64 {
    t.duration_since(SystemTime::UNIX_EPOCH).map_or(0, |d| d.as_millis() as u64)
}

/// A clock that goes on while this computer sleeps: CLOCK_MONOTONIC on macOS,
/// CLOCK_BOOTTIME on Linux (Instant stops while asleep on both). Windows: the
/// wall clock (a jump of it looks like sleep there; the line then only comes
/// back a few seconds early, with its key)
#[cfg(unix)]
fn clock_through_sleep() -> Duration {
    #[cfg(target_os = "linux")]
    const CLOCK: libc::clockid_t = libc::CLOCK_BOOTTIME;
    #[cfg(not(target_os = "linux"))]
    const CLOCK: libc::clockid_t = libc::CLOCK_MONOTONIC;
    let mut t = libc::timespec { tv_sec: 0, tv_nsec: 0 };
    // SAFETY: t is a valid timespec to write to
    if unsafe { libc::clock_gettime(CLOCK, &mut t) } != 0 {
        return Duration::ZERO;
    }
    Duration::new(t.tv_sec as u64, t.tv_nsec as u32)
}

#[cfg(not(unix))]
fn clock_through_sleep() -> Duration {
    SystemTime::now().duration_since(SystemTime::UNIX_EPOCH).unwrap_or_default()
}

/// Whether this computer slept: the clock that goes on while asleep went
/// much further than the one that stops (Instant), since the last look
struct Sleep {
    through: Duration,
    mono: Instant,
}

impl Sleep {
    fn new() -> Self {
        Sleep { through: clock_through_sleep(), mono: Instant::now() }
    }
    /// How much longer the one went than the other since the last look
    fn slept(&mut self) -> Duration {
        let (through, mono) = (clock_through_sleep(), Instant::now());
        let w = through.saturating_sub(self.through);
        let m = mono.duration_since(self.mono);
        self.through = through;
        self.mono = mono;
        w.saturating_sub(m)
    }
}

/// While connected: if this computer slept longer than the Zirah waits for a
/// quiet line (20 s), the line is gone there, so it's let go here at once and
/// the app comes back now, not 20 s after waking
async fn watch_sleep(app: AppHandle, generation: u64, session: Arc<Session>) {
    let st = app.state::<App>();
    let mut sleep = Sleep::new();
    loop {
        tokio::time::sleep(Duration::from_secs(1)).await;
        match st.live.lock().await.as_ref() {
            Some(l) if l.generation == generation && l.away.is_none() && Arc::ptr_eq(&l.session, &session) => {}
            _ => return,
        }
        // (the Zirah reads "slept" as a dropped line and keeps the session:
        // door.rs ended_why)
        if sleep.slept() > Duration::from_secs(15) {
            session.drop_line("slept");
            return;
        }
    }
}

/// The line dropped: new connections to the same Zirah, each with the key,
/// every 1 to 5 seconds (at once after Try now or waking from sleep), until
/// the Zirah takes it, says it no longer keeps the session (then the
/// password, on that connection), or the time it keeps it is over
// (boxed: it starts pump, which starts it)
fn come_back(app: AppHandle, generation: u64) -> std::pin::Pin<Box<dyn std::future::Future<Output = ()> + Send>> {
    Box::pin(come_back_with(app, generation))
}

async fn come_back_with(app: AppHandle, generation: u64) {
    let st = app.state::<App>();
    let identity = match st.identity() {
        Ok(i) => i,
        Err(f) => {
            // (this computer's keys can't be read: nothing to come back with)
            let events = st.live.lock().await.as_ref().filter(|l| l.generation == generation).map(|l| l.events.clone());
            if let Some(events) = events {
                let _ = events.send(json_msg(json!({"type": "ended", "why": f.code, "title": f.message, "detail": f.detail})));
            }
            clear(&st, generation).await;
            return;
        }
    };
    let mut tries = 0u32;
    // (a changed key where it was: something else has that address now, so
    // the other places next; said only if it's still so when the time is over)
    let mut key_changed = false;
    loop {
        let (key, until, zirah, wake, events, last) = {
            let live = st.live.lock().await;
            match live.as_ref() {
                Some(l) if l.generation == generation => match (&l.back, l.away) {
                    // (a line through the relay was at the relay's address, not the Zirah's)
                    (Some(b), Some(until)) => {
                        let last = (!l.session.path.through_relay()).then_some(l.session.address);
                        (line::wipe::Secret(b.key.0.clone()), until, l.zirah.clone(), l.wake.clone(), l.events.clone(), last)
                    }
                    _ => return,
                },
                _ => return,
            }
        };
        let left = until.duration_since(SystemTime::now()).unwrap_or_default();
        if left.is_zero() {
            give_up(&st, generation, &events, if key_changed { "key-changed" } else { "kept-over" }).await;
            return;
        }
        if tries > 0 {
            // 1, 2, 3, then every 5 seconds; at once on Try now or after sleep
            let wait = Duration::from_secs([1, 2, 3, 5][(tries as usize - 1).min(3)]).min(left);
            let start = Instant::now();
            let mut sleep = Sleep::new();
            while start.elapsed() < wait {
                tokio::select! {
                    _ = wake.notified() => break,
                    _ = tokio::time::sleep(Duration::from_millis(250)) => {}
                }
                if sleep.slept() > Duration::from_secs(2) {
                    break;
                }
            }
        }
        tries += 1;
        let Some(saved) = st.store.zirahs().into_iter().find(|s| s.id() == zirah) else {
            give_up(&st, generation, &events, "forgotten").await;
            return;
        };
        let left = until.duration_since(SystemTime::now()).unwrap_or_default();
        let _ = events.send(json_msg(json!({"type": "trying", "tries": tries, "until": unix_ms(until), "left": left.as_secs()})));
        // (10 s a place: the hybrid handshake is large, and far, lossy lines are slow)
        let first = if key_changed { Vec::new() } else { last.into_iter().collect() };
        let r = reach(&identity, &saved, first, Some(Duration::from_secs(10))).await.map_err(|n| (n.why, n.relay));
        // (Leave pressed, or another Zirah opened, while it tried)
        if !still_away(&st, generation).await {
            if let Ok(s) = r {
                s.drop_line("bye");
            }
            return;
        }
        let session = match r {
            Ok(s) if s.paired => Arc::new(s),
            Ok(s) => {
                s.drop_line("bye");
                give_up(&st, generation, &events, "not-paired").await;
                return;
            }
            Err((line::app::Refused::NoAnswer, _)) | Err((line::app::Refused::Failed { .. }, _)) => continue,
            Err((line::app::Refused::KeyChanged, _)) => {
                // Refused here, before anything was sent: the key never leaves
                // for a Zirah that isn't the one paired
                key_changed = true;
                continue;
            }
            Err((r, relay)) => {
                let f = words::not_reached(r, relay.as_deref());
                let _ = events.send(json_msg(json!({"type": "ended", "why": f.code, "title": f.message, "detail": f.detail})));
                clear(&st, generation).await;
                return;
            }
        };
        key_changed = false;
        let sent = session.come_back(&key.0, false).await;
        drop(key);
        if sent.is_err() {
            session.drop_line("bye");
            continue;
        }
        let (mut rx, tx) = session.clone().run().await;
        // The answer, for as long as this line lives (QUIC lets a dead one go
        // within 20 s), it's still away, and the time kept isn't over. Never
        // given up on while the line lives: the Zirah may already have let it
        // in, and a connection left open would hold the session with nobody there
        let answer: Result<(bool, String), String> = loop {
            let left = until.duration_since(SystemTime::now()).unwrap_or_default();
            if left.is_zero() {
                break Err("kept-over".into());
            }
            match tokio::time::timeout(Duration::from_millis(500).min(left), rx.recv()).await {
                Ok(Some(Event::ComeBack { ok, why })) => break Ok((ok, why)),
                Ok(Some(Event::Ended { why })) => break Err(why),
                Ok(Some(_)) => {}
                Ok(None) => break Err("lost".into()),
                Err(_) => {
                    if !still_away(&st, generation).await {
                        break Err("left".into());
                    }
                }
            }
        };
        match answer {
            Ok((ok, why)) => {
                let mut live = st.live.lock().await;
                let Some(l) = live.as_mut().filter(|l| l.generation == generation && l.away.is_some()) else {
                    // Left meanwhile: in again there, so out at once (it ends there now)
                    drop(live);
                    bye(&tx).await;
                    return;
                };
                l.session = session.clone();
                l.input = Some(tx);
                l.away = None;
                // ok: the key stays until the next one comes (the Zirah takes
                // it until then). Not: the Zirah no longer keeps it
                if !ok {
                    l.back = None;
                }
                drop(live);
                // ok: in again (GO follows, with a fresh picture). Not: the
                // password, here, on this connection
                if let Some(s) = st.store.zirahs().into_iter().find(|s| s.id() == zirah) {
                    let through = session.path.through_relay();
                    let address = session.address.to_string();
                    st.store.seen(&s.id(), (!through).then_some(address.as_str()), &session.zirah_name, &session.zirah_look, session.relay.as_deref(), session.path.name());
                }
                let _ = events.send(json_msg(json!({"type": if ok { "back" } else { "backRefused" }, "why": why, "path": session.path.name(), "relay": relay_of(&session)})));
                tauri::async_runtime::spawn(pump(app.clone(), rx, events, session, generation));
                return;
            }
            Err(why) if why == "left" => {
                bye(&tx).await;
                return;
            }
            Err(why) if why == "kept-over" => {
                bye(&tx).await;
                give_up(&st, generation, &events, "kept-over").await;
                return;
            }
            // Dropped again before the answer: once more, with the same key
            Err(why) if dropped(&why) || why == "ended" => {
                session.drop_line("bye");
                continue;
            }
            // The Zirah ended it (turned off, stopped, not paired…)
            Err(why) => {
                give_up(&st, generation, &events, &why).await;
                return;
            }
        }
    }
}

/// Still waiting to come back: not left, no other Zirah opened since
async fn still_away(st: &App, generation: u64) -> bool {
    st.live.lock().await.as_ref().is_some_and(|l| l.generation == generation && l.away.is_some())
}

/// Leaves a connection that was taken in: the Zirah ends the session there now
async fn bye(tx: &tokio::sync::mpsc::Sender<Input>) {
    let _ = tx.send(Input::Bye).await;
    tokio::time::sleep(Duration::from_millis(80)).await;
}

async fn clear(st: &App, generation: u64) {
    let mut live = st.live.lock().await;
    if live.as_ref().is_some_and(|l| l.generation == generation) {
        *live = None;
    }
}

async fn give_up(st: &App, generation: u64, events: &Channel<InvokeResponseBody>, why: &str) {
    let (title, detail) = words::ended(why);
    let _ = events.send(json_msg(json!({"type": "ended", "why": why, "title": title, "detail": detail})));
    clear(st, generation).await;
}

/// Try now, while coming back
#[tauri::command]
async fn come_back_now(st: State<'_, App>) -> Result<(), ()> {
    if let Some(l) = st.live.lock().await.as_ref().filter(|l| l.away.is_some()) {
        l.wake.notify_one();
    }
    Ok(())
}

/// Keys, the pointer, buttons and the wheel, as the page saw them (already in
/// the Zirah's terms: Linux key codes, its screen's pixels)
#[derive(Deserialize)]
#[serde(tag = "t", rename_all = "lowercase")]
enum In {
    Key { code: u16, down: bool },
    Pointer { x: i32, y: i32 },
    Button { button: u8, down: bool },
    Wheel { dx: i16, dy: i16 },
    Mode { motion: bool },
    /// The page's decoder failed: the whole picture again
    Refresh,
}

#[tauri::command]
async fn input(st: State<'_, App>, events: Vec<In>) -> Result<(), ()> {
    let tx = {
        let live = st.live.lock().await;
        match live.as_ref() {
            Some(Live { input: Some(tx), can_use, .. }) => Some((tx.clone(), *can_use)),
            _ => None,
        }
    };
    let Some((tx, can_use)) = tx else { return Ok(()) };
    for e in events {
        let i = match e {
            // See only: nothing from here moves anything there (the Zirah
            // ignores it too); the picture's mode is still the viewer's choice
            In::Mode { motion } => Input::Mode { motion },
            In::Refresh => Input::Refresh,
            _ if !can_use => continue,
            In::Key { code, down } => Input::Key { code, down },
            In::Pointer { x, y } => Input::Pointer { x, y },
            In::Button { button, down } => Input::Button { button, down },
            In::Wheel { dx, dy } => Input::Wheel { dx, dy },
        };
        if tx.send(i).await.is_err() {
            break;
        }
    }
    Ok(())
}

/// This computer's clipboard to the Zirah's (when the window comes to the
/// front, and on ⌘V/Ctrl+V), if it holds text that changed
#[tauri::command]
async fn clipboard_to_zirah(st: State<'_, App>, last: Option<String>) -> Result<Option<String>, ()> {
    let tx = {
        let live = st.live.lock().await;
        match live.as_ref() {
            Some(Live { input: Some(tx), can_use: true, .. }) => Some(tx.clone()),
            _ => None,
        }
    };
    let Some(tx) = tx else { return Ok(None) };
    let text = tauri::async_runtime::spawn_blocking(clip::read).await.ok().flatten();
    match text {
        Some(t) if !t.is_empty() && t.len() <= 1 << 20 && Some(&t) != last.as_ref() => {
            let _ = tx.send(Input::Clipboard(t.clone())).await;
            Ok(Some(t))
        }
        _ => Ok(None),
    }
}

/// Returns the leave told to a Zirah that keeps the session (when it was
/// away): quitting waits for it, briefly, so nothing is kept there for nobody
async fn disconnect_now(st: &App) -> Option<tauri::async_runtime::JoinHandle<()>> {
    let live = st.live.lock().await.take();
    let mut leaving = None;
    if let Some(mut l) = live {
        if let Some(tx) = l.input.take() {
            let _ = tx.send(Input::Bye).await;
            tokio::time::sleep(Duration::from_millis(80)).await;
        }
        // Left while coming back: the Zirah is told (once, briefly), so the
        // session it keeps ends there now, not when its time is over
        if let (Some(_), Some(back)) = (l.away, l.back.take()) {
            if let (Ok(identity), Some(saved)) = (st.identity(), st.store.zirahs().into_iter().find(|s| s.id() == l.zirah)) {
                let last = (!l.session.path.through_relay()).then_some(l.session.address);
                leaving = Some(tauri::async_runtime::spawn(async move {
                    if let Ok(s) = reach(&identity, &saved, last.into_iter().collect(), Some(Duration::from_secs(3))).await {
                        if s.come_back(&back.key.0, true).await.is_ok() {
                            tokio::time::sleep(Duration::from_millis(500)).await;
                        }
                        s.drop_line("bye");
                    }
                    drop(back);
                }));
            }
        }
        drop(l.session);
    }
    leaving
}

#[tauri::command]
async fn disconnect(st: State<'_, App>) -> Result<(), ()> {
    disconnect_now(&st).await;
    Ok(())
}

fn main() {
    tauri::Builder::default()
        .setup(|app| {
            let dir = app.path().app_config_dir().map_err(|e| format!("no config folder: {e}"))?;
            app.manage(App {
                store: Store::new(dir),
                identity: StdMutex::new(None),
                pairing: Mutex::new(None),
                live: Mutex::new(None),
                generation: AtomicU64::new(0),
            });
            Ok(())
        })
        .invoke_handler(tauri::generate_handler![
            app_info,
            update_check,
            come_back_now,
            update_install,
            set_theme,
            list_zirahs,
            forget,
            find_zirahs,
            pair_start,
            pair_wait,
            pair_cancel,
            connect,
            sign_in,
            send_code,
            input,
            clipboard_to_zirah,
            disconnect
        ])
        .build(tauri::generate_context!())
        .expect("Zirah Remote couldn’t start")
        .run(|app, event| {
            // Quitting while connected: say bye, so the Zirah ends it at once
            if let tauri::RunEvent::Exit = event {
                let st = app.state::<App>();
                tauri::async_runtime::block_on(async {
                    // (and, if it was coming back, the Zirah told to stop keeping it: 4 s at most)
                    if let Ok(Some(leaving)) = tokio::time::timeout(Duration::from_millis(400), disconnect_now(&st)).await {
                        let _ = tokio::time::timeout(Duration::from_secs(4), leaving).await;
                    }
                });
            }
        });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn where_a_relay_may_be() {
        for a in ["127.0.0.1", "127.8.9.1", "0.0.0.0", "224.0.0.251", "255.255.255.255", "169.254.10.1", "::1", "::", "ff02::fb", "fe80::1", "::ffff:127.0.0.1", "::ffff:169.254.1.1"] {
            assert!(!may_be_a_relay(a.parse().unwrap()), "{a}");
        }
        for a in ["203.0.113.5", "192.168.1.20", "10.0.0.1", "2001:db8::5", "::ffff:203.0.113.5"] {
            assert!(may_be_a_relay(a.parse().unwrap()), "{a}");
        }
    }

    #[test]
    fn this_computers_own_addresses() {
        let own = own_addresses();
        #[cfg(unix)]
        assert!(own.contains(&IpAddr::V4(Ipv4Addr::LOCALHOST)), "{own:?}");
        // Each of its interfaces' (a relay a Zirah names is never one of them), by the list and without it
        for ip in &own {
            assert!(is_own(*ip, &own), "{ip}");
        }
        for ip in own.iter().filter(|ip| ip.is_ipv4()) {
            assert!(is_own(*ip, &[]), "{ip}, found by the system alone");
        }
        assert!(is_own("127.0.0.1".parse().unwrap(), &[]));
        if let Some(v4) = own.iter().find_map(|ip| match ip {
            IpAddr::V4(v4) => Some(*v4),
            _ => None,
        }) {
            assert!(is_own(IpAddr::V6(v4.to_ipv6_mapped()), &own), "{v4} written as IPv6");
        }
        // Somewhere else: not its own
        for a in ["192.0.2.1", "203.0.113.77", "2001:db8::77"] {
            assert!(!is_own(a.parse().unwrap(), &own), "{a}");
        }
    }
}
