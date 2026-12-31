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
use std::io::Read;
use std::net::SocketAddr;
use std::sync::Arc;
use std::time::{Duration, Instant};
use zirah_remote::app::{Event, Input, Session, Zirah};
use zirah_remote::keys::Identity;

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
    let (ver, ok) = zirah_remote::ossl::version();
    println!("libcrypto: {ver}{}", if ok { "" } else { " (too old)" });
    match what {
        "pair" => {
            let code = args.get(3).expect("the six numbers");
            let mut k = kept();
            let me = Identity::from_json(&k.me).unwrap();
            let s = match Session::open(&me, addr, None, "Probe", "macos").await {
                Ok(s) => s,
                Err(e) => return println!("REFUSED {e:?}"),
            };
            println!("sealed: {} {}; Zirah \"{}\" ({})", s.group, s.cipher, s.zirah_name, s.zirah_system);
            match s.pair(code).await {
                Ok(w) => println!("WORDS {}", w.join(" ")),
                Err(e) => return println!("PAIR FAILED {e}"),
            }
            match s.pair_done().await {
                Ok(z) => {
                    println!("PAIRED, may {}", z.may);
                    k.zirah = Some(z);
                    keep(&k);
                }
                Err(e) => println!("NOT PAIRED {e}"),
            }
        }
        "see" => {
            let k = kept();
            let me = Identity::from_json(&k.me).unwrap();
            let z = k.zirah.expect("pair first");
            let secs: u64 = args.get(3).and_then(|a| a.parse().ok()).unwrap_or(10);
            let mut pw = String::new();
            std::io::stdin().read_to_string(&mut pw).unwrap();
            let pw = pw.trim_end_matches(['\n', '\r']).to_string();
            let t0 = Instant::now();
            let s = match Session::open(&me, addr, Some(&z.peer), "Probe", "macos").await {
                Ok(s) => Arc::new(s),
                Err(e) => return println!("REFUSED {e:?}"),
            };
            println!("sealed in {} ms: {} {}, rtt {:?}", t0.elapsed().as_millis(), s.group, s.cipher, s.rtt());
            s.sign_in(&pw).await.unwrap();
            let (mut ev, input) = s.clone().run().await;
            let end = Instant::now() + Duration::from_secs(secs + 30);
            let (mut frames, mut keys, mut bytes, mut tiles, mut tile_bytes) = (0u32, 0u32, 0usize, 0u32, 0usize);
            let mut feed_frames = [0u32; 4];
            let mut live_at: Option<Instant> = None;
            let mut first_frame: Option<Duration> = None;
            let mut stats = serde_json::Value::Null;
            let mut typed = false;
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
                    Event::SignIn { ok, left, why } => println!("SIGN-IN ok={ok} left={left} {why}"),
                    Event::Waiting { seconds } => println!("WAITING {seconds} s (a question on the Zirah's screen)"),
                    Event::Go { can, width, height, codec, encoder } => {
                        println!("GO can={can} {width}x{height} {codec} by {encoder}");
                        live_at = Some(Instant::now());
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
                    Event::Frame { feed, key, data, .. } => {
                        frames += 1;
                        feed_frames[(feed as usize).min(3)] += 1;
                        keys += key as u32;
                        bytes += data.len();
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
                    Event::Clipboard(_) => {}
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
        "stranger" => {
            let me = Identity::generate().unwrap();
            let k = kept();
            let peer = k.zirah.map(|z| z.peer);
            let t0 = Instant::now();
            match Session::open(&me, addr, peer.as_ref(), "Stranger", "linux").await {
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
