//! The app's side of the line: reach a Zirah, pair with it, sign in, and
//! then the picture in and keys out. Used by the app (remote-app/) and by
//! Zirah's own viewer.
use crate::desk::{self, Agreed};
use crate::fec::{self, Reassembler};
use crate::keys::{hex, unhex, Identity, Peer};
use crate::proof::{self, Confirm, Pairing};
use crate::seal::{self, PinnedZirah};
use crate::carry;
use crate::sound;
use crate::wire::{self, kind};
use crate::{knock, PROTOCOL};
use serde::{Deserialize, Serialize};
use serde_json::json;
use std::net::SocketAddr;
use std::sync::Arc;
use std::time::{Duration, Instant};
use tokio::sync::{mpsc, Mutex};

/// Why a connection didn't go
#[derive(Debug, Clone, PartialEq, Serialize)]
#[serde(tag = "why", rename_all = "kebab-case")]
pub enum Refused {
    /// Nothing answered (off, another network, the firewall, or not paired: the knock)
    NoAnswer,
    /// The Zirah's key isn't the one saved at pairing: someone may be in between
    KeyChanged,
    /// The Zirah answered, but not as Zirah Remote 1 does (an older or newer one)
    OtherVersion { theirs: u32 },
    /// The Zirah refused this app's key (forgotten there)
    NotPaired,
    /// The Zirah's proof inside the seal didn't check
    BadProof,
    /// Anything else
    Failed { what: String },
}

#[derive(Deserialize)]
struct HelloBack {
    v: u32,
    name: String,
    #[serde(default)]
    system: String,
    mldsa: String,
    sig: String,
    #[serde(default)]
    paired: bool,
    #[serde(default)]
    look: String,
    #[serde(default)]
    why: String,
    /// What it does for work (desk.rs); a Zirah without any says nothing
    #[serde(default)]
    desk: serde_json::Value,
}

/// What the app keeps of a Zirah, and what it learned this time
#[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
pub struct Zirah {
    #[serde(flatten)]
    pub peer: Peer,
    #[serde(default)]
    pub look: String,
    #[serde(default)]
    pub addresses: Vec<String>,
    #[serde(default)]
    pub may: String,
}

/// What comes from the Zirah once in
#[derive(Debug)]
pub enum Event {
    SignIn { ok: bool, left: u32, why: String },
    /// Someone at the Zirah is being asked (30 seconds)
    Waiting { seconds: u32 },
    Go { can: String, width: u32, height: u32, codec: String, encoder: String },
    /// A whole frame: u16 count, rectangles (u16 x, y, w, h) that changed, then H.264 (Annex B)
    Frame { number: u32, key: bool, data: Vec<u8> },
    /// Exact tiles (CONTRACT.md "Exact tiles"): u32 after, u16 count, then each u16 x, y, w, h, u32 length, PNG
    Tiles(Vec<u8>),
    Screen { width: u32, height: u32 },
    Clipboard(String),
    /// The Zirah types with this layout now (desk "layout"); ok: false when
    /// it has none of that name and kept the one it had
    Layout { layout: String, variant: String, ok: bool },
    /// About the line, every second: kbps, rttMs, loss, spares, fps, encoder…
    Stats(serde_json::Value),
    /// A SOUND datagram (sound.rs: a number, an Opus packet of 20 ms, maybe the
    /// one before), as it came: the page plays it (desk "sound")
    Sound(Vec<u8>),
    /// This computer's microphone on the Zirah, now (desk "mic"); why: asked,
    /// here (turned off at the Zirah), locked, error, see
    Mic { on: bool, why: String },
    /// A picture copied on the Zirah, PNG (desk "pictures", carry.rs);
    /// its text comes as Clipboard
    Picture(Vec<u8>),
    /// The Zirah's clipboard holds this computer's copy n now (CLIP_SET)
    ClipSet { n: u32, ok: bool },
    /// This computer's file n is in the Zirah's Downloads, or why not
    /// (FILE_GOT; why: room, big, many, locked, off, short, error)
    FileGot { n: u32, ok: bool, why: String },
    /// Pages printed on the Zirah to this computer's printer there (desk
    /// "print"): a PDF comes on `from`. Say what became of it with
    /// Session::got(kind::PRINT_GOT, n, …)
    Print { n: u32, title: String, copies: u32, from: Incoming },
    /// A file sent from the Zirah's Files (desk "send"): its plain name, its
    /// size, its bytes on `from`. Say what became of it with
    /// Session::got(kind::SEND_GOT, n, …)
    Sent { n: u32, name: String, size: u64, from: Incoming },
    Ended { why: String },
}

/// Pages or a file coming from the Zirah on a stream of its own (carry.rs
/// PRINT, SEND), after its header
pub struct Incoming(quinn::RecvStream);

impl std::fmt::Debug for Incoming {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str("Incoming")
    }
}

impl Incoming {
    /// Its next bytes; None at its end. Err: the Zirah stopped it, or the connection ended
    pub async fn read(&mut self, buf: &mut [u8]) -> Result<Option<usize>, String> {
        self.0.read(buf).await.map_err(|e| e.to_string())
    }
    /// Not wanted after all (no room here, too big): the Zirah stops sending it
    pub fn stop(&mut self) {
        let _ = self.0.stop(1u32.into());
    }
}

pub enum Input {
    Key { code: u16, down: bool },
    Pointer { x: i32, y: i32 },
    Button { button: u8, down: bool },
    Wheel { dx: i16, dy: i16 },
    Mode { motion: bool },
    Clipboard(String),
    /// Type with this layout (XKB names: "fr" and "mac"), desk "layout"
    Layout { layout: String, variant: String },
    /// Text an input method composed here (desk "text"), cut to size by the line
    Text(String),
    /// The Zirah's lock and power menu (desk "power")
    Power,
    /// This computer's microphone on the Zirah: asked for, or let go (desk "mic")
    MicAsk(bool),
    /// An Opus packet of 20 ms from this computer's microphone (desk "mic"),
    /// once the Zirah said it's on
    Mic(Vec<u8>),
    /// A copy on this computer's clipboard, numbered (desk "pictures";
    /// carry::TEXT or carry::PNG): the Zirah says CLIP_SET once it holds it
    Clip { n: u32, what: u8, data: Vec<u8> },
    /// The whole picture again (REFRESH): the viewer's decoder failed, so the
    /// changes that follow mean nothing until a key frame
    Refresh,
    Bye,
}

pub struct Session {
    conn: quinn::Connection,
    _endpoint: quinn::Endpoint,
    send: Mutex<quinn::SendStream>,
    recv: Mutex<Option<quinn::RecvStream>>,
    exporter: [u8; 32],
    transcript: Vec<u8>,
    pub zirah_ed25519: [u8; 32],
    pub zirah_mldsa: Vec<u8>,
    pub zirah_name: String,
    pub zirah_system: String,
    pub zirah_look: String,
    pub paired: bool,
    my_mldsa: Vec<u8>,
    my_name: String,
    confirm: Mutex<Option<Confirm>>,
    pub group: String,
    pub cipher: String,
    pub address: SocketAddr,
    /// What this Zirah does for work, as both ends said (desk.rs)
    pub desk: Agreed,
}

fn failed(e: impl std::fmt::Display) -> Refused {
    Refused::Failed { what: e.to_string() }
}

/// The Zirah's word when it closed the connection ("not-paired", "stopped"…;
/// door.rs end()): its END may be lost with the connection, the close isn't
fn closed_why(conn: &quinn::Connection) -> Option<String> {
    match conn.close_reason()? {
        quinn::ConnectionError::ApplicationClosed(c) if !c.reason.is_empty() => Some(String::from_utf8_lossy(&c.reason).into_owned()),
        // TLS 1.3 finishes the app's side of the handshake before the Zirah has
        // checked the app's key, so a key it doesn't know (forgotten there) comes
        // back after "connected", as an alert: bad or unknown certificate, or
        // access denied (seal.rs PairedApps)
        quinn::ConnectionError::ConnectionClosed(c) if matches!(u64::from(c.error_code), 0x100..=0x1ff)
            && matches!(u64::from(c.error_code) - 0x100, 42 | 46 | 48 | 49) => Some("not-paired".into()),
        _ => None,
    }
}

/// The Zirah's END before signing in, as the app's refusal
fn refused_for(why: &str) -> Refused {
    match why {
        "other-version" => Refused::OtherVersion { theirs: 0 },
        "not-paired" | "key-changed" => Refused::NotPaired,
        _ => Refused::Failed { what: why.into() },
    }
}

/// The most a TILES message may be
const MOST_TILES: usize = 32 << 20;
/// A CLIP's body at most: its number, what it is, and the biggest copy
const MOST_CLIP: usize = 5 + if carry::MOST_PICTURE > carry::MOST_TEXT { carry::MOST_PICTURE } else { carry::MOST_TEXT };
/// What the Zirah's streams may have read here at once, all together (three
/// of the biggest tiles), counted in UNITs
const READING: usize = 96 << 20;
const UNIT: usize = 64 << 10;

fn units(len: usize) -> u32 {
    len.div_ceil(UNIT).clamp(1, READING / UNIT) as u32
}

/// A message's body of `len` bytes, kept as it comes (never made room for
/// before): None if the stream ends first
async fn body_of(s: &mut quinn::RecvStream, len: usize) -> Option<Vec<u8>> {
    let mut body = Vec::with_capacity(len.min(UNIT));
    while body.len() < len {
        let c = s.read_chunk(len - body.len(), true).await.ok()??;
        body.extend_from_slice(&c.bytes);
    }
    Some(body)
}

/// What the page may show of the Zirah's STATS: its numbers only, by name
/// (a word from the Zirah never reaches the page this way)
fn stats_of(v: &serde_json::Value) -> serde_json::Value {
    const NUMBERS: &[&str] = &["kbps", "sentKbps", "gotKbps", "rttMs", "tripMs", "baseRttMs", "queueMs", "loss", "spares", "fps"];
    let mut o = serde_json::Map::new();
    for k in NUMBERS {
        if let Some(n) = v.get(*k).filter(|n| n.as_f64().is_some_and(f64::is_finite)) {
            o.insert((*k).into(), n.clone());
        }
    }
    serde_json::Value::Object(o)
}

async fn endpoint(addr: &SocketAddr, knock_key: ring::hmac::Key) -> Result<quinn::Endpoint, Refused> {
    let bind: SocketAddr = if addr.is_ipv4() { "0.0.0.0:0".parse().unwrap() } else { "[::]:0".parse().unwrap() };
    let socket = std::net::UdpSocket::bind(bind).map_err(failed)?;
    let runtime: Arc<dyn quinn::Runtime> = Arc::new(quinn::TokioRuntime);
    let inner = runtime.wrap_udp_socket(socket).map_err(failed)?;
    let socket = knock::Knock::new(inner, knock::Side::App(knock_key));
    quinn::Endpoint::new_with_abstract_socket(quinn::EndpointConfig::default(), None, socket, runtime).map_err(failed)
}

impl Session {
    /// Reach a Zirah: the one saved at pairing (`known`), or any while pairing
    pub async fn open(identity: &Identity, address: SocketAddr, known: Option<&Peer>, my_name: &str, system: &str) -> Result<Session, Refused> {
        let expect = match known {
            Some(p) => Some(p.ed25519_key().ok_or(Refused::Failed { what: "a saved key that isn't one".into() })?),
            None => None,
        };
        let knock_key = match &expect {
            Some(k) => knock::paired_key(k),
            None => knock::pairing_key(),
        };
        let endpoint = endpoint(&address, knock_key).await?;
        let pinned = PinnedZirah::new(expect);
        let config = seal::client_config(identity, pinned.clone()).map_err(failed)?;
        let connecting = endpoint.connect_with(config, address, seal::SERVER_NAME).map_err(failed)?;
        let conn = match tokio::time::timeout(Duration::from_secs(8), connecting).await {
            Err(_) => return Err(Refused::NoAnswer),
            Ok(Err(e)) => {
                let text = e.to_string();
                return Err(if expect.is_some() && pinned.seen.lock().unwrap().is_some_and(|s| Some(s) != expect) {
                    Refused::KeyChanged
                } else if text.contains("timed out") {
                    Refused::NoAnswer
                } else if text.contains("certificate") || text.contains("42") || text.contains("46") {
                    Refused::NotPaired
                } else {
                    Refused::Failed { what: text }
                });
            }
            Ok(Ok(c)) => c,
        };
        let (group, cipher) = seal::settled(&conn).map_err(failed)?;
        let zirah_ed25519 = seal::peer_key(&conn).ok_or(Refused::BadProof)?;
        let exporter = seal::exporter(&conn).map_err(failed)?;
        let transcript = proof::transcript(&exporter, &identity.ed25519, &zirah_ed25519);
        let lost = |e: &dyn std::fmt::Display| closed_why(&conn).map(|w| refused_for(&w)).unwrap_or_else(|| failed(e));
        let (mut send, mut recv) = conn.open_bi().await.map_err(|e| lost(&e))?;
        let _ = send.set_priority(10);
        let sig = proof::sign(identity, &transcript, true).map_err(failed)?;
        wire::write_json(
            &mut send,
            kind::HELLO,
            &json!({"v": PROTOCOL, "name": my_name, "system": system, "mldsa": hex(&identity.mldsa_public), "sig": hex(&sig),
                    "want": if known.is_some() { "use" } else { "pair" }, "desk": desk::app_offer()}),
        )
        .await
        .map_err(|e| lost(&e))?;
        let back = match tokio::time::timeout(Duration::from_secs(10), wire::read(&mut recv, wire::MAX_CONTROL)).await {
            Ok(Ok(Some((kind::HELLO_BACK, body)))) => wire::json::<HelloBack>(&body).map_err(failed)?,
            Ok(Ok(Some((kind::END, body)))) => {
                let why = serde_json::from_slice::<serde_json::Value>(&body).ok().and_then(|v| v["why"].as_str().map(String::from)).unwrap_or_default();
                return Err(refused_for(&why));
            }
            Ok(Ok(_)) => return Err(Refused::Failed { what: "an answer that isn't one".into() }),
            Ok(Err(e)) => return Err(lost(&e)),
            Err(_) => return Err(Refused::NoAnswer),
        };
        if back.v != PROTOCOL {
            return Err(Refused::OtherVersion { theirs: back.v });
        }
        let zirah_mldsa = unhex(&back.mldsa).ok_or(Refused::BadProof)?;
        let sig = unhex(&back.sig).ok_or(Refused::BadProof)?;
        if let Some(p) = known {
            // Its ML-DSA key must be the saved one, as its Ed25519 key was
            if p.mldsa_key().as_deref() != Some(&zirah_mldsa[..]) {
                return Err(Refused::KeyChanged);
            }
        }
        if !proof::check(&zirah_mldsa, &transcript, false, &sig) {
            return Err(Refused::BadProof);
        }
        let _ = back.why;
        let desk = Agreed::of(&back.desk, &desk::app_offer());
        Ok(Session {
            conn,
            _endpoint: endpoint,
            send: Mutex::new(send),
            recv: Mutex::new(Some(recv)),
            exporter,
            transcript,
            zirah_ed25519,
            zirah_mldsa,
            zirah_name: back.name,
            zirah_system: back.system,
            zirah_look: back.look,
            paired: back.paired,
            my_mldsa: identity.mldsa_public.clone(),
            my_name: my_name.to_string(),
            confirm: Mutex::new(None),
            group,
            cipher,
            address,
            desk,
        })
    }

    async fn read(&self) -> Result<(u8, Vec<u8>), String> {
        let mut guard = self.recv.lock().await;
        let recv = guard.as_mut().ok_or("already reading elsewhere")?;
        match wire::read(recv, wire::MAX_CONTROL).await {
            Ok(Some(m)) => Ok(m),
            Ok(None) => Err("the Zirah ended it".into()),
            Err(e) => Err(e.to_string()),
        }
    }

    async fn write_json(&self, k: u8, v: &serde_json::Value) -> Result<(), String> {
        wire::write_json(&mut *self.send.lock().await, k, v).await.map_err(|e| e.to_string())
    }

    /// What became of pages the Zirah printed here (kind::PRINT_GOT: they're
    /// here and the print window opened) or a file it sent (kind::SEND_GOT:
    /// it's in Downloads); why, when not: room, big, short, busy, off, error
    pub async fn got(&self, k: u8, n: u32, ok: bool, why: &str) -> Result<(), String> {
        if !matches!(k, kind::PRINT_GOT | kind::SEND_GOT) {
            return Err("not a word on one".into());
        }
        let v = if ok { json!({"n": n, "ok": true}) } else { json!({"n": n, "ok": false, "why": crate::carry::back::why(why)}) };
        self.write_json(k, &v).await
    }

    /// Pairing, part one: SPAKE2 on the six numbers. Then the four words, to
    /// show while the Zirah asks the person there
    pub async fn pair(&self, code: &str) -> Result<[&'static str; 4], String> {
        if !proof::good_code(code) {
            return Err("six numbers".into());
        }
        let mut p = Pairing::app(code);
        self.write_json(kind::PAIR_START, &json!({"spake": hex(&p.message)})).await?;
        let (k, body) = self.read().await?;
        if k != kind::PAIR_ANSWER {
            return Err(Self::why(k, &body));
        }
        let theirs = wire::json::<serde_json::Value>(&body).ok().and_then(|v| v["spake"].as_str().and_then(unhex)).ok_or("no answer")?;
        let confirm = p.finish(&theirs).ok_or("the numbers didn't match")?;
        let pt = proof::pairing_transcript(&self.transcript, &self.my_mldsa, &self.zirah_mldsa, &self.my_name, &self.zirah_name);
        self.write_json(kind::PAIR_CONFIRM, &json!({"mac": hex(&confirm.mac(&self.exporter, &pt, true))})).await?;
        let (k, body) = self.read().await?;
        if k != kind::PAIR_CONFIRMED {
            return Err(Self::why(k, &body));
        }
        let mac = wire::json::<serde_json::Value>(&body).ok().and_then(|v| v["mac"].as_str().and_then(unhex)).ok_or("no answer")?;
        if !confirm.check(&self.exporter, &pt, false, &mac) {
            return Err("the numbers didn't match".into());
        }
        let words = confirm.words(&self.exporter, &pt);
        *self.confirm.lock().await = Some(confirm);
        Ok(words)
    }

    /// Pairing, part two: the person at the Zirah pressed Pair (or not). The
    /// pairing connection ends here; open again with the Zirah returned to sign in
    pub async fn pair_done(&self) -> Result<Zirah, String> {
        let (k, body) = self.read().await?;
        if k != kind::PAIR_DONE {
            return Err(Self::why(k, &body));
        }
        let v: serde_json::Value = wire::json(&body).map_err(|e| e.to_string())?;
        if v["ok"] != true {
            return Err(v["why"].as_str().unwrap_or("not paired").to_string());
        }
        Ok(Zirah {
            peer: Peer { ed25519: hex(&self.zirah_ed25519), mldsa: hex(&self.zirah_mldsa), name: self.zirah_name.clone(), system: self.zirah_system.clone() },
            look: self.zirah_look.clone(),
            addresses: vec![self.address.to_string()],
            may: v["may"].as_str().unwrap_or("use").to_string(),
        })
    }

    fn why(k: u8, body: &[u8]) -> String {
        if k == kind::END || k == kind::PAIR_DONE {
            if let Ok(v) = serde_json::from_slice::<serde_json::Value>(body) {
                return v["why"].as_str().unwrap_or("ended").to_string();
            }
        }
        format!("an answer that isn't one ({k:#x})")
    }

    /// The account's password, sealed (it goes nowhere else: PAM on the Zirah checks it)
    pub async fn sign_in(&self, password: &str) -> Result<(), String> {
        self.write_json(kind::SIGN_IN, &json!({"password": password})).await
    }

    /// From here on, events come on the channel and input goes in on the other
    pub async fn run(self: Arc<Self>) -> (mpsc::Receiver<Event>, mpsc::Sender<Input>) {
        let (etx, erx) = mpsc::channel::<Event>(256);
        let (itx, mut irx) = mpsc::channel::<Input>(1024);
        let recv = self.recv.lock().await.take();
        // The control stream: everything but the picture
        if let Some(mut recv) = recv {
            let etx = etx.clone();
            let conn = self.conn.clone();
            tokio::spawn(async move {
                loop {
                    let m = match wire::read(&mut recv, wire::MAX_CONTROL).await {
                        Ok(Some(m)) => m,
                        Ok(None) => {
                            let _ = etx.send(Event::Ended { why: "ended".into() }).await;
                            break;
                        }
                        Err(e) => {
                            let why = closed_why(&conn).unwrap_or_else(|| format!("lost: {e}"));
                            let _ = etx.send(Event::Ended { why }).await;
                            break;
                        }
                    };
                    let v: serde_json::Value = serde_json::from_slice(&m.1).unwrap_or_default();
                    let ev = match m.0 {
                        kind::SIGN_IN_RESULT => Event::SignIn {
                            ok: v["ok"] == true,
                            left: v["left"].as_u64().unwrap_or(0) as u32,
                            why: v["why"].as_str().unwrap_or("").into(),
                        },
                        kind::WAITING => Event::Waiting { seconds: v["seconds"].as_u64().unwrap_or(30) as u32 },
                        kind::GO => Event::Go {
                            can: v["can"].as_str().unwrap_or("see").into(),
                            width: v["width"].as_u64().unwrap_or(0) as u32,
                            height: v["height"].as_u64().unwrap_or(0) as u32,
                            codec: v["codec"].as_str().unwrap_or("avc1.640033").into(),
                            encoder: v["encoder"].as_str().unwrap_or("").into(),
                        },
                        kind::SCREEN => Event::Screen { width: v["width"].as_u64().unwrap_or(0) as u32, height: v["height"].as_u64().unwrap_or(0) as u32 },
                        kind::STATS => Event::Stats(stats_of(&v)),
                        kind::CLIPBOARD => Event::Clipboard(String::from_utf8_lossy(&m.1).into_owned()),
                        kind::LAYOUT_SET => Event::Layout {
                            layout: v["layout"].as_str().unwrap_or("").into(),
                            variant: v["variant"].as_str().unwrap_or("").into(),
                            ok: v["ok"] == true,
                        },
                        kind::MIC => Event::Mic { on: v["on"] == true, why: v["why"].as_str().unwrap_or("asked").chars().take(16).collect() },
                        kind::CLIP_SET => Event::ClipSet { n: v["n"].as_u64().unwrap_or(0) as u32, ok: v["ok"] == true },
                        kind::FILE_GOT => Event::FileGot {
                            n: v["n"].as_u64().unwrap_or(0) as u32,
                            ok: v["ok"] == true,
                            why: if v["ok"] == true { String::new() } else { v["why"].as_str().unwrap_or("error").chars().take(16).collect() },
                        },
                        kind::END => {
                            let _ = etx.send(Event::Ended { why: v["why"].as_str().unwrap_or("ended").into() }).await;
                            break;
                        }
                        _ => continue,
                    };
                    if etx.send(ev).await.is_err() {
                        break;
                    }
                }
            });
        }
        // The picture: datagrams, mended and put in order, and what came, every 100 ms
        {
            let me = self.clone();
            let etx = etx.clone();
            tokio::spawn(async move {
                let mut r = Reassembler::default();
                let mut tick = tokio::time::interval(Duration::from_millis(100));
                let mut last = Instant::now();
                loop {
                    tokio::select! {
                        d = me.conn.read_datagram() => {
                            let Ok(d) = d else { break };
                            // The Zirah's sound (sound.rs): straight to the page, never waited for
                            if d.first() == Some(&sound::SOUND) {
                                if me.desk.has(desk::SOUND) && sound::read(sound::SOUND, &d).is_some()
                                    && etx.send(Event::Sound(d.to_vec())).await.is_err() { return; }
                                continue;
                            }
                            let now = Instant::now();
                            r.push(&d, now);
                            let (frames, lost) = r.ready(now);
                            if lost > 0 {
                                let _ = wire::write(&mut *me.send.lock().await, kind::REFRESH, &[]).await;
                            }
                            for f in frames {
                                if etx.send(Event::Frame { number: f.number, key: f.key, data: f.data }).await.is_err() { return; }
                            }
                        }
                        _ = tick.tick() => {
                            let now = Instant::now();
                            let (frames, lost) = r.ready(now);
                            if lost > 0 {
                                let _ = wire::write(&mut *me.send.lock().await, kind::REFRESH, &[]).await;
                            }
                            for f in frames {
                                if etx.send(Event::Frame { number: f.number, key: f.key, data: f.data }).await.is_err() { return; }
                            }
                            let c = r.take_counts();
                            let ms = now.duration_since(last).as_millis() as u64;
                            last = now;
                            let fb = json!({"ms": ms, "bytes": c.bytes, "frames": c.frames, "lostFrames": c.lost_frames,
                                            "fragments": c.fragments, "lostFragments": c.lost_fragments, "mended": c.mended});
                            if wire::write_json(&mut *me.send.lock().await, kind::FEEDBACK, &fb).await.is_err() { break; }
                        }
                    }
                }
            });
        }
        // Exact tiles, and for work the copies, pages and files: a stream each.
        // What a stream's header says it holds is only read as it comes, so much
        // at a time in all (READING); copies past 4 at once, then 1 a second, and
        // anything not agreed are stopped at the header, before any of it is read
        {
            let me = self.clone();
            let etx = etx.clone();
            tokio::spawn(async move {
                let reading = Arc::new(tokio::sync::Semaphore::new(READING / UNIT));
                let clips = Arc::new(std::sync::Mutex::new(desk::Bucket::new(4.0, 1.0)));
                while let Ok(mut s) = me.conn.accept_uni().await {
                    let etx = etx.clone();
                    let (reading, clips) = (reading.clone(), clips.clone());
                    let (pictures, print, send) = (me.desk.has(desk::PICTURES), me.desk.has(desk::PRINT), me.desk.has(desk::SEND));
                    tokio::spawn(async move {
                        let Ok((k, len)) = carry::read_head(&mut s).await else { return };
                        let fits = match k {
                            kind::TILES => len <= MOST_TILES,
                            kind::CLIP => pictures && (6..=MOST_CLIP).contains(&len) && clips.lock().unwrap().take(Instant::now()),
                            kind::PRINT => print && len <= carry::MOST_HEAD,
                            kind::SEND => send && len <= carry::MOST_HEAD,
                            _ => false,
                        };
                        if !fits {
                            let _ = s.stop(2u32.into());
                            return;
                        }
                        let Ok(_reading) = reading.acquire_many(units(len)).await else { return };
                        // (16 MB on a slow line: minutes)
                        let Ok(Some(body)) = tokio::time::timeout(Duration::from_secs(600), body_of(&mut s, len)).await else {
                            let _ = s.stop(2u32.into());
                            return;
                        };
                        match k {
                            kind::TILES => { let _ = etx.send(Event::Tiles(body)).await; }
                            // A copy made on the Zirah (carry.rs), checked
                            kind::CLIP if pictures => match carry::read_clip(&body) {
                                Some((_, carry::TEXT, t)) => { let _ = etx.send(Event::Clipboard(String::from_utf8_lossy(t).into_owned())).await; }
                                Some((_, _, png)) => { let _ = etx.send(Event::Picture(png.to_vec())).await; }
                                None => {}
                            },
                            // Pages printed there, and files sent from there (carry.rs), their headers checked
                            kind::PRINT if print => match carry::PrintHead::check(&body) {
                                Some(h) => { let _ = etx.send(Event::Print { n: h.n, title: h.title, copies: h.copies, from: Incoming(s) }).await; }
                                None => { let _ = s.stop(2u32.into()); }
                            },
                            kind::SEND if send => match carry::FileHead::check(&body) {
                                Some(h) => { let _ = etx.send(Event::Sent { n: h.n, name: h.name, size: h.size, from: Incoming(s) }).await; }
                                None => { let _ = s.stop(2u32.into()); }
                            },
                            _ => { let _ = s.stop(2u32.into()); }
                        }
                    });
                }
            });
        }
        // Input: keys and buttons as they come, the pointer at most every 4 ms
        // (the newest place; a button sends the place first)
        {
            let me = self.clone();
            tokio::spawn(async move {
                let mut pending: Option<(i32, i32)> = None;
                let mut sent_at = Instant::now() - Duration::from_secs(1);
                // Keys down at the Zirah: each goes down once and up once, though
                // two ways may say so (the page, and the app's shortcut capture)
                let mut down: std::collections::HashSet<u16> = std::collections::HashSet::new();
                // This computer's microphone, numbered, each with the one before (sound.rs)
                let mut mic = sound::Packets::default();
                loop {
                    let due = sent_at + Duration::from_millis(4);
                    let wait = async {
                        if pending.is_some() {
                            tokio::time::sleep_until(due.into()).await
                        } else {
                            std::future::pending::<()>().await
                        }
                    };
                    tokio::select! {
                        i = irx.recv() => {
                            let Some(i) = i else { break };
                            let mut s = me.send.lock().await;
                            let r = match i {
                                Input::Pointer { x, y } => {
                                    if Instant::now() >= due {
                                        sent_at = Instant::now();
                                        pending = None;
                                        wire::write(&mut *s, kind::POINTER, &wire::pointer(x, y)).await
                                    } else {
                                        pending = Some((x, y));
                                        Ok(())
                                    }
                                }
                                Input::Key { code, down: d } => {
                                    if (d && down.len() < 256 && down.insert(code)) || (!d && down.remove(&code)) {
                                        wire::write(&mut *s, kind::KEY, &wire::key(code, d)).await
                                    } else {
                                        Ok(())
                                    }
                                }
                                Input::Button { button, down } => {
                                    if let Some((x, y)) = pending.take() { let _ = wire::write(&mut *s, kind::POINTER, &wire::pointer(x, y)).await; }
                                    wire::write(&mut *s, kind::BUTTON, &wire::button(button, down)).await
                                }
                                Input::Wheel { dx, dy } => wire::write(&mut *s, kind::WHEEL, &wire::wheel(dx, dy)).await,
                                Input::Mode { motion } => wire::write_json(&mut *s, kind::MODE, &json!({"mode": if motion { "motion" } else { "text" }})).await,
                                Input::Clipboard(t) => wire::write(&mut *s, kind::CLIPBOARD, t.as_bytes()).await,
                                // (for work: only to a Zirah that said it does it)
                                Input::Layout { layout, variant } if me.desk.has(desk::LAYOUT) => {
                                    wire::write_json(&mut *s, kind::LAYOUT, &json!({"layout": layout, "variant": variant})).await
                                }
                                Input::Text(t) if me.desk.has(desk::TEXT) => {
                                    let mut r = Ok(());
                                    for p in desk::pieces(&t) {
                                        r = wire::write(&mut *s, kind::TEXT, p.as_bytes()).await;
                                        if r.is_err() { break; }
                                    }
                                    r
                                }
                                Input::Power if me.desk.has(desk::POWER) => wire::write_json(&mut *s, kind::ASK, &json!({"what": "power"})).await,
                                Input::MicAsk(on) if me.desk.has(desk::MIC) => wire::write_json(&mut *s, kind::ASK, &json!({"what": "mic", "on": on})).await,
                                Input::Mic(opus) if me.desk.has(desk::MIC) => {
                                    // (a datagram: never waited for; one too big is dropped)
                                    if let Some(d) = mic.datagram(sound::MIC, &opus, true, me.conn.max_datagram_size().unwrap_or(1200)) {
                                        let _ = me.conn.send_datagram(d);
                                    }
                                    Ok(())
                                }
                                Input::Clip { n, what, data } if me.desk.has(desk::PICTURES) => {
                                    // (a stream of its own, so the keys after it don't wait for it)
                                    let conn = me.conn.clone();
                                    tokio::spawn(async move {
                                        if let Ok(mut c) = conn.open_uni().await {
                                            let _ = c.set_priority(-1);
                                            if wire::write(&mut c, kind::CLIP, &carry::clip(n, what, &data)).await.is_ok() {
                                                let _ = c.finish();
                                            }
                                        }
                                    });
                                    Ok(())
                                }
                                Input::Layout { .. } | Input::Text(_) | Input::Power | Input::MicAsk(_) | Input::Mic(_) | Input::Clip { .. } => Ok(()),
                                Input::Refresh => wire::write(&mut *s, kind::REFRESH, &[]).await,
                                Input::Bye => { let _ = wire::write(&mut *s, kind::BYE, &[]).await; let _ = s.finish(); me.conn.close(0u32.into(), b"bye"); break; }
                            };
                            if r.is_err() { break; }
                        }
                        _ = wait => {
                            if let Some((x, y)) = pending.take() {
                                sent_at = Instant::now();
                                if wire::write(&mut *me.send.lock().await, kind::POINTER, &wire::pointer(x, y)).await.is_err() { break; }
                            }
                        }
                    }
                }
            });
        }
        let _ = fec::HEADER;
        (erx, itx)
    }

    pub fn rtt(&self) -> Duration {
        self.conn.rtt()
    }

    /// A file to the Zirah's Downloads (desk "files", carry.rs): its own name
    /// and its size, then its bytes, on a stream of its own below everything
    /// else, and no faster than the line takes without the trip growing (so
    /// the picture and the keys keep going while it goes). `sent` hears how
    /// much has gone; `stop` set ends it. The Zirah's word on it comes as
    /// FileGot n. Err: what went wrong here
    pub async fn send_file<R: tokio::io::AsyncRead + Unpin>(
        &self,
        n: u32,
        name: &str,
        size: u64,
        mut from: R,
        mut sent: impl FnMut(u64),
        stop: &std::sync::atomic::AtomicBool,
    ) -> Result<(), String> {
        use std::sync::atomic::Ordering;
        use tokio::io::AsyncReadExt;
        if !self.desk.has(desk::FILES) {
            return Err("off".into());
        }
        let head = serde_json::to_vec(&carry::FileHead { n, name: carry::plain_name(name), size }).map_err(|e| e.to_string())?;
        let mut s = self.conn.open_uni().await.map_err(|e| e.to_string())?;
        let _ = s.set_priority(-2);
        wire::write(&mut s, kind::FILE, &head).await.map_err(|e| e.to_string())?;
        let mut pace = Pace::new(Instant::now());
        let mut buf = vec![0u8; 64 * 1024];
        let mut done: u64 = 0;
        while done < size {
            if stop.load(Ordering::Relaxed) {
                let _ = s.reset(1u32.into());
                return Err("stopped".into());
            }
            let want = ((size - done) as usize).min(buf.len());
            let got = from.read(&mut buf[..want]).await.map_err(|e| e.to_string())?;
            if got == 0 {
                let _ = s.reset(1u32.into());
                return Err("short".into());
            }
            tokio::time::sleep(pace.wait(got, self.conn.rtt(), Instant::now())).await;
            // (the Zirah may stop it: no room, or it's locked; its word comes as FileGot)
            s.write_all(&buf[..got]).await.map_err(|_| "refused".to_string())?;
            done += got as u64;
            sent(done);
        }
        s.finish().map_err(|e| e.to_string())?;
        // Until the Zirah has all of it (or stops it)
        let _ = s.stopped().await;
        Ok(())
    }
}

/// How fast a file goes: up while the trip stays near the shortest seen,
/// down as soon as it grows (the file filling a queue somewhere on the way,
/// which the picture's own acknowledgements would wait in)
pub struct Pace {
    bytes_per_sec: f64,
    shortest: Duration,
    shortest_at: Instant,
    looked: Instant,
    next: Instant,
}

impl Pace {
    pub const FIRST: f64 = 1_000_000.0;
    pub const SLOWEST: f64 = 64_000.0;
    pub const FASTEST: f64 = 1_000_000_000.0;

    pub fn new(now: Instant) -> Pace {
        Pace { bytes_per_sec: Self::FIRST, shortest: Duration::from_secs(10), shortest_at: now, looked: now, next: now }
    }

    pub fn rate(&self) -> f64 {
        self.bytes_per_sec
    }

    /// How long to wait before sending `bytes` more, with the trip as it is now
    pub fn wait(&mut self, bytes: usize, trip: Duration, now: Instant) -> Duration {
        // The shortest trip of the last 30 s: the line without a queue
        if trip <= self.shortest || now.duration_since(self.shortest_at) > Duration::from_secs(30) {
            self.shortest = trip;
            self.shortest_at = now;
        }
        if now.duration_since(self.looked) >= Duration::from_millis(100) {
            self.looked = now;
            let queued = trip.saturating_sub(self.shortest);
            if queued > Duration::from_millis(60) {
                self.bytes_per_sec = (self.bytes_per_sec * 0.6).max(Self::SLOWEST);
            } else if queued < Duration::from_millis(25) {
                self.bytes_per_sec = (self.bytes_per_sec * 1.25).min(Self::FASTEST);
            }
        }
        let at = self.next.max(now);
        self.next = at + Duration::from_secs_f64(bytes as f64 / self.bytes_per_sec);
        at.saturating_duration_since(now)
    }
}

#[cfg(test)]
mod stream_tests {
    use super::*;

    #[test]
    fn stats_are_numbers_only() {
        let v = json!({"kbps": 2500, "rttMs": 11, "baseRttMs": 9, "loss": 0.1, "fps": "<div data-act=\"mic\"></div>",
                       "spares": null, "encoder": "<b>x</b>", "group": "X25519MLKEM768", "other": 5, "tripMs": [1]});
        assert_eq!(stats_of(&v), json!({"kbps": 2500, "rttMs": 11, "baseRttMs": 9, "loss": 0.1}));
        assert_eq!(stats_of(&json!("a string")), json!({}));
        assert_eq!(stats_of(&serde_json::Value::Null), json!({}));
    }

    #[test]
    fn reading_is_counted_in_units() {
        assert_eq!(units(0), 1);
        assert_eq!(units(1), 1);
        assert_eq!(units(UNIT), 1);
        assert_eq!(units(UNIT + 1), 2);
        // (the biggest tiles: a third of what may be read at once)
        assert_eq!(units(MOST_TILES) as usize * 3, READING / UNIT);
        assert_eq!(units(usize::MAX) as usize, READING / UNIT);
        assert_eq!(MOST_CLIP, 5 + carry::MOST_PICTURE);
    }
}

#[cfg(test)]
mod pace_tests {
    use super::Pace;
    use std::time::{Duration, Instant};

    #[test]
    fn a_file_gives_way_when_the_trip_grows() {
        let t0 = Instant::now();
        let mut p = Pace::new(t0);
        let ms = Duration::from_millis;
        // An empty line (a 20 ms trip): faster each tenth of a second
        for i in 1..=10 {
            p.wait(64 * 1024, ms(20), t0 + ms(100 * i));
        }
        let fast = p.rate();
        assert!(fast > Pace::FIRST * 5.0, "{fast}");
        // The file fills a queue (the trip 120 ms): slower at once, and on until it empties
        p.wait(64 * 1024, ms(120), t0 + ms(1100));
        assert!(p.rate() < fast * 0.7);
        for i in 12..=30 {
            p.wait(64 * 1024, ms(120), t0 + ms(100 * i));
        }
        assert_eq!(p.rate(), Pace::SLOWEST);
        // Between the two: kept
        let r = p.rate();
        p.wait(64 * 1024, ms(60), t0 + ms(3100));
        assert_eq!(p.rate(), r);
        // Each piece waits its turn at that rate
        let mut q = Pace::new(t0);
        assert_eq!(q.wait(100_000, ms(20), t0), Duration::ZERO);
        let w = q.wait(100_000, ms(20), t0);
        assert!(w >= ms(99) && w <= ms(101), "{w:?}");
    }
}
