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
use std::net::{IpAddr, SocketAddr};
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, Mutex as StdMutex};
use std::time::Duration;
use store::{Settings, Store};
use tauri::ipc::{Channel, InvokeResponseBody};
use tauri::{AppHandle, Manager, State, WebviewUrl, WebviewWindowBuilder};
use tokio::sync::{mpsc, Mutex};
use words::Failure;

const THEMES: &[&str] = &["Frosted", "Glass", "Gel", "Unix Classic", "Gray Classic", "Mono"];

/// What reaches the page on a connection's channel: one kind byte, then
///   FRAME  u32 frame number, u8 key, then the frame as the line gives it
///          (u16 count, that many u16 x, y, w, h that changed, then H.264, Annex B)
///   TILES  the tiles message (u32 after, u16 count, each u16 x, y, w, h, u32 length, PNG)
///   JSON   UTF-8 JSON {"type": …}: signIn, waiting, go, screen, screens, stats, clipboard, full, ended
/// The window's others (full screen on a computer with more screens, labels
/// "feed-1"…"feed-3": src/remote/CONTRACT.md "Several screens") get their own
/// FRAME, TILES and screen on channels of their own (feed_channel).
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
    drop(session);
    match done {
        Err(_) => Err(words::pairing("turned-away")),
        Ok(Err(e)) => Err(words::pairing(&e)),
        Ok(Ok(zirah)) => {
            let saved = st.store.add(zirah).map_err(|e| Failure::new("save", "Paired, but it couldn’t be kept", e))?;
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
    // This network is asked at once, for if the saved places don't answer
    let mut browse = Some(tauri::async_runtime::spawn_blocking(|| discover::browse(Duration::from_millis(1500))));
    let mut tried: Vec<SocketAddr> = Vec::new();
    let mut first: Vec<SocketAddr> = Vec::new();
    if let Some(a) = address.filter(|a| !a.trim().is_empty()) {
        if let Ok(v) = resolve(&a).await {
            first.extend(v);
        }
    }
    for a in saved.zirah.addresses.iter().take(3) {
        if let Ok(v) = resolve(a).await {
            first.extend(v.into_iter().take(2));
        }
    }
    let mut session = None;
    let mut refused = None;
    'outer: for round in 0..2 {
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
            match Session::open(&identity, addr, Some(&saved.zirah.peer), &my_name(), system()).await {
                Ok(s) => {
                    session = Some(s);
                    break 'outer;
                }
                Err(line::app::Refused::NoAnswer) => refused = Some(line::app::Refused::NoAnswer),
                // A changed key, not paired, another version: said at once, not tried elsewhere
                Err(r) => {
                    refused = Some(r);
                    break 'outer;
                }
            }
        }
        if round == 0 && session.is_none() && !matches!(refused, Some(line::app::Refused::NoAnswer) | None) {
            break;
        }
    }
    let Some(session) = session else {
        return Err(words::refused(refused.unwrap_or(line::app::Refused::NoAnswer), false));
    };
    if !session.paired {
        return Err(words::refused(line::app::Refused::NotPaired, false));
    }
    let address = session.address.to_string();
    st.store.seen(&id, &address, &session.zirah_name, &session.zirah_look);
    let info = json!({"id": id, "name": session.zirah_name, "system": session.zirah_system, "look": session.zirah_look,
                      "address": address, "group": session.group, "cipher": session.cipher, "signature": "ML-DSA-65",
                      "print": line::keys::print_of(&session.zirah_ed25519, &session.zirah_mldsa),
                      "key": hex(&session.zirah_ed25519[..4])});
    let generation = st.generation.fetch_add(1, Ordering::SeqCst) + 1;
    if let Ok(mut f) = st.feeds.lock() {
        *f = Feeds { generation, ..Feeds::default() };
    }
    *st.live.lock().await = Some(Live { generation, session: Arc::new(session), events, input: None, can_use: false });
    Ok(info)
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

fn json_msg(v: serde_json::Value) -> InvokeResponseBody {
    let mut b = vec![to_page::JSON];
    b.extend_from_slice(v.to_string().as_bytes());
    InvokeResponseBody::Raw(b)
}

/// The line's events to the page, as they come
async fn pump(app: AppHandle, mut rx: mpsc::Receiver<Event>, events: Channel<InvokeResponseBody>, session: Arc<Session>, generation: u64) {
    let st = app.state::<App>();
    let mut ended = false;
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
            Event::SignIn { ok, left, why } => json_msg(json!({"type": "signIn", "ok": ok, "left": left, "why": why})),
            Event::Waiting { seconds } => json_msg(json!({"type": "waiting", "seconds": seconds})),
            Event::Go { can, width, height, codec, encoder } => {
                if let Some(l) = st.live.lock().await.as_mut().filter(|l| l.generation == generation) {
                    l.can_use = can == "use";
                }
                // (view: the Zirah draws at this window's size, if told it: CONTRACT.md "The app's window";
                // screens: it says what screens it has, and shows another one, or more in more windows)
                let view = session.offers.iter().any(|o| o == "view");
                let screens = session.offers.iter().any(|o| o == "screens");
                let go = json!({"type": "go", "can": can, "width": width, "height": height, "codec": codec, "encoder": encoder, "view": view, "screens": screens});
                if let Ok(mut f) = st.feeds.lock() {
                    if f.generation == generation {
                        f.go = Some(go.clone());
                    }
                }
                json_msg(go)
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
            Event::Ended { why } => {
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
    let mut live = st.live.lock().await;
    if live.as_ref().is_some_and(|l| l.generation == generation) {
        *live = None;
    }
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

async fn disconnect_now(st: &App) {
    if let Ok(mut f) = st.feeds.lock() {
        *f = Feeds::default();
    }
    let live = st.live.lock().await.take();
    if let Some(l) = live {
        if let Some(tx) = l.input {
            let _ = tx.send(Input::Bye).await;
            tokio::time::sleep(Duration::from_millis(80)).await;
        }
        drop(l.session);
    }
}

#[tauri::command]
async fn disconnect(app: AppHandle, st: State<'_, App>) -> Result<(), ()> {
    close_feeds(&app, 1);
    disconnect_now(&st).await;
    Ok(())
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
    f.channels[feed] = Some(events);
    Ok(json!({"feed": feed, "go": go, "screen": f.gave.get(feed).copied()}))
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
                feeds: StdMutex::new(Feeds::default()),
            });
            Ok(())
        })
        .invoke_handler(tauri::generate_handler![
            app_info,
            update_check,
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
            input,
            clipboard_to_zirah,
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
            // Quitting while connected: say bye, so the Zirah ends it at once
            if let tauri::RunEvent::Exit = event {
                let st = app.state::<App>();
                tauri::async_runtime::block_on(async {
                    let _ = tokio::time::timeout(Duration::from_millis(400), disconnect_now(&st)).await;
                });
            }
        });
}
