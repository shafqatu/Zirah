//! The whole line tried in one process: a door with a stand-in shell and a
//! stand-in screen, and the app's side against it: pairing, a wrong and a
//! right password, the picture, the sound both ways, copies on the clipboard
//! both ways and dropped files (carry.rs), pages printed and files sent
//! back, a second connection by the saved keys, the same line over TCP
//! where UDP gets no answer, through a relay (check/relay.rs), the knock
//! secret of each pairing (an app from before, a new one, going back to the
//! old knock refused), and what must be refused (an unknown key, a changed
//! key, X25519 alone, something else on TCP).
//! `zirah-remote-line --check` prints it; `cargo test` runs it too.
use crate::app::{Event, Input, Refused, Session};
use crate::door::{self, FromShell, PairedPeer, ToShell};
use crate::keys::{hex, spki_of, Identity, KnockSecret, Peer};
use crate::media::{from_screen, to_screen};
use crate::wire::{self, kind};
use serde_json::json;
use std::net::SocketAddr;
use std::sync::Arc;
use std::time::Duration;
use tokio::sync::mpsc;

mod relay;

const CODE: &str = "482913";

/// The paths and addresses the stand-in shell heard in each hello
static HELLOS: std::sync::Mutex<Vec<(String, String)>> = std::sync::Mutex::new(Vec::new());
/// The offers the stand-in shell heard in the first hello (the app's, as the door kept them)
static OFFERED: std::sync::Mutex<Option<Vec<String>>> = std::sync::Mutex::new(None);

/// The stand-in security service's paired apps (the shell's app list for
/// the door): each with its knock secret, and whether it holds it
static PEERS: std::sync::Mutex<Vec<(Peer, bool)>> = std::sync::Mutex::new(Vec::new());
/// How many times the door said an app holds its knock secret
static HELD: std::sync::atomic::AtomicUsize = std::sync::atomic::AtomicUsize::new(0);

/// The stand-in's knock secret for an app (the security service's are random)
fn secret_of(ed25519: &str) -> KnockSecret {
    let mut b = crate::relay::sha256(format!("check knock {ed25519}").as_bytes());
    KnockSecret::of(&mut b)
}

/// The app list to the door, as the shell sends it when the security service's changes
async fn send_peers(to: &mpsc::Sender<FromShell>) {
    let list: Vec<PairedPeer> = PEERS.lock().unwrap().iter().map(|(p, own)| PairedPeer { peer: p.clone(), may: "use".into(), own: *own }).collect();
    let _ = to.send(FromShell::Peers(list)).await;
}

/// Until the door has said `n` apps hold their knock secret (2 s at most)
async fn held(n: usize) -> bool {
    for _ in 0..40 {
        if HELD.load(std::sync::atomic::Ordering::SeqCst) >= n {
            return true;
        }
        tokio::time::sleep(Duration::from_millis(50)).await;
    }
    false
}

/// A waiting loop's deadline for all of it, not only for each event: while
/// a connection is live its stats come every second, so a loop waiting for
/// something that never comes would otherwise never end (and hide why)
struct Within {
    until: tokio::time::Instant,
    secs: u64,
    late: bool,
}

impl Within {
    fn secs(secs: u64) -> Self {
        Within { until: tokio::time::Instant::now() + Duration::from_secs(secs), secs, late: false }
    }

    /// The next event; None when the events end, when `quiet` passes with
    /// none, or when the deadline has passed (then `late`)
    async fn next(&mut self, ev: &mut mpsc::Receiver<Event>, quiet: Duration) -> Option<Event> {
        if tokio::time::Instant::now() >= self.until {
            self.late = true;
            return None;
        }
        let by = self.until.min(tokio::time::Instant::now() + quiet);
        match tokio::time::timeout_at(by, ev.recv()).await {
            Ok(e) => e,
            Err(_) => {
                self.late = tokio::time::Instant::now() >= self.until;
                None
            }
        }
    }

    /// Once it ran out: a failure that says what it was still waiting for
    fn late(&self, what: &str, waiting_for: &str) -> Option<(bool, String)> {
        self.late.then(|| (false, format!("{what}: no end in {} s, still waiting for {waiting_for}", self.secs)))
    }

    /// The same, as words to add to a line ("" in time)
    fn note(&self, waiting_for: &str) -> String {
        if self.late { format!("; no end in {} s, still waiting for {waiting_for}", self.secs) } else { String::new() }
    }
}

fn frame_bytes(n: usize) -> Vec<u8> {
    (0..n).map(|i| (i * 7 % 253) as u8).collect()
}

/// Pictures the stand-in screens sent again, asked by REFRESH: a frame lost
/// on the way (a busy computer's socket overflows: the kernel drops datagrams)
static REFRESHED: std::sync::atomic::AtomicUsize = std::sync::atomic::AtomicUsize::new(0);

/// Pictures sent again since start(): " (N sent again, …)" for a check's
/// line when some were, so what the app mended is said, never hidden
struct Again(usize);

impl Again {
    fn start() -> Self {
        Again(REFRESHED.load(std::sync::atomic::Ordering::SeqCst))
    }

    fn note(&self) -> String {
        match REFRESHED.load(std::sync::atomic::Ordering::SeqCst) - self.0 {
            0 => String::new(),
            n => format!(" ({n} sent again, asked by REFRESH after one was lost on the way{})", dropped_note()),
        }
    }
}

/// The kernel's count of UDP datagrams it dropped for a full socket buffer
/// (Linux, all of this computer's), as words; "" where it can't be read
fn dropped_note() -> String {
    let Ok(t) = std::fs::read_to_string("/proc/net/snmp") else { return String::new() };
    let mut udp = t.lines().filter(|l| l.starts_with("Udp:"));
    let (Some(names), Some(values)) = (udp.next(), udp.next()) else { return String::new() };
    names.split_whitespace().zip(values.split_whitespace()).find(|(n, _)| *n == "RcvbufErrors").map(|(_, v)| format!("; the kernel's UDP drops for full buffers: {v} since it started")).unwrap_or_default()
}

/// The next stand-in screen leaves out its second frame, as if lost on the
/// way (what a busy computer's full socket does): the app must ask again
static LOSE_ONE: std::sync::atomic::AtomicBool = std::sync::atomic::AtomicBool::new(false);

/// A stand-in for zirah-remote-desktop: its hello, then a frame for each credit (kept till
/// used, as the real one keeps them), 3 in all, and tiles once; a lost frame's REFRESH, a
/// fresh key frame (as the real one: 3 at most); with LOSE_ONE, no frame 2;
/// once the line says the app takes the sound, a packet of it; the microphone on when asked,
/// and what came from it back as sound (desk.rs, sound.rs)
async fn screen(stream: tokio::io::DuplexStream) {
    let (mut r, mut w) = tokio::io::split(stream);
    let _ = wire::write_json(&mut w, from_screen::HELLO, &json!({"width": 1280, "height": 800, "encoder": "check", "codec": "avc1.640033", "fps": 30})).await;
    let (mut n, mut asked, mut refreshes, mut credit) = (0u32, false, 0u32, 0u32);
    let mut lose = LOSE_ONE.swap(false, std::sync::atomic::Ordering::SeqCst);
    while let Ok(Some((k, b))) = wire::read(&mut r, wire::MAX_MEDIA).await {
        match k {
            to_screen::REFRESH if refreshes < 3 => {
                refreshes += 1;
                asked = true;
                REFRESHED.fetch_add(1, std::sync::atomic::Ordering::SeqCst);
            }
            to_screen::CREDIT => credit += b.get(..2).map_or(1, |c| u16::from_be_bytes([c[0], c[1]]) as u32),
            to_screen::SOUND => { let _ = wire::write(&mut w, from_screen::SOUND, b"opus-from-the-zirah").await; }
            to_screen::ASK if b == [crate::desk::ask::MIC_ON] => { let _ = wire::write_json(&mut w, from_screen::MIC, &json!({"on": true, "why": "asked"})).await; }
            to_screen::MIC => {
                if let Some((_, opus, _)) = crate::sound::read(crate::sound::MIC, &b) {
                    let mut back = b"heard:".to_vec();
                    back.extend_from_slice(opus);
                    let _ = wire::write(&mut w, from_screen::SOUND, &back).await;
                }
            }
            // A copy from the app: held (CLIP_SET), and back as the Zirah's own copy
            to_screen::CLIP => {
                if let Some((n, what, data)) = crate::carry::read_clip(&b) {
                    let mut set = n.to_be_bytes().to_vec();
                    set.push(1);
                    let _ = wire::write(&mut w, from_screen::CLIP_SET, &set).await;
                    if what == crate::carry::TEXT {
                        let _ = wire::write(&mut w, from_screen::CLIPBOARD, data).await;
                    } else {
                        let mut back = vec![what];
                        back.extend_from_slice(data);
                        let _ = wire::write(&mut w, from_screen::CLIP, &back).await;
                    }
                }
            }
            to_screen::STOP => break,
            _ => {}
        }
        // A frame for each credit there is, while there's one to send
        while credit > 0 && (n < 3 || asked) {
            credit -= 1;
            n += 1;
            if lose && n == 2 {
                // (never sent: the next one's number says it's missing)
                lose = false;
                n += 1;
            }
            let key = n == 1 || asked;
            asked = false;
            let mut body = n.to_be_bytes().to_vec();
            body.push(key as u8);
            body.extend_from_slice(&frame_bytes(30_000 + n as usize));
            let _ = wire::write(&mut w, from_screen::FRAME, &body).await;
            if n == 3 {
                let mut t = 3u32.to_be_bytes().to_vec();
                t.extend_from_slice(&0u16.to_be_bytes());
                let _ = wire::write(&mut w, from_screen::TILES, &t).await;
            }
        }
    }
}

/// A stand-in for zirah-remote-files: says yes to each file but "refuse-me",
/// and that it's there once all its bytes came as they should (a pattern)
async fn keeper(stream: tokio::io::DuplexStream) {
    use crate::carry::keeper;
    let (mut r, mut w) = tokio::io::split(stream);
    let mut files: std::collections::HashMap<u32, (u64, u64, bool)> = Default::default();
    while let Ok(Some((k, b))) = wire::read(&mut r, keeper::PIECE + 16).await {
        if b.len() < 4 {
            continue;
        }
        let n = wire::u32_at(&b, 0);
        match k {
            keeper::FILE => {
                let h: serde_json::Value = serde_json::from_slice(&b[4..]).unwrap_or_default();
                if h["name"] == "refuse-me.bin" {
                    let _ = wire::write(&mut w, keeper::GOT, &keeper::numbered(n, b"\0room")).await;
                } else {
                    files.insert(n, (h["size"].as_u64().unwrap_or(0), 0, true));
                    let _ = wire::write(&mut w, keeper::READY, &keeper::numbered(n, &[])).await;
                }
            }
            keeper::DATA => {
                if let Some(f) = files.get_mut(&n) {
                    for (i, x) in b[4..].iter().enumerate() {
                        f.2 &= *x == ((f.1 + i as u64) % 251) as u8;
                    }
                    f.1 += (b.len() - 4) as u64;
                }
            }
            keeper::END => {
                let ok = files.remove(&n).is_some_and(|(size, got, same)| size == got && same);
                let _ = wire::write(&mut w, keeper::GOT, &keeper::numbered(n, if ok { &b"\x01"[..] } else { &b"\0error"[..] })).await;
            }
            _ => {}
        }
    }
}

/// A small PDF, whole
fn a_pdf() -> Vec<u8> {
    let mut v = b"%PDF-1.7\n%\xe2\xe3\xcf\xd3\n".to_vec();
    v.extend_from_slice(&frame_bytes(40_000));
    v.extend_from_slice(b"\nstartxref\n116\n%%EOF\n");
    v
}

/// A stand-in for the shell's side of "print-out": pages printed (2 copies),
/// a file sent, pages cut short on the way, and the word on each logged
async fn printer(stream: tokio::io::DuplexStream, log: mpsc::Sender<String>, jobs: bool) {
    use crate::carry::back;
    let (mut r, mut w) = tokio::io::split(stream);
    async fn send(w: &mut tokio::io::WriteHalf<tokio::io::DuplexStream>, n: u32, head: serde_json::Value, data: Vec<u8>, end: bool) {
        use crate::carry::{back, keeper::numbered};
        let mut out = vec![(back::START, numbered(n, head.to_string().as_bytes()))];
        for p in data.chunks(back::PIECE) {
            out.push((back::DATA, numbered(n, p)));
        }
        out.push((if end { back::END } else { back::DROP }, numbered(n, &[])));
        for (k, b) in out {
            if wire::write(w, k, &b).await.is_err() {
                break;
            }
        }
    }
    let mut cut = a_pdf();
    cut.truncate(cut.len() - 9);
    let writer = async {
        // (a later session's printer is quiet: nobody prints there)
        if !jobs {
            std::future::pending::<()>().await;
        }
        send(&mut w, 1, json!({"what": "print", "title": "Quarterly report", "copies": 2}), a_pdf(), true).await;
        send(&mut w, 2, json!({"what": "send", "name": "notes for the app.txt", "size": 300_000}), pattern(300_000), true).await;
        send(&mut w, 3, json!({"what": "print", "title": "Cut short", "copies": 1}), cut, true).await;
        // (a path from the Zirah is never a name at the app's end)
        send(&mut w, 4, json!({"what": "send", "name": "../../.profile", "size": 3}), pattern(3), true).await;
        // (one the app stops as it starts, its word coming while the line reads
        // the shell's next piece; the one after it still whole)
        send(&mut w, 5, json!({"what": "send", "name": "stop this.bin", "size": 8 << 20}), pattern(8 << 20), true).await;
        send(&mut w, 6, json!({"what": "send", "name": "after.txt", "size": 1000}), pattern(1000), true).await;
        std::future::pending::<()>().await;
    };
    let reader = async {
        while let Ok(Some((k, b))) = wire::read(&mut r, 64).await {
            if k == back::GOT && b.len() >= 5 {
                let _ = log.send(format!("back {} {} {}", wire::u32_at(&b, 0), b[4] == 1, String::from_utf8_lossy(&b[5..]))).await;
            }
        }
    };
    tokio::select! { _ = writer => {}, _ = reader => {} }
}

fn pattern(n: usize) -> Vec<u8> {
    (0..n).map(|i| (i % 251) as u8).collect()
}

fn a_png() -> Vec<u8> {
    let mut v = b"\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR\0\0\x01\0\0\0\0\x80\x08\x06\0\0\0".to_vec();
    v.extend_from_slice(&frame_bytes(5000));
    v
}

/// The stand-in shell's printer has its pages and files for the first session
/// that signs in alone (the one whose app reads them), not for those after it
static PRINTED: std::sync::atomic::AtomicBool = std::sync::atomic::AtomicBool::new(false);
/// The come-back key the stand-in shell gives (the real shell makes a random one each time)
/// The stand-in shell heard the app say it has the key (COME_BACK_GOT)
static GOT_KEY: std::sync::atomic::AtomicBool = std::sync::atomic::AtomicBool::new(false);
const BACK_KEY: &str = "6b6579206f6e65206b6579206f6e65206b6579206f6e65206b6579206f6e6521";
/// The stand-in shell's second step: "second" as the password asks for these six numbers next
const NUMBERS: &[u8] = b"135790";
/// How many sets of six numbers reached the stand-in shell (only ones it asked for may)
static CODES: std::sync::atomic::AtomicUsize = std::sync::atomic::AtomicUsize::new(0);

/// A stand-in for the shell: opens pairing, says yes to Pair, takes "right" as
/// the password, or "second" and then NUMBERS (the second step), gives
/// BACK_KEY once in and takes it to come back
async fn shell(mut from: mpsc::Receiver<ToShell>, to: mpsc::Sender<FromShell>, port: mpsc::Sender<u16>, log: mpsc::Sender<String>, links: mpsc::Sender<crate::relay::Report>) {
    while let Some(m) = from.recv().await {
        match m {
            ToShell::Ready { port: p, .. } => {
                let _ = to.send(FromShell::PairOpen { code: CODE.into(), may: "use".into(), seconds: 60 }).await;
                let _ = port.send(p).await;
            }
            ToShell::PairAsk { id, words, .. } => {
                let _ = log.send(format!("words {}", words.join(" "))).await;
                let _ = to.send(FromShell::PairAnswer { id, ok: true }).await;
            }
            ToShell::Password { id, password } if password == b"second" => {
                let _ = to.send(FromShell::PasswordResult { id, ok: true, left: 0, next: "code".into() }).await;
            }
            ToShell::Code { id, code } => {
                CODES.fetch_add(1, std::sync::atomic::Ordering::SeqCst);
                let ok = code == NUMBERS;
                let _ = to.send(FromShell::PasswordResult { id: id.clone(), ok, left: if ok { 0 } else { 2 }, next: if ok { String::new() } else { "code".into() } }).await;
                if ok {
                    let (a, b) = tokio::io::duplex(1 << 20);
                    tokio::spawn(screen(b));
                    let _ = to.send(FromShell::Media { id, can: "use".into(), stream: Box::new(a) }).await;
                }
            }
            ToShell::Password { id, password } => {
                let ok = password == b"right";
                let _ = to.send(FromShell::PasswordResult { id: id.clone(), ok, left: if ok { 3 } else { 2 }, next: String::new() }).await;
                if ok {
                    let _ = to.send(FromShell::Asking { id: id.clone(), seconds: 30 }).await;
                    let (a, b) = tokio::io::duplex(1 << 20);
                    tokio::spawn(screen(b));
                    let _ = to.send(FromShell::Media { id: id.clone(), can: "use".into(), stream: Box::new(a) }).await;
                    let (a, b) = tokio::io::duplex(1 << 20);
                    tokio::spawn(keeper(b));
                    let _ = to.send(FromShell::Files { id: id.clone(), stream: Box::new(a) }).await;
                    // (smaller than a piece, as a socket's buffer may be: the shell's pieces come in parts)
                    let (a, b) = tokio::io::duplex(48 << 10);
                    tokio::spawn(printer(b, log.clone(), !PRINTED.swap(true, std::sync::atomic::Ordering::SeqCst)));
                    let _ = to.send(FromShell::PrintOut { id, stream: Box::new(a) }).await;
                }
            }
            ToShell::Refused { why, .. } => {
                let _ = log.send(format!("refused {why}")).await;
            }
            ToShell::Live { id, group, cipher, .. } => {
                let _ = log.send(format!("live {group} {cipher}")).await;
                let _ = to.send(FromShell::ComeBackKey { id, key: crate::wipe::Secret(BACK_KEY.into()), seconds: 600 }).await;
            }
            ToShell::ComeBackGot { .. } => GOT_KEY.store(true, std::sync::atomic::Ordering::SeqCst),
            ToShell::Hello { path, address, offers, .. } => {
                OFFERED.lock().unwrap().get_or_insert(offers);
                HELLOS.lock().unwrap().push((path, address));
            }
            // As the security service: the pairing kept with a knock secret
            // made for it, the app list to the door again
            ToShell::Paired { mut peer, .. } => {
                peer.knock = secret_of(&peer.ed25519);
                PEERS.lock().unwrap().push((peer, false));
                send_peers(&to).await;
            }
            ToShell::KnockHeld { key } => {
                for (p, own) in PEERS.lock().unwrap().iter_mut() {
                    if p.ed25519 == key {
                        *own = true;
                    }
                }
                HELD.fetch_add(1, std::sync::atomic::Ordering::SeqCst);
                send_peers(&to).await;
            }
            ToShell::Relay(r) => {
                let _ = links.try_send(r);
            }
            ToShell::ComeBack { id, key, leave } => {
                let ok = hex(&key) == BACK_KEY && !leave;
                let _ = to.send(FromShell::ComeBackResult { id: id.clone(), ok, why: if ok { String::new() } else { "wrong".into() } }).await;
                if ok {
                    let (a, b) = tokio::io::duplex(1 << 20);
                    tokio::spawn(screen(b));
                    let _ = to.send(FromShell::Media { id, can: "use".into(), stream: Box::new(a) }).await;
                }
            }
            _ => {}
        }
    }
}

/// A new connection that comes back with a key: Some(true) when it got in and
/// a frame came, Some(false) when the key was refused, None on anything else;
/// with words on what it was still waiting for, when it ran out of time
async fn come_back(app: &Identity, addr: SocketAddr, zirah: &Peer, key: &str) -> (Option<bool>, String) {
    let Ok(s) = Session::open(app, addr, Some(zirah), "Check App", "linux").await else { return (None, String::new()) };
    let s = Arc::new(s);
    if s.come_back(key, false).await.is_err() {
        return (None, String::new());
    }
    let (mut ev, input) = s.clone().run().await;
    let mut answer = None;
    let again = Again::start();
    let mut within = Within::secs(30);
    while let Some(e) = within.next(&mut ev, Duration::from_secs(10)).await {
        match e {
            Event::ComeBack { ok: false, .. } => {
                answer = Some(false);
                break;
            }
            Event::ComeBack { ok: true, .. } => answer = Some(true),
            Event::Frame { .. } if answer == Some(true) => break,
            Event::Ended { .. } => break,
            _ => {}
        }
    }
    let _ = input.send(Input::Bye).await;
    let late = within.note(if answer == Some(true) { "a frame" } else { "the Zirah's answer to the key" });
    (answer, format!("{late}{}", again.note()))
}

async fn over_tcp(app: &Identity, door: u16, zirah: &Peer) -> Vec<(bool, String)> {
    let mut out = Vec::new();
    // (a UDP port that takes everything and answers nothing)
    let Ok(hole) = std::net::UdpSocket::bind("127.0.0.1:0") else {
        return vec![(false, "over TCP: no UDP port to stand for a closed one".into())];
    };
    let Ok(quiet) = hole.local_addr() else { return vec![(false, "over TCP: no address".into())] };
    crate::tcp::reach_tcp_on(door);
    let started = std::time::Instant::now();
    match Session::open(app, quiet, Some(zirah), "Check App", "linux").await {
        Ok(s) => {
            let took = started.elapsed();
            out.push((s.path == crate::app::Path::Tcp && s.group == "X25519MLKEM768",
                      format!("UDP gets no answer: over TCP after {:.1} s, sealed the same ({})", took.as_secs_f32(), s.group)));
            out.push((took >= Duration::from_millis(1400), "TCP only once UDP had 1.5 s".into()));
            let s = Arc::new(s);
            let _ = s.sign_in("right").await;
            let (mut ev, input) = s.clone().run().await;
            let (mut went, mut frames) = (false, 0);
            let again = Again::start();
            let mut within = Within::secs(30);
            while let Some(e) = within.next(&mut ev, Duration::from_secs(10)).await {
                match e {
                    Event::Go { can, .. } => went = can == "use",
                    Event::Frame { number, data, .. } => {
                        frames += (data == frame_bytes(30_000 + number as usize)) as u32;
                        if frames == 3 {
                            break;
                        }
                    }
                    Event::Ended { why } => {
                        out.push((false, format!("over TCP: ended: {why}")));
                        break;
                    }
                    _ => {}
                }
            }
            out.extend(within.late("over TCP", &format!("3 whole frames ({frames} came{})", if went { "" } else { ", and no GO" })));
            out.push((went && frames == 3, format!("over TCP: in, the picture whole ({frames} frames){}", again.note())));
            let _ = input.send(Input::Bye).await;
            tokio::time::sleep(Duration::from_millis(300)).await;
        }
        Err(e) => out.push((false, format!("over TCP: {e:?}"))),
    }
    // Something else on that TCP port: a proxy that opens sealed lines, with
    // its own TLS alert. Never taken: said as such.
    if let Ok(l) = tokio::net::TcpListener::bind("127.0.0.1:0").await {
        let fake = l.local_addr().map(|a| a.port()).unwrap_or(0);
        tokio::spawn(async move {
            while let Ok((mut c, _)) = l.accept().await {
                use tokio::io::AsyncWriteExt;
                let _ = c.write_all(&[0x15, 0x03, 0x03, 0x00, 0x02, 0x02, 0x28]).await;
                tokio::time::sleep(Duration::from_secs(2)).await;
            }
        });
        crate::tcp::reach_tcp_on(fake);
        match Session::open(app, quiet, Some(zirah), "Check App", "linux").await {
            Err(Refused::LooksInside) => out.push((true, "something else answering on TCP: refused, said as a network that looks inside".into())),
            r => out.push((false, format!("something else on TCP: {:?}", r.err()))),
        }
    }
    crate::tcp::reach_tcp_on(crate::tcp::WEB_PORT);
    drop(hole);
    out
}

async fn second_step(app: &Identity, addr: SocketAddr, zirah: &Peer) -> Vec<(bool, String)> {
    let mut out = Vec::new();
    let Ok(s) = Session::open(app, addr, Some(zirah), "Check App", "linux").await else {
        return vec![(false, "a second step: no connection".into())];
    };
    let s = Arc::new(s);
    let before = CODES.load(std::sync::atomic::Ordering::SeqCst);
    let _ = s.code("135790").await;   // (not asked for yet)
    tokio::time::sleep(Duration::from_millis(200)).await;
    out.push((CODES.load(std::sync::atomic::Ordering::SeqCst) == before, "six numbers before the password: not passed on".into()));
    out.push((s.code("12345").await.is_err() && s.code("12345a").await.is_err(), "the app sends only six numbers".into()));
    let _ = s.sign_in("second").await;
    let (mut ev, input) = s.clone().run().await;
    let (mut asked, mut wrong, mut went) = (false, false, false);
    let mut within = Within::secs(30);
    while let Some(e) = within.next(&mut ev, Duration::from_secs(10)).await {
        match e {
            Event::SignIn { ok: true, next, .. } if next == "code" && !asked => {
                asked = true;
                let _ = s.code("000 000").await;
            }
            Event::SignIn { ok: false, left, next, .. } if asked && next == "code" && left == 2 => {
                wrong = true;
                let _ = s.code("135 790").await;
            }
            Event::Go { .. } => {}
            Event::Frame { .. } => {
                went = true;
                break;
            }
            Event::Ended { .. } => break,
            _ => {}
        }
    }
    let _ = input.send(Input::Bye).await;
    tokio::time::sleep(Duration::from_millis(300)).await;
    out.extend(within.late("a second step", if !asked { "the question for six numbers" } else if !wrong { "the wrong numbers' refusal" } else { "a picture after the right numbers" }));
    out.push((asked, "a second step: the right password asks for six numbers".into()));
    out.push((wrong, "wrong numbers: refused, tries left, asked again".into()));
    out.push((went && CODES.load(std::sync::atomic::Ordering::SeqCst) == before + 2, "the right ones: in, a picture".into()));
    out
}

/// An app that offers what the seal doesn't take (X25519 alone, or AES-128
/// alone): must get nothing
#[allow(deprecated)]
async fn odd_app(addr: SocketAddr, knock: ring::hmac::Key, me: &Identity, aes128_only: bool) -> bool {
    use rustls::client::danger::{HandshakeSignatureValid, ServerCertVerified, ServerCertVerifier};
    #[derive(Debug)]
    struct Any;
    impl ServerCertVerifier for Any {
        fn verify_server_cert(&self, _: &rustls::pki_types::CertificateDer<'_>, _: &[rustls::pki_types::CertificateDer<'_>], _: &rustls::pki_types::ServerName<'_>, _: &[u8], _: rustls::pki_types::UnixTime) -> Result<ServerCertVerified, rustls::Error> {
            Ok(ServerCertVerified::assertion())
        }
        fn verify_tls12_signature(&self, _: &[u8], _: &rustls::pki_types::CertificateDer<'_>, _: &rustls::DigitallySignedStruct) -> Result<HandshakeSignatureValid, rustls::Error> {
            Ok(HandshakeSignatureValid::assertion())
        }
        fn verify_tls13_signature(&self, _: &[u8], _: &rustls::pki_types::CertificateDer<'_>, _: &rustls::DigitallySignedStruct) -> Result<HandshakeSignatureValid, rustls::Error> {
            Ok(HandshakeSignatureValid::assertion())
        }
        fn supported_verify_schemes(&self) -> Vec<rustls::SignatureScheme> {
            vec![rustls::SignatureScheme::ED25519]
        }
        fn requires_raw_public_keys(&self) -> bool {
            true
        }
    }
    let provider = if aes128_only {
        let mut p = (*crate::seal::provider()).clone();
        p.cipher_suites = vec![rustls::crypto::ring::cipher_suite::TLS13_AES_128_GCM_SHA256];
        Arc::new(p)
    } else {
        Arc::new(rustls::crypto::ring::default_provider())
    };
    let der = rustls::pki_types::PrivateKeyDer::Pkcs8(rustls::pki_types::PrivatePkcs8KeyDer::from(me.pkcs8().to_vec()));
    let key = provider.key_provider.load_private_key(der).unwrap();
    let ck = Arc::new(rustls::sign::CertifiedKey::new(vec![rustls::pki_types::CertificateDer::from(spki_of(&me.ed25519))], key));
    let mut tls = rustls::ClientConfig::builder_with_provider(provider)
        .with_protocol_versions(&[&rustls::version::TLS13])
        .unwrap()
        .dangerous()
        .with_custom_certificate_verifier(Arc::new(Any))
        .with_client_cert_resolver(Arc::new(rustls::client::AlwaysResolvesClientRawPublicKeys::new(ck)));
    tls.alpn_protocols = vec![crate::seal::ALPN.to_vec()];
    let Ok(quic) = quinn::crypto::rustls::QuicClientConfig::try_from(tls) else { return true };
    let socket = std::net::UdpSocket::bind(if addr.is_ipv4() { "0.0.0.0:0" } else { "[::]:0" }).unwrap();   // as app.rs
    let runtime: Arc<dyn quinn::Runtime> = Arc::new(quinn::TokioRuntime);
    let inner = runtime.wrap_udp_socket(socket).unwrap();
    let s = crate::knock::Knock::new(inner, crate::knock::Side::App(knock));
    let ep = quinn::Endpoint::new_with_abstract_socket(quinn::EndpointConfig::default(), None, s, runtime).unwrap();
    let Ok(c) = ep.connect_with(quinn::ClientConfig::new(Arc::new(quic)), addr, crate::seal::SERVER_NAME) else { return true };
    !matches!(tokio::time::timeout(Duration::from_secs(5), c).await, Ok(Ok(_)))
}

/// Within 4 s, or no answer (a knock nobody takes gets none: the app's own
/// wait for one is longer)
async fn soon(open: impl std::future::Future<Output = Result<Session, Refused>>) -> Result<Session, Refused> {
    tokio::time::timeout(Duration::from_secs(4), open).await.unwrap_or(Err(Refused::NoAnswer))
}

/// The knock secret (CONTRACT.md "A knock of its own"), with `app` holding
/// its own and `older` paired from before (its pairing knocks the old way)
async fn knocks(app: &Identity, older: &Identity, addr: SocketAddr, zirah: &Peer, shell: &mpsc::Sender<FromShell>) -> Vec<(bool, String)> {
    let mut out = Vec::new();
    // (the Zirah as the older app saved it: no secret)
    let plain = Peer { knock: KnockSecret::default(), ..zirah.clone() };
    match soon(Session::open_from_before(older, addr, Some(&plain), "Older App", "linux")).await {
        Ok(s) => out.push((s.paired, "an app from before: in, knocking the old way while its pairing does".into())),
        Err(e) => out.push((false, format!("an app from before: {e:?}"))),
    }
    // Back to the old way, with a secret of its own: sent away; nor with another pairing's
    match soon(Session::open_from_before(app, addr, Some(&plain), "Check App", "linux")).await {
        Err(Refused::NotPaired) => out.push((true, "an app with a knock of its own knocking the old way: sent away".into())),
        r => out.push((false, format!("an app with a knock of its own knocking the old way: {:?}", r.map(|s| s.paired)))),
    }
    let crossed = Peer { knock: secret_of(&hex(&older.ed25519)), ..zirah.clone() };
    match soon(Session::open(app, addr, Some(&crossed), "Check App", "linux")).await {
        Err(Refused::NotPaired) => out.push((true, "an app knocking with another pairing's secret: sent away".into())),
        r => out.push((false, format!("an app knocking with another pairing's secret: {:?}", r.map(|s| s.paired)))),
    }
    // The older app updated: it says it takes one, and gets its pairing's
    let before = HELD.load(std::sync::atomic::Ordering::SeqCst);
    match soon(Session::open(older, addr, Some(&plain), "Older App", "linux")).await {
        Ok(s) => {
            let s = Arc::new(s);
            let (mut ev, input) = s.clone().run().await;
            let mut got = None;
            let mut within = Within::secs(15);
            while let Some(e) = within.next(&mut ev, Duration::from_secs(3)).await {
                if let Event::Knock { secret } = e {
                    got = Some(secret);
                    break;
                }
            }
            out.extend(within.late("an app from before, updated", "KNOCK"));
            let right = got.as_ref() == Some(&secret_of(&hex(&older.ed25519)));
            let _ = s.knock_got().await;
            out.push((right && held(before + 1).await, "an app from before, updated: given its pairing's knock secret at sign-in, and kept".into()));
            // (it was the last knocking the old way, and goes on knocking as it
            // began: its connection still takes what it sends)
            let _ = s.sign_in("right").await;
            let mut signed = false;
            let mut within = Within::secs(15);
            while let Some(e) = within.next(&mut ev, Duration::from_secs(3)).await {
                if let Event::SignIn { ok, .. } = e {
                    signed = ok;
                    break;
                }
            }
            out.extend(within.late("the last app knocking the old way, updated", "the answer to its sign-in"));
            out.push((signed, "the last app knocking the old way, updated on its way in: its connection goes on (it signs in)".into()));
            let _ = input.send(Input::Bye).await;
        }
        Err(e) => out.push((false, format!("an app from before, updated: {e:?}"))),
    }
    // No pairing knocks the old way now: that knock gets no answer at all,
    // even from someone who knows this Zirah's public key
    tokio::time::sleep(Duration::from_millis(200)).await;
    match soon(Session::open_from_before(older, addr, Some(&plain), "Older App", "linux")).await {
        Err(Refused::NoAnswer) => out.push((true, "no pairing knocking the old way: the old knock gets no answer".into())),
        r => out.push((false, format!("the old knock with none knocking so: {:?}", r.map(|s| s.paired)))),
    }
    // Its KNOCK_GOT lost (the Zirah still thinks it knocks the old way): its
    // knock with the secret says it holds it
    for (p, own) in PEERS.lock().unwrap().iter_mut() {
        if p.ed25519 == hex(&older.ed25519) {
            *own = false;
        }
    }
    send_peers(shell).await;
    tokio::time::sleep(Duration::from_millis(100)).await;
    let before = HELD.load(std::sync::atomic::Ordering::SeqCst);
    let with = Peer { knock: secret_of(&hex(&older.ed25519)), ..zirah.clone() };
    match soon(Session::open(older, addr, Some(&with), "Older App", "linux")).await {
        Ok(s) => out.push((s.paired && held(before + 1).await, "its word lost, an app knocking with its secret: in, and that it holds it is kept".into())),
        Err(e) => out.push((false, format!("knocking with its secret, its word lost: {e:?}"))),
    }
    // (the older app forgotten again)
    PEERS.lock().unwrap().retain(|(p, _)| p.ed25519 != hex(&older.ed25519));
    send_peers(shell).await;
    tokio::time::sleep(Duration::from_millis(100)).await;
    out
}

pub async fn run() -> Vec<(bool, String)> {
    let mut out = Vec::new();
    // (this app's page can play sound and use the microphone)
    crate::desk::app_can(true, true);
    let zirah = Identity::generate().unwrap();
    let zirah_key = zirah.ed25519;
    let app = Identity::generate().unwrap();
    let (tsx, tsr) = mpsc::channel(64);
    let (fsx, fsr) = mpsc::channel(64);
    let (psx, mut psr) = mpsc::channel(1);
    let (lsx, mut lsr) = mpsc::channel::<String>(64);
    let (rsx, mut rsr) = mpsc::channel(64);
    tokio::spawn(shell(tsr, fsx.clone(), psx, lsx, rsx));
    let cfg = door::Config { port: 0, name: "Check Zirah".into(), look: "frosted".into(), announce: false, tcp: true, identity: zirah, peers: vec![], relay: None };
    tokio::spawn(door::run(cfg, tsx, fsr));
    let Some(port) = psr.recv().await else {
        out.push((false, "the door didn't open".into()));
        return out;
    };
    // Over 127.0.0.1, not ::1: on a Zirah the outgoing filter (OpenSnitch 1.6)
    // can't tell which program sends ECN-marked UDP over ::1, as QUIC sends it,
    // so its default answer drops it; IPv4 loopback it knows (tested 30 Dec on
    // the x86-64 image). The door takes both: it listens on [::] with IPV6_V6ONLY
    // off (door::bind_both), on Windows too.
    let addr: SocketAddr = format!("127.0.0.1:{port}").parse().unwrap();
    let mut logs = Vec::new();

    // 1. Pairing, then in on the same connection
    let session = match Session::open(&app, addr, None, "Check App", "linux").await {
        Ok(s) => s,
        Err(e) => {
            out.push((false, format!("reaching it to pair: {e:?}")));
            return out;
        }
    };
    out.push((session.group == "X25519MLKEM768", format!("sealed: TLS 1.3, {}, {}", session.group, session.cipher)));
    // (each within its own deadline: a Zirah that says nothing fails, never hangs)
    let words = tokio::time::timeout(Duration::from_secs(20), session.pair(CODE)).await.unwrap_or_else(|_| Err("no end in 20 s, still waiting for the Zirah's half of SPAKE2".into()));
    out.push((words.is_ok(), format!("six numbers (SPAKE2): {}", words.as_ref().map(|w| w.join(" ")).unwrap_or_else(|e| e.clone()))));
    let saved = tokio::time::timeout(Duration::from_secs(20), session.pair_done()).await.unwrap_or_else(|_| Err("no end in 20 s, still waiting for PAIR_DONE".into()));
    out.push((saved.is_ok(), format!("Pair pressed: both keys saved{}", saved.as_ref().err().map(|e| format!(" ({e})")).unwrap_or_default())));
    let Ok(saved) = saved else { return out };
    // Its knock secret, the pairing's own, given on the pairing connection
    let given = saved.peer.knock == secret_of(&hex(&app.ed25519));
    // (let go at once after, as the app does: the word still gets there)
    let said = session.knock_got_at_pairing().await.is_ok();
    drop(session);
    let kept = held(1).await;
    out.push((given && said && kept, format!("a knock secret of its own, given when paired ({given}) and kept ({said}, {kept}): it knocks with that alone now")));
    let session = match Session::open(&app, addr, Some(&saved.peer), "Check App", "linux").await {
        Ok(s) => s,
        Err(e) => {
            out.push((false, format!("back by the saved keys: {e:?}")));
            return out;
        }
    };
    out.push((session.paired, "back by the keys saved at pairing".into()));
    out.push((session.desk.has(crate::desk::SOUND) && session.desk.has(crate::desk::MIC), format!("for work: {}", session.desk.names().join(", "))));
    let session = Arc::new(session);
    let _ = session.sign_in("wrong").await;
    let (mut ev, input) = session.clone().run().await;
    let mut wrong_said = false;
    let mut frames = Vec::new();
    let mut tiles = false;
    let mut went = false;
    let mut signed = false;
    let mut back_key = None;
    let (mut sound, mut mic, mut heard) = (false, false, false);
    // Copies both ways (a picture, and text too long for the control stream), two files
    let long_text = "Zirah ".repeat(12_000);
    let (mut set, mut picture_back, mut text_back) = (Vec::new(), false, false);
    let mut files_got: Vec<(u32, bool, String)> = Vec::new();
    // Pages and files from the Zirah: what came here, read whole
    let (btx, mut brx) = mpsc::channel::<String>(8);
    let mut came: Vec<String> = Vec::new();
    // (and the come-back key, once in)
    let done = |frames: &Vec<bool>, tiles: bool, heard: bool, set: &Vec<u32>, picture: bool, text: bool, files: &Vec<(u32, bool, String)>, came: &Vec<String>, key: bool| {
        frames.len() >= 3 && tiles && heard && set.len() == 2 && picture && text && files.len() == 2 && came.iter().any(|c| c.starts_with("send 6 ")) && key
    };
    let again = Again::start();
    let mut within = Within::secs(60);
    loop {
        let e = tokio::select! {
            e = within.next(&mut ev, Duration::from_secs(10)) => match e {
                Some(e) => e,
                None => break,
            },
            Some(c) = brx.recv() => {
                came.push(c);
                if done(&frames, tiles, heard, &set, picture_back, text_back, &files_got, &came, back_key.is_some()) {
                    break;
                }
                continue;
            }
        };
        match e {
            Event::SignIn { ok: false, .. } if !signed => {
                wrong_said = true;
                let _ = session.sign_in("right").await;
            }
            Event::SignIn { ok: true, .. } => signed = true,
            Event::Go { can, width, height, .. } => {
                went = can == "use" && width == 1280 && height == 800;
                let _ = input.send(Input::MicAsk(true)).await;
                let _ = input.send(Input::Clip { n: 1, what: crate::carry::PNG, data: a_png() }).await;
                let _ = input.send(Input::Clip { n: 2, what: crate::carry::TEXT, data: long_text.clone().into_bytes() }).await;
                // (one after another, as the app sends them: each one's number higher)
                let s = session.clone();
                tokio::spawn(async move {
                    for (n, name, size) in [(5u32, "notes.txt", 700_000usize), (6, "refuse-me.bin", 10)] {
                        let stop = std::sync::atomic::AtomicBool::new(false);
                        let _ = s.send_file(n, name, size as u64, &pattern(size)[..], |_| {}, &stop).await;
                    }
                });
            }
            Event::ClipSet { n, ok: true } => {
                set.push(n);
                if done(&frames, tiles, heard, &set, picture_back, text_back, &files_got, &came, back_key.is_some()) {
                    break;
                }
            }
            Event::Picture(p) => {
                picture_back = p == a_png();
                if done(&frames, tiles, heard, &set, picture_back, text_back, &files_got, &came, back_key.is_some()) {
                    break;
                }
            }
            Event::Clipboard(t) => {
                text_back = t == long_text;
                if done(&frames, tiles, heard, &set, picture_back, text_back, &files_got, &came, back_key.is_some()) {
                    break;
                }
            }
            Event::FileGot { n, ok, why } => {
                files_got.push((n, ok, why));
                if done(&frames, tiles, heard, &set, picture_back, text_back, &files_got, &came, back_key.is_some()) {
                    break;
                }
            }
            Event::Frame { number, data, .. } => {
                frames.push(data == frame_bytes(30_000 + number as usize));
                if done(&frames, tiles, heard, &set, picture_back, text_back, &files_got, &came, back_key.is_some()) {
                    break;
                }
            }
            Event::Tiles { .. } => {
                tiles = true;
                if done(&frames, tiles, heard, &set, picture_back, text_back, &files_got, &came, back_key.is_some()) {
                    break;
                }
            }
            Event::ComeBackKey { key, seconds } => {
                back_key = Some((key, seconds));
                if done(&frames, tiles, heard, &set, picture_back, text_back, &files_got, &came, back_key.is_some()) {
                    break;
                }
            }
            Event::Sound(d) => match crate::sound::read(crate::sound::SOUND, &d) {
                Some((_, b"opus-from-the-zirah", _)) => sound = true,
                Some((_, b"heard:opus-from-the-app", _)) => {
                    heard = true;
                    if done(&frames, tiles, heard, &set, picture_back, text_back, &files_got, &came, back_key.is_some()) {
                        break;
                    }
                }
                _ => {}
            },
            Event::Mic { on: true, .. } => {
                mic = true;
                let _ = input.send(Input::Mic(b"opus-from-the-app".to_vec())).await;
            }
            // (read apart, as the app does, so the picture goes on meanwhile)
            Event::Print { n, title, copies, mut from } => {
                let (s, btx) = (session.clone(), btx.clone());
                tokio::spawn(async move {
                    let (mut all, mut buf) = (Vec::new(), vec![0u8; 65536]);
                    let ended = loop {
                        match from.read(&mut buf).await {
                            Ok(Some(k)) => all.extend_from_slice(&buf[..k]),
                            Ok(None) => break true,
                            Err(_) => break false,
                        }
                    };
                    let whole = ended && crate::carry::whole_pdf(&all, &all);
                    let _ = s.got(kind::PRINT_GOT, n, whole, if whole { "" } else { "short" }).await;
                    let _ = btx.send(format!("print {n} {title} x{copies} {}", if whole && all == a_pdf() { "whole" } else { "not whole" })).await;
                });
            }
            Event::Sent { n, name, size, mut from } => {
                let (s, btx) = (session.clone(), btx.clone());
                tokio::spawn(async move {
                    let (mut all, mut buf) = (Vec::new(), vec![0u8; 65536]);
                    if name.starts_with("stop") {
                        let _ = from.read(&mut buf).await;
                        from.stop();
                        let _ = s.got(kind::SEND_GOT, n, false, "stopped").await;
                        let _ = btx.send(format!("send {n} {name} stopped")).await;
                        return;
                    }
                    while let Ok(Some(k)) = from.read(&mut buf).await {
                        all.extend_from_slice(&buf[..k]);
                    }
                    let whole = all.len() as u64 == size && all == pattern(size as usize);
                    let _ = s.got(kind::SEND_GOT, n, whole, if whole { "" } else { "short" }).await;
                    let _ = btx.send(format!("send {n} {name} {}", if whole { "whole" } else { "not whole" })).await;
                });
            }
            Event::Ended { why } => {
                out.push((false, format!("ended: {why}")));
                break;
            }
            _ => {}
        }
    }
    let missing: Vec<&str> = [
        (signed && went, "the sign-in and GO"),
        (frames.len() >= 3, "3 frames"),
        (tiles, "tiles"),
        (heard, "the microphone's sound back"),
        (set.len() == 2, "both copies held"),
        (picture_back, "the picture copied back"),
        (text_back, "the text copied back"),
        (files_got.len() == 2, "both files' word"),
        (came.iter().any(|c| c.starts_with("send 6 ")), "file 6 from the Zirah"),
        (back_key.is_some(), "the come-back key"),
    ]
    .into_iter()
    .filter(|(done, _)| !done)
    .map(|(_, what)| what)
    .collect();
    out.extend(within.late("signed in, the whole line", &missing.join(", ")));
    out.push((wrong_said, "a wrong password: refused, tries left".into()));
    out.push((signed && went, "the right one: in, to see and use".into()));
    out.push((frames.len() == 3 && frames.iter().all(|f| *f), format!("the picture: {} frames whole{}", frames.iter().filter(|f| **f).count(), again.note())));
    out.push((tiles, "exact tiles on a stream of their own".into()));
    out.push((sound, "the Zirah's sound, as a datagram".into()));
    out.push((mic && heard, "this computer's microphone: asked, on, and its packets there".into()));
    set.sort();
    out.push((set == [1, 2], format!("this computer's copies held on the Zirah (CLIP_SET {set:?})")));
    out.push((picture_back, "a picture copied on the Zirah, on a stream of its own".into()));
    out.push((text_back, "text too long for the control stream, on a stream of its own".into()));
    files_got.sort_by_key(|f| f.0);
    out.push((
        files_got == [(5, true, String::new()), (6, false, "room".into())],
        format!("dropped files: one there whole, one refused ({files_got:?})"),
    ));
    came.sort();
    // (the one cut short may come here or not, as the line stops it: never as whole)
    out.push((
        came.iter().any(|c| c == "print 1 Quarterly report x2 whole") && came.iter().any(|c| c == "send 2 notes for the app.txt whole")
            && !came.iter().any(|c| c == "print 3 Cut short x1 whole") && came.iter().any(|c| c == "send 4 .profile whole")
            && came.iter().any(|c| c == "send 6 after.txt whole"),
        format!("pages printed there and files sent from there, here whole ({came:?})"),
    ));

    // One list of offers for both ends (wire::OFFERS): all of it, both ways
    let heard = OFFERED.lock().unwrap().clone().unwrap_or_default();
    out.push((
        session.offers.iter().map(String::as_str).eq(crate::wire::OFFERS.iter().copied()) && heard.iter().map(String::as_str).eq(crate::wire::OFFERS.iter().copied()),
        format!("the offers, all of wire::OFFERS both ways (the Zirah's {:?}, the app's {heard:?})", session.offers),
    ));
    out.push((session.offers("come-back") && back_key.as_ref().is_some_and(|(k, s)| k.0 == BACK_KEY && *s == 600), "a one-time key for coming back, once in".into()));
    if back_key.is_some() {
        let said = session.got_back_key().await.is_ok();
        tokio::time::sleep(Duration::from_millis(300)).await;
        out.push((said && GOT_KEY.load(std::sync::atomic::Ordering::SeqCst), "the app says it has the key: the Zirah takes that one from now on".into()));
    }

    // 1b. Coming back after a drop: a wrong key is refused (the password then),
    // the right one lets it in again with a fresh picture
    if let Some((key, _)) = back_key {
        let wrong = "00".repeat(32);
        let (wrong_back, late) = come_back(&app, addr, &saved.peer, &wrong).await;
        out.push((wrong_back == Some(false), format!("coming back with a wrong key: refused{late}")));
        let (back, late) = come_back(&app, addr, &saved.peer, &key.0).await;
        out.push((back == Some(true), format!("coming back with its key: in again, a fresh picture{late}")));
    }
    let _ = input.send(Input::Bye).await;
    tokio::time::sleep(Duration::from_millis(300)).await;

    // 1c. A second step: six numbers sent before they're asked for go nowhere;
    // after the password they do: wrong ones are refused with tries left, the
    // right ones let it in
    out.extend(second_step(&app, addr, &saved.peer).await);

    // 2. Again, by the saved keys
    match Session::open(&app, addr, Some(&saved.peer), "Check App", "linux").await {
        Ok(s) => out.push((s.paired, "again later: by the keys saved at pairing".into())),
        Err(e) => out.push((false, format!("again later: {e:?}"))),
    }

    // 2a. A frame lost on the way (a busy computer's full socket drops
    // datagrams, more than the spares mend): the app asks for the picture
    // again (REFRESH), and it comes, whole
    LOSE_ONE.store(true, std::sync::atomic::Ordering::SeqCst);
    match Session::open(&app, addr, Some(&saved.peer), "Check App", "linux").await {
        Ok(s) => {
            let (went, frames, why) = relay::picture(s).await;
            out.push((went && frames == 3 && why.contains(" sent again, asked by REFRESH"), format!("a frame lost on the way: asked for again, the picture whole ({frames} frames){why}")));
        }
        Err(e) => out.push((false, format!("a frame lost on the way: {e:?}"))),
    }
    LOSE_ONE.store(false, std::sync::atomic::Ordering::SeqCst);

    // 2b. A network that lets no UDP through: UDP to a port where nothing
    // answers, then the same line over TCP (the door's own TCP port here, 443
    // on a Zirah), sealed the same, all the way to the picture
    out.extend(over_tcp(&app, port, &saved.peer).await);

    // 2c. Through a relay: the door's link to it over UDP and TCP, apps
    // through it over UDP and TCP, and what it must never let through. An
    // app from before is paired too (its pairing knocks the old way), as on
    // a Zirah whose other computer hasn't updated yet
    let older = Identity::generate().unwrap();
    let older_peer = Peer { ed25519: hex(&older.ed25519), mldsa: hex(&older.mldsa_public), name: "Older App".into(), system: "linux".into(), knock: secret_of(&hex(&older.ed25519)) };
    PEERS.lock().unwrap().push((older_peer, false));
    send_peers(&fsx).await;
    tokio::time::sleep(Duration::from_millis(100)).await;
    out.extend(relay::run(&app, &older, &zirah_key, addr, &saved.peer, &fsx, &mut rsr).await);

    // 2d. The knock: each pairing's own secret, the old way only while a
    // pairing still knocks so, never back to it
    out.extend(knocks(&app, &older, addr, &saved.peer, &fsx).await);

    // 3. What must be refused
    let stranger = Identity::generate().unwrap();
    // (with the app's knock secret: the seal refuses it all the same)
    let fake = Peer { ed25519: hex(&zirah_key), mldsa: saved.peer.mldsa.clone(), name: "x".into(), knock: saved.peer.knock.clone(), ..Default::default() };
    match Session::open(&stranger, addr, Some(&fake), "Stranger", "linux").await {
        Err(Refused::NotPaired) | Err(Refused::Failed { .. }) => out.push((true, "a key it doesn't know: refused".into())),
        r => out.push((false, format!("a key it doesn't know: {:?}", r.err()))),
    }
    // (its Ed25519 key as saved, its ML-DSA key not: someone with only half of its keys)
    let other = Identity::generate().unwrap();
    let changed = Peer { ed25519: hex(&zirah_key), mldsa: hex(&other.mldsa_public), name: "x".into(), knock: saved.peer.knock.clone(), ..Default::default() };
    match Session::open(&app, addr, Some(&changed), "Check App", "linux").await {
        Err(Refused::KeyChanged) => out.push((true, "a Zirah whose key changed: refused, warned".into())),
        r => out.push((false, format!("a Zirah whose key changed: {:?}", r.err()))),
    }
    let own = saved.peer.knock.bytes().map(|mut b| {
        let k = crate::knock::own_key(&b);
        crate::wipe::bytes(&mut b);
        k
    });
    let own = own.unwrap_or_else(|| crate::knock::paired_key(&zirah_key));
    out.push((odd_app(addr, own.clone(), &app, false).await, "a paired app with X25519 alone: no connection".into()));
    out.push((odd_app(addr, own, &app, true).await, "a paired app with AES-128 alone: no connection".into()));
    let _ = fsx.send(FromShell::Off).await;
    while let Ok(l) = lsr.try_recv() {
        logs.push(l);
    }
    // The shell heard what became of each, once: the app's word, or the line's on one cut short
    let mut backs: Vec<&String> = logs.iter().filter(|l| l.starts_with("back ")).collect();
    backs.sort();
    out.push((
        backs == ["back 1 true ", "back 2 true ", "back 3 false short", "back 4 true ", "back 5 false stopped", "back 6 true "],
        format!("the shell told of each, once ({backs:?})"),
    ));
    for l in logs {
        out.push((true, format!("(door) {l}")));
    }
    out
}

#[cfg(test)]
mod tests {
    #[tokio::test(flavor = "multi_thread", worker_threads = 2)]
    async fn the_whole_line() {
        // (each wait in it has a deadline of its own; this is the backstop: it
        // takes about a minute, so five are a hang, never a slow computer)
        let report = tokio::time::timeout(std::time::Duration::from_secs(300), super::run()).await.expect("the whole line: no end in 300 s");
        for (ok, l) in &report {
            eprintln!("{} {l}", if *ok { "ok" } else { "NO" });
        }
        assert!(report.iter().all(|(ok, _)| *ok));
    }
}

