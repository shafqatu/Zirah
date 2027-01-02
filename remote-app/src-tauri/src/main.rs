// Zirah Remote: the window (ui/) and its commands. The line itself (QUIC
// sealed with TLS 1.3 and X25519MLKEM768, the knock, pairing, the picture)
// is src/remote/line, the same crate the Zirah's door is built from; its
// app.rs is what this file drives. src/remote/CONTRACT.md has the design.
#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod back;
mod clip;
mod files;
mod keycap;
mod layout;
mod signed;
mod store;
mod update;
mod words;

use line::app::{Event, Input, Session};
use line::discover;
use line::keys::{hex, Identity};
use serde::{Deserialize, Serialize};
use serde_json::json;
use std::collections::HashMap;
use std::net::{IpAddr, Ipv4Addr, Ipv6Addr, SocketAddr};
use std::sync::atomic::{AtomicBool, AtomicU32, AtomicU64, Ordering};
use std::sync::{Arc, Mutex as StdMutex};
use std::time::{Duration, Instant, SystemTime};
use store::{Saved, Settings, Store};
use tauri::ipc::{Channel, InvokeResponseBody};
use tauri::{AppHandle, Manager, State, WebviewUrl, WebviewWindowBuilder};
use tokio::sync::{mpsc, Mutex, Notify};
use words::Failure;

const THEMES: &[&str] = &["Frosted", "Glass", "Gel", "Unix Classic", "Gray Classic", "Mono"];

/// What reaches the page on a connection's channel: one kind byte, then
///   FRAME  u32 frame number, u8 key, then the frame as the line gives it
///          (u16 count, that many u16 x, y, w, h that changed, then H.264, Annex B)
///   TILES  the tiles message (u32 after, u16 count, each u16 x, y, w, h, u32 length, PNG)
///   SOUND  the Zirah's sound: a SOUND datagram as it came (line sound.rs: u8 kind,
///          u8 flags, u16 length, u32 number, Opus of 20 ms, maybe the one before);
///          for work, when the page said it plays it (webview_can)
///   JSON   UTF-8 JSON {"type": …}: signIn, waiting, go, screen, screens, stats, clipboard, full, ended;
///          coming back after a drop: away, trying, back, backRefused; the
///          Zirah's limit: ends;
///          for work: layout (what the Zirah types with), letGo (⌃⌥⇧L),
///          mic {"on", "why"} (this computer's microphone on the Zirah),
///          clipboard {"picture": true} (a picture copied there), drag {"on",
///          "count", "no"} (files over the window; "no": why they can't go),
///          files, fileSent, fileDone (dropped files, files.rs),
///          incoming, incomingGot, incomingDone, printing (from the Zirah, back.rs)
/// The window's others (full screen on a computer with more screens, labels
/// "feed-1"…"feed-3": src/remote/CONTRACT.md "Several screens") get their own
/// FRAME, TILES and screen on channels of their own (feed_channel).
/// All of it as raw bytes (InvokeResponseBody::Raw), in order: Tauri numbers
/// a channel's messages and the page's Channel hands them on in that order.
mod to_page {
    pub const FRAME: u8 = 1;
    pub const TILES: u8 = 2;
    pub const SOUND: u8 = 3;
    /// The pointer over the picture (the line's media::pointer_look, after the feed)
    pub const POINTER: u8 = 4;
    pub const JSON: u8 = 16;
}

/// The person pressed the microphone button and it isn't off again: only then
/// may the page have this computer's microphone (the webview asks main(), and
/// the system asks the person the first time)
static MIC_PRESSED: AtomicBool = AtomicBool::new(false);

/// This app's window has the keys (Tauri's window events)
static WINDOW_FOCUSED: AtomicBool = AtomicBool::new(false);

struct App {
    store: Store,
    identity: StdMutex<Option<Arc<Identity>>>,
    /// Between pair_start and pair_wait: the pairing connection
    pairing: Mutex<Option<Session>>,
    /// The Zirah this window is connected to (one at a time)
    live: Mutex<Option<Live>>,
    generation: AtomicU64,
    /// The other windows' channels (1…3; the main window's is Live's), the
    /// connection's go and the Zirah's screens, for them and for full_screens
    feeds: StdMutex<Feeds>,
}

#[derive(Default)]
struct Feeds {
    generation: u64,
    channels: [Option<Channel<InvokeResponseBody>>; MOST_FEEDS],
    go: Option<serde_json::Value>,
    /// SCREENS: {"screens": [{"width", "height"}…], "shown": [screen of each window, -1: none]}
    screens: Option<serde_json::Value>,
    /// The screen full_screens gave each window (its name: "Screen 2")
    gave: Vec<u8>,
    /// Each other window's latest pointer messages (its shape, then where the
    /// Zirah's is), for the window whose page wasn't there yet when they came:
    /// the Zirah says them once, when they change
    pointers: [(Option<Vec<u8>>, Option<Vec<u8>>); MOST_FEEDS],
}

const MOST_FEEDS: usize = line::media::MOST_FEEDS;

fn feed_label(feed: usize) -> String {
    format!("feed-{feed}")
}

/// The other windows closed (and their channels let go): out of full screen,
/// the connection over, or the Zirah's screen they showed gone
fn close_feeds(app: &AppHandle, from: usize) {
    if let Ok(mut f) = app.state::<App>().feeds.lock() {
        for c in f.channels.iter_mut().skip(from.max(1)) {
            *c = None;
        }
        for p in f.pointers.iter_mut().skip(from.max(1)) {
            *p = (None, None);
        }
    }
    for feed in from.max(1)..MOST_FEEDS {
        if let Some(w) = app.get_webview_window(&feed_label(feed)) {
            let _ = w.destroy();
        }
    }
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
    back_key: Option<BackKey>,
    /// The line dropped: coming back with the key (come_back), until then
    away: Option<SystemTime>,
    /// Try now (the page's button), or this computer woke up
    wake: Arc<Notify>,
    /// This computer's layout as last sent to the Zirah (for work, LAYOUT)
    layout: Arc<StdMutex<Option<layout::Layout>>>,
    /// For work ("pictures"): copies sent to the Zirah, waiting for its word (CLIP_SET)
    clips: Arc<StdMutex<HashMap<u32, tokio::sync::oneshot::Sender<bool>>>>,
    /// For work ("files"): files dropped on the window, on their way
    files: Arc<files::Queue>,
    /// For work ("print", "send"): pages and files from the Zirah (back.rs)
    back: Arc<back::Back>,
    /// Copies made on the Zirah, on their way to this computer's clipboard
    from_zirah: Arc<FromZirah>,
}

/// The Zirah's one-time key for coming back after a drop (CONTRACT.md
/// "Coming back"): in memory only, wiped when it goes
struct BackKey {
    /// (wiped when it goes)
    key: line::wipe::Secret,
    /// How long the Zirah keeps the session once the line drops
    seconds: u32,
}

/// Why a line ended that the app may come back from: dropped, not ended by
/// anyone ("service-away": the Zirah let its line go while its security
/// service starts again, and keeps the session; wire::OFFERS)
fn dropped(why: &str) -> bool {
    why.starts_with("lost") || why == "app-gone" || why == "service-away"
}

/// Copies made on the Zirah, on their way to this computer's clipboard: only
/// the newest waits (clip_writer)
#[derive(Default)]
struct FromZirah {
    newest: StdMutex<Option<clip::Copy>>,
    came: tokio::sync::Notify,
}

impl FromZirah {
    fn put(&self, c: clip::Copy) {
        *self.newest.lock().unwrap() = Some(c);
        self.came.notify_waiters();
    }
    fn waiting(&self) -> bool {
        self.newest.lock().unwrap().is_some()
    }
    /// Copying from the Zirah turned off: the copy waiting for this clipboard
    /// goes too (the review's L6)
    fn drop_waiting(&self) {
        self.newest.lock().unwrap().take();
    }
}

/// The copies' numbers (never 0: that's the Zirah's own)
static CLIP_N: AtomicU32 = AtomicU32::new(0);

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
        return Err(Failure::new("address", "Type the Zirah’s address", "Its name or IP address, as Control Panel › Remote access on the Zirah shows it (Sharing on older Zirahs)."));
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
    /// This computer's key print (4 groups of 4), as the Zirah's Remote access page lists it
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
    match done {
        Err(_) => Err(words::pairing("turned-away")),
        Ok(Err(e)) => Err(words::pairing(&e)),
        Ok(Ok(zirah)) => {
            let knock = !zirah.peer.knock.is_empty();
            let saved = st.store.add(zirah).map_err(|e| Failure::new("save", "Paired, but it couldn’t be kept", e))?;
            // (its relay, if it has one, for when it can't be reached directly)
            st.store.seen(&saved.id(), Some(&address), "", "", relay.as_deref(), path);
            // Its knock secret, kept with it now: the Zirah hears so on the
            // pairing connection, and takes only that from this app from now
            // on (CONTRACT.md "A knock of its own"); it waits a moment for the
            // Zirah to end the pairing connection, so the word isn't lost as
            // the session is let go here; a word lost still, and its first
            // knock with it says so
            if knock {
                let _ = session.knock_got_at_pairing().await;
            }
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
    // (files and pages from it, as the person chose: Never offers it neither)
    line::desk::app_never_back(st.store.never_back());
    let takes = saved.from_zirah();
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
    st.store.rules_seen(&id, &session.turned_off());
    let info = json!({"id": id, "name": session.zirah_name, "system": session.zirah_system, "look": session.zirah_look,
                      "address": address, "group": session.group, "cipher": session.cipher, "signature": "ML-DSA-65", "path": session.path.name(),
                      "relay": relay_of(&session),
                      "print": line::keys::print_of(&session.zirah_ed25519, &session.zirah_mldsa),
                      "key": hex(&session.zirah_ed25519[..4])});
    let generation = st.generation.fetch_add(1, Ordering::SeqCst) + 1;
    if let Ok(mut f) = st.feeds.lock() {
        *f = Feeds { generation, ..Feeds::default() };
    }
    *st.live.lock().await = Some(Live {
        generation,
        session: Arc::new(session),
        events,
        input: None,
        can_use: false,
        zirah: id,
        back_key: None,
        away: None,
        wake: Arc::new(Notify::new()),
        layout: Arc::new(StdMutex::new(None)),
        clips: Default::default(),
        files: Default::default(),
        back: Arc::new(back::Back::new(takes)),
        from_zirah: Default::default(),
    });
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
        let mut held = None;
        if let Some(l) = st.live.lock().await.as_mut().filter(|l| l.generation == generation) {
            l.input = Some(tx);
            held = Some(l.from_zirah.clone());
        }
        if let Some(held) = held {
            tauri::async_runtime::spawn(clip_writer(app.clone(), held, events.clone(), generation));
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

pub(crate) fn json_msg(v: serde_json::Value) -> InvokeResponseBody {
    let mut b = vec![to_page::JSON];
    b.extend_from_slice(v.to_string().as_bytes());
    InvokeResponseBody::Raw(b)
}

/// A knock secret the Zirah gave at sign-in (this app knocked the old way, as
/// one paired before 0.1.1): kept with the saved Zirah of this connection, then
/// said, so the Zirah takes only that from this app from now on (CONTRACT.md
/// "A knock of its own"). Not kept (forgotten meanwhile, can't be written):
/// not said, and it comes again next time
async fn keep_knock(st: &App, generation: u64, session: &Session, secret: line::keys::KnockSecret) {
    let Some(id) = st.live.lock().await.as_ref().filter(|l| l.generation == generation).map(|l| l.zirah.clone()) else { return };
    if matches!(st.store.keep_knock(&id, &secret), Ok(true)) {
        let _ = session.knock_got().await;
    }
}

/// The Zirah's rules turned parts off while connected (CONTRACT.md "Rules"):
/// they stop here too (the line drops what still comes of them), the page
/// says which, and a window opened later knows them
fn turned_off(st: &App, generation: u64, session: &Session, newly: Vec<String>) -> InvokeResponseBody {
    if newly.iter().any(|n| n == "mic" || n == "sound") {
        MIC_PRESSED.store(false, Ordering::Relaxed);
    }
    let desk = session.desk_now();
    let all = session.turned_off();
    // (its card says so, until it's reached again)
    st.store.rules_seen(&line::keys::key_id(&session.zirah_ed25519), &all);
    if let Ok(mut f) = st.feeds.lock() {
        if f.generation == generation {
            if let Some(go) = f.go.as_mut().and_then(|g| g.as_object_mut()) {
                go.insert("desk".into(), json!(desk));
                go.insert("off".into(), json!(all));
            }
        }
    }
    json_msg(json!({"type": "turnedOff", "off": newly, "desk": desk, "all": all}))
}

/// The line's events to the page, as they come
async fn pump(app: AppHandle, mut rx: mpsc::Receiver<Event>, events: Channel<InvokeResponseBody>, session: Arc<Session>, generation: u64) {
    let st = app.state::<App>();
    let mut ended = false;
    tauri::async_runtime::spawn(watch_sleep(app.clone(), generation, session.clone()));
    let (clips, dropped_files, back, held) = match st.live.lock().await.as_ref().filter(|l| l.generation == generation) {
        Some(l) => (l.clips.clone(), l.files.clone(), l.back.clone(), l.from_zirah.clone()),
        None => (Default::default(), Default::default(), Default::default(), Default::default()),
    };
    while let Some(ev) = rx.recv().await {
        let msg = match ev {
            Event::Frame { feed, number, key, data } => {
                let mut b = Vec::with_capacity(6 + data.len());
                b.push(to_page::FRAME);
                b.extend_from_slice(&number.to_be_bytes());
                b.push(key as u8);
                b.extend_from_slice(&data);
                if feed > 0 {
                    to_feed(&st, generation, feed, InvokeResponseBody::Raw(b));
                    continue;
                }
                InvokeResponseBody::Raw(b)
            }
            Event::Tiles { feed, body } => {
                let mut b = Vec::with_capacity(1 + body.len());
                b.push(to_page::TILES);
                b.extend_from_slice(&body);
                if feed > 0 {
                    to_feed(&st, generation, feed, InvokeResponseBody::Raw(b));
                    continue;
                }
                InvokeResponseBody::Raw(b)
            }
            Event::SignIn { ok, left, why, next } => json_msg(json!({"type": "signIn", "ok": ok, "left": left, "why": why, "next": next})),
            Event::Waiting { seconds } => json_msg(json!({"type": "waiting", "seconds": seconds})),
            Event::Go { can, width, height, codec, encoder } => {
                let mut work = None;
                if let Some(l) = st.live.lock().await.as_mut().filter(|l| l.generation == generation) {
                    l.can_use = can == "use";
                    if l.can_use {
                        work = l.input.clone().map(|tx| (tx, l.layout.clone()));
                    }
                }
                if let Some((tx, sent)) = work {
                    at_work(&app, &session, tx, sent, events.clone(), generation);
                }
                // (view: the Zirah draws at this window's size, if told it: CONTRACT.md "The app's window";
                // screens: it says what screens it has, and shows another one, or more in more windows)
                let view = session.offers.iter().any(|o| o == "view");
                let screens = session.offers.iter().any(|o| o == "screens");
                // (desk: what both ends do, less what the Zirah's rules turned
                // off; off: those, for the page to say so: CONTRACT.md "Rules")
                let go = json!({"type": "go", "can": can, "width": width, "height": height, "codec": codec, "encoder": encoder,
                                "desk": session.desk_now(), "off": session.turned_off(), "view": view, "screens": screens});
                if let Ok(mut f) = st.feeds.lock() {
                    if f.generation == generation {
                        f.go = Some(go.clone());
                    }
                }
                json_msg(go)
            }
            Event::Layout { layout, variant, ok } => {
                let here = st.live.lock().await.as_ref().filter(|l| l.generation == generation).and_then(|l| l.layout.lock().unwrap().clone());
                let name = here.filter(|h| h.layout == layout && h.variant == variant).map(|h| h.name);
                json_msg(json!({"type": "layout", "layout": layout, "variant": variant, "ok": ok, "name": name}))
            }
            Event::Pointer { feed, look } => {
                let mut b = Vec::with_capacity(1 + look.len());
                b.push(to_page::POINTER);
                b.extend_from_slice(&look);
                if feed > 0 {
                    // (kept for a window whose page isn't there yet: feed_channel)
                    if let Ok(mut f) = st.feeds.lock() {
                        if f.generation == generation && (feed as usize) < MOST_FEEDS {
                            let kept = &mut f.pointers[feed as usize];
                            match look.first() {
                                Some(3) | Some(4) => kept.1 = Some(b.clone()),
                                _ => *kept = (Some(b.clone()), None),
                            }
                        }
                    }
                    to_feed(&st, generation, feed, InvokeResponseBody::Raw(b));
                    continue;
                }
                InvokeResponseBody::Raw(b)
            }
            Event::Screen { feed, width, height } => {
                let m = json_msg(json!({"type": "screen", "width": width, "height": height}));
                if feed > 0 {
                    to_feed(&st, generation, feed, m);
                    continue;
                }
                m
            }
            Event::Screens(v) => {
                // A window whose screen went (or that the Zirah has no picture for):
                // out of full screen everywhere, as when it's left (the windows are
                // the Zirah's screens in order: one gone would leave a gap)
                let shown: Vec<i64> = v["shown"].as_array().map(|a| a.iter().map(|s| s.as_i64().unwrap_or(-1)).collect()).unwrap_or_default();
                let mut gone = false;
                if let Ok(mut f) = st.feeds.lock() {
                    if f.generation == generation {
                        f.screens = Some(v.clone());
                        gone = (1..MOST_FEEDS).any(|feed| f.channels[feed].is_some() && shown.get(feed).copied().unwrap_or(-1) < 0);
                    }
                }
                let mut m = v;
                if let Some(o) = m.as_object_mut() {
                    o.insert("type".into(), json!("screens"));
                }
                let _ = events.send(json_msg(m));
                if gone {
                    let _ = full_screens_now(&app, false).await;
                }
                continue;
            }
            Event::Clipboard(text) => {
                // Copied on the Zirah: on this computer's clipboard too, once it may
                // (clip_writer); never while copying from the Zirah is off
                if session.copy_from() {
                    held.put(clip::Copy::Text(text));
                }
                continue;
            }
            Event::Picture(png) => {
                // A picture copied on the Zirah ("pictures"): here too, as text is
                if session.copy_from() {
                    held.put(clip::Copy::Picture(png));
                }
                continue;
            }
            Event::ClipSet { n, ok } => {
                // What was copied here is on the Zirah's clipboard now (or isn't): ⌘V may go
                let waiter = clips.lock().unwrap().remove(&n);
                if let Some(tx) = waiter {
                    let _ = tx.send(ok);
                }
                continue;
            }
            Event::FileGot { n, ok, why } => {
                dropped_files.got(n, ok, why);
                continue;
            }
            Event::Print { n, title, copies, from } => {
                // Printed on the Zirah to this computer: kept for the card's Print… (back.rs)
                let now = back_now(&st, generation, &session).await;
                tauri::async_runtime::spawn(back.clone().print(app.clone(), session.clone(), events.clone(), now, n, title, copies, from));
                continue;
            }
            Event::Sent { n, name, size, from } => {
                // Sent from the Zirah's Files: into Downloads (back.rs)
                let now = back_now(&st, generation, &session).await;
                tauri::async_runtime::spawn(back.clone().receive(session.clone(), events.clone(), now, n, name, size, from));
                continue;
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
                        l.back_key = Some(BackKey { key, seconds });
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
            Event::Knock { secret } => {
                keep_knock(&st, generation, &session, secret).await;
                continue;
            }
            // The Zirah's limit for a session (its owner's "End sessions after"): when, on this computer's clock
            Event::Ends { seconds } => {
                let at = if seconds > 0 { unix_ms(SystemTime::now() + Duration::from_secs(seconds as u64)) } else { 0 };
                json_msg(json!({"type": "ends", "seconds": seconds, "at": at}))
            }
            Event::Sound(d) => {
                let mut b = Vec::with_capacity(1 + d.len());
                b.push(to_page::SOUND);
                b.extend_from_slice(&d);
                InvokeResponseBody::Raw(b)
            }
            Event::Mic { on, why } => {
                if !on {
                    MIC_PRESSED.store(false, Ordering::Relaxed);
                }
                json_msg(json!({"type": "mic", "on": on, "why": why}))
            }
            Event::TurnedOff(newly) => {
                // (the pages waiting for Print… go, and the file coming stops;
                // a copy from the Zirah not yet on this clipboard goes)
                back.turned_off(newly.iter().any(|n| n == "print"), newly.iter().any(|n| n == "send"));
                if !session.copy_from() || newly.iter().any(|n| n == "copy-from" || n == "clipboard") {
                    held.drop_waiting();
                }
                turned_off(&st, generation, &session, newly)
            }
            Event::Ended { why } => {
                // The line dropped and the Zirah keeps the session: come back with its key
                if dropped(&why) {
                    let mut live = st.live.lock().await;
                    if let Some(l) = live.as_mut().filter(|l| l.generation == generation && l.back_key.is_some() && l.away.is_none()) {
                        let seconds = l.back_key.as_ref().map_or(0, |b| b.seconds);
                        let until = SystemTime::now() + Duration::from_secs(seconds as u64);
                        l.away = Some(until);
                        l.input = None;
                        l.can_use = false;
                        // For work, the parts were this connection's, and the
                        // Zirah ended them with its screen's program: here too
                        // (files going stop, pages not printed go, the
                        // microphone is off). Coming back starts them anew with
                        // GO; the Zirah's numbers for pages and files start
                        // again, so back.rs's do too
                        l.files.stop();
                        l.back.end();
                        // (the person's Ask, Always or Never stays as the screen says it)
                        l.back = Arc::new(l.back.afresh());
                        MIC_PRESSED.store(false, Ordering::Relaxed);
                        drop(live);
                        // Its other windows (full screen on more screens) close: their
                        // pictures went with the Zirah's screen program, and coming
                        // back starts with this window's alone. Out of full screen
                        // here too, as when they close (full_screens_now)
                        let had = (1..MOST_FEEDS).any(|n| app.get_webview_window(&feed_label(n)).is_some());
                        close_feeds(&app, 1);
                        if had {
                            if let Some(main) = app.get_webview_window("main") {
                                let _ = main.set_fullscreen(false);
                            }
                            let _ = events.send(json_msg(json!({"type": "full", "on": false})));
                        }
                        // (the words for a restart of the Zirah's security service: calm, words::away)
                        let calm = words::away(&why);
                        let _ = events.send(json_msg(json!({"type": "away", "why": why, "seconds": seconds, "until": unix_ms(until),
                            "title": calm.map(|c| c.0), "detail": calm.map(|c| c.1)})));
                        tauri::async_runtime::spawn(come_back(app.clone(), generation));
                        return;
                    }
                }
                ended = true;
                close_feeds(&app, 1);
                let (title, detail) = words::ended(&why);
                json_msg(json!({"type": "ended", "why": why, "title": title, "detail": detail}))
            }
        };
        if events.send(msg).is_err() || ended {
            break;
        }
    }
    if !ended {
        close_feeds(&app, 1);
        let (title, detail) = words::ended("ended");
        let _ = events.send(json_msg(json!({"type": "ended", "why": "ended", "title": title, "detail": detail})));
    }
    back.end();
    let mut live = st.live.lock().await;
    if live.as_ref().is_some_and(|l| l.generation == generation) {
        *live = None;
        keycap::done();
        MIC_PRESSED.store(false, Ordering::Relaxed);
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
                Some(l) if l.generation == generation => match (&l.back_key, l.away) {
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
                Ok(Some(Event::Knock { secret })) => keep_knock(&st, generation, &session, secret).await,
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
                    l.back_key = None;
                }
                drop(live);
                // ok: in again (GO follows, with a fresh picture). Not: the
                // password, here, on this connection
                if let Some(s) = st.store.zirahs().into_iter().find(|s| s.id() == zirah) {
                    let through = session.path.through_relay();
                    let address = session.address.to_string();
                    st.store.seen(&s.id(), (!through).then_some(address.as_str()), &session.zirah_name, &session.zirah_look, session.relay.as_deref(), session.path.name());
                    st.store.rules_seen(&s.id(), &session.turned_off());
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

/// What back.rs needs to know as pages or a file start coming
async fn back_now(st: &App, generation: u64, session: &Session) -> back::Now {
    let can_use = st.live.lock().await.as_ref().is_some_and(|l| l.generation == generation && l.can_use);
    back::Now { can_use, zirah: session.zirah_name.clone() }
}

/// The Zirah's copies onto this computer's clipboard, one at a time (clip.rs
/// Gate): only while this window has the keys and the connection may see and
/// use; until then only the newest waits. The page hears of each once it's there
async fn clip_writer(app: AppHandle, held: Arc<FromZirah>, events: Channel<InvokeResponseBody>, generation: u64) {
    let mut gate = clip::Gate::new();
    loop {
        // (made before looking: a copy that comes meanwhile still wakes it)
        let came = held.came.notified();
        let can_use = {
            let st = app.state::<App>();
            let live = st.live.lock().await;
            match live.as_ref().filter(|l| l.generation == generation) {
                Some(l) => l.can_use,
                None => return,
            }
        };
        if !held.waiting() {
            let _ = tokio::time::timeout(Duration::from_secs(5), came).await;
            continue;
        }
        if let Err(wait) = gate.may(Instant::now(), can_use && WINDOW_FOCUSED.load(Ordering::SeqCst)) {
            let _ = tokio::time::timeout(wait, came).await;
            continue;
        }
        let Some(copy) = held.newest.lock().unwrap().take() else { continue };
        let said = match &copy {
            clip::Copy::Text(t) => json!({"type": "clipboard", "chars": t.chars().count()}),
            clip::Copy::Picture(_) => json!({"type": "clipboard", "picture": true}),
        };
        let wrote = tauri::async_runtime::spawn_blocking(move || copy.write()).await.unwrap_or(false);
        if wrote && events.send(json_msg(said)).is_err() {
            return;
        }
    }
}

/// For work, once in with see and use: this computer's layout to the Zirah
/// (now and whenever it changes), and its shortcuts once the page says the
/// picture fills the screen (keycap.rs)
fn at_work(app: &AppHandle, session: &Arc<Session>, tx: mpsc::Sender<Input>, sent: Arc<StdMutex<Option<layout::Layout>>>, events: Channel<InvokeResponseBody>, generation: u64) {
    let keys = tx.clone();
    keycap::prepare(
        Box::new(move |code, down| {
            // (from the system's own key thread: never waits there; a key's way
            // up that finds the queue full goes a moment later, never lost)
            if keys.try_send(Input::Key { code, down }).is_err() && !down {
                let keys = keys.clone();
                tauri::async_runtime::spawn(async move {
                    let _ = keys.send(Input::Key { code, down }).await;
                });
            }
        }),
        Box::new(move || {
            let _ = events.send(json_msg(json!({"type": "letGo"})));
        }),
    );
    if !session.desk.has(line::desk::LAYOUT) {
        return;
    }
    let app = app.clone();
    tauri::async_runtime::spawn(async move {
        let mut last: Option<layout::Layout> = None;
        loop {
            {
                let st = app.state::<App>();
                if !st.live.lock().await.as_ref().is_some_and(|l| l.generation == generation) {
                    break;
                }
            }
            // (Text Input Source Services and Windows' layout: on the window's thread)
            let (otx, orx) = tokio::sync::oneshot::channel();
            if app.run_on_main_thread(move || { let _ = otx.send(layout::current()); }).is_err() {
                break;
            }
            let now = orx.await.ok().flatten();
            if now.is_some() && now != last {
                let l = now.clone().unwrap();
                *sent.lock().unwrap() = Some(l.clone());
                // (a Mac's keypad always types digits: it has no Num Lock, and the
                // Zirah's keyboard for this app starts with it off; a Zirah before
                // 0.9.14 takes the layout without it)
                let options = if cfg!(target_os = "macos") { "numpad:mac" } else { "" };
                if tx.send(Input::Layout { layout: l.layout, variant: l.variant, options: options.into() }).await.is_err() {
                    break;
                }
                last = now;
            }
            tokio::time::sleep(Duration::from_millis(1500)).await;
        }
    });
}

/// One of the other windows' FRAME, TILES or screen, on its own channel (if it's still there)
fn to_feed(st: &App, generation: u64, feed: u8, msg: InvokeResponseBody) {
    let channel = st.feeds.lock().ok().filter(|f| f.generation == generation).and_then(|f| f.channels.get(feed as usize).cloned().flatten());
    if let Some(c) = channel {
        let _ = c.send(msg);
    }
}

/// Keys, the pointer, buttons and the wheel, as the page saw them (already in
/// the Zirah's terms: Linux key codes, its screen's pixels). feed: the window
/// the pointer, size or lost frame is in (0: the main one)
#[derive(Deserialize)]
#[serde(tag = "t", rename_all = "lowercase")]
enum In {
    Key { code: u16, down: bool },
    Pointer { x: i32, y: i32, #[serde(default)] feed: u8 },
    Button { button: u8, down: bool },
    Wheel { dx: i16, dy: i16 },
    Mode { motion: bool },
    /// The window's size in its own pixels and its screen's scale
    View { width: u32, height: u32, scale: f64, #[serde(default)] feed: u8 },
    /// The page's decoder failed: the whole picture again
    Refresh { #[serde(default)] feed: u8 },
    /// The screen each window shows (the main window's switch, "1 of 2")
    Show { feeds: Vec<u8> },
    /// For work: what an input method here composed (Chinese, Japanese, emoji)
    Text { text: String },
    /// For work: the Zirah's lock and power menu (Ctrl+Alt+Del, the bar's button)
    Power,
}

/// The most text one go takes (an input method's composing is a word or a line)
const MOST_TEXT: usize = 16 * 1024;

/// What each key types on this computer's layout now, by its place (layout.rs
/// typed()): the page sends a key event whose characters aren't its key's as
/// those characters. None where it isn't known (Windows, Linux).
#[tauri::command]
async fn key_table(app: AppHandle) -> Option<std::collections::HashMap<&'static str, Vec<String>>> {
    // (Text Input Source Services: on the window's thread)
    let (tx, rx) = tokio::sync::oneshot::channel();
    app.run_on_main_thread(move || {
        let _ = tx.send(layout::typed());
    })
    .ok()?;
    rx.await.ok().flatten()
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
            In::View { width, height, scale, feed } if (feed as usize) < MOST_FEEDS => Input::View { feed, width, height, scale },
            In::Refresh { feed } if (feed as usize) < MOST_FEEDS => Input::Refresh { feed },
            // (seeing another screen moves nothing there: see only too)
            In::Show { feeds } if !feeds.is_empty() && feeds.len() <= MOST_FEEDS => Input::Show(feeds),
            In::View { .. } | In::Refresh { .. } | In::Show { .. } => continue,
            _ if !can_use => continue,
            In::Key { code, down } => Input::Key { code, down },
            In::Pointer { x, y, feed } if (feed as usize) < MOST_FEEDS => Input::Pointer { feed, x, y },
            In::Pointer { .. } => continue,
            In::Button { button, down } => Input::Button { button, down },
            In::Wheel { dx, dy } => Input::Wheel { dx, dy },
            In::Text { text } => {
                if text.len() > MOST_TEXT {
                    continue;
                }
                Input::Text(text)
            }
            In::Power => Input::Power,
        };
        if tx.send(i).await.is_err() {
            break;
        }
    }
    Ok(())
}

/// This computer's clipboard to the Zirah's (when the window comes to the
/// front, and on ⌘V/Ctrl+V), if it changed: text, or (a Zirah that takes
/// them, "pictures") a picture. Then, with "pictures", until the Zirah says
/// it's on its clipboard (5 s at most), so the ⌘V after it pastes it. The
/// page keeps what this returns and gives it back as `last`
#[tauri::command]
async fn clipboard_to_zirah(st: State<'_, App>, last: Option<String>) -> Result<Option<String>, ()> {
    let work = {
        let live = st.live.lock().await;
        match live.as_ref() {
            // (none while the Zirah's rules turn copying to it off)
            Some(Live { input: Some(tx), can_use: true, session, clips, .. }) if session.copy_to() => {
                Some((tx.clone(), session.has(line::desk::PICTURES), clips.clone()))
            }
            _ => None,
        }
    };
    let Some((tx, pictures, clips)) = work else { return Ok(None) };
    // (a copy from the Zirah waits to go on this computer's clipboard: that's
    // the newest, and the Zirah has it already)
    if st.live.lock().await.as_ref().is_some_and(|l| l.from_zirah.waiting()) {
        return Ok(None);
    }
    // (a password manager's copy stays here)
    if tauri::async_runtime::spawn_blocking(clip::secret).await.unwrap_or(true) {
        return Ok(None);
    }
    let text = tauri::async_runtime::spawn_blocking(clip::read).await.ok().flatten();
    if let Some(t) = text.filter(|t| !t.is_empty() && t.len() <= line::carry::MOST_TEXT) {
        if Some(&t) == last.as_ref() {
            return Ok(None);
        }
        if !pictures {
            let _ = tx.send(Input::Clipboard(t.clone())).await;
        } else {
            clip_over(&tx, &clips, line::carry::TEXT, t.clone().into_bytes()).await;
        }
        return Ok(Some(t));
    }
    if !pictures {
        return Ok(None);
    }
    let Some(png) = tauri::async_runtime::spawn_blocking(clip::read_picture).await.ok().flatten() else { return Ok(None) };
    let mark = {
        use std::hash::{Hash, Hasher};
        let mut h = std::collections::hash_map::DefaultHasher::new();
        png.hash(&mut h);
        format!("picture {} {:016x}", png.len(), h.finish())
    };
    if Some(&mark) == last.as_ref() {
        return Ok(None);
    }
    clip_over(&tx, &clips, line::carry::PNG, png).await;
    Ok(Some(mark))
}

/// A copy to the Zirah ("pictures"), then its word on it
async fn clip_over(tx: &mpsc::Sender<Input>, clips: &StdMutex<HashMap<u32, tokio::sync::oneshot::Sender<bool>>>, what: u8, data: Vec<u8>) -> bool {
    let n = CLIP_N.fetch_add(1, Ordering::Relaxed).wrapping_add(1).max(1);
    let (otx, orx) = tokio::sync::oneshot::channel();
    clips.lock().unwrap().insert(n, otx);
    if tx.send(Input::Clip { n, what, data }).await.is_err() {
        clips.lock().unwrap().remove(&n);
        return false;
    }
    let ok = tokio::time::timeout(Duration::from_secs(5), orx).await.ok().and_then(|r| r.ok()).unwrap_or(false);
    clips.lock().unwrap().remove(&n);
    ok
}

/// Files over the window and dropped on it (for work, "files"): to the Zirah's
/// Downloads, one after another (files.rs); the page shows them going
async fn dragged(app: AppHandle, d: tauri::DragDropEvent) {
    let st = app.state::<App>();
    let live = st.live.lock().await;
    // (only on the live page: signed in, the picture there)
    let Some(l) = live.as_ref().filter(|l| l.input.is_some()) else { return };
    let no = if !l.can_use {
        "see"
    } else if l.session.turned_off().iter().any(|o| o == line::desk::FILES) {
        "rules"
    } else if !l.session.has(line::desk::FILES) {
        "old"
    } else {
        ""
    };
    match d {
        tauri::DragDropEvent::Enter { paths, .. } => {
            let _ = l.events.send(json_msg(json!({"type": "drag", "on": true, "count": paths.len(), "no": no})));
        }
        tauri::DragDropEvent::Leave => {
            let _ = l.events.send(json_msg(json!({"type": "drag", "on": false})));
        }
        tauri::DragDropEvent::Drop { paths, .. } => {
            let _ = l.events.send(json_msg(json!({"type": "drag", "on": false})));
            if no.is_empty() {
                let m = l.files.add(paths, l.session.clone(), l.events.clone());
                let _ = l.events.send(m);
            } else {
                let _ = l.events.send(json_msg(json!({"type": "filesNo", "why": no, "count": paths.len()})));
            }
        }
        _ => {}
    }
}

/// The files panel's Stop: the file going now and those waiting
#[tauri::command]
async fn files_stop(st: State<'_, App>) -> Result<(), ()> {
    if let Some(l) = st.live.lock().await.as_ref() {
        l.files.stop();
    }
    Ok(())
}

/// A file coming from the Zirah, not wanted after all (Stop, or Decline on the card)
#[tauri::command]
async fn incoming_stop(st: State<'_, App>, n: u32) -> Result<(), ()> {
    if let Some(l) = st.live.lock().await.as_ref() {
        l.back.stop(n);
    }
    Ok(())
}

/// Accept on the card: a file from the Zirah may go into Downloads
#[tauri::command]
async fn incoming_accept(st: State<'_, App>, n: u32) -> Result<(), ()> {
    if let Some(l) = st.live.lock().await.as_ref() {
        l.back.accept(n);
    }
    Ok(())
}

/// Print… on the card: this computer's print window with the Zirah's pages,
/// or why not ("busy": one is open; "gone"; "error")
#[tauri::command]
async fn print_now(app: AppHandle, st: State<'_, App>, n: u32) -> Result<(), String> {
    let back = st.live.lock().await.as_ref().map(|l| l.back.clone());
    let Some(back) = back else { return Err("gone".into()) };
    back.print_now(&app, n).await.map_err(String::from)
}

/// Dismiss on the card: the Zirah's pages go
#[tauri::command]
async fn print_dismiss(st: State<'_, App>, n: u32) -> Result<(), ()> {
    if let Some(l) = st.live.lock().await.as_ref() {
        l.back.dismiss(n);
    }
    Ok(())
}

/// "Files and pages from this Zirah" on its card or in the connection's
/// details: Ask, Always or Never, kept with it and at once on a connection to
/// it (Never stops a file coming and dismisses pages waiting; the pages'
/// number comes back so the page drops their card). Never leaves print and
/// send out of what the next connection offers it
#[tauri::command]
async fn set_from_zirah(st: State<'_, App>, id: String, choice: String) -> Result<Option<u32>, String> {
    let takes = store::Takes::of(&choice);
    st.store.set_from_zirah(&id, takes)?;
    line::desk::app_never_back(st.store.never_back());
    let live = st.live.lock().await;
    Ok(live.as_ref().filter(|l| l.zirah == id).and_then(|l| l.back.set_takes(takes)))
}

/// A file that came from the Zirah, shown where it is (only ones this put there)
#[tauri::command]
async fn incoming_show(st: State<'_, App>, n: u32) -> Result<(), ()> {
    let path = st.live.lock().await.as_ref().and_then(|l| l.back.placed(n));
    let Some(path) = path else { return Err(()) };
    let shown = if cfg!(target_os = "macos") {
        std::process::Command::new("/usr/bin/open").arg("-R").arg(&path).spawn()
    } else if cfg!(windows) {
        explorer_select(&path)
    } else {
        std::process::Command::new("xdg-open").arg(path.parent().unwrap_or(&path)).spawn()
    };
    shown.map(|_| ()).map_err(|_| ())
}

/// Explorer with the file chosen in its folder: its path in quotes (Explorer
/// reads commas in what it's given as its own)
fn explorer_select(path: &std::path::Path) -> std::io::Result<std::process::Child> {
    let mut select = std::ffi::OsString::from("/select,\"");
    select.push(path.as_os_str());
    select.push("\"");
    let mut c = std::process::Command::new("explorer");
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        c.raw_arg(select);
    }
    #[cfg(not(windows))]
    c.arg(select);
    c.spawn()
}

/// For work: this computer's shortcuts go to the Zirah (on), or stay here.
/// The page asks while the picture fills the screen and the window has the
/// keys. On the window's thread (not async: Tauri runs it there). Says what
/// this system can do (keycap.rs: "tap", "permission", "hook", "grab", "none")
#[tauri::command]
fn capture_keys(window: tauri::WebviewWindow, on: bool, ask: bool) -> &'static str {
    // (the window's own word on the keys, not only the page's)
    keycap::focused(window.is_focused().unwrap_or(false));
    keycap::set(on, ask)
}

/// What this webview can do with sound (ui/sound.js asks it at the start):
/// the line offers the Zirah only those ("sound", "mic" in HELLO)
#[tauri::command]
fn webview_can(sound: bool, mic: bool) {
    line::desk::app_can(sound, mic);
}

/// The microphone button: `on` says the person wants this computer's
/// microphone for the Zirah (the webview may open it), `zirah` asks the Zirah
/// too (in see and use). Off always goes; the Zirah answers with a mic event
#[tauri::command]
async fn ask_mic(st: State<'_, App>, on: bool, zirah: bool) -> Result<(), ()> {
    let tx = {
        let live = st.live.lock().await;
        match live.as_ref() {
            Some(Live { input: Some(tx), can_use: true, .. }) => Some(tx.clone()),
            _ => None,
        }
    };
    MIC_PRESSED.store(on && tx.is_some(), Ordering::Relaxed);
    if let (Some(tx), true) = (tx, zirah) {
        let _ = tx.send(Input::MicAsk(on)).await;
    }
    Ok(())
}

/// One Opus packet of 20 ms from this computer's microphone (the raw body),
/// while the button is on
#[tauri::command]
async fn mic_packet(st: State<'_, App>, request: tauri::ipc::Request<'_>) -> Result<(), ()> {
    let tauri::ipc::InvokeBody::Raw(opus) = request.body() else { return Ok(()) };
    if opus.is_empty() || opus.len() > line::sound::MOST_OPUS || !MIC_PRESSED.load(Ordering::Relaxed) {
        return Ok(());
    }
    let tx = {
        let live = st.live.lock().await;
        match live.as_ref() {
            Some(Live { input: Some(tx), can_use: true, .. }) => Some(tx.clone()),
            _ => None,
        }
    };
    if let Some(tx) = tx {
        // (a packet that finds the queue full is dropped: it's sound, late is no use)
        let _ = tx.try_send(Input::Mic(opus.clone()));
    }
    Ok(())
}

/// Returns the leave told to a Zirah that keeps the session (when it was
/// away): quitting waits for it, briefly, so nothing is kept there for nobody
async fn disconnect_now(st: &App) -> Option<tauri::async_runtime::JoinHandle<()>> {
    if let Ok(mut f) = st.feeds.lock() {
        *f = Feeds::default();
    }
    let live = st.live.lock().await.take();
    let mut leaving = None;
    keycap::done();
    MIC_PRESSED.store(false, Ordering::Relaxed);
    if let Some(mut l) = live {
        l.files.stop();
        l.back.end();
        if let Some(tx) = l.input.take() {
            let _ = tx.send(Input::Bye).await;
            tokio::time::sleep(Duration::from_millis(80)).await;
        }
        // Left while coming back: the Zirah is told (once, briefly), so the
        // session it keeps ends there now, not when its time is over
        if let (Some(_), Some(back)) = (l.away, l.back_key.take()) {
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
async fn disconnect(app: AppHandle, st: State<'_, App>) -> Result<(), ()> {
    close_feeds(&app, 1);
    disconnect_now(&st).await;
    Ok(())
}

/// Linux: WebKitGTK gives the page no microphone at all unless its
/// enable-media-stream setting is on (wry leaves it off). On, the page may
/// still have it only as on the other systems: after the person pressed the
/// button, each time (on_permission_request below); the system's sound server
/// decides which microphone
#[cfg(target_os = "linux")]
fn linux_mic(app: &tauri::App) {
    use webkit2gtk::{SettingsExt, WebViewExt};
    if let Some(w) = app.get_webview_window("main") {
        let _ = w.with_webview(|v| {
            if let Some(settings) = v.inner().settings() {
                settings.set_enable_media_stream(true);
            }
        });
    }
}

#[cfg(not(target_os = "linux"))]
fn linux_mic(_: &tauri::App) {}

/// The window shows only the app's own pages (ui/): a link or a form in
/// anything shown in it goes nowhere. tauri://localhost on macOS and Linux,
/// http://tauri.localhost on Windows
fn own_page(url: &tauri::Url) -> bool {
    match url.scheme() {
        "tauri" => url.host_str() == Some("localhost"),
        "http" | "https" => url.host_str() == Some("tauri.localhost"),
        _ => false,
    }
}

/// One of this computer's screens, as Tauri has it (physical pixels)
struct Monitor {
    x: i32,
    y: i32,
    width: u32,
    height: u32,
    scale: f64,
}

/// Full screen on a computer with more screens: each of the Zirah's screens
/// on one of these (CONTRACT.md "Several screens"), both left to right, the
/// main window's among them. A window more on each of the others, full screen
/// there; the Zirah sends a picture for each. Off: those windows close, and
/// the main one shows the screen it showed. Returns the screen each window
/// shows now (the main one's first), or nothing (one window: as before)
#[tauri::command]
async fn full_screens(app: AppHandle, on: bool) -> Result<serde_json::Value, ()> {
    full_screens_now(&app, on).await
}

async fn full_screens_now(app: &AppHandle, on: bool) -> Result<serde_json::Value, ()> {
    let st = app.state::<App>();
    let (tx, generation, events) = {
        let live = st.live.lock().await;
        match live.as_ref() {
            Some(Live { input: Some(tx), generation, events, .. }) => (tx.clone(), *generation, events.clone()),
            _ => return Ok(json!(null)),
        }
    };
    let (screens, shown, channels) = {
        let f = st.feeds.lock().map_err(|_| ())?;
        if f.generation != generation {
            return Ok(json!(null));
        }
        let s = f.screens.clone().unwrap_or(json!(null));
        let count = s["screens"].as_array().map_or(0, |a| a.len());
        let main = s["shown"].get(0).and_then(|v| v.as_i64()).filter(|&v| v >= 0).unwrap_or(0) as usize;
        (count, main, f.channels.iter().skip(1).any(|c| c.is_some()))
    };
    if !on || screens < 2 {
        let had = channels || (1..MOST_FEEDS).any(|n| app.get_webview_window(&feed_label(n)).is_some());
        close_feeds(app, 1);
        if screens >= 2 {
            let _ = tx.send(Input::Show(vec![shown as u8])).await;
        }
        // (asked from one of the others: the main window out of full screen too)
        if !on && had {
            if let Some(main) = app.get_webview_window("main") {
                let _ = main.set_fullscreen(false);
            }
            let _ = events.send(json_msg(json!({"type": "full", "on": false})));
        }
        return Ok(json!(null));
    }
    let Some(main) = app.get_webview_window("main") else { return Ok(json!(null)) };
    let mut monitors: Vec<Monitor> = app
        .available_monitors()
        .unwrap_or_default()
        .iter()
        .map(|m| Monitor { x: m.position().x, y: m.position().y, width: m.size().width, height: m.size().height, scale: m.scale_factor() })
        .collect();
    monitors.sort_by_key(|m| (m.x, m.y));
    let here = main.current_monitor().ok().flatten().map(|m| (m.position().x, m.position().y));
    let mine = monitors.iter().position(|m| Some((m.x, m.y)) == here).unwrap_or(0);
    let n = monitors.len().min(screens).min(MOST_FEEDS);
    if n < 2 {
        return Ok(json!(null));
    }
    // n of them side by side, the main window's among them; each its own screen of the Zirah's
    let first = mine.min(monitors.len() - n);
    let mut feeds = vec![(mine - first) as u8];
    let mut feed = 1;
    for (i, m) in monitors.iter().enumerate().skip(first).take(n) {
        if i == mine {
            continue;
        }
        let label = feed_label(feed);
        if app.get_webview_window(&label).is_none() {
            let built = WebviewWindowBuilder::new(app, &label, WebviewUrl::App("index.html".into()))
                .title("Zirah Remote")
                .decorations(false)
                .position(m.x as f64 / m.scale, m.y as f64 / m.scale)
                .inner_size(m.width as f64 / m.scale, m.height as f64 / m.scale)
                .focused(false)
                .build();
            match built {
                Ok(w) => {
                    let _ = w.set_fullscreen(true);
                }
                Err(_) => break,
            }
        }
        feeds.push((i - first) as u8);
        feed += 1;
    }
    close_feeds(app, feed);
    if let Ok(mut f) = st.feeds.lock() {
        f.gave = feeds.clone();
    }
    let _ = tx.send(Input::Show(feeds.clone())).await;
    Ok(json!(feeds))
}

/// One of the other windows, ready: its channel, and the connection's go
/// (its codec, see or use) for its picture
#[tauri::command]
async fn feed_channel(window: tauri::WebviewWindow, st: State<'_, App>, events: Channel<InvokeResponseBody>) -> Result<serde_json::Value, ()> {
    let feed: usize = window.label().strip_prefix("feed-").and_then(|n| n.parse().ok()).filter(|&n| n >= 1 && n < MOST_FEEDS).ok_or(())?;
    let mut f = st.feeds.lock().map_err(|_| ())?;
    let Some(go) = f.go.clone() else { return Err(()) };
    // (the pointer as the Zirah last said it for this window, said before its page was there)
    let (look, at) = f.pointers[feed].clone();
    for b in [look, at].into_iter().flatten() {
        let _ = events.send(InvokeResponseBody::Raw(b));
    }
    f.channels[feed] = Some(events);
    Ok(json!({"feed": feed, "go": go, "screen": f.gave.get(feed).copied()}))
}

fn main() {
    tauri::Builder::default()
        .plugin(tauri::plugin::Builder::<tauri::Wry>::new("own-pages").on_navigation(|_, url| own_page(url)).build())
        .setup(|app| {
            let dir = app.path().app_config_dir().map_err(|e| format!("no config folder: {e}"))?;
            linux_mic(app);
            // (what a crash left of files coming from a Zirah: only this app's own)
            std::thread::spawn(back::sweep_downloads);
            app.manage(App {
                store: Store::new(dir),
                identity: StdMutex::new(None),
                pairing: Mutex::new(None),
                live: Mutex::new(None),
                generation: AtomicU64::new(0),
                feeds: StdMutex::new(Feeds::default()),
            });
            Ok(())
        })
        // The webview asks before the page has this computer's microphone: yes
        // only after the person pressed its button (the system asks them too,
        // the first time); sound may play without a click; nothing else
        .on_permission_request(|_, kind| {
            use tauri::webview::{PermissionKind, PermissionResponse};
            match kind {
                PermissionKind::Microphone if MIC_PRESSED.load(Ordering::Relaxed) => PermissionResponse::Allow,
                PermissionKind::Autoplay => PermissionResponse::Allow,
                _ => PermissionResponse::Deny,
            }
        })
        .invoke_handler(tauri::generate_handler![
            webview_can,
            set_from_zirah,
            ask_mic,
            mic_packet,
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
            key_table,
            clipboard_to_zirah,
            files_stop,
            incoming_stop,
            incoming_accept,
            incoming_show,
            print_now,
            print_dismiss,
            capture_keys,
            disconnect,
            full_screens,
            feed_channel
        ])
        // A window closed by this computer (⌘W, Alt+F4), not by the app: the main
        // one takes the others and the connection with it; one of the others
        // takes full screen everywhere with it (its screen would still be sent)
        .on_window_event(|window, event| {
            if !matches!(event, tauri::WindowEvent::Destroyed) {
                return;
            }
            let app = window.app_handle().clone();
            let label = window.label().to_string();
            if label == "main" {
                tauri::async_runtime::spawn(async move {
                    close_feeds(&app, 1);
                    disconnect_now(&app.state::<App>()).await;
                });
            } else if let Some(feed) = label.strip_prefix("feed-").and_then(|n| n.parse::<usize>().ok()) {
                // (close_feeds lets go of a window's channel before it closes it)
                let open = app.state::<App>().feeds.lock().is_ok_and(|f| f.channels.get(feed).is_some_and(|c| c.is_some()));
                if open {
                    tauri::async_runtime::spawn(async move {
                        let _ = full_screens_now(&app, false).await;
                    });
                }
            }
        })
        .build(tauri::generate_context!())
        .expect("Zirah Remote couldn’t start")
        .run(|app, event| {
            // This computer's shortcuts go to the Zirah only while this window has the keys
            if let tauri::RunEvent::WindowEvent { event: tauri::WindowEvent::Focused(f), .. } = event {
                WINDOW_FOCUSED.store(f, Ordering::SeqCst);
                keycap::focused(f);
                return;
            }
            // Files over the window, dropped on it
            let drag = match &event {
                tauri::RunEvent::WindowEvent { event: tauri::WindowEvent::DragDrop(d), .. } => Some(d.clone()),
                tauri::RunEvent::WebviewEvent { event: tauri::WebviewEvent::DragDrop(d), .. } => Some(d.clone()),
                _ => None,
            };
            if let Some(d) = drag {
                if !matches!(d, tauri::DragDropEvent::Over { .. }) {
                    tauri::async_runtime::spawn(dragged(app.clone(), d));
                }
                return;
            }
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
    fn what_it_comes_back_from() {
        // A dropped line, and the Zirah's security service starting again
        // (its END, from a Zirah that offers "service-away")
        for why in ["lost", "lost: timed out", "app-gone", "service-away"] {
            assert!(dropped(why), "{why}");
        }
        // Ended by someone, or refused: not
        for why in ["stopped", "off", "time-up", "kept-over", "not-paired", "ended", "", "service"] {
            assert!(!dropped(why), "{why}");
        }
    }

    #[test]
    fn only_the_apps_own_pages() {
        let ok = |u: &str| own_page(&tauri::Url::parse(u).unwrap());
        assert!(ok("tauri://localhost/"));
        assert!(ok("tauri://localhost/index.html"));
        assert!(ok("http://tauri.localhost/index.html"));
        assert!(ok("https://tauri.localhost/"));
        assert!(!ok("https://zirah.org/"));
        assert!(!ok("http://tauri.localhost.example.com/"));
        assert!(!ok("tauri://example.com/"));
        assert!(!ok("file:///etc/passwd"));
        assert!(!ok("data:text/html,hi"));
        assert!(!ok("javascript:alert(1)"));
    }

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
