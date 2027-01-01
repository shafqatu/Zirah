//! A test client without a window, for trying a real Zirah (QEMU, a PC):
//! the app's side of the line and nothing else. Not part of the app.
//!
//!   probe pair ADDRESS CODE          pair with the six numbers on the Zirah's
//!                                    card, print the four words, wait for Pair;
//!                                    keeps both keys in ./probe-keys.json
//!   probe see ADDRESS [SECONDS]      come back with the saved keys, sign in
//!                                    with the password on stdin, take the
//!                                    picture for SECONDS (10), print what came
//!   probe stranger ADDRESS           a new key that never paired: must get
//!                                    no answer (the knock)
//!   probe back ADDRESS [SECONDS]     sign in (password on stdin), keep the
//!                                    come-back key, wait for the line to drop
//!                                    (block it on the Zirah meanwhile), come
//!                                    back with the key, take the picture for
//!                                    SECONDS (5), then try the used key again
//!                                    (must be refused) and leave with the new
//!   probe long ADDRESS [SECONDS]     the long-session run: sign in (password
//!                                    on stdin), the pointer moving and Shift
//!                                    every 5 s for SECONDS (28800); after a
//!                                    dropped line, back with the come-back key;
//!                                    after the Zirah's limit (time-up), signed in
//!                                    again; MIN lines a minute, SUMMARY at the end
//!
//! With see: PROBE_VIEW="WxH@S[;WxH@S…]" tells the app window's size in pixels
//! and its scale (VIEW, only if the Zirah offers it), the first 1 s after GO,
//! then one every PROBE_VIEW_EVERY (10) s; SCREEN then says how long after.
//! PROBE_SAVE=DIR keeps each set of exact tiles as it came (tiles-NNNNN.bin;
//! another window's feedN-tiles-NNNNN.bin). PROBE_SHOW="S[,S…][;…]" says
//! which screen each window shows (SHOW, "1": the app's window on the second;
//! "0,1": a second window), 3 s after GO, then every PROBE_SHOW_EVERY (8) s;
//! PROBE_POINT_FEED=N moves the pointer in window N's picture (PROBE_POINT_SIZE=WxH
//! its size, if not GO's; PROBE_CLICK=1 clicks where it ends).
//! PROBE_POINTS="F:X,Y[:B];…" instead puts the pointer on each spot of window F's
//! picture in turn, PROBE_POINT_WAIT ms (1500) apart, from PROBE_POINT_AT s (5)
//! after GO; ":B" clicks button B there (1 left, 3 right). Each says when (Unix
//! time), so the tile set saved after it (PROBE_SAVE, by the file's time) shows
//! where the pointer is in that window's picture. PROBE_VIEW_FEED=N sends the
//! VIEWs for window N.
//!
//! ADDRESS is ip:port (QEMU on the Mac: 127.0.0.1:14741). Built with the
//! system's libcrypto: on a Mac, ZIRAH_REMOTE_OPENSSL_LIB=$(brew --prefix openssl@3)/lib.
//! PROBE_TCP=PORT: the same line over TCP goes to that port instead of 443
//! (QEMU's forward of the guest's 443); give a UDP port nothing answers on to
//! see it go over TCP.
//! PROBE_LOCK=TAP_FOR,TYPE_AT (see, with PROBE_STILL=1): Shift every 5 s for
//! TAP_FOR seconds, then nothing, then the password and Enter at TYPE_AT.
//! PROBE_RELAY=HOST:PORT: see, back and stranger go through the Zirah's relay
//! there instead (ADDRESS is then not used); with PROBE_TCP, the relay's TCP
//! port is that one.
//!
//! The knock secret (CONTRACT.md "A knock of its own"): the probe keeps the
//! one its Zirah gives (at pairing, or at the first sign-in) in
//! ./probe-keys.json and knocks with it from then on. PROBE_OLD=1: as an app
//! from before 0.1.2 (the old knock, from the Zirah's public key, and no
//! secret taken; with a secret kept, that's going back to the old way).
//! PROBE_NO_GOT=1: keep a secret it's given, but never say so.
//!
//! With see, for the rules each way (the board A13): PROBE_NEVER=1 offers the
//! Zirah neither print nor send (the app's Never for it); PROBE_TAKE=KBPS takes
//! pages and Send-to files at about that speed (0: at once) and says what
//! came, PROBE_TAKE=refuse answers each `stopped` (Never chosen while in);
//! PROBE_FILE=MB drops a file of that size on the window PROBE_FILE_AT s (3)
//! after GO, at the line's own pace. PROBE_RAW=1 skips this end's own checks,
//! as a changed app's would be: what PROBE_CLIP, PROBE_FILE and the microphone
//! send goes whatever the Zirah said is off. PROBE_PICTURE=1 copies a picture
//! to the Zirah every 5 s and prints its word (CLIP SET). PROBE_LATE=SECS
//! reads nothing of pages or a file from the Zirah for that long first. PROBE_CLIP=TEXT copies TEXT to the
//! Zirah every 5 s from 4 s after GO (each with its own number on the end);
//! what the Zirah copies comes out as CLIPBOARD lines.
use std::io::Read;
use std::net::SocketAddr;
use std::sync::Arc;
use std::time::{Duration, Instant};
use zirah_remote::app::{Event, Input, Refused, Session, Zirah};
use zirah_remote::keys::{Identity, Peer};

// (see: when the last VIEW went, for SCREEN's "after")
static VIEW_AT: std::sync::Mutex<Option<Instant>> = std::sync::Mutex::new(None);

const KEEP: &str = "probe-keys.json";

#[derive(serde::Serialize, serde::Deserialize)]
struct Kept {
    me: String,
    zirah: Option<Zirah>,
}

fn kept() -> Kept {
    match std::fs::read_to_string(KEEP) {
        Ok(t) => serde_json::from_str(&t).expect("probe-keys.json"),
        Err(_) => Kept { me: Identity::generate().unwrap().to_json().unwrap(), zirah: None },
    }
}

/// The relay to go through (PROBE_RELAY), looked up here
fn relay() -> Option<SocketAddr> {
    use std::net::ToSocketAddrs;
    let r = std::env::var("PROBE_RELAY").ok().filter(|r| !r.is_empty())?;
    let a = r.to_socket_addrs().unwrap_or_else(|e| panic!("PROBE_RELAY {r}: {e}")).next();
    Some(a.unwrap_or_else(|| panic!("PROBE_RELAY {r}: no address")))
}

fn old() -> bool {
    std::env::var("PROBE_OLD").is_ok_and(|v| v == "1")
}

/// To the Zirah at `addr`, or through its relay (PROBE_RELAY)
async fn open(me: &Identity, addr: SocketAddr, peer: &Peer, name: &str) -> Result<Session, Refused> {
    let knocks = if old() { "the old way" } else if peer.knock.is_empty() { "the old way, taking a secret" } else { "with its own secret" };
    println!("knocking {knocks}");
    match (relay(), old()) {
        (Some(r), false) => Session::open_via(me, r, peer, name, "macos").await,
        (Some(r), true) => Session::open_via_from_before(me, r, peer, name, "macos").await,
        (None, false) => Session::open(me, addr, Some(peer), name, "macos").await,
        (None, true) => Session::open_from_before(me, addr, Some(peer), name, "macos").await,
    }
}

/// A knock secret given: kept with the pairing, then said (unless PROBE_NO_GOT=1;
/// at pairing, before the pairing connection is let go, as the app does)
async fn kept_knock(s: &Session, secret: zirah_remote::keys::KnockSecret, when: &str) {
    let mut k = kept();
    if let Some(z) = k.zirah.as_mut() {
        z.peer.knock = secret;
    }
    keep(&k);
    if std::env::var("PROBE_NO_GOT").is_ok_and(|v| v == "1") {
        println!("KNOCK SECRET given {when}, kept, NOT said");
    } else {
        let said = if when == "at pairing" { s.knock_got_at_pairing().await } else { s.knock_got().await }.is_ok();
        println!("KNOCK SECRET given {when}, kept{}", if said { ", said" } else { ", saying it failed" });
    }
}

/// A page or a file from the Zirah (PROBE_TAKE): read at about KBPS (0: at
/// once) and answered, or "refuse": stopped at once, answered `stopped`
fn take(s: Arc<Session>, got: u8, n: u32, what: String, mut from: zirah_remote::app::Incoming) {
    let how = std::env::var("PROBE_TAKE").unwrap_or_default();
    tokio::spawn(async move {
        if how.is_empty() || how == "refuse" {
            from.stop();
            let _ = s.got(got, n, false, "stopped").await;
            return println!("{what}: refused (stopped)");
        }
        let kbps: u64 = how.parse().unwrap_or(0);
        // PROBE_LATE=SECS: nothing read for that long, as the app's Ask reads
        // nothing until Accept (the Zirah waits carry::back::SEND_WAIT for a file)
        if let Some(late) = std::env::var("PROBE_LATE").ok().and_then(|v| v.parse::<u64>().ok()) {
            println!("{what}: nothing read for {late} s (as if waiting for Accept)");
            tokio::time::sleep(Duration::from_secs(late)).await;
        }
        let (t, mut total, mut buf) = (Instant::now(), 0u64, vec![0u8; 64 * 1024]);
        let whole = loop {
            match from.read(&mut buf).await {
                Ok(Some(k)) => total += k as u64,
                Ok(None) => break true,
                Err(e) => {
                    println!("{what}: cut after {} KB ({e})", total >> 10);
                    break false;
                }
            }
            if kbps > 0 {
                let due = Duration::from_secs_f64(total as f64 / (kbps as f64 * 1024.0));
                if due > t.elapsed() {
                    tokio::time::sleep(due - t.elapsed()).await;
                }
            }
        };
        // PROBE_GOT_LATE=SECS: had whole, said only that long after (as an app
        // slow to answer: the Zirah's part turned off meanwhile, the review's low 3)
        if let Some(late) = std::env::var("PROBE_GOT_LATE").ok().and_then(|v| v.parse::<u64>().ok()).filter(|_| whole) {
            println!("{what}: {} KB whole; saying so in {late} s", total >> 10);
            tokio::time::sleep(Duration::from_secs(late)).await;
        }
        let _ = s.got(got, n, whole, if whole { "" } else { "short" }).await;
        println!("{what}: {} KB in {:.1} s, {}", total >> 10, t.elapsed().as_secs_f64(), if whole { "whole" } else { "not whole" });
    });
}

fn keep(k: &Kept) {
    std::fs::write(KEEP, serde_json::to_string_pretty(k).unwrap()).unwrap();
}

#[tokio::main]
async fn main() {
    let args: Vec<String> = std::env::args().collect();
    let what = args.get(1).map(String::as_str).unwrap_or("");
    let addr: SocketAddr = match args.get(2).and_then(|a| a.parse().ok()) {
        Some(a) => a,
        None => {
            eprintln!("probe pair|see|stranger ADDRESS …");
            std::process::exit(2);
        }
    };
    if let Some(p) = std::env::var("PROBE_TCP").ok().and_then(|p| p.parse::<u16>().ok()) {
        zirah_remote::tcp::reach_tcp_on(p);
    }
    let (ver, ok) = zirah_remote::ossl::version();
    println!("libcrypto: {ver}{}", if ok { "" } else { " (too old)" });
    match what {
        "pair" => {
            let code = args.get(3).expect("the six numbers");
            let mut k = kept();
            let me = Identity::from_json(&k.me).unwrap();
            let s = match if old() { Session::open_from_before(&me, addr, None, "Probe", "macos").await } else { Session::open(&me, addr, None, "Probe", "macos").await } {
                Ok(s) => s,
                Err(e) => return println!("REFUSED {e:?}"),
            };
            println!("sealed over {}: {} {}; Zirah \"{}\" ({})", s.path.name(), s.group, s.cipher, s.zirah_name, s.zirah_system);
            match s.pair(code).await {
                Ok(w) => println!("WORDS {}", w.join(" ")),
                Err(e) => return println!("PAIR FAILED {e}"),
            }
            match s.pair_done().await {
                Ok(mut z) => {
                    println!("PAIRED, may {}", z.may);
                    let secret = std::mem::take(&mut z.peer.knock);
                    k.zirah = Some(z);
                    keep(&k);
                    if secret.is_empty() {
                        println!("NO KNOCK SECRET at pairing");
                    } else {
                        kept_knock(&s, secret, "at pairing").await;
                    }
                }
                Err(e) => println!("NOT PAIRED {e}"),
            }
        }
        "see" => {
            let k = kept();
            let me = Identity::from_json(&k.me).unwrap();
            let z = k.zirah.expect("pair first");
            let secs: u64 = args.get(3).and_then(|a| a.parse().ok()).unwrap_or(10);
            if std::env::var_os("PROBE_NEVER").is_some() {
                zirah_remote::desk::app_never_back(vec![z.peer.id()]);
                println!("NEVER: print and send not offered");
            }
            let mut pw = String::new();
            std::io::stdin().read_to_string(&mut pw).unwrap();
            let pw = pw.trim_end_matches(['\n', '\r']).to_string();
            let t0 = Instant::now();
            let s = match open(&me, addr, &z.peer, "Probe").await {
                Ok(s) => Arc::new(s),
                Err(e) => return println!("REFUSED {e:?}"),
            };
            println!("sealed in {} ms over {}: {} {}, rtt {:?}", t0.elapsed().as_millis(), s.path.name(), s.group, s.cipher, s.rtt());
            // PROBE_RAW=1: this end's own checks skipped, as a changed app's would be
            // (copies, files and the microphone sent whatever the Zirah said is off)
            if std::env::var_os("PROBE_RAW").is_some() {
                s.skip_own_checks();
                println!("RAW: this end's own checks skipped");
            }
            s.sign_in(&pw).await.unwrap();
            let (mut ev, input) = s.clone().run().await;
            let end = Instant::now() + Duration::from_secs(secs + 30);
            let (mut frames, mut keys, mut bytes, mut tiles, mut tile_bytes) = (0u32, 0u32, 0usize, 0u32, 0usize);
            let mut feed_frames = [0u32; 4];
            let mut live_at: Option<Instant> = None;
            let mut first_frame: Option<Duration> = None;
            let mut stats = serde_json::Value::Null;
            let mut typed = false;
            let mut codes_tried = 0usize;
            while Instant::now() < end {
                let e = match tokio::time::timeout(Duration::from_millis(500), ev.recv()).await {
                    Ok(Some(e)) => e,
                    Ok(None) => break,
                    Err(_) => {
                        if live_at.is_some_and(|t| t.elapsed() > Duration::from_secs(secs)) {
                            break;
                        }
                        continue;
                    }
                };
                match e {
                    Event::SignIn { ok, left, why, next } => {
                        println!("SIGN-IN ok={ok} left={left} next={next} {why}");
                        // PROBE_CODES=a,b,…: the second step's six numbers, tried in turn
                        // (worked out just before from the secret: each is good for ~60 s)
                        if next == "code" {
                            let codes = std::env::var("PROBE_CODES").unwrap_or_default();
                            match codes.split(',').filter(|c| !c.is_empty()).nth(codes_tried) {
                                Some(c) => {
                                    codes_tried += 1;
                                    println!("CODE {c}");
                                    if let Err(e) = s.code(c).await {
                                        println!("CODE not sent: {e}");
                                    }
                                }
                                None => println!("CODE none left to try"),
                            }
                        }
                    }
                    Event::Waiting { seconds } => println!("WAITING {seconds} s (a question on the Zirah's screen)"),
                    Event::Go { can, width, height, codec, encoder } => {
                        println!("GO can={can} {width}x{height} {codec} by {encoder}");
                        // (what's for work now, and what the Zirah's rules keep off)
                        println!("DESK {:?} OFF {:?}", s.desk_now(), s.turned_off());
                        live_at = Some(Instant::now());
                        // PROBE_CLIP=TEXT: this computer's copy, to the Zirah, again and again
                        if let Ok(text) = std::env::var("PROBE_CLIP") {
                            let input = input.clone();
                            tokio::spawn(async move {
                                tokio::time::sleep(Duration::from_secs(4)).await;
                                for i in 1u32.. {
                                    if input.send(Input::Clipboard(format!("{text} {i}"))).await.is_err() {
                                        return;
                                    }
                                    println!("COPIED to the Zirah: “{text} {i}”");
                                    tokio::time::sleep(Duration::from_secs(5)).await;
                                }
                            });
                        }
                        // PROBE_PICTURE=1: a picture copied here, to the Zirah, again and again
                        // (its word comes back as CLIP SET; the review's M1)
                        if std::env::var_os("PROBE_PICTURE").is_some() {
                            let input = input.clone();
                            tokio::spawn(async move {
                                tokio::time::sleep(Duration::from_secs(6)).await;
                                // (a real PNG, 64×48 of one blue: the Zirah reads each one
                                // and writes it again, so a made-up one gets ok=false)
                                let png = b"\x89PNG\r\n\x1a\n\x00\x00\x00\x0dIHDR\x00\x00\x00\x40\x00\x00\x00\x30\x08\x06\x00\x00\x00\xa1\x4b\x7c\x1f\
\x00\x00\x00\x53IDAT\x78\xda\xed\xd0\x31\x01\x00\x00\x04\x00\x30\x71\xa4\x93\x53\x2b\x7a\xb0\x63\x05\x16\x59\x3d\x9f\x85\
\x00\x01\x02\x04\x08\x10\x20\x40\x80\x00\x01\x02\x04\x08\x10\x20\x40\x80\x00\x01\x02\x04\x08\x10\x20\x40\x80\x00\x01\x02\x04\
\x08\x10\x20\x40\x80\x00\x01\x02\x04\x08\x10\x20\x40\x80\x00\x01\x02\x04\x08\x10\x70\xcf\x02\xa0\xc1\x5d\xa5\x22\x74\xa8\x76\
\x00\x00\x00\x00IEND\xae\x42\x60\x82".to_vec();
                                for n in 1u32.. {
                                    if input.send(Input::Clip { n, what: 2, data: png.clone() }).await.is_err() {
                                        return;
                                    }
                                    println!("PICTURE {n} copied to the Zirah");
                                    tokio::time::sleep(Duration::from_secs(5)).await;
                                }
                            });
                        }
                        // PROBE_FILE=MB: a file dropped on the window, a while after GO
                        if let Some(mb) = std::env::var("PROBE_FILE").ok().and_then(|v| v.parse::<u64>().ok()) {
                            let s = s.clone();
                            let at: u64 = std::env::var("PROBE_FILE_AT").ok().and_then(|v| v.parse().ok()).unwrap_or(3);
                            tokio::spawn(async move {
                                use tokio::io::AsyncReadExt as _;
                                tokio::time::sleep(Duration::from_secs(at)).await;
                                let size = mb << 20;
                                let t = Instant::now();
                                let last = std::sync::atomic::AtomicU64::new(0);
                                let r = s
                                    .send_file(1, "probe-file.bin", size, tokio::io::repeat(0x5a).take(size), |n| {
                                        // (every 8 MB)
                                        if n >> 23 != last.swap(n, std::sync::atomic::Ordering::Relaxed) >> 23 {
                                            println!("FILE going: {} MB", n >> 20);
                                        }
                                    }, &std::sync::atomic::AtomicBool::new(false))
                                    .await;
                                println!("FILE sent {mb} MB: {r:?} after {:.1} s", t.elapsed().as_secs_f64());
                            });
                        }
                        // The app window's sizes (PROBE_VIEW), one after another
                        if let Ok(list) = std::env::var("PROBE_VIEW") {
                            let input = input.clone();
                            let every: u64 = std::env::var("PROBE_VIEW_EVERY").ok().and_then(|s| s.parse().ok()).unwrap_or(10);
                            let feed: u8 = std::env::var("PROBE_VIEW_FEED").ok().and_then(|s| s.parse().ok()).unwrap_or(0);
                            let views: Vec<(u32, u32, f64)> = list
                                .split(';')
                                .filter_map(|v| {
                                    let (size, scale) = v.split_once('@')?;
                                    let (w, h) = size.split_once('x')?;
                                    Some((w.parse().ok()?, h.parse().ok()?, scale.parse().ok()?))
                                })
                                .collect();
                            tokio::spawn(async move {
                                tokio::time::sleep(Duration::from_secs(1)).await;
                                for (i, (width, height, scale)) in views.into_iter().enumerate() {
                                    if i > 0 {
                                        tokio::time::sleep(Duration::from_secs(every)).await;
                                    }
                                    VIEW_AT.lock().unwrap().replace(Instant::now());
                                    if input.send(Input::View { feed, width, height, scale }).await.is_err() {
                                        return;
                                    }
                                    if feed == 0 {
                                        println!("VIEW {width}x{height}@{scale}");
                                    } else {
                                        println!("VIEW {width}x{height}@{scale} for window {feed}");
                                    }
                                }
                            });
                        }
                        // (zrs, 31 Dec) PROBE_SHOW="S[,S…][;…]": the screen each window shows
                        // (SHOW), 3 s after GO and then every PROBE_SHOW_EVERY s (8); "1" is
                        // the app's window on the second screen, "0,1" two windows
                        if let Ok(list) = std::env::var("PROBE_SHOW") {
                            let input = input.clone();
                            let every: u64 = std::env::var("PROBE_SHOW_EVERY").ok().and_then(|s| s.parse().ok()).unwrap_or(8);
                            let shows: Vec<Vec<u8>> = list.split(';').map(|v| v.split(',').filter_map(|n| n.trim().parse().ok()).collect()).collect();
                            tokio::spawn(async move {
                                tokio::time::sleep(Duration::from_secs(3)).await;
                                for (i, feeds) in shows.into_iter().enumerate() {
                                    if i > 0 {
                                        tokio::time::sleep(Duration::from_secs(every)).await;
                                    }
                                    println!("SHOW {feeds:?}");
                                    if input.send(Input::Show(feeds)).await.is_err() {
                                        return;
                                    }
                                }
                            });
                        }
                        // The whole picture again after 2 s (as the app does when its
                        // decoder fails): a second whole frame should come
                        {
                            let input = input.clone();
                            tokio::spawn(async move {
                                tokio::time::sleep(Duration::from_secs(2)).await;
                                if input.send(Input::Refresh { feed: 0 }).await.is_ok() {
                                    println!("ASKED for the whole picture");
                                }
                            });
                        }
                        // PROBE_LOCK=TAP_FOR,TYPE_AT (the lock rule, W7): Shift every 5 s
                        // until TAP_FOR seconds (the Zirah mustn't lock meanwhile), then
                        // nothing (it locks after its own lock time), and at TYPE_AT
                        // seconds the password and Enter, as keys (it unlocks)
                        if let Some((tap_for, type_at)) = std::env::var("PROBE_LOCK").ok().and_then(|v| {
                            let (a, b) = v.split_once(',')?;
                            Some((a.parse::<u64>().ok()?, b.parse::<u64>().ok()?))
                        }) {
                            let input = input.clone();
                            let pw = pw.clone();
                            tokio::spawn(async move {
                                let t0 = Instant::now();
                                let tap = |code: u16, down: bool| Input::Key { code, down };
                                while t0.elapsed() < Duration::from_secs(tap_for) {
                                    tokio::time::sleep(Duration::from_secs(5)).await;
                                    if input.send(tap(42, true)).await.is_err() || input.send(tap(42, false)).await.is_err() {
                                        return;
                                    }
                                }
                                println!("TAPPED Shift every 5 s for {tap_for} s; nothing from now");
                                tokio::time::sleep(Duration::from_secs(type_at.saturating_sub(tap_for))).await;
                                // (evdev codes; the password itself is never printed)
                                const ROW: &str = "qwertyuiop\0asdfghjkl\0zxcvbnm";
                                let mut n = 0;
                                for c in pw.chars() {
                                    let lower = c.to_ascii_lowercase();
                                    let code = match lower {
                                        '1'..='9' => Some(lower as u16 - '1' as u16 + 2),
                                        '0' => Some(11),
                                        _ => ROW.find(lower).map(|i| match i {
                                            0..=9 => 16 + i as u16,
                                            11..=19 => 30 + (i - 11) as u16,
                                            _ => 44 + (i - 21) as u16,
                                        }),
                                    };
                                    let Some(code) = code else { return println!("TYPE: a character without a key here") };
                                    let shift = c.is_ascii_uppercase();
                                    if shift {
                                        let _ = input.send(tap(42, true)).await;
                                    }
                                    let _ = input.send(tap(code, true)).await;
                                    let _ = input.send(tap(code, false)).await;
                                    if shift {
                                        let _ = input.send(tap(42, false)).await;
                                    }
                                    n += 1;
                                    tokio::time::sleep(Duration::from_millis(60)).await;
                                }
                                let _ = input.send(tap(28, true)).await;
                                let _ = input.send(tap(28, false)).await;
                                println!("TYPED the password ({n} keys) and Enter at {} s", t0.elapsed().as_secs());
                            });
                        }
                        // Input from the start: the pointer along the dock and back for the
                        // whole run (the dock's hover changes the screen: frames), ending at
                        // MOVE_TO, where the Zirah's own screenshot should show the pointer
                        // (PROBE_PUSH=1: also when it may only see, which the Zirah must ignore;
                        // PROBE_STILL=1: never, to use the Zirah's own screen meanwhile)
                        // (PROBE_POINTS: spot after spot, in any window's picture)
                        if let Ok(list) = std::env::var("PROBE_POINTS") {
                            let input = input.clone();
                            let wait: u64 = std::env::var("PROBE_POINT_WAIT").ok().and_then(|s| s.parse().ok()).unwrap_or(1500);
                            let at: u64 = std::env::var("PROBE_POINT_AT").ok().and_then(|s| s.parse().ok()).unwrap_or(5);
                            let steps: Vec<(u8, i32, i32, u8)> = list
                                .split(';')
                                .filter_map(|s| {
                                    let mut p = s.trim().split(':');
                                    let feed = p.next()?.trim().parse().ok()?;
                                    let (x, y) = p.next()?.split_once(',')?;
                                    let b = p.next().and_then(|b| b.trim().parse().ok()).unwrap_or(0);
                                    Some((feed, x.trim().parse().ok()?, y.trim().parse().ok()?, b))
                                })
                                .collect();
                            tokio::spawn(async move {
                                tokio::time::sleep(Duration::from_secs(at)).await;
                                for (i, (feed, x, y, b)) in steps.into_iter().enumerate() {
                                    if input.send(Input::Pointer { feed, x, y }).await.is_err() {
                                        return;
                                    }
                                    let unix = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.as_secs_f64()).unwrap_or(0.0);
                                    if b != 0 {
                                        tokio::time::sleep(Duration::from_millis(150)).await;
                                        let _ = input.send(Input::Button { button: b, down: true }).await;
                                        tokio::time::sleep(Duration::from_millis(80)).await;
                                        let _ = input.send(Input::Button { button: b, down: false }).await;
                                        println!("POINT {i} window {feed} at {x},{y}, button {b} clicked, t={unix:.3}");
                                    } else {
                                        println!("POINT {i} window {feed} at {x},{y}, t={unix:.3}");
                                    }
                                    tokio::time::sleep(Duration::from_millis(wait)).await;
                                }
                                println!("POINTS done");
                            });
                        }
                        if (can == "use" || std::env::var_os("PROBE_PUSH").is_some())
                            && std::env::var_os("PROBE_STILL").is_none()
                            && std::env::var_os("PROBE_POINTS").is_none()
                        {
                            let input = input.clone();
                            // (PROBE_POINT_SIZE=WxH: that window's picture, if not GO's size)
                            let (w, h) = std::env::var("PROBE_POINT_SIZE")
                                .ok()
                                .and_then(|s| s.split_once('x').and_then(|(a, b)| Some((a.parse().ok()?, b.parse().ok()?))))
                                .unwrap_or((width as i32, height as i32));
                            // (PROBE_POINT_FEED=N: in that window's picture, the screen it shows)
                            let feed: u8 = std::env::var("PROBE_POINT_FEED").ok().and_then(|s| s.parse().ok()).unwrap_or(0);
                            tokio::spawn(async move {
                                tokio::time::sleep(Duration::from_millis(500)).await;
                                let t0 = Instant::now();
                                while t0.elapsed() < Duration::from_secs(secs.saturating_sub(2)) {
                                    let f = (t0.elapsed().as_millis() % 4000) as i32;
                                    let x = w * 28 / 100 + (w * 44 / 100) * (if f < 2000 { f } else { 4000 - f }) / 2000;
                                    if input.send(Input::Pointer { feed, x, y: h - 40 }).await.is_err() {
                                        return;
                                    }
                                    tokio::time::sleep(Duration::from_millis(16)).await;
                                }
                                let _ = input.send(Input::Pointer { feed, x: w / 2, y: h / 3 }).await;
                                println!("MOVED the pointer, ending at {},{}", w / 2, h / 3);
                                // (PROBE_CLICK=1: and a left click there)
                                if std::env::var_os("PROBE_CLICK").is_some() {
                                    tokio::time::sleep(Duration::from_millis(200)).await;
                                    let _ = input.send(Input::Button { button: 1, down: true }).await;
                                    tokio::time::sleep(Duration::from_millis(80)).await;
                                    let _ = input.send(Input::Button { button: 1, down: false }).await;
                                    println!("CLICKED there");
                                }
                            });
                        }
                    }
                    Event::Frame { feed, key, data, number } => {
                        frames += 1;
                        feed_frames[(feed as usize).min(3)] += 1;
                        keys += key as u32;
                        bytes += data.len();
                        // (PROBE_SAVE: each window's H.264 one after the other in
                        // feedN.h264, and each frame's number, time and changed
                        // rectangles in frames.txt)
                        if let Some(dir) = std::env::var_os("PROBE_SAVE") {
                            if data.len() >= 2 {
                                let count = u16::from_be_bytes([data[0], data[1]]) as usize;
                                let at = 2 + count * 8;
                                if data.len() >= at {
                                    use std::io::Write;
                                    let dir = std::path::Path::new(&dir);
                                    let open = |name: String| std::fs::OpenOptions::new().create(true).append(true).open(dir.join(name));
                                    if let Ok(mut f) = open(format!("feed{feed}.h264")) {
                                        let _ = f.write_all(&data[at..]);
                                    }
                                    let rects: Vec<String> = (0..count)
                                        .map(|i| {
                                            let u = |j: usize| u16::from_be_bytes([data[2 + i * 8 + j], data[3 + i * 8 + j]]);
                                            format!("{},{},{}x{}", u(0), u(2), u(4), u(6))
                                        })
                                        .collect();
                                    let unix = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.as_secs_f64()).unwrap_or(0.0);
                                    if let Ok(mut f) = open("frames.txt".into()) {
                                        let _ = writeln!(f, "{feed} {number} {} {unix:.3} {}", key as u8, rects.join(" "));
                                    }
                                }
                            }
                        }
                        if first_frame.is_none() {
                            first_frame = live_at.map(|t| t.elapsed());
                        }
                        // A key once the picture comes: Shift, which changes nothing on the screen
                        if !typed && frames > 5 {
                            typed = true;
                            let _ = input.send(Input::Key { code: 42, down: true }).await;
                            let _ = input.send(Input::Key { code: 42, down: false }).await;
                        }
                    }
                    Event::Tiles { feed, body: d } => {
                        tiles += 1;
                        tile_bytes += d.len();
                        if let Some(dir) = std::env::var_os("PROBE_SAVE") {
                            // (the app's own window's as before; the others' by their feed)
                            let name = if feed == 0 { format!("tiles-{tiles:05}.bin") } else { format!("feed{feed}-tiles-{tiles:05}.bin") };
                            let _ = std::fs::write(std::path::Path::new(&dir).join(name), &d);
                        }
                    }
                    Event::Screens(v) => println!("SCREENS {v}"),
                    Event::Screen { feed, width, height } => {
                        let after = VIEW_AT
                            .lock()
                            .unwrap()
                            .map(|t| format!(" ({} ms after the VIEW)", t.elapsed().as_millis()))
                            .unwrap_or_default();
                        if feed == 0 {
                            println!("SCREEN {width}x{height}{after}");
                        } else {
                            println!("SCREEN {width}x{height} in window {feed}{after}");
                        }
                    }
                    Event::ComeBackKey { seconds, .. } => println!("COME-BACK KEY for {seconds} s"),
                    Event::Ends { seconds } => println!("ENDS in {seconds} s"),
                    Event::Clipboard(t) => println!("CLIPBOARD from the Zirah: {} chars, “{}”", t.chars().count(), t.chars().take(40).collect::<String>()),
                    Event::ComeBack { .. } => {}
                    Event::Knock { secret } => kept_knock(&s, secret, "at sign-in").await,
                    Event::Stats(v) => {
                        if std::env::var_os("PROBE_STATS").is_some() {
                            println!("stats {v}");
                        }
                        stats = v
                    }
                    Event::Ended { why } => {
                        println!("ENDED {why}");
                        break;
                    }
                    // (1 Jan 2027, one pointer) POINTER_LOOK: printed; the shapes saved with PROBE_SAVE
                    Event::Pointer { feed, look } => {
                        let u = |i: usize| u16::from_be_bytes([look[i], look[i + 1]]);
                        let t = live_at.map(|t| t.elapsed().as_millis()).unwrap_or(0);
                        match look[0] {
                            0 => println!("POINTER none (window {feed}, {t} ms)"),
                            1 => {
                                let png = &look[11..];
                                println!("POINTER shape {}x{} hot {},{} scale {}/120 png {} B (window {feed}, {t} ms)", u(1), u(3), u(5), u(7), u(9), png.len());
                                if let Some(dir) = std::env::var_os("PROBE_SAVE") {
                                    static N: std::sync::atomic::AtomicU32 = std::sync::atomic::AtomicU32::new(0);
                                    let n = N.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
                                    let _ = std::fs::write(std::path::Path::new(&dir).join(format!("pointer-{n:03}.png")), png);
                                }
                            }
                            2 => println!("POINTER drawn (window {feed}, {t} ms)"),
                            3 => println!("POINTER elsewhere {},{} (window {feed}, {t} ms)", u(1), u(3)),
                            _ => println!("POINTER here (window {feed}, {t} ms)"),
                        }
                    }
                    Event::TurnedOff(v) => println!("TURNED OFF {v:?}; desk now {:?}", s.desk_now()),
                    Event::FileGot { n, ok, why } => println!("FILE GOT n={n} ok={ok} {why}"),
                    Event::ClipSet { n, ok } => println!("CLIP SET n={n} ok={ok}"),
                    // PROBE_TAKE: pages and Send-to files from the Zirah, read and answered
                    Event::Print { n, title, copies, from } => take(s.clone(), zirah_remote::wire::kind::PRINT_GOT, n, format!("PAGES “{title}” ×{copies}"), from),
                    Event::Sent { n, name, size, from } => take(s.clone(), zirah_remote::wire::kind::SEND_GOT, n, format!("SENT “{name}” {size} B"), from),
                    // (what's for work: nothing the probe looks at)
                    _ => {}
                }
                if live_at.is_some_and(|t| t.elapsed() > Duration::from_secs(secs)) {
                    break;
                }
            }
            let _ = input.send(Input::Bye).await;
            let live = live_at.map(|t| t.elapsed().as_secs_f64()).unwrap_or(0.0);
            println!("FRAMES {frames} ({keys} whole), {} KB in {live:.1} s; first after {:?}", bytes / 1024, first_frame);
            if feed_frames[1..].iter().any(|&n| n > 0) {
                println!("FRAMES by window {feed_frames:?}");
            }
            println!("TILES {tiles} sets, {} KB", tile_bytes / 1024);
            println!("STATS {stats}");
            tokio::time::sleep(Duration::from_millis(300)).await;
        }
        "back" => {
            let k = kept();
            let me = Identity::from_json(&k.me).unwrap();
            let z = k.zirah.expect("pair first");
            let secs: u64 = args.get(3).and_then(|a| a.parse().ok()).unwrap_or(5);
            let mut pw = String::new();
            std::io::stdin().read_to_string(&mut pw).unwrap();
            let pw = pw.trim_end_matches(['\n', '\r']).to_string();
            let s = match open(&me, addr, &z.peer, "Probe").await {
                Ok(s) => Arc::new(s),
                Err(e) => return println!("REFUSED {e:?}"),
            };
            println!("OFFERS {:?}", s.offers);
            s.sign_in(&pw).await.unwrap();
            drop(pw);
            let (mut ev, _input) = s.clone().run().await;
            // In, a key, frames; then wait (up to 3 minutes) for the line to drop
            let mut key: Option<(String, u32)> = None;
            let mut frames = 0u32;
            let dropped_at = loop {
                match tokio::time::timeout(Duration::from_secs(180), ev.recv()).await {
                    Ok(Some(Event::Go { can, .. })) => println!("GO can={can}"),
                    Ok(Some(Event::SignIn { ok, next, .. })) => {
                        println!("SIGN-IN ok={ok} next={next}");
                        // (the second step at the first sign-in: PROBE_CODES' first)
                        if next == "code" {
                            let c = std::env::var("PROBE_CODES").unwrap_or_default();
                            let c = c.split(',').next().unwrap_or("").to_string();
                            println!("CODE {c}");
                            let _ = s.code(&c).await;
                        }
                    }
                    Ok(Some(Event::ComeBackKey { key: k, seconds })) => {
                        // PROBE_NO_ACK=1: never say it got here (the Zirah must not keep it then)
                        let ack = std::env::var("PROBE_NO_ACK").map_or(true, |v| v != "1");
                        if ack {
                            s.got_back_key().await.unwrap();
                        }
                        println!("KEY for {seconds} s{}", if ack { ", said got" } else { ", NOT said got" });
                        key = Some((k.0.clone(), seconds));
                    }
                    Ok(Some(Event::Frame { .. })) => {
                        frames += 1;
                        if frames == 1 {
                            println!("FRAMES coming; block the line now");
                        }
                    }
                    Ok(Some(Event::Ends { seconds })) => println!("ENDS in {seconds} s"),
                    Ok(Some(Event::Ended { why })) => {
                        println!("ENDED {why}");
                        break Instant::now();
                    }
                    Ok(Some(_)) => {}
                    _ => return println!("NO DROP within 3 minutes"),
                }
            };
            let Some((key, _)) = key else { return println!("NO KEY was given") };
            // Come back: a new connection every 2 s until one is taken
            let mut tries = 0;
            let back = loop {
                tries += 1;
                if dropped_at.elapsed() > Duration::from_secs(600) {
                    return println!("NOT BACK in 10 minutes");
                }
                let open = tokio::time::timeout(Duration::from_secs(4), open(&me, addr, &z.peer, "Probe")).await;
                let Ok(Ok(b)) = open else {
                    tokio::time::sleep(Duration::from_secs(2)).await;
                    continue;
                };
                let b = Arc::new(b);
                b.come_back(&key, false).await.unwrap();
                break b;
            };
            let (mut ev, input) = back.clone().run().await;
            let (mut frames, mut keys, mut new_key) = (0u32, 0u32, None);
            let mut live_at = None;
            while live_at.map_or(true, |t: Instant| t.elapsed() < Duration::from_secs(secs)) {
                match tokio::time::timeout(Duration::from_secs(15), ev.recv()).await {
                    Ok(Some(Event::ComeBack { ok, why })) => {
                        println!("COME-BACK ok={ok} {why} after {:.1} s, try {tries}", dropped_at.elapsed().as_secs_f64());
                        if !ok {
                            return;
                        }
                    }
                    Ok(Some(Event::Go { can, .. })) => {
                        println!("GO again can={can}");
                        live_at = Some(Instant::now());
                    }
                    Ok(Some(Event::ComeBackKey { key: k, .. })) => {
                        back.got_back_key().await.unwrap();
                        new_key = Some(k.0.clone());
                    }
                    Ok(Some(Event::Frame { key: whole, .. })) => {
                        frames += 1;
                        keys += whole as u32;
                    }
                    Ok(Some(Event::Ends { seconds })) => println!("ENDS again in {seconds} s"),
                    Ok(Some(Event::Ended { why })) => return println!("ENDED again {why}"),
                    Ok(Some(_)) => {}
                    _ => break,
                }
            }
            println!("BACK: {frames} frames ({keys} whole) in {secs} s; a new key: {}", new_key.as_ref().is_some_and(|k| *k != key));
            // The used key, again, on another connection: must be refused
            if let Ok(o) = open(&me, addr, &z.peer, "Probe").await {
                let o = Arc::new(o);
                o.come_back(&key, false).await.unwrap();
                let (mut ev2, i2) = o.clone().run().await;
                while let Ok(Some(e)) = tokio::time::timeout(Duration::from_secs(10), ev2.recv()).await {
                    if let Event::ComeBack { ok, why } = e {
                        println!("USED KEY again: ok={ok} {why}");
                        break;
                    }
                }
                let _ = i2.send(Input::Bye).await;
            }
            // Leave, as Leave does while coming back: the new key with leave
            let _ = input.send(Input::Bye).await;
            tokio::time::sleep(Duration::from_millis(500)).await;
            println!("LEFT");
        }
        "long" => {
            // The long-session run (CONTRACT.md "Long days"; 0.9.13's 8-hour run):
            // sign in, keep the picture moving (the pointer along the dock and
            // back) and press Shift every 5 s for SECONDS; after a dropped line,
            // come back with the come-back key and carry on. A line a minute
            // (MIN), each event as it comes (t= seconds since the start), and
            // SUMMARY at the end. The run itself judges nothing: long.sh does.
            let k = kept();
            let me = Identity::from_json(&k.me).unwrap();
            let z = k.zirah.expect("pair first");
            let secs: u64 = args.get(3).and_then(|a| a.parse().ok()).unwrap_or(28800);
            let mut pw = String::new();
            std::io::stdin().read_to_string(&mut pw).unwrap();
            let pw = pw.trim_end_matches(['\n', '\r']).to_string();
            let t0 = Instant::now();
            let at = move || t0.elapsed().as_secs();
            let end = t0 + Duration::from_secs(secs);
            let mut s = match open(&me, addr, &z.peer, "Probe").await {
                Ok(s) => Arc::new(s),
                Err(e) => return println!("REFUSED {e:?}"),
            };
            println!("t={} sealed over {}: {} {}", at(), s.path.name(), s.group, s.cipher);
            s.sign_in(&pw).await.unwrap();
            let mut signed = Instant::now();
            let mut said: Option<(Instant, u32)> = None;
            let mut key: Option<String> = None;
            let (mut frames_all, mut frames_min, mut minutes, mut empty, mut away_minutes) = (0u64, 0u64, 0u64, 0u64, 0u64);
            let (mut drops, mut backs, mut time_ups) = (0u32, 0u32, 0u32);
            let (mut fps_low, mut fps_sum, mut counted) = (f64::MAX, 0f64, 0u64);
            let mut stats = serde_json::Value::Null;
            let mut ends: Vec<u32> = Vec::new();
            let mut away = true; // (until GO, and while coming back: those minutes aren't empty ones)
            let mut tick = tokio::time::interval(Duration::from_secs(60));
            tick.set_missed_tick_behavior(tokio::time::MissedTickBehavior::Delay);
            tick.tick().await;
            let finished = 'sessions: loop {
                let (mut ev, input) = s.clone().run().await;
                let mut pump: Option<tokio::task::JoinHandle<()>> = None;
                let ended = loop {
                    let left = end.saturating_duration_since(Instant::now());
                    if left.is_zero() {
                        if let Some(p) = pump.take() {
                            p.abort();
                        }
                        let _ = input.send(Input::Bye).await;
                        tokio::time::sleep(Duration::from_millis(500)).await;
                        break 'sessions String::from("done");
                    }
                    tokio::select! {
                        _ = tick.tick() => {
                            minutes += 1;
                            let got = frames_min as f64 / 60.0;
                            println!("MIN {minutes} t={} frames={frames_min} fps={got:.1} zirah-fps={} kbps={} rtt={} loss={}{}", at(),
                                stats.get("fps").cloned().unwrap_or_default(), stats.get("gotKbps").cloned().unwrap_or_default(),
                                stats.get("rttMs").cloned().unwrap_or_default(), stats.get("loss").cloned().unwrap_or_default(),
                                if away { " (away)" } else { "" });
                            if away {
                                away_minutes += 1;
                            } else {
                                if frames_min == 0 {
                                    empty += 1;
                                }
                                fps_low = fps_low.min(got);
                                fps_sum += got;
                                counted += 1;
                            }
                            frames_min = 0;
                        }
                        _ = tokio::time::sleep(left) => {}
                        e = ev.recv() => match e {
                            Some(Event::Go { can, width, height, .. }) => {
                                println!("t={} GO can={can} {width}x{height}", at());
                                away = false;
                                if let Some(p) = pump.take() {
                                    p.abort();
                                }
                                let input = input.clone();
                                let (w, h) = (width as i32, height as i32);
                                pump = Some(tokio::spawn(async move {
                                    let t = Instant::now();
                                    let mut keyed = Instant::now();
                                    loop {
                                        let f = (t.elapsed().as_millis() % 4000) as i32;
                                        let x = w * 28 / 100 + (w * 44 / 100) * (if f < 2000 { f } else { 4000 - f }) / 2000;
                                        if input.send(Input::Pointer { feed: 0, x, y: h - 40 }).await.is_err() {
                                            return;
                                        }
                                        if keyed.elapsed() >= Duration::from_secs(5) {
                                            keyed = Instant::now();
                                            if input.send(Input::Key { code: 42, down: true }).await.is_err()
                                                || input.send(Input::Key { code: 42, down: false }).await.is_err()
                                            {
                                                return;
                                            }
                                        }
                                        tokio::time::sleep(Duration::from_millis(33)).await;
                                    }
                                }));
                            }
                            Some(Event::Frame { .. }) => {
                                frames_all += 1;
                                frames_min += 1;
                            }
                            Some(Event::Stats(v)) => stats = v,
                            Some(Event::ComeBackKey { key: k, seconds }) => {
                                let _ = s.got_back_key().await;
                                key = Some(k.0.clone());
                                println!("t={} KEY for {seconds} s", at());
                            }
                            Some(Event::ComeBack { ok, why }) => {
                                println!("t={} COME-BACK ok={ok} {why}", at());
                                if !ok {
                                    break 'sessions format!("come-back refused ({why})");
                                }
                                backs += 1;
                            }
                            Some(Event::Ends { seconds }) => {
                                println!("t={} ENDS in {seconds} s", at());
                                ends.push(seconds);
                                said = Some((Instant::now(), seconds));
                            }
                            Some(Event::SignIn { ok, why, next, .. }) => {
                                println!("t={} SIGN-IN ok={ok} next={next} {why}", at());
                                if !ok || next == "code" {
                                    break 'sessions format!("sign-in ok={ok} next={next} {why}");
                                }
                            }
                            Some(Event::Ended { why }) => break why,
                            Some(_) => {}
                            None => break String::from("lost: closed"),
                        }
                    }
                };
                if let Some(p) = pump.take() {
                    p.abort();
                }
                println!("t={} ENDED {ended}", at());
                // The Zirah's limit: a new session, with the password, as a person would
                if ended == "time-up" {
                    time_ups += 1;
                    let late = said.map(|(t, n)| t.elapsed().as_secs_f64() - n as f64);
                    println!(
                        "t={} TIME-UP {:.0} s after signing in; {} the last ENDS said",
                        at(),
                        signed.elapsed().as_secs_f64(),
                        late.map_or("no ENDS came, so not as".into(), |l| format!("{l:+.1} s from what"))
                    );
                    if end.saturating_duration_since(Instant::now()) < Duration::from_secs(60) {
                        break 'sessions String::from("done (at the limit)");
                    }
                    key = None;
                    said = None;
                    away = true;
                    s = match open(&me, addr, &z.peer, "Probe").await {
                        Ok(n) => Arc::new(n),
                        Err(e) => break 'sessions format!("signing in again refused ({e:?})"),
                    };
                    if let Err(e) = s.sign_in(&pw).await {
                        break 'sessions format!("signing in again failed ({e})");
                    }
                    signed = Instant::now();
                    println!("t={} SIGNED IN AGAIN", at());
                    continue 'sessions;
                }
                // Only a dropped line comes back; the Zirah ending it otherwise (stopped…) ends the run
                if !ended.starts_with("lost") {
                    break 'sessions format!("ended by the Zirah ({ended})");
                }
                let Some(k) = key.take() else { break 'sessions String::from("dropped, with no come-back key") };
                drops += 1;
                away = true;
                let dropped = Instant::now();
                let mut tries = 0u32;
                s = loop {
                    tries += 1;
                    if Instant::now() >= end {
                        break 'sessions String::from("done (while coming back)");
                    }
                    if dropped.elapsed() > Duration::from_secs(600) {
                        break 'sessions String::from("not back within 10 minutes");
                    }
                    let Ok(Ok(b)) = tokio::time::timeout(Duration::from_secs(4), open(&me, addr, &z.peer, "Probe")).await else {
                        tokio::time::sleep(Duration::from_secs(2)).await;
                        continue;
                    };
                    let b = Arc::new(b);
                    if b.come_back(&k, false).await.is_err() {
                        continue;
                    }
                    println!("t={} BACK on try {tries}, {:.1} s after the drop was seen", at(), dropped.elapsed().as_secs_f64());
                    break b;
                };
            };
            let avg = if counted > 0 { fps_sum / counted as f64 } else { 0.0 };
            let low = if counted > 0 { fps_low } else { 0.0 };
            println!(
                "SUMMARY t={} end={finished} frames={frames_all} minutes={minutes} empty_minutes={empty} away_minutes={away_minutes} fps_avg={avg:.1} fps_lowest_minute={low:.1} drops={drops} come_backs={backs} time_ups={time_ups} ends={ends:?}",
                at()
            );
        }
        "stranger" => {
            let me = Identity::generate().unwrap();
            let k = kept();
            let peer = k.zirah.map(|z| z.peer);
            let t0 = Instant::now();
            let tried = match (relay(), peer.as_ref()) {
                (Some(r), Some(p)) => Session::open_via(&me, r, p, "Stranger", "linux").await,
                _ => Session::open(&me, addr, peer.as_ref(), "Stranger", "linux").await,
            };
            match tried {
                Ok(_) => println!("LET IN (wrong!)"),
                Err(e) => println!("REFUSED {e:?} after {} ms", t0.elapsed().as_millis()),
            }
        }
        _ => {
            eprintln!("probe pair|see|stranger ADDRESS …");
            std::process::exit(2);
        }
    }
}
