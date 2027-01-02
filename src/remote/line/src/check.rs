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
/// What reached the stand-in screen ("clipboard", "text N" letters, "clip N",
/// "mic"), keeper ("file N", "data N", "end N", "drop N") and the table's
/// printer ("got N true|false why") (rules_every_way)
static AT_SCREEN: std::sync::Mutex<Vec<String>> = std::sync::Mutex::new(Vec::new());
static AT_KEEPER: std::sync::Mutex<Vec<String>> = std::sync::Mutex::new(Vec::new());
static AT_PRINTER: std::sync::Mutex<Vec<String>> = std::sync::Mutex::new(Vec::new());
/// rules_every_way is on: the stand-in screen makes copies of its own when
/// asked (REFRESH TABLE_COPIES) instead of sending the app's back, and the
/// stand-in shell gives the table's printer (its jobs from TABLE_JOBS), on
/// coming back too
static TABLE: std::sync::atomic::AtomicBool = std::sync::atomic::AtomicBool::new(false);
static TABLE_JOBS: std::sync::Mutex<Option<mpsc::UnboundedReceiver<(u32, &'static str, usize)>>> = std::sync::Mutex::new(None);
const TABLE_COPIES: u8 = 0x7e;

fn seen(at: &std::sync::Mutex<Vec<String>>, what: &str) -> bool {
    at.lock().unwrap().iter().any(|s| s == what)
}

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
            // (the table: the Zirah's own copies, short, long and a picture, and its
            // sound; before the REFRESH below, which would take its ask too)
            to_screen::REFRESH if b == [TABLE_COPIES] => {
                let _ = wire::write(&mut w, from_screen::CLIPBOARD, "the Zirah's copy".as_bytes()).await;
                let _ = wire::write(&mut w, from_screen::CLIPBOARD, &vec![b'z'; crate::carry::MOST_CONTROL_TEXT + 1000]).await;
                let mut pic = vec![crate::carry::PNG];
                pic.extend_from_slice(&a_png());
                let _ = wire::write(&mut w, from_screen::CLIP, &pic).await;
                let _ = wire::write(&mut w, from_screen::SOUND, b"opus-from-the-zirah").await;
            }
            to_screen::REFRESH if refreshes < 3 => {
                refreshes += 1;
                asked = true;
                REFRESHED.fetch_add(1, std::sync::atomic::Ordering::SeqCst);
            }
            to_screen::CREDIT => credit += b.get(..2).map_or(1, |c| u16::from_be_bytes([c[0], c[1]]) as u32),
            to_screen::SOUND => { let _ = wire::write(&mut w, from_screen::SOUND, b"opus-from-the-zirah").await; }
            to_screen::ASK if b == [crate::desk::ask::MIC_ON] => { let _ = wire::write_json(&mut w, from_screen::MIC, &json!({"on": true, "why": "asked"})).await; }
            to_screen::MIC => {
                AT_SCREEN.lock().unwrap().push("mic".into());
                if let Some((_, opus, _)) = crate::sound::read(crate::sound::MIC, &b) {
                    let mut back = b"heard:".to_vec();
                    back.extend_from_slice(opus);
                    let _ = wire::write(&mut w, from_screen::SOUND, &back).await;
                }
            }
            to_screen::CLIPBOARD => AT_SCREEN.lock().unwrap().push("clipboard".into()),
            to_screen::TEXT => AT_SCREEN.lock().unwrap().push(format!("text {}", String::from_utf8_lossy(&b).chars().count())),
            // A copy from the app: held (CLIP_SET), and back as the Zirah's own copy
            to_screen::CLIP => {
                if let Some((n, what, data)) = crate::carry::read_clip(&b) {
                    AT_SCREEN.lock().unwrap().push(format!("clip {n}"));
                    let mut set = n.to_be_bytes().to_vec();
                    set.push(1);
                    let _ = wire::write(&mut w, from_screen::CLIP_SET, &set).await;
                    if TABLE.load(std::sync::atomic::Ordering::SeqCst) {
                    } else if what == crate::carry::TEXT {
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
        {
            let mut at = AT_KEEPER.lock().unwrap();
            let said = match k {
                keeper::FILE => format!("file {n}"),
                keeper::DATA => format!("data {n}"),
                keeper::END => format!("end {n}"),
                keeper::DROP => format!("drop {n}"),
                _ => String::new(),
            };
            if !said.is_empty() && at.last() != Some(&said) {
                at.push(said);
            }
        }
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

/// What the stand-in shell's printer sends: nothing (a later session's:
/// nobody prints there), the usual pages and files, or one big file that the
/// rules cut off on the way, then pages
#[derive(Clone, Copy, PartialEq)]
enum Jobs {
    None,
    Usual,
    Big,
}

/// The big file's size, and the printer's word that the line stopped it ("off")
const BIG: u64 = 64 << 20;
static BIG_OFF: std::sync::atomic::AtomicBool = std::sync::atomic::AtomicBool::new(false);

/// A stand-in for the shell's side of "print-out": pages printed (2 copies),
/// a file sent, pages cut short on the way, and the word on each logged
async fn printer(stream: tokio::io::DuplexStream, log: mpsc::Sender<String>, jobs: Jobs) {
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
    // (the line's word on the big file came: it's stopped, or went whole)
    let answered = std::sync::atomic::AtomicBool::new(false);
    let writer = async {
        // (a later session's printer is quiet: nobody prints there)
        if jobs == Jobs::None {
            std::future::pending::<()>().await;
        }
        // One big file, piece by piece, until the line says the rules turned it
        // off; then pages, which are still on
        if jobs == Jobs::Big {
            use crate::carry::keeper::numbered;
            let head = json!({"what": "send", "name": "big.bin", "size": BIG});
            let _ = wire::write(&mut w, back::START, &numbered(1, head.to_string().as_bytes())).await;
            // (each piece whole: the line reads on, and drops those of one it stopped)
            let mut at = 0u64;
            while at < BIG && !answered.load(std::sync::atomic::Ordering::SeqCst) {
                let piece: Vec<u8> = (at..(at + back::PIECE as u64).min(BIG)).map(|i| (i % 251) as u8).collect();
                if wire::write(&mut w, back::DATA, &numbered(1, &piece)).await.is_err() {
                    break;
                }
                at += piece.len() as u64;
            }
            if at >= BIG {
                let _ = wire::write(&mut w, back::END, &numbered(1, &[])).await;
            }
            for _ in 0..600 {
                if answered.load(std::sync::atomic::Ordering::SeqCst) {
                    break;
                }
                tokio::time::sleep(Duration::from_millis(50)).await;
            }
            send(&mut w, 2, json!({"what": "print", "title": "After the file", "copies": 1}), a_pdf(), true).await;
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
                // (the big file's session keeps its words to itself: the first
                // session's are counted in the log)
                if jobs == Jobs::Big {
                    if wire::u32_at(&b, 0) == 1 {
                        BIG_OFF.store(&b[4..] == b"\0off", std::sync::atomic::Ordering::SeqCst);
                        answered.store(true, std::sync::atomic::Ordering::SeqCst);
                    }
                    continue;
                }
                let _ = log.send(format!("back {} {} {}", wire::u32_at(&b, 0), b[4] == 1, String::from_utf8_lossy(&b[5..]))).await;
            }
        }
    };
    tokio::select! { _ = writer => {}, _ = reader => {} }
}

/// The table's stand-in for the shell's side of "print-out": each job it's
/// given, START, its pieces and END (pages as a whole PDF of about that
/// size), and the line's word on each kept in AT_PRINTER
async fn table_printer(stream: tokio::io::DuplexStream, mut jobs: mpsc::UnboundedReceiver<(u32, &'static str, usize)>) {
    use crate::carry::{back, keeper::numbered};
    let (mut r, mut w) = tokio::io::split(stream);
    let writer = async {
        while let Some((n, what, size)) = jobs.recv().await {
            let (head, data) = if what == "print" {
                let mut v = b"%PDF-1.7\n%\xe2\xe3\xcf\xd3\n".to_vec();
                v.extend_from_slice(&frame_bytes(size));
                v.extend_from_slice(b"\nstartxref\n116\n%%EOF\n");
                (json!({"what": "print", "title": "Table pages", "copies": 1}), v)
            } else {
                (json!({"what": "send", "name": "table.bin", "size": size}), pattern(size))
            };
            let mut out = vec![(back::START, numbered(n, head.to_string().as_bytes()))];
            out.extend(data.chunks(back::PIECE).map(|p| (back::DATA, numbered(n, p))));
            out.push((back::END, numbered(n, &[])));
            for (k, b) in out {
                if wire::write(&mut w, k, &b).await.is_err() {
                    return;
                }
            }
        }
        std::future::pending::<()>().await;
    };
    let reader = async {
        while let Ok(Some((k, b))) = wire::read(&mut r, 64).await {
            if k == back::GOT && b.len() >= 5 {
                AT_PRINTER.lock().unwrap().push(format!("got {} {} {}", wire::u32_at(&b, 0), b[4] == 1, String::from_utf8_lossy(&b[5..])));
            }
        }
    };
    tokio::select! { _ = writer => {}, _ = reader => {} }
}

/// The table's keeper and printer for a connection (TABLE)
async fn table_parts(to: &mpsc::Sender<FromShell>, id: &str) {
    let (a, b) = tokio::io::duplex(1 << 20);
    tokio::spawn(keeper(b));
    let _ = to.send(FromShell::Files { id: id.into(), stream: Box::new(a) }).await;
    let (a, b) = tokio::io::duplex(48 << 10);
    let jobs = TABLE_JOBS.lock().unwrap().take().unwrap_or_else(|| mpsc::unbounded_channel().1);
    tokio::spawn(table_printer(b, jobs));
    let _ = to.send(FromShell::PrintOut { id: id.into(), stream: Box::new(a) }).await;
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
                // ("big": as "right", with the printer's one big file;
                // "table": with the table's printer, rules_every_way)
                let big = password == b"big";
                let table = password == b"table";
                let ok = password == b"right" || big || table;
                let _ = to.send(FromShell::PasswordResult { id: id.clone(), ok, left: if ok { 3 } else { 2 }, next: String::new() }).await;
                if ok {
                    let _ = to.send(FromShell::Asking { id: id.clone(), seconds: 30 }).await;
                    let (a, b) = tokio::io::duplex(1 << 20);
                    tokio::spawn(screen(b));
                    let _ = to.send(FromShell::Media { id: id.clone(), can: "use".into(), stream: Box::new(a) }).await;
                    if table {
                        table_parts(&to, &id).await;
                        continue;
                    }
                    let (a, b) = tokio::io::duplex(1 << 20);
                    tokio::spawn(keeper(b));
                    let _ = to.send(FromShell::Files { id: id.clone(), stream: Box::new(a) }).await;
                    // (smaller than a piece, as a socket's buffer may be: the shell's pieces come in parts)
                    let (a, b) = tokio::io::duplex(48 << 10);
                    let jobs = if big {
                        Jobs::Big
                    } else if PRINTED.swap(true, std::sync::atomic::Ordering::SeqCst) {
                        Jobs::None
                    } else {
                        Jobs::Usual
                    };
                    tokio::spawn(printer(b, log.clone(), jobs));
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
                    let _ = to.send(FromShell::Media { id: id.clone(), can: "use".into(), stream: Box::new(a) }).await;
                    if TABLE.load(std::sync::atomic::Ordering::SeqCst) {
                        table_parts(&to, &id).await;
                    }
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

/// The Zirah's rules (CONTRACT.md "Rules"): what's off isn't offered, and
/// is said in HELLO_BACK; turned off while an app is in, it goes at once and
/// the app is told (TURNED_OFF), and what it then sends of it goes nowhere
async fn rules(app: &Identity, addr: SocketAddr, zirah: &Peer, shell: &mpsc::Sender<FromShell>) -> Vec<(bool, String)> {
    use crate::desk;
    let mut out = Vec::new();
    let _ = shell.send(FromShell::Rules { off: vec!["files".into(), "print".into()] }).await;
    tokio::time::sleep(Duration::from_millis(100)).await;
    let session = match Session::open(app, addr, Some(zirah), "Check App", "linux").await {
        Ok(s) => Arc::new(s),
        Err(e) => {
            out.push((false, format!("rules: reaching it: {e:?}")));
            return out;
        }
    };
    out.push((
        session.off == ["files", "print"] && !session.has(desk::FILES) && !session.has(desk::PRINT) && session.has(desk::SEND) && session.has(desk::PICTURES) && session.clipboard(),
        format!("rules: files and printing off aren't offered, and are named ({:?}; for work: {})", session.off, session.desk.names().join(", ")),
    ));
    let _ = session.sign_in("right").await;
    let (mut ev, input) = session.clone().run().await;
    let mut turned: Option<Vec<String>> = None;
    let mut went = false;
    while let Ok(Some(e)) = tokio::time::timeout(Duration::from_secs(10), ev.recv()).await {
        match e {
            Event::Go { .. } if !went => {
                went = true;
                let _ = shell.send(FromShell::Rules { off: vec!["files".into(), "print".into(), "clipboard".into(), "mic".into(), "sound".into()] }).await;
            }
            Event::TurnedOff(off) => {
                turned = Some(off);
                break;
            }
            Event::Ended { why } => {
                out.push((false, format!("rules: ended: {why}")));
                break;
            }
            _ => {}
        }
    }
    let mut said = turned.clone().unwrap_or_default();
    said.sort();
    out.push((
        went && said == ["clipboard", "mic", "sound"] && !session.clipboard() && !session.has(desk::MIC) && !session.has(desk::SOUND) && !session.has(desk::PICTURES) && session.has(desk::SEND),
        format!("rules: the clipboard, the microphone and sound turned off while in: gone at once, the app told ({turned:?}; on now: {})", session.desk_now().join(", ")),
    ));
    // (what it would send of those goes nowhere: dropped here, and at the door)
    let sent = session.send_file(9, "after.txt", 3, &b"abc"[..], |_| {}, &std::sync::atomic::AtomicBool::new(false)).await;
    out.push((sent.is_err(), "rules: files off: nothing goes".into()));
    let _ = input.send(Input::Bye).await;
    let _ = shell.send(FromShell::Rules { off: vec![] }).await;
    tokio::time::sleep(Duration::from_millis(300)).await;
    out.extend(rules_off_from_the_start(app, addr, zirah, shell).await);
    out.extend(rules_copy_one_way(app, addr, zirah, shell).await);
    out.extend(rules_every_way(app, addr, zirah, shell).await);
    out.extend(send_waits(app, addr, zirah, shell).await);
    out.extend(rules_mid_file(app, addr, zirah, shell).await);
    out
}

/// The clipboard off by the rules from the start: HELLO_BACK says so, and
/// after GO the app hears nothing more of it (the Zirah says it again then,
/// for what was turned off before it let the app in; the app knew already,
/// so its page shows no second "turned off")
async fn rules_off_from_the_start(app: &Identity, addr: SocketAddr, zirah: &Peer, shell: &mpsc::Sender<FromShell>) -> Vec<(bool, String)> {
    let mut out = Vec::new();
    let _ = shell.send(FromShell::Rules { off: vec!["clipboard".into()] }).await;
    tokio::time::sleep(Duration::from_millis(100)).await;
    let session = match Session::open(app, addr, Some(zirah), "Check App", "linux").await {
        Ok(s) => Arc::new(s),
        Err(e) => {
            out.push((false, format!("rules from the start: reaching it: {e:?}")));
            return out;
        }
    };
    let _ = session.sign_in("right").await;
    let (mut ev, input) = session.clone().run().await;
    let (mut went, mut turned) = (false, Vec::new());
    let mut until = tokio::time::Instant::now() + Duration::from_secs(10);
    while let Ok(Some(e)) = tokio::time::timeout_at(until, ev.recv()).await {
        match e {
            Event::Go { .. } if !went => {
                went = true;
                // (what the Zirah sends right after GO comes well within this)
                until = tokio::time::Instant::now() + Duration::from_millis(1500);
            }
            Event::TurnedOff(off) => turned.push(off),
            Event::Ended { why } => {
                out.push((false, format!("rules from the start: ended: {why}")));
                break;
            }
            _ => {}
        }
    }
    out.push((
        went && turned.is_empty() && session.off == ["clipboard"] && !session.clipboard() && session.turned_off() == ["clipboard"],
        format!("rules: the clipboard off from the start: named in the answer, and no TURNED_OFF for it after GO (heard {turned:?}; off {:?})", session.off),
    ));
    let _ = input.send(Input::Bye).await;
    let _ = shell.send(FromShell::Rules { off: vec![] }).await;
    tokio::time::sleep(Duration::from_millis(300)).await;
    out
}

/// Copying one way only (the board A13): off from the Zirah at the start,
/// then the other way too while in. The app's end knows which, each time
async fn rules_copy_one_way(app: &Identity, addr: SocketAddr, zirah: &Peer, shell: &mpsc::Sender<FromShell>) -> Vec<(bool, String)> {
    use crate::desk;
    let mut out = Vec::new();
    let _ = shell.send(FromShell::Rules { off: vec!["copy-from".into()] }).await;
    tokio::time::sleep(Duration::from_millis(100)).await;
    let session = match Session::open(app, addr, Some(zirah), "Check App", "linux").await {
        Ok(s) => Arc::new(s),
        Err(e) => {
            out.push((false, format!("rules, one way: reaching it: {e:?}")));
            return out;
        }
    };
    out.push((
        session.off == ["copy-from"] && !session.copy_from() && session.copy_to() && session.clipboard() && session.has(desk::PICTURES) && session.has(desk::FILES),
        format!("rules: copying from the Zirah off, to it on: named, and the app copies only to it ({:?}; for work: {})", session.off, session.desk.names().join(", ")),
    ));
    let _ = session.sign_in("right").await;
    let (mut ev, input) = session.clone().run().await;
    let mut turned: Option<Vec<String>> = None;
    let mut went = false;
    while let Ok(Some(e)) = tokio::time::timeout(Duration::from_secs(10), ev.recv()).await {
        match e {
            Event::Go { .. } if !went => {
                went = true;
                let _ = shell.send(FromShell::Rules { off: vec!["copy-from".into(), "copy-to".into()] }).await;
            }
            Event::TurnedOff(off) => {
                turned = Some(off);
                break;
            }
            Event::Ended { why } => {
                out.push((false, format!("rules, one way: ended: {why}")));
                break;
            }
            _ => {}
        }
    }
    let said = turned.clone().unwrap_or_default();
    out.push((
        went && said.iter().any(|n| n == "copy-to") && !said.iter().any(|n| n == "copy-from") && !session.copy_to() && !session.clipboard() && !session.has(desk::PICTURES) && session.has(desk::FILES),
        format!("rules: copying to the Zirah turned off too while in: both ways gone, the app told ({turned:?}; on now: {})", session.desk_now().join(", ")),
    ));
    let _ = input.send(Input::Bye).await;
    let _ = shell.send(FromShell::Rules { off: vec![] }).await;
    tokio::time::sleep(Duration::from_millis(300)).await;
    out
}

/// Every way data goes for work, and the part of the rules that stops it
/// there (rules_every_way)
#[derive(Clone, Copy, Debug, PartialEq)]
enum Way {
    /// The app's copy on the control stream (CLIPBOARD: the clipboard every
    /// app has, an older one without desk names too)
    ClipboardIn,
    /// Typing past 32 letters at once (TEXT: a paste by another road)
    LongTextIn,
    /// The app's copy of a picture on a CLIP stream of its own (3 MB: more
    /// than a stream holds unread, so whether the door stopped it or read it
    /// all shows at the app's end: table_clip)
    ClipIn,
    /// The Zirah's copy on the control stream (CLIPBOARD, as older apps take it)
    ClipboardOut,
    /// The Zirah's long copy on a CLIP stream
    LongTextOut,
    /// The Zirah's picture on a CLIP stream
    PictureOut,
    /// Pages printed on the Zirah (START, pieces, END)
    PrintStart,
    /// A file from Files › Send to
    SendStart,
    /// A file dropped on the app's window
    Drop,
    /// The Zirah's sound
    Sound,
    /// The app's microphone (asked, then its packets)
    Mic,
    /// Pages, a file sent and a file dropped, going when the rules change
    PrintMid,
    SendMid,
    DropMid,
    /// A picture copied from the app, its start read before the rules
    /// change and the rest after (the desk's own gate: desk.rs clip)
    ClipMid,
}

impl Way {
    /// What a session sends at once (and again after the rules change mid-way)
    const AT_ONCE: [Way; 6] = [Way::ClipboardIn, Way::LongTextIn, Way::ClipIn, Way::ClipboardOut, Way::LongTextOut, Way::PictureOut];
    const MORE: [Way; 5] = [Way::Sound, Way::Mic, Way::PrintStart, Way::SendStart, Way::Drop];
    const MID: [Way; 4] = [Way::PrintMid, Way::SendMid, Way::DropMid, Way::ClipMid];
    /// An app without desk names has only the clipboard on the control stream
    const OLDER: [Way; 2] = [Way::ClipboardIn, Way::ClipboardOut];
    /// Stopped, these say so (the others stopped are only not there)
    const ANSWERED: [Way; 8] = [Way::PrintStart, Way::SendStart, Way::PrintMid, Way::SendMid, Way::Drop, Way::DropMid, Way::ClipIn, Way::ClipMid];

    /// The rules' names (desk::RULED) that stop it
    fn stopped_by(self) -> &'static [&'static str] {
        use crate::desk::{CLIPBOARD, COPY_FROM, COPY_TO, FILES, MIC, PRINT, SEND, SOUND};
        match self {
            Way::ClipboardIn | Way::LongTextIn | Way::ClipIn | Way::ClipMid => &[COPY_TO, CLIPBOARD],
            Way::ClipboardOut | Way::LongTextOut | Way::PictureOut => &[COPY_FROM, CLIPBOARD],
            Way::PrintStart | Way::PrintMid => &[PRINT],
            Way::SendStart | Way::SendMid => &[SEND],
            Way::Drop | Way::DropMid => &[FILES],
            Way::Sound => &[SOUND],
            Way::Mic => &[MIC],
        }
    }

    fn stopped(self, off: &[&str]) -> bool {
        self.stopped_by().iter().any(|n| off.contains(n))
    }
}

/// What the app's end heard in a table session ("clipboard-out", "long-out",
/// "picture-out", "sound", "set N true", "print N whole|cut", "send N …",
/// "file-got N true|false why", "drop N sent|stopped", "turned-off NAME")
type Heard = Arc<std::sync::Mutex<Vec<String>>>;

/// Numbers of the table's copies, pages and files (each way its own)
const T_CLIP: u32 = 41;
const T_CLIP_MID: u32 = 42;
const T_PRINT: u32 = 51;
const T_SEND: u32 = 52;
const T_DROP: u32 = 61;
const T_PRINT_MID: u32 = 71;
const T_SEND_MID: u32 = 72;
const T_DROP_MID: u32 = 81;

/// Whether a way went (Some(true)), was stopped as the contract says
/// (Some(false)), or neither yet (None), with the rules `off` now
fn way_now(w: Way, heard: &Heard, off: &[&str]) -> Option<bool> {
    let h = |s: &str| heard.lock().unwrap().iter().any(|x| x == s);
    let screen = |s: &str| seen(&AT_SCREEN, s);
    let printer = |s: &str| seen(&AT_PRINTER, s);
    let keeper = |s: &str| seen(&AT_KEEPER, s);
    let back = |n: u32, what: &str| {
        // (went: the app had it whole and said so; stopped: the shell told "off", the app none of it whole)
        if h(&format!("{what} {n} whole")) && printer(&format!("got {n} true ")) {
            Some(true)
        } else if printer(&format!("got {n} false off")) && !h(&format!("{what} {n} whole")) {
            Some(false)
        } else {
            None
        }
    };
    match w {
        Way::ClipboardIn => screen("clipboard").then_some(true),
        Way::LongTextIn => screen("text 200").then_some(true),
        // A picture on the Zirah's screen went, whatever came back; where it
        // should go, it went only once the Zirah's word on it came back too
        // (that word goes by the same rule, so it can't be what tells a
        // leak). Where it shouldn't, the door must stop its stream: one the
        // door read to the end went past the door's gate (carried), even if
        // the desk's kept it from the screen
        Way::ClipIn | Way::ClipMid => {
            let n = if w == Way::ClipIn { T_CLIP } else { T_CLIP_MID };
            if screen(&format!("clip {n}")) && (w.stopped(off) || h(&format!("set {n} true"))) {
                Some(true)
            } else if w == Way::ClipIn && w.stopped(off) && h(&format!("clip-read {n}")) {
                Some(true)
            } else if w == Way::ClipIn && h(&format!("clip-stopped {n}")) {
                Some(false)
            } else if w == Way::ClipMid && h(&format!("clip-read {n}")) && !screen(&format!("clip {n}")) {
                // (past the door's gate before the rules changed: the desk's holds it)
                Some(false)
            } else {
                None
            }
        }
        Way::ClipboardOut => h("clipboard-out").then_some(true),
        Way::LongTextOut => h("long-out").then_some(true),
        Way::PictureOut => h("picture-out").then_some(true),
        Way::Sound => h("sound").then_some(true),
        Way::Mic => screen("mic").then_some(true),
        Way::PrintStart => back(T_PRINT, "print"),
        Way::SendStart => back(T_SEND, "send"),
        Way::PrintMid => back(T_PRINT_MID, "print"),
        Way::SendMid => back(T_SEND_MID, "send"),
        // (dropped before: its stream stopped, nothing at the keeper; mid-way:
        // the app told "off", the keeper told to drop it)
        Way::Drop => {
            if keeper(&format!("end {T_DROP}")) && h(&format!("file-got {T_DROP} true ")) {
                Some(true)
            } else if h(&format!("drop {T_DROP} stopped")) && !keeper(&format!("file {T_DROP}")) {
                Some(false)
            } else {
                None
            }
        }
        Way::DropMid => {
            if keeper(&format!("end {T_DROP_MID}")) && h(&format!("file-got {T_DROP_MID} true ")) {
                Some(true)
            } else if h(&format!("file-got {T_DROP_MID} false off")) && keeper(&format!("drop {T_DROP_MID}")) && !keeper(&format!("end {T_DROP_MID}")) {
                Some(false)
            } else {
                None
            }
        }
    }
}

/// How a table session gets in
#[derive(Clone, Copy, PartialEq)]
enum GetsIn {
    Password,
    ComeBack,
    /// An app without desk names (as before 0.9.13's desk)
    Older,
}

/// Sends these ways, past the app's own checks
async fn table_send(ways: &[Way], s: &Arc<Session>, input: &mpsc::Sender<Input>, jobs: &mpsc::UnboundedSender<(u32, &'static str, usize)>, heard: &Heard) {
    for w in ways {
        match w {
            Way::ClipboardIn => { let _ = input.send(Input::Clipboard("the app's copy".into())).await; }
            Way::LongTextIn => { let _ = input.send(Input::Text("x".repeat(200))).await; }
            // (the picture seen through before the rest: 3 MB on the way slows
            // the drop's pace; the one in two parts waits for the rules)
            Way::ClipIn => table_clip(s, heard, T_CLIP, false).await,
            Way::ClipMid => {
                let (s, heard) = (s.clone(), heard.clone());
                tokio::spawn(async move { table_clip(&s, &heard, T_CLIP_MID, true).await });
            }
            // (the stand-in screen makes its copies and sound at once, for these four)
            Way::ClipboardOut => { let _ = input.send(Input::Refresh { feed: TABLE_COPIES }).await; }
            Way::LongTextOut | Way::PictureOut | Way::Sound => {}
            Way::Mic => {
                let _ = input.send(Input::MicAsk(true)).await;
                tokio::time::sleep(Duration::from_millis(50)).await;
                let _ = input.send(Input::Mic(b"opus-from-the-app".to_vec())).await;
            }
            Way::PrintStart => { let _ = jobs.send((T_PRINT, "print", 40_000)); }
            Way::SendStart => { let _ = jobs.send((T_SEND, "send", 100_000)); }
            Way::PrintMid => { let _ = jobs.send((T_PRINT_MID, "print", 2 << 20)); }
            Way::SendMid => { let _ = jobs.send((T_SEND_MID, "send", 2 << 20)); }
            Way::Drop | Way::DropMid => {
                let (n, size) = if *w == Way::Drop { (T_DROP, 100_000) } else { (T_DROP_MID, 2 << 20) };
                let (s, heard) = (s.clone(), heard.clone());
                tokio::spawn(async move {
                    let stop = std::sync::atomic::AtomicBool::new(false);
                    let data = std::io::Cursor::new(pattern(size));
                    let r = tokio::time::timeout(Duration::from_secs(10), s.send_file(n, "table drop.bin", size as u64, data, |_| {}, &stop)).await;
                    heard.lock().unwrap().push(format!("drop {n} {}", if matches!(r, Ok(Ok(()))) { "sent" } else { "stopped" }));
                });
            }
        }
    }
}

/// A picture copied from the app on a stream of the table's own: 3 MB whole
/// (more than a stream holds unread), or (`mid`) 256 KB, its start ("clip-start
/// N" once written) and the rest once the table says "mid-now". Then
/// "clip-stopped N" (the Zirah stopped it) or "clip-read N" (it read it all)
async fn table_clip(s: &Arc<Session>, heard: &Heard, n: u32, mid: bool) {
    let mut png = a_png();
    png.resize(if mid { 256 << 10 } else { 3 << 20 }, 0x5a);
    let mut body = crate::carry::clip(n, crate::carry::PNG, &png);
    let mut head = (body.len() as u32 + 1).to_be_bytes().to_vec();
    head.push(kind::CLIP);
    head.append(&mut body);
    let Ok(mut c) = s.conn_for_checks().open_uni().await else { return };
    let h = |x: String| heard.lock().unwrap().push(x);
    let first = if mid { 64 << 10 } else { head.len() };
    if c.write_all(&head[..first]).await.is_err() {
        return h(format!("clip-stopped {n}"));
    }
    if mid {
        h(format!("clip-start {n}"));
        let t = std::time::Instant::now();
        while t.elapsed() < Duration::from_secs(8) && !heard.lock().unwrap().iter().any(|x| x == "mid-now") {
            tokio::time::sleep(Duration::from_millis(5)).await;
        }
        if c.write_all(&head[first..]).await.is_err() {
            return h(format!("clip-stopped {n}"));
        }
    }
    let _ = c.finish();
    match tokio::time::timeout(Duration::from_secs(8), c.stopped()).await {
        Ok(Ok(Some(_))) => h(format!("clip-stopped {n}")),
        Ok(Ok(None)) => h(format!("clip-read {n}")),
        _ => {}
    }
}

/// One table session: in (the rules `off` from the start), the ways sent at
/// once; with `mid`, the ways going when the rules turn `mid` off, and those
/// at once sent again after. Each way's result (or what was seen, when it
/// doesn't come to one of the two)
async fn table_session(
    app: &Identity,
    addr: SocketAddr,
    zirah: &Peer,
    shell: &mpsc::Sender<FromShell>,
    into: GetsIn,
    off: &[&str],
    mid: Option<(&[&str], Way)>,
) -> Result<Vec<(Way, Option<bool>)>, String> {
    let _ = shell.send(FromShell::Rules { off: off.iter().map(|s| s.to_string()).collect() }).await;
    tokio::time::sleep(Duration::from_millis(100)).await;
    let (jobs, rx) = mpsc::unbounded_channel();
    *TABLE_JOBS.lock().unwrap() = Some(rx);
    crate::desk::app_offer_none(into == GetsIn::Older);
    let opened = Session::open(app, addr, Some(zirah), "Check App", "linux").await;
    crate::desk::app_offer_none(false);
    let s = Arc::new(opened.map_err(|e| format!("{e:?}"))?);
    s.skip_own_checks();
    match into {
        GetsIn::ComeBack => s.come_back(BACK_KEY, false).await?,
        _ => s.sign_in("table").await?,
    }
    let (mut ev, input) = s.clone().run().await;
    let heard: Heard = Default::default();
    let (live_tx, mut live) = mpsc::channel::<()>(1);
    {
        let (s, heard) = (s.clone(), heard.clone());
        tokio::spawn(async move {
            while let Some(e) = ev.recv().await {
                let said = match e {
                    Event::Go { .. } => { let _ = live_tx.try_send(()); continue; }
                    Event::ClipSet { n, ok } => format!("set {n} {ok}"),
                    Event::Clipboard(t) if t.len() > crate::carry::MOST_CONTROL_TEXT => "long-out".into(),
                    Event::Clipboard(_) => "clipboard-out".into(),
                    Event::Picture(_) => "picture-out".into(),
                    Event::Sound(_) => "sound".into(),
                    Event::FileGot { n, ok, why } => format!("file-got {n} {ok} {why}"),
                    Event::TurnedOff(v) => v.iter().map(|n| format!("turned-off {n}")).collect::<Vec<_>>().join("\n"),
                    Event::Print { n, from, .. } => {
                        tokio::spawn(table_take(s.clone(), heard.clone(), "print", kind::PRINT_GOT, n, from));
                        continue;
                    }
                    Event::Sent { n, from, .. } => {
                        tokio::spawn(table_take(s.clone(), heard.clone(), "send", kind::SEND_GOT, n, from));
                        continue;
                    }
                    Event::Ended { .. } => break,
                    _ => continue,
                };
                heard.lock().unwrap().extend(said.lines().map(String::from));
            }
        });
    }
    if tokio::time::timeout(Duration::from_secs(10), live.recv()).await.is_err() {
        let _ = input.send(Input::Bye).await;
        return Err("never live".into());
    }
    for at in [&AT_SCREEN, &AT_KEEPER, &AT_PRINTER] {
        at.lock().unwrap().clear();
    }
    let mut ways: Vec<Way> = if into == GetsIn::Older { Way::OLDER.to_vec() } else { Way::AT_ONCE.iter().chain(Way::MORE.iter()).copied().collect() };
    let mut now_off: Vec<&str> = off.to_vec();
    match mid {
        None => table_send(&ways, &s, &input, &jobs, &heard).await,
        Some((turn, job)) => {
            // One of pages or a file sent, a file dropped and a picture copied, going: the rules then
            ways = vec![job, Way::DropMid, Way::ClipMid];
            table_send(&ways, &s, &input, &jobs, &heard).await;
            let job_n = if job == Way::PrintMid { T_PRINT_MID } else { T_SEND_MID };
            let t = std::time::Instant::now();
            // (the pages or the file partly at the app, the drop partly at the keeper)
            while t.elapsed() < Duration::from_secs(5)
                && !(seen(&AT_KEEPER, &format!("data {T_DROP_MID}"))
                    && heard.lock().unwrap().iter().any(|h| h == &format!("reading {job_n}"))
                    && heard.lock().unwrap().iter().any(|h| h == &format!("clip-start {T_CLIP_MID}")))
            {
                tokio::time::sleep(Duration::from_millis(5)).await;
            }
            // (the picture's start read at the door before the rules change)
            tokio::time::sleep(Duration::from_millis(100)).await;
            let _ = shell.send(FromShell::Rules { off: turn.iter().map(|s| s.to_string()).collect() }).await;
            now_off = turn.to_vec();
            // (told: then what's sent at once goes by the new rules)
            let t = std::time::Instant::now();
            while !turn.is_empty() && t.elapsed() < Duration::from_secs(3) && !turn.iter().all(|n| heard.lock().unwrap().iter().any(|h| h == &format!("turned-off {n}"))) {
                tokio::time::sleep(Duration::from_millis(5)).await;
            }
            // (what came of those before, the sound at the start too, isn't theirs)
            heard.lock().unwrap().retain(|h| !matches!(h.as_str(), "sound" | "clipboard-out" | "long-out" | "picture-out"));
            AT_SCREEN.lock().unwrap().clear();
            heard.lock().unwrap().push("mid-now".into());
            table_send(&Way::AT_ONCE, &s, &input, &jobs, &heard).await;
            table_send(&[Way::Sound, Way::Mic], &s, &input, &jobs, &heard).await;
            ways.extend(Way::AT_ONCE);
            ways.extend([Way::Sound, Way::Mic]);
        }
    }
    // Until each way that should go went, and each stopped one that's answered
    // was (6 s at most), then a moment for anything that shouldn't come
    let t = std::time::Instant::now();
    let done = |w: &Way| match way_now(*w, &heard, &now_off) {
        Some(true) => !w.stopped(&now_off),
        Some(false) => w.stopped(&now_off),
        None => w.stopped(&now_off) && !Way::ANSWERED.contains(w),
    };
    while t.elapsed() < Duration::from_secs(6) && !ways.iter().all(done) {
        tokio::time::sleep(Duration::from_millis(10)).await;
    }
    tokio::time::sleep(Duration::from_millis(500)).await;
    let out = ways.iter().map(|w| (*w, way_now(*w, &heard, &now_off))).collect();
    if mid.is_some() && !now_off.is_empty() {
        let told: Vec<String> = heard.lock().unwrap().iter().filter_map(|h| h.strip_prefix("turned-off ").map(String::from)).collect();
        if !now_off.iter().all(|n| told.iter().any(|t| t == n)) {
            let _ = input.send(Input::Bye).await;
            return Err(format!("the app wasn't told all of {now_off:?} (told {told:?})"));
        }
    }
    let _ = input.send(Input::Bye).await;
    let _ = shell.send(FromShell::Rules { off: vec![] }).await;
    tokio::time::sleep(Duration::from_millis(200)).await;
    Ok(out)
}

/// Pages or a file from the Zirah, read as they come ("reading N" once the
/// first came), then "print|send N whole|cut", and the app's word on it
async fn table_take(s: Arc<Session>, heard: Heard, what: &'static str, k: u8, n: u32, mut from: crate::app::Incoming) {
    let mut buf = vec![0u8; 64 * 1024];
    let mut first = true;
    let whole = loop {
        match from.read(&mut buf).await {
            Ok(Some(_)) => {
                if std::mem::take(&mut first) {
                    heard.lock().unwrap().push(format!("reading {n}"));
                }
            }
            Ok(None) => break true,
            Err(_) => break false,
        }
    };
    heard.lock().unwrap().push(format!("{what} {n} {}", if whole { "whole" } else { "cut" }));
    let _ = s.got(k, n, whole, if whole { "" } else { "short" }).await;
}

/// How the app's word on a file from the Zirah may come (the review's L3):
/// accepted late, declined, or never said
#[derive(Clone, Copy, PartialEq, Debug)]
enum Late {
    Accept,
    Decline,
    Never,
}

/// The app's side of one that comes late: nothing read for `wait`, as the
/// app reads nothing until the person accepts it
async fn late_take(s: Arc<Session>, heard: Heard, what: &'static str, k: u8, n: u32, mut from: crate::app::Incoming, wait: Duration, late: Late) {
    tokio::time::sleep(wait).await;
    match late {
        Late::Accept => table_take(s, heard, what, k, n, from).await,
        Late::Decline => {
            from.stop();
            heard.lock().unwrap().push(format!("{what} {n} declined"));
            let _ = s.got(k, n, false, "stopped").await;
        }
        // (late_session holds it, not read, no word, until the session ends)
        Late::Never => drop(from),
    }
}

/// One session: job `n` (`what`, `size` bytes) answered `late` after `wait`,
/// then a small file sent at once after it. The shell's word on each, and
/// how long the first took
async fn late_session(
    app: &Identity,
    addr: SocketAddr,
    zirah: &Peer,
    shell: &mpsc::Sender<FromShell>,
    job: (u32, &'static str, usize),
    wait: Duration,
    late: Late,
) -> Result<(String, String, Duration), String> {
    let _ = shell.send(FromShell::Rules { off: vec![] }).await;
    let (jobs, rx) = mpsc::unbounded_channel();
    *TABLE_JOBS.lock().unwrap() = Some(rx);
    let s = Arc::new(Session::open(app, addr, Some(zirah), "Check App", "linux").await.map_err(|e| format!("{e:?}"))?);
    s.sign_in("table").await?;
    let (mut ev, input) = s.clone().run().await;
    let heard: Heard = Default::default();
    let (live_tx, mut live) = mpsc::channel::<()>(1);
    let first = job.0;
    {
        let (s, heard) = (s.clone(), heard.clone());
        tokio::spawn(async move {
            let mut held = Vec::new();
            while let Some(e) = ev.recv().await {
                let (what, k, n, from) = match e {
                    Event::Go { .. } => {
                        let _ = live_tx.try_send(());
                        continue;
                    }
                    Event::Print { n, from, .. } => ("print", kind::PRINT_GOT, n, from),
                    Event::Sent { n, from, .. } => ("send", kind::SEND_GOT, n, from),
                    Event::Ended { .. } => break,
                    _ => continue,
                };
                let (wait, late) = if n == first { (wait, late) } else { (Duration::ZERO, Late::Accept) };
                if late == Late::Never {
                    held.push(from);
                    continue;
                }
                tokio::spawn(late_take(s.clone(), heard.clone(), what, k, n, from, wait, late));
            }
        });
    }
    if tokio::time::timeout(Duration::from_secs(10), live.recv()).await.is_err() {
        let _ = input.send(Input::Bye).await;
        return Err("never live".into());
    }
    AT_PRINTER.lock().unwrap().clear();
    let t = std::time::Instant::now();
    let _ = jobs.send(job);
    let _ = jobs.send((first + 1, "send", 20_000));
    let word = |n: u32| AT_PRINTER.lock().unwrap().iter().find(|l| l.starts_with(&format!("got {n} "))).cloned();
    // (both words waited for, in whatever order they come: the next job is
    // small, and its word reached the shell before the big one's once, on a
    // loaded machine)
    let mut took = None;
    let until = crate::carry::back::send_wait() * 2 + wait;
    loop {
        if took.is_none() && word(first).is_some() {
            took = Some(t.elapsed());
        }
        if (took.is_some() && word(first + 1).is_some()) || t.elapsed() >= until {
            break;
        }
        tokio::time::sleep(Duration::from_millis(20)).await;
    }
    let _ = input.send(Input::Bye).await;
    tokio::time::sleep(Duration::from_millis(200)).await;
    let said = |n: u32| word(n).unwrap_or_else(|| "nothing".into());
    Ok((said(first), said(first + 1), took.unwrap_or_else(|| t.elapsed())))
}

/// Files sent from the Zirah wait for the person (the review's L3, the
/// coordinator's A): the app reads none of it until Accept, so the door waits
/// SEND_WAIT for room for each piece (pages only PRINT_STALL, as before). On
/// a clock 60 times shorter (SEND_WAIT 10 s, PRINT_STALL 2 s): a 3 MB file
/// accepted after 3 "minutes" comes whole; declined, or never answered, it
/// ends (the latter once SEND_WAIT is over) and the next one still comes;
/// pages not read for 5 "minutes" are given up at PRINT_STALL, as before.
/// Each case waits for both jobs' words, in whatever order they come
async fn send_waits(app: &Identity, addr: SocketAddr, zirah: &Peer, shell: &mpsc::Sender<FromShell>) -> Vec<(bool, String)> {
    use crate::carry::back;
    let mut out = Vec::new();
    back::shorter_clock(60);
    let big = 3 << 20;
    let minute = Duration::from_secs(1);
    let cases: [(&str, (u32, &'static str, usize), Duration, Late); 4] = [
        ("a 3 MB file accepted after 3 minutes", (91, "send", big), minute * 3, Late::Accept),
        ("a 3 MB file declined after a minute", (93, "send", big), minute, Late::Decline),
        ("a 3 MB file never answered", (95, "send", big), minute * 30, Late::Never),
        ("3 MB of pages not read for 5 minutes", (97, "print", big), minute * 5, Late::Accept),
    ];
    for (name, job, wait, late) in cases {
        let r = late_session(app, addr, zirah, shell, job, wait, late).await;
        let (ok, said) = match &r {
            Err(e) => (false, e.clone()),
            Ok((first, next, took)) => {
                let right = match (job.1, late) {
                    ("send", Late::Accept) => first == &format!("got {} true ", job.0) && *took >= wait,
                    ("send", Late::Decline) => first == &format!("got {} false stopped", job.0),
                    ("send", _) => first == &format!("got {} false error", job.0) && *took >= back::send_wait(),
                    _ => first == &format!("got {} false error", job.0) && *took < wait,
                };
                (right && next == &format!("got {} true ", job.0 + 1), format!("{first:?} after {took:.1?}, then {next:?}"))
            }
        };
        out.push((ok, format!("send to waits: {name}: {said}")));
    }
    back::shorter_clock(1);
    out
}

/// The rules at every way data goes, the app's own checks skipped as a
/// changed app's would be (the board A13; the review's M2): a row for each
/// part the rules name (desk::RULED: a new part without a way it stops fails
/// here) and for files both ways off (the old name "files"), with nothing off
/// first. Each row: off from the start, signed in; the same coming back with
/// the key; an app without desk names (the clipboard older apps use); and
/// nothing off until pages or a file and a drop are going, then the row
/// turned off. Every way the row stops must be stopped, with the contract's
/// word where it has one (pages and files: the shell told "off"; a drop: its
/// stream stopped before, the app told "off" mid-way), and every other way
/// must go, so nothing passes by stopping everything. It fails both ways
/// with the fixes taken out (tried 2 Jan): the Zirah's word on a picture
/// copied from the app gated on copying from the Zirah (the review's M1)
/// fails the copy-from rows' ClipIn; the door's copy-to gate on CLIPBOARD
/// taken out fails every copy-to and clipboard row's ClipboardIn. And each
/// picture gate taken out in turn (the re-review's low 1, tried 2 Jan): the
/// door's (carried) fails the copy-to and clipboard rows' ClipIn, from the
/// start, coming back and mid-way (the door read all of it); the desk's
/// (Desk::clip) fails the same two rows' ClipMid mid-way (on the screen),
/// where it alone holds: from the start the door stops it first
async fn rules_every_way(app: &Identity, addr: SocketAddr, zirah: &Peer, shell: &mpsc::Sender<FromShell>) -> Vec<(bool, String)> {
    use crate::desk::{FILES, RULED, SEND};
    let mut out = Vec::new();
    let all: Vec<Way> = Way::AT_ONCE.iter().chain(Way::MORE.iter()).chain(Way::MID.iter()).copied().collect();
    for n in RULED {
        if !all.iter().any(|w| w.stopped_by().contains(n)) {
            out.push((false, format!("rules, every way: no way in the table that \"{n}\" stops")));
        }
    }
    let mut rows: Vec<Vec<&str>> = vec![vec![]];
    rows.extend(RULED.iter().map(|n| vec![*n]));
    rows.push(vec![FILES, SEND]);
    TABLE.store(true, std::sync::atomic::Ordering::SeqCst);
    for (i, row) in rows.iter().enumerate() {
        // (going when it's turned off: pages or a file sent, in turn, or the one it stops)
        let job = if row.contains(&crate::desk::PRINT) {
            Way::PrintMid
        } else if row.contains(&SEND) || i % 2 == 1 {
            Way::SendMid
        } else {
            Way::PrintMid
        };
        for (into, mid, said) in [
            (GetsIn::Password, None, "from the start"),
            (GetsIn::ComeBack, None, "coming back"),
            (GetsIn::Older, None, "an app without desk names"),
            (GetsIn::Password, Some((&row[..], job)), "turned off mid-way"),
        ] {
            let off: &[&str] = if mid.is_some() { &[] } else { row };
            let r = table_session(app, addr, zirah, shell, into, off, mid).await;
            let (ok, detail) = match r {
                Err(e) => (false, e),
                Ok(results) => {
                    let wrong: Vec<String> = results
                        .iter()
                        .filter(|(w, got)| *got != Some(!w.stopped(row)) && !(w.stopped(row) && got.is_none() && !Way::ANSWERED.contains(w)))
                        .map(|(w, got)| format!("{w:?} {}", match got { Some(true) => "went", Some(false) => "stopped", None => "neither" }))
                        .collect();
                    let stopped: Vec<String> = results.iter().filter(|(w, _)| w.stopped(row)).map(|(w, _)| format!("{w:?}")).collect();
                    if wrong.is_empty() {
                        (true, format!("stopped [{}], the other {} went", stopped.join(", "), results.len() - stopped.len()))
                    } else {
                        (false, format!("wrong: {} (screen {:?}, keeper {:?}, printer {:?})", wrong.join(", "), AT_SCREEN.lock().unwrap(), AT_KEEPER.lock().unwrap(), AT_PRINTER.lock().unwrap()))
                    }
                }
            };
            out.push((ok, format!("rules, every way: {row:?} off {said}: {detail}")));
        }
    }
    TABLE.store(false, std::sync::atomic::Ordering::SeqCst);
    out
}

/// Files turned off while a big one goes to the app (Send to), printing still
/// on: the file stops at once, even with the app reading slowly (the line
/// waiting to write), and the pages printed after it still come whole
async fn rules_mid_file(app: &Identity, addr: SocketAddr, zirah: &Peer, shell: &mpsc::Sender<FromShell>) -> Vec<(bool, String)> {
    let mut out = Vec::new();
    let session = match Session::open(app, addr, Some(zirah), "Check App", "linux").await {
        Ok(s) => Arc::new(s),
        Err(e) => return vec![(false, format!("rules mid-file: reaching it: {e:?}"))],
    };
    let _ = session.sign_in("big").await;
    let (mut ev, input) = session.clone().run().await;
    let (ftx, mut fdone) = mpsc::channel::<(u64, bool, Duration)>(1);
    let (mtx, mut mid) = mpsc::channel::<()>(1);
    let mut printed = None;
    let mut file = None;
    let mut turned = None;
    let mut off_at = None;
    let end = std::time::Instant::now() + Duration::from_secs(40);
    while std::time::Instant::now() < end && (file.is_none() || printed.is_none()) {
        tokio::select! {
            e = ev.recv() => match e {
                Some(Event::Sent { n, size, mut from, .. }) if n == 1 && size == BIG => {
                    let (ftx, mtx) = (ftx.clone(), mtx.clone());
                    tokio::spawn(async move {
                        // (a slow reader: about 12 MB/s, so the line waits on it)
                        let (mut got, mut buf, mut told) = (0u64, vec![0u8; 65536], None::<std::time::Instant>);
                        let whole = loop {
                            match from.read(&mut buf).await {
                                Ok(Some(k)) => got += k as u64,
                                Ok(None) => break true,
                                Err(_) => break false,
                            }
                            if got >= 1 << 20 && told.is_none() {
                                told = Some(std::time::Instant::now());
                                let _ = mtx.send(()).await;
                            }
                            tokio::time::sleep(Duration::from_millis(5)).await;
                        };
                        let _ = ftx.send((got, whole, told.map(|t| t.elapsed()).unwrap_or_default())).await;
                    });
                }
                Some(Event::Print { n, mut from, .. }) => {
                    let (mut all, mut buf) = (Vec::new(), vec![0u8; 65536]);
                    while let Ok(Some(k)) = from.read(&mut buf).await {
                        all.extend_from_slice(&buf[..k]);
                    }
                    let whole = all == a_pdf();
                    let _ = session.got(kind::PRINT_GOT, n, whole, if whole { "" } else { "short" }).await;
                    printed = Some((n, whole));
                }
                Some(Event::TurnedOff(v)) => turned = Some(v),
                Some(Event::Ended { why }) => {
                    out.push((false, format!("rules mid-file: ended: {why}")));
                    break;
                }
                None => break,
                _ => {}
            },
            Some(()) = mid.recv() => {
                off_at = Some(std::time::Instant::now());
                let _ = shell.send(FromShell::Rules { off: vec!["files".into(), "send".into()] }).await;
            }
            Some(f) = fdone.recv() => file = Some(f),
            _ = tokio::time::sleep(Duration::from_millis(200)) => {}
        }
    }
    let (got, whole, after) = file.unwrap_or((0, true, Duration::ZERO));
    out.push((
        off_at.is_some() && !whole && got < BIG / 2 && after < Duration::from_secs(2) && BIG_OFF.load(std::sync::atomic::Ordering::SeqCst),
        format!("rules: files turned off mid-way through a big Send to: stopped at once ({} of {} MB, {:?} after; the shell told \"off\")", got >> 20, BIG >> 20, after),
    ));
    out.push((
        printed == Some((2, true)) && turned == Some(vec!["files".to_string(), "send".to_string()]),
        format!("rules: printing still on: the pages after it came whole ({printed:?}); the app told {turned:?}"),
    ));
    let _ = input.send(Input::Bye).await;
    let _ = shell.send(FromShell::Rules { off: vec![] }).await;
    tokio::time::sleep(Duration::from_millis(300)).await;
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
    // (read at the end: room for every session's lines, or the stand-in
    // shell would wait on it and hear nothing more, relay reports included)
    let (lsx, mut lsr) = mpsc::channel::<String>(4096);
    let (rsx, mut rsr) = mpsc::channel(64);
    tokio::spawn(shell(tsr, fsx.clone(), psx, lsx, rsx));
    let cfg = door::Config { port: 0, name: "Check Zirah".into(), look: "frosted".into(), announce: false, tcp: true, identity: zirah, peers: vec![], relay: None, off: vec![] };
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

    // 1d. The Zirah's rules: parts off aren't offered; turned off while in, gone at once
    out.extend(rules(&app, addr, &saved.peer, &fsx).await);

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

