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
//! PROBE_SAVE=DIR keeps each set of exact tiles as it came (tiles-NNNNN.bin).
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
                                    if input.send(Input::View { width, height, scale }).await.is_err() {
                                        return;
                                    }
                                    println!("VIEW {width}x{height}@{scale}");
                                }
                            });
                        }
                        // The whole picture again after 2 s (as the app does when its
                        // decoder fails): a second whole frame should come
                        {
                            let input = input.clone();
                            tokio::spawn(async move {
                                tokio::time::sleep(Duration::from_secs(2)).await;
                                if input.send(Input::Refresh).await.is_ok() {
                                    println!("ASKED for the whole picture");
                                }
                            });
                        }
                        // Input from the start: the pointer along the dock and back for the
                        // whole run (the dock's hover changes the screen: frames), ending at
                        // MOVE_TO, where the Zirah's own screenshot should show the pointer
                        // (PROBE_PUSH=1: also when it may only see, which the Zirah must ignore;
                        // PROBE_STILL=1: never, to use the Zirah's own screen meanwhile)
                        if (can == "use" || std::env::var_os("PROBE_PUSH").is_some()) && std::env::var_os("PROBE_STILL").is_none() {
                            let input = input.clone();
                            let (w, h) = (width as i32, height as i32);
                            tokio::spawn(async move {
                                tokio::time::sleep(Duration::from_millis(500)).await;
                                let t0 = Instant::now();
                                while t0.elapsed() < Duration::from_secs(secs.saturating_sub(2)) {
                                    let f = (t0.elapsed().as_millis() % 4000) as i32;
                                    let x = w * 28 / 100 + (w * 44 / 100) * (if f < 2000 { f } else { 4000 - f }) / 2000;
                                    if input.send(Input::Pointer { x, y: h - 40 }).await.is_err() {
                                        return;
                                    }
                                    tokio::time::sleep(Duration::from_millis(16)).await;
                                }
                                let _ = input.send(Input::Pointer { x: w / 2, y: h / 3 }).await;
                                println!("MOVED the pointer, ending at {},{}", w / 2, h / 3);
                            });
                        }
                    }
                    Event::Frame { key, data, .. } => {
                        frames += 1;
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
                    Event::Tiles(d) => {
                        tiles += 1;
                        tile_bytes += d.len();
                        if let Some(dir) = std::env::var_os("PROBE_SAVE") {
                            let _ = std::fs::write(std::path::Path::new(&dir).join(format!("tiles-{tiles:05}.bin")), &d);
                        }
                    }
                    Event::Screen { width, height } => {
                        let after = VIEW_AT
                            .lock()
                            .unwrap()
                            .map(|t| format!(" ({} ms after the VIEW)", t.elapsed().as_millis()))
                            .unwrap_or_default();
                        println!("SCREEN {width}x{height}{after}");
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
