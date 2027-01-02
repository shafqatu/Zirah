//! The app's side of the line: reach a Zirah, pair with it, sign in, and
//! then the picture in and keys out. Used by the app (remote-app/) and by
//! Zirah's own viewer.
use crate::desk::{self, Agreed};
use crate::fec::{self, Reassembler};
use crate::keys::{hex, unhex, Identity, KnockSecret, Peer};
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
    /// UDP got no answer, and on TCP 443 something other than a Zirah
    /// answered: a network that opens sealed lines to look inside (tcp.rs)
    LooksInside,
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
    #[serde(default)]
    offers: serde_json::Value,
    /// Its relay, "host:port", when it has one (CONTRACT.md "Through a relay")
    #[serde(default)]
    relay: String,
    /// What it does for work (desk.rs); a Zirah without any says nothing
    #[serde(default)]
    desk: serde_json::Value,
    /// What its rules turned off (desk.rs RULED; CONTRACT.md "Rules"): not in
    /// desk, and said so the page can tell why; an older Zirah says nothing
    #[serde(default)]
    off: serde_json::Value,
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
    /// next: "code" when the six numbers of a second step are asked for next
    /// (after a right password, or numbers that were wrong, with tries left)
    SignIn { ok: bool, left: u32, why: String, next: String },
    /// Someone at the Zirah is being asked (30 seconds)
    Waiting { seconds: u32 },
    Go { can: String, width: u32, height: u32, codec: String, encoder: String },
    /// A whole frame: u16 count, rectangles (u16 x, y, w, h) that changed, then H.264 (Annex B).
    /// feed: the window it's for (0 the app's own; 1…3 its others, CONTRACT.md "Several screens")
    Frame { feed: u8, number: u32, key: bool, data: Vec<u8> },
    /// Exact tiles (CONTRACT.md "Exact tiles"): u32 after, u16 count, then each u16 x, y, w, h, u32 length, PNG
    Tiles { feed: u8, body: Vec<u8> },
    Screen { feed: u8, width: u32, height: u32 },
    /// The pointer over a window's picture (media::pointer_look, checked):
    /// its bytes after the feed; the app shows it as its own (CONTRACT.md
    /// "One pointer")
    Pointer { feed: u8, look: Vec<u8> },
    /// The Zirah's screens: {"screens": [{"width", "height"}, …], "shown": [screen of each window, -1: none]}
    Screens(serde_json::Value),
    Clipboard(String),
    /// A one-time key for coming back after a drop, kept only in memory, and
    /// how long the Zirah keeps the session for it (CONTRACT.md "Coming back")
    ComeBackKey { key: crate::wipe::Secret, seconds: u32 },
    /// The answer to come_back: ok, and GO follows; else sign in with the password
    ComeBack { ok: bool, why: String },
    /// The session ends in this many seconds, the Zirah's limit (0: it doesn't
    /// end); again when the Zirah's owner changes it (CONTRACT.md "Long days")
    Ends { seconds: u32 },
    /// The Zirah types with this layout now (desk "layout"); ok: false when
    /// it has none of that name and kept the one it had
    Layout { layout: String, variant: String, ok: bool },
    /// The pairing's knock secret (CONTRACT.md "A knock of its own"): kept
    /// with the pairing, then knock_got(); this app knocks with it from then on
    Knock { secret: KnockSecret },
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
    /// The Zirah's rules turned these parts off now, for the rest of this
    /// connection (desk.rs RULED: "clipboard", "copy-from", "copy-to",
    /// "files", "send", "print", "sound", "mic"); they stop here too
    /// (`Session::has`, `copy_from`, `copy_to`)
    TurnedOff(Vec<String>),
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
    /// In that window's picture (feed 0: the app's own)
    Pointer { feed: u8, x: i32, y: i32 },
    Button { button: u8, down: bool },
    Wheel { dx: i16, dy: i16 },
    Mode { motion: bool },
    /// The window: its size in its own pixels, its screen's scale (only to a
    /// Zirah that offers "view": `Session::offers`)
    View { feed: u8, width: u32, height: u32, scale: f64 },
    Clipboard(String),
    /// Type with this layout (XKB names: "fr" and "mac"), desk "layout";
    /// options: an XKB option it asks for too (desk::XKB_OPTIONS, "numpad:mac"
    /// from a Mac), or "" (a Zirah before 0.9.14 takes the layout without it)
    Layout { layout: String, variant: String, options: String },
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
    Refresh { feed: u8 },
    /// The screen each window shows, by its place in `Event::Screens` (only to
    /// a Zirah that offers "screens")
    Show(Vec<u8>),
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
    /// What the Zirah offered beyond protocol 1, of those known here
    /// (wire::OFFERS: "view" for `Input::View`, "screens" for `Input::Show`)
    pub offers: Vec<String>,
    /// How the line goes: UDP, or TCP 443 where a network lets no UDP through;
    /// either of those to the Zirah's relay
    pub path: Path,
    /// The Zirah's relay as it said it ("host:port"), to keep with it
    pub relay: Option<String>,
    /// What this Zirah does for work, as both ends said (desk.rs); those
    /// turned off since are in `cut` (ask `has`)
    pub desk: Agreed,
    /// This app said it takes a knock secret ("knock" in its offers)
    takes_knock: bool,
    /// What the Zirah's rules had turned off when it answered (desk.rs RULED)
    pub off: Vec<String>,
    /// Parts turned off since (TURNED_OFF), for the rest of this connection
    cut: desk::Cut,
    /// This end's own checks on what it sends and takes (false only for a test
    /// tool: skip_own_checks)
    own_checks: std::sync::atomic::AtomicBool,
}

/// How a line goes (tcp.rs, relay.rs)
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
pub enum Path {
    #[serde(rename = "udp")]
    Udp,
    #[serde(rename = "tcp")]
    Tcp,
    /// Through the Zirah's relay, over UDP to it
    #[serde(rename = "relay")]
    Relay,
    /// Through the relay, over TCP 443 to it
    #[serde(rename = "relay-tcp")]
    RelayTcp,
}

impl Path {
    pub fn name(self) -> &'static str {
        match self {
            Path::Udp => "udp",
            Path::Tcp => "tcp",
            Path::Relay => "relay",
            Path::RelayTcp => "relay-tcp",
        }
    }

    pub fn through_relay(self) -> bool {
        matches!(self, Path::Relay | Path::RelayTcp)
    }
}

/// A relay as HELLO_BACK says it, "host:port", if it is one: a DNS name
/// (letters, digits, hyphens, dots), an IPv4 address or [an IPv6 one], and
/// a port; small letters. Anything else is no relay.
pub fn relay_reach(r: &str) -> Option<String> {
    let r = r.trim().to_ascii_lowercase();
    let (host, port) = r.rsplit_once(':')?;
    port.parse::<u16>().ok().filter(|p| *p > 0)?;
    if let Some(v6) = host.strip_prefix('[').and_then(|h| h.strip_suffix(']')) {
        v6.parse::<std::net::Ipv6Addr>().ok()?;
        return Some(r);
    }
    if host.parse::<std::net::Ipv4Addr>().is_ok() {
        return Some(r);
    }
    let label = |l: &str| !l.is_empty() && l.len() <= 63 && !l.starts_with('-') && !l.ends_with('-') && l.bytes().all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'-');
    let name = host.strip_suffix('.').unwrap_or(host);
    (!name.is_empty() && name.len() <= 253 && name.split('.').all(label) && !name.bytes().all(|b| b.is_ascii_digit() || b == b'.')).then_some(r)
}

/// The way to the Zirah: to it, or to its relay, its packets with the
/// relay's first byte and the relay knock key's id before them (relay::app_prefix)
#[derive(Clone)]
enum Via {
    Direct,
    Relay(Vec<u8>),
}

impl Via {
    fn knocked(&self, inner: Arc<dyn quinn::AsyncUdpSocket>, key: ring::hmac::Key) -> Arc<knock::Knock> {
        match self {
            Via::Direct => knock::Knock::new(inner, knock::Side::App(key)),
            Via::Relay(prefix) => knock::Knock::app_via(inner, key, prefix.clone()),
        }
    }

    fn path(&self, tcp: bool) -> Path {
        match (self, tcp) {
            (Via::Direct, false) => Path::Udp,
            (Via::Direct, true) => Path::Tcp,
            (Via::Relay(_), false) => Path::Relay,
            (Via::Relay(_), true) => Path::RelayTcp,
        }
    }
}

/// How long the hybrid handshake may take on one way
const HANDSHAKE: Duration = Duration::from_secs(8);
/// UDP alone this long; then, if nothing at all came back, TCP 443 as well
/// (the board W1: "when UDP gets no answer in 1.5 s")
const UDP_ALONE: Duration = Duration::from_millis(1500);

/// One way's handshake, done
struct Reached {
    conn: quinn::Connection,
    endpoint: quinn::Endpoint,
    path: Path,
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
        // ("knock": it knocked the old way, though its pairing has a secret of
        // its own, which this app doesn't have now: pairing again gives it one)
        "not-paired" | "key-changed" | "knock" => Refused::NotPaired,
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

async fn endpoint(addr: &SocketAddr, knock_key: ring::hmac::Key, via: &Via) -> Result<(quinn::Endpoint, Arc<knock::Knock>), Refused> {
    let bind: SocketAddr = if addr.is_ipv4() { "0.0.0.0:0".parse().unwrap() } else { "[::]:0".parse().unwrap() };
    let socket = std::net::UdpSocket::bind(bind).map_err(failed)?;
    // (the pictures come in here: room for them while the app waits, as the door)
    crate::roomy(&socket);
    let runtime: Arc<dyn quinn::Runtime> = Arc::new(quinn::TokioRuntime);
    let inner = runtime.wrap_udp_socket(socket).map_err(failed)?;
    let knocked = via.knocked(inner, knock_key);
    let e = quinn::Endpoint::new_with_abstract_socket(quinn::EndpointConfig::default(), None, knocked.clone(), runtime).map_err(failed)?;
    Ok((e, knocked))
}

/// The handshake on one way, with the keys saved at pairing (or none, pairing)
async fn handshake(identity: &Identity, endpoint: quinn::Endpoint, to: SocketAddr, expect: Option<[u8; 32]>, path: Path) -> Result<Reached, Refused> {
    let pinned = PinnedZirah::new(expect);
    let config = seal::client_config(identity, pinned.clone()).map_err(failed)?;
    let connecting = endpoint.connect_with(config, to, seal::SERVER_NAME).map_err(failed)?;
    match tokio::time::timeout(HANDSHAKE, connecting).await {
        Err(_) => Err(Refused::NoAnswer),
        Ok(Err(e)) => {
            let text = e.to_string();
            Err(if expect.is_some() && pinned.seen.lock().unwrap().is_some_and(|s| Some(s) != expect) {
                Refused::KeyChanged
            } else if text.contains("timed out") {
                Refused::NoAnswer
            } else if text.contains("certificate") || text.contains("42") || text.contains("46") {
                Refused::NotPaired
            } else {
                Refused::Failed { what: text }
            })
        }
        Ok(Ok(conn)) => Ok(Reached { conn, endpoint, path }),
    }
}

/// The same line over TCP 443 (tcp.rs), to the same computer (or relay)
async fn over_tcp(identity: &Identity, address: SocketAddr, knock_key: ring::hmac::Key, expect: Option<[u8; 32]>, via: &Via) -> Result<Reached, Refused> {
    let to = SocketAddr::new(address.ip(), crate::tcp::web_port());
    let client = crate::tcp::Client::connect(to, Duration::from_secs(4)).await.map_err(|_| Refused::NoAnswer)?;
    let runtime: Arc<dyn quinn::Runtime> = Arc::new(quinn::TokioRuntime);
    let knocked = via.knocked(client.clone(), knock_key);
    let endpoint = quinn::Endpoint::new_with_abstract_socket(quinn::EndpointConfig::default(), None, knocked, runtime).map_err(failed)?;
    match handshake(identity, endpoint, to, expect, via.path(true)).await {
        Err(Refused::NoAnswer) | Err(Refused::Failed { .. }) if client.looks_inside() => Err(Refused::LooksInside),
        r => r,
    }
}

/// UDP first; TCP 443 too once UDP has had no answer at all for 1.5 s (or
/// none in the end). The first handshake done is the line; a clear answer
/// on UDP (a changed key, not paired) is said at once.
async fn reach_either(identity: &Identity, address: SocketAddr, knock_key: ring::hmac::Key, expect: Option<[u8; 32]>, via: Via) -> Result<Reached, Refused> {
    let (endpoint, knocked) = endpoint(&address, knock_key.clone(), &via).await?;
    let via = &via;
    let mut udp = Box::pin(handshake(identity, endpoint, address, expect, via.path(false)));
    let mut tcp: Option<std::pin::Pin<Box<dyn std::future::Future<Output = Result<Reached, Refused>> + Send + '_>>> = None;
    let alone = tokio::time::sleep(UDP_ALONE);
    tokio::pin!(alone);
    let (mut udp_said, mut tcp_said, mut waited) = (None::<Refused>, None::<Refused>, false);
    loop {
        tokio::select! {
            r = &mut udp, if udp_said.is_none() => match r {
                Ok(x) => return Ok(x),
                Err(Refused::NoAnswer) => {
                    udp_said = Some(Refused::NoAnswer);
                    if tcp.is_none() {
                        tcp = Some(Box::pin(over_tcp(identity, address, knock_key.clone(), expect, via)));
                    }
                }
                Err(e) => return Err(e),
            },
            _ = &mut alone, if !waited && tcp.is_none() => {
                waited = true;
                if knocked.received() == 0 {
                    tcp = Some(Box::pin(over_tcp(identity, address, knock_key.clone(), expect, via)));
                }
            }
            r = async { tcp.as_mut().unwrap().await }, if tcp.is_some() && tcp_said.is_none() => match r {
                Ok(x) => return Ok(x),
                Err(e) => tcp_said = Some(e),
            },
        }
        if let Some(u) = &udp_said {
            if let Some(t) = tcp_said.take() {
                // Both gave up: TCP's clear answer if it had one
                return Err(match t {
                    Refused::NoAnswer | Refused::Failed { .. } => u.clone(),
                    t => t,
                });
            }
        }
    }
}

/// The knock key for a saved Zirah: its pairing's own, from the secret it
/// gave (known.knock), else the old way's, from its public key
fn knock_for(zirah: &[u8; 32], known: &Peer, takes: bool) -> ring::hmac::Key {
    match known.knock.bytes().filter(|_| takes) {
        Some(mut s) => {
            let k = knock::own_key(&s);
            crate::wipe::bytes(&mut s);
            k
        }
        None => knock::paired_key(zirah),
    }
}

/// The relay knock key's bytes for a saved Zirah, the same way
fn relay_knock_for(zirah: &[u8; 32], known: &Peer, takes: bool) -> [u8; 32] {
    match known.knock.bytes().filter(|_| takes) {
        Some(mut s) => {
            let k = knock::relay_key_bytes(&s);
            crate::wipe::bytes(&mut s);
            k
        }
        None => knock::relay_key_bytes(zirah),
    }
}

impl Session {
    /// Reach a Zirah: the one saved at pairing (`known`), or any while
    /// pairing. A saved one with a knock secret (known.knock) is knocked on
    /// with it; without, the old way, and this app says it takes one.
    pub async fn open(identity: &Identity, address: SocketAddr, known: Option<&Peer>, my_name: &str, system: &str) -> Result<Session, Refused> {
        Self::open_as(identity, address, known, true, my_name, system).await
    }

    /// As an app from before 0.1.1 does it: the old knock, and no knock
    /// secret taken (the checks and the probe: what such an app still gets)
    pub async fn open_from_before(identity: &Identity, address: SocketAddr, known: Option<&Peer>, my_name: &str, system: &str) -> Result<Session, Refused> {
        Self::open_as(identity, address, known, false, my_name, system).await
    }

    async fn open_as(identity: &Identity, address: SocketAddr, known: Option<&Peer>, takes: bool, my_name: &str, system: &str) -> Result<Session, Refused> {
        let expect = match known {
            Some(p) => Some(p.ed25519_key().ok_or(Refused::Failed { what: "a saved key that isn't one".into() })?),
            None => None,
        };
        let knock_key = match (&expect, known) {
            (Some(k), Some(p)) => knock_for(k, p, takes),
            _ => knock::pairing_key(),
        };
        let reached = reach_either(identity, address, knock_key, expect, Via::Direct).await?;
        Self::hello(identity, reached, address, known, takes, my_name, system).await
    }

    /// Reach a paired Zirah through its relay at `relay` (an address the app
    /// looked up from the "host:port" the Zirah said): the same line, end to
    /// end, its packets tagged with the relay knock key (never the one that
    /// knocks on the Zirah directly). No pairing through a relay.
    ///
    /// Whatever stops it before the Zirah has proved its key (another key, a
    /// refusal, another version) is NoAnswer: the relay, or anyone between
    /// it and the app, can say those as well as the Zirah can. Only what the
    /// Zirah says after (in HELLO_BACK) is its own.
    pub async fn open_via(identity: &Identity, relay: SocketAddr, known: &Peer, my_name: &str, system: &str) -> Result<Session, Refused> {
        Self::open_via_as(identity, relay, known, true, my_name, system).await
    }

    /// Through the relay as an app from before 0.1.1 (open_from_before)
    pub async fn open_via_from_before(identity: &Identity, relay: SocketAddr, known: &Peer, my_name: &str, system: &str) -> Result<Session, Refused> {
        Self::open_via_as(identity, relay, known, false, my_name, system).await
    }

    async fn open_via_as(identity: &Identity, relay: SocketAddr, known: &Peer, takes: bool, my_name: &str, system: &str) -> Result<Session, Refused> {
        let zirah = known.ed25519_key().ok_or(Refused::Failed { what: "a saved key that isn't one".into() })?;
        let mut relay_key = relay_knock_for(&zirah, known, takes);
        let via = Via::Relay(crate::relay::app_prefix(&zirah, &relay_key));
        let knock_key = knock::key_of(&relay_key);
        crate::wipe::bytes(&mut relay_key);
        let reached = reach_either(identity, relay, knock_key, Some(zirah), via).await.map_err(|_| Refused::NoAnswer)?;
        Self::hello(identity, reached, relay, Some(known), takes, my_name, system).await
    }

    #[allow(clippy::too_many_arguments)]
    async fn hello(identity: &Identity, reached: Reached, address: SocketAddr, known: Option<&Peer>, takes: bool, my_name: &str, system: &str) -> Result<Session, Refused> {
        let Reached { conn, endpoint, path } = reached;
        let (group, cipher) = seal::settled(&conn).map_err(failed)?;
        let zirah_ed25519 = seal::peer_key(&conn).ok_or(Refused::BadProof)?;
        let exporter = seal::exporter(&conn).map_err(failed)?;
        let transcript = proof::transcript(&exporter, &identity.ed25519, &zirah_ed25519);
        let lost = |e: &dyn std::fmt::Display| closed_why(&conn).map(|w| refused_for(&w)).unwrap_or_else(|| failed(e));
        let (mut send, mut recv) = conn.open_bi().await.map_err(|e| lost(&e))?;
        let _ = send.set_priority(10);
        let sig = proof::sign(identity, &transcript, true).map_err(failed)?;
        // (an app from before said no "knock")
        let offers: Vec<&str> = wire::OFFERS.iter().copied().filter(|o| takes || *o != "knock").collect();
        // (to a Zirah the person takes no files or pages from: no print, no send)
        let offer = desk::app_offer_to(known.map(|p| p.id()).as_deref());
        wire::write_json(
            &mut send,
            kind::HELLO,
            &json!({"v": PROTOCOL, "name": my_name, "system": system, "mldsa": hex(&identity.mldsa_public), "sig": hex(&sig),
                    "want": if known.is_some() { "use" } else { "pair" }, "offers": offers, "desk": offer}),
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
        let offers = wire::offered(&back.offers);
        // ("host:port", a name or an address: nothing else is kept)
        let relay = relay_reach(&back.relay);
        let desk = Agreed::of(&back.desk, &offer);
        let off = desk::ruled(&back.off);
        // (what HELLO_BACK said is off is known already: a Zirah's TURNED_OFF
        // right after GO that says it again, for what its rules had off from
        // the start, tells the page nothing new)
        let cut = desk::Cut::default();
        cut.add(&off);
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
            offers,
            path,
            relay,
            desk,
            takes_knock: takes,
            off,
            cut,
            own_checks: std::sync::atomic::AtomicBool::new(true),
        })
    }

    /// For test tools only (the whole-line check, the probe): from now on this
    /// end skips its own checks on what it sends and takes, as a changed app
    /// would, so a test sees only what the Zirah itself holds back
    #[doc(hidden)]
    pub fn skip_own_checks(&self) {
        self.own_checks.store(false, std::sync::atomic::Ordering::Relaxed);
    }

    /// The connection itself, for the whole-line check's streams of its own
    /// (check.rs: a picture sent in two parts, and whether the Zirah read it)
    pub(crate) fn conn_for_checks(&self) -> &quinn::Connection {
        &self.conn
    }

    /// One of this end's own checks: `ok`, unless a test tool skips them
    fn ours(&self, ok: bool) -> bool {
        ok || !self.own_checks.load(std::sync::atomic::Ordering::Relaxed)
    }

    /// A part for work both ends agreed on and the Zirah hasn't turned off since
    pub fn has(&self, what: &str) -> bool {
        self.desk.has(what) && !self.cut.off(what)
    }

    /// Copying from this computer to the Zirah (the text clipboard, every
    /// Zirah's): unless the Zirah's rules turned it off
    pub fn copy_to(&self) -> bool {
        !desk::off_in(&self.off, desk::COPY_TO) && !self.cut.off(desk::COPY_TO)
    }

    /// Copying from the Zirah to this computer: unless its rules turned it off
    pub fn copy_from(&self) -> bool {
        !desk::off_in(&self.off, desk::COPY_FROM) && !self.cut.off(desk::COPY_FROM)
    }

    /// The text clipboard, either way
    pub fn clipboard(&self) -> bool {
        self.copy_to() || self.copy_from()
    }

    /// What's on now, of what both ends agreed
    pub fn desk_now(&self) -> Vec<String> {
        self.desk.names().iter().filter(|n| self.has(n)).cloned().collect()
    }

    /// What the Zirah's rules turned off: when it answered, and since
    pub fn turned_off(&self) -> Vec<String> {
        let mut all = self.off.clone();
        for n in self.cut.names() {
            if !all.contains(&n) {
                all.push(n);
            }
        }
        all
    }

    /// Whether the Zirah offered this (wire::OFFERS; an older one offers none)
    pub fn offers(&self, what: &str) -> bool {
        self.offers.iter().any(|o| o == what)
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
    /// pairing connection ends here; open again with the Zirah returned to
    /// sign in. A Zirah that gives knock secrets gives the pairing's then
    /// (peer.knock): keep it with the rest, then knock_got().
    pub async fn pair_done(&self) -> Result<Zirah, String> {
        let (k, body) = self.read().await?;
        if k != kind::PAIR_DONE {
            return Err(Self::why(k, &body));
        }
        let v: serde_json::Value = wire::json(&body).map_err(|e| e.to_string())?;
        if v["ok"] != true {
            return Err(v["why"].as_str().unwrap_or("not paired").to_string());
        }
        // (the Zirah waits a moment for its security service to make it; none
        // in time, or none at all: the first sign-in brings it)
        let mut knock = KnockSecret::default();
        if self.takes_knock && self.offers("knock") {
            if let Ok(Ok((kind::KNOCK, mut b))) = tokio::time::timeout(Duration::from_secs(8), self.read()).await {
                knock = Self::knock_of(&mut b).unwrap_or_default();
            }
        }
        Ok(Zirah {
            peer: Peer { ed25519: hex(&self.zirah_ed25519), mldsa: hex(&self.zirah_mldsa), name: self.zirah_name.clone(), system: self.zirah_system.clone(), knock },
            look: self.zirah_look.clone(),
            addresses: vec![self.address.to_string()],
            may: v["may"].as_str().unwrap_or("use").to_string(),
        })
    }

    /// KNOCK's secret, its copies wiped
    fn knock_of(body: &mut Vec<u8>) -> Option<KnockSecret> {
        let mut v: serde_json::Value = serde_json::from_slice(body).unwrap_or_default();
        crate::wipe::bytes(body);
        let s = match v.get_mut("secret") {
            Some(serde_json::Value::String(s)) => KnockSecret(std::mem::take(s)),
            _ => return None,
        };
        let mut b = s.bytes()?;
        crate::wipe::bytes(&mut b);
        Some(s)
    }

    /// Says the knock secret is kept (with the pairing, where it stays): the
    /// Zirah takes only that for this app from now on
    pub async fn knock_got(&self) -> Result<(), String> {
        self.write_json(kind::KNOCK_GOT, &json!({})).await
    }

    /// knock_got() on the pairing connection, then a wait (3 s at most) for
    /// the Zirah to end that connection, as it does once it has heard it: a
    /// connection let go here at once sends nothing more, and the word would
    /// be lost (its first sign-in would say it then)
    pub async fn knock_got_at_pairing(&self) -> Result<(), String> {
        self.knock_got().await?;
        let _ = tokio::time::timeout(Duration::from_secs(3), self.conn.closed()).await;
        Ok(())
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

    /// The second step's six numbers, from an authenticator app (after an
    /// Event::SignIn with next "code"); the answer is another Event::SignIn
    pub async fn code(&self, code: &str) -> Result<(), String> {
        let digits: String = code.chars().filter(|c| !c.is_whitespace()).collect();
        if digits.len() != 6 || !digits.bytes().all(|b| b.is_ascii_digit()) {
            return Err("six numbers".into());
        }
        let mut m = Vec::with_capacity(24);
        m.extend_from_slice(b"{\"code\":\"");
        m.extend_from_slice(digits.as_bytes());
        m.extend_from_slice(b"\"}");
        let r = wire::write(&mut *self.send.lock().await, kind::CODE, &m).await.map_err(|e| e.to_string());
        crate::wipe::bytes(&mut m);
        r
    }

    /// Instead of the password, after a dropped line: the one-time key the
    /// Zirah gave in the session before (leave: end that session there, and
    /// this connection too). The answer comes as Event::ComeBack
    pub async fn come_back(&self, key: &str, leave: bool) -> Result<(), String> {
        if !key.bytes().all(|b| b.is_ascii_hexdigit()) {
            return Err("not a key".into());
        }
        // (by hand, not json!, so the one copy here is wiped)
        let mut m = Vec::with_capacity(96);
        m.extend_from_slice(b"{\"key\":\"");
        m.extend_from_slice(key.as_bytes());
        m.extend_from_slice(if leave { b"\",\"leave\":true}" } else { b"\",\"leave\":false}" });
        let r = wire::write(&mut *self.send.lock().await, kind::COME_BACK, &m).await.map_err(|e| e.to_string());
        crate::wipe::bytes(&mut m);
        r
    }

    /// Says the newest come-back key got here (kept safe): until then the
    /// Zirah still takes the one before, so a drop right after it came loses nothing
    pub async fn got_back_key(&self) -> Result<(), String> {
        self.write_json(kind::COME_BACK_GOT, &json!({})).await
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
            let takes_knock = self.takes_knock;
            let cut = self.cut.clone();
            let me = self.clone();
            tokio::spawn(async move {
                loop {
                    let mut m = match wire::read(&mut recv, wire::MAX_CONTROL).await {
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
                    let mut v: serde_json::Value = serde_json::from_slice(&m.1).unwrap_or_default();
                    let ev = match m.0 {
                        kind::SIGN_IN_RESULT => Event::SignIn {
                            ok: v["ok"] == true,
                            left: v["left"].as_u64().unwrap_or(0) as u32,
                            why: v["why"].as_str().unwrap_or("").into(),
                            next: v["next"].as_str().unwrap_or("").into(),
                        },
                        kind::WAITING => Event::Waiting { seconds: v["seconds"].as_u64().unwrap_or(30) as u32 },
                        kind::GO => Event::Go {
                            can: v["can"].as_str().unwrap_or("see").into(),
                            width: v["width"].as_u64().unwrap_or(0) as u32,
                            height: v["height"].as_u64().unwrap_or(0) as u32,
                            codec: v["codec"].as_str().unwrap_or("avc1.640033").into(),
                            encoder: v["encoder"].as_str().unwrap_or("").into(),
                        },
                        // (another window's, by its feed; one the app can't have: dropped,
                        // not taken as the main window's)
                        kind::SCREEN => match v.get("feed").map(|f| f.as_u64().filter(|&f| (f as usize) < crate::media::MOST_FEEDS)) {
                            Some(None) => continue,
                            feed => Event::Screen {
                                feed: feed.flatten().unwrap_or(0) as u8,
                                width: v["width"].as_u64().unwrap_or(0) as u32,
                                height: v["height"].as_u64().unwrap_or(0) as u32,
                            },
                        },
                        // (checked here too, as the door does: sizes and what each window shows only)
                        kind::SCREENS => match crate::media::screens(&m.1) {
                            Some(v) => Event::Screens(v),
                            None => continue,
                        },
                        kind::STATS => Event::Stats(stats_of(&v)),
                        kind::POINTER_LOOK if crate::media::pointer_look(&m.1) => Event::Pointer { feed: m.1[0], look: m.1[1..].to_vec() },
                        // (none taken while copying from the Zirah is off: the review's L6)
                        kind::CLIPBOARD if me.ours(me.copy_from()) => Event::Clipboard(String::from_utf8_lossy(&m.1).into_owned()),
                        kind::CLIPBOARD => continue,
                        kind::COME_BACK_KEY => {
                            // (the key moved out, its copies wiped)
                            let k = match v.get_mut("key") {
                                Some(serde_json::Value::String(s)) => crate::wipe::Secret(std::mem::take(s)),
                                _ => crate::wipe::Secret(String::new()),
                            };
                            crate::wipe::bytes(&mut m.1);
                            if k.0.len() != 64 || !k.0.bytes().all(|b| b.is_ascii_hexdigit()) {
                                continue;
                            }
                            Event::ComeBackKey { key: k, seconds: v["seconds"].as_u64().unwrap_or(0).min(8 * 3600) as u32 }
                        }
                        kind::COME_BACK_RESULT => Event::ComeBack { ok: v["ok"] == true, why: v["why"].as_str().unwrap_or("").into() },
                        kind::ENDS => Event::Ends { seconds: v["in"].as_u64().unwrap_or(0).min(48 * 3600) as u32 },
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
                        kind::KNOCK if takes_knock => {
                            // (moved out, its copies wiped)
                            let secret = match v.get_mut("secret") {
                                Some(serde_json::Value::String(s)) => KnockSecret(std::mem::take(s)),
                                _ => KnockSecret::default(),
                            };
                            crate::wipe::bytes(&mut m.1);
                            if secret.bytes().is_none() {
                                continue;
                            }
                            Event::Knock { secret }
                        }
                        // (RULED's names only, each once: what's newly off)
                        kind::TURNED_OFF => {
                            let newly = cut.add(&desk::ruled(&v["off"]));
                            if newly.is_empty() {
                                continue;
                            }
                            Event::TurnedOff(newly)
                        }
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
        // The picture: datagrams, mended and put in order (each window's on its
        // own: they count their frames each), and what came, every 100 ms
        {
            let me = self.clone();
            let etx = etx.clone();
            tokio::spawn(async move {
                let mut rs: Vec<Reassembler> = (0..crate::media::MOST_FEEDS).map(|_| Reassembler::default()).collect();
                let mut tick = tokio::time::interval(Duration::from_millis(100));
                let mut last = Instant::now();
                // (a lost frame: that window's picture again; the app's own as an older Zirah takes it)
                let refresh = |feed: u8| if feed == 0 { Vec::new() } else { vec![feed] };
                loop {
                    tokio::select! {
                        d = me.conn.read_datagram() => {
                            let Ok(d) = d else { break };
                            // The Zirah's sound (sound.rs): straight to the page, never waited for
                            if d.first() == Some(&sound::SOUND) {
                                if me.ours(me.has(desk::SOUND)) && sound::read(sound::SOUND, &d).is_some()
                                    && etx.send(Event::Sound(d.to_vec())).await.is_err() { return; }
                                continue;
                            }
                            let now = Instant::now();
                            let feed = fec::feed(&d);
                            let Some(r) = rs.get_mut(feed as usize) else { continue };
                            r.push(&d, now);
                            let (frames, lost) = r.ready(now);
                            if lost > 0 {
                                let _ = wire::write(&mut *me.send.lock().await, kind::REFRESH, &refresh(feed)).await;
                            }
                            for f in frames {
                                if etx.send(Event::Frame { feed, number: f.number, key: f.key, data: f.data }).await.is_err() { return; }
                            }
                        }
                        _ = tick.tick() => {
                            let now = Instant::now();
                            let mut c = fec::Counts::default();
                            for (feed, r) in rs.iter_mut().enumerate() {
                                let feed = feed as u8;
                                let (frames, lost) = r.ready(now);
                                if lost > 0 {
                                    let _ = wire::write(&mut *me.send.lock().await, kind::REFRESH, &refresh(feed)).await;
                                }
                                for f in frames {
                                    if etx.send(Event::Frame { feed, number: f.number, key: f.key, data: f.data }).await.is_err() { return; }
                                }
                                let n = r.take_counts();
                                c.bytes += n.bytes;
                                c.frames += n.frames;
                                c.lost_frames += n.lost_frames;
                                c.fragments += n.fragments;
                                c.lost_fragments += n.lost_fragments;
                                c.mended += n.mended;
                            }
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
                    let (pictures, print, send) = (me.ours(me.has(desk::PICTURES) && me.copy_from()), me.ours(me.has(desk::PRINT)), me.ours(me.has(desk::SEND)));
                    let me = me.clone();
                    tokio::spawn(async move {
                        let Ok((k, len)) = carry::read_head(&mut s).await else { return };
                        let fits = match k {
                            kind::TILES | kind::FEED_TILES => len <= MOST_TILES,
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
                            kind::TILES => { let _ = etx.send(Event::Tiles { feed: 0, body }).await; }
                            // (one of the app's other windows, by its feed; one it can't have: dropped)
                            kind::FEED_TILES => {
                                let mut body = body;
                                if !body.is_empty() && (body[0] as usize) < crate::media::MOST_FEEDS {
                                    let feed = body.remove(0);
                                    let _ = etx.send(Event::Tiles { feed, body }).await;
                                }
                            }
                            // A copy made on the Zirah (carry.rs), checked
                            // (and copying from the Zirah still on once it's all here: the review's L6)
                            kind::CLIP if pictures && me.ours(me.copy_from()) => match carry::read_clip(&body) {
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
        // (the newest place; a button, or a place in another window, sends the
        // one waiting first)
        {
            let me = self.clone();
            tokio::spawn(async move {
                let mut pending: Option<(u8, i32, i32)> = None;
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
                                Input::Pointer { feed, x, y } => {
                                    // (one waiting in another window goes first: either way it's replaced below)
                                    if let Some((f, px, py)) = pending.filter(|p| p.0 != feed) {
                                        let _ = wire::write(&mut *s, kind::POINTER, &wire::pointer_on(f, px, py)).await;
                                    }
                                    if Instant::now() >= due {
                                        sent_at = Instant::now();
                                        pending = None;
                                        wire::write(&mut *s, kind::POINTER, &wire::pointer_on(feed, x, y)).await
                                    } else {
                                        pending = Some((feed, x, y));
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
                                    if let Some((f, x, y)) = pending.take() { let _ = wire::write(&mut *s, kind::POINTER, &wire::pointer_on(f, x, y)).await; }
                                    wire::write(&mut *s, kind::BUTTON, &wire::button(button, down)).await
                                }
                                Input::Wheel { dx, dy } => wire::write(&mut *s, kind::WHEEL, &wire::wheel(dx, dy)).await,
                                Input::Mode { motion } => wire::write_json(&mut *s, kind::MODE, &json!({"mode": if motion { "motion" } else { "text" }})).await,
                                Input::View { feed, width, height, scale } if me.offers.iter().any(|o| o == "view") => {
                                    let v = if feed == 0 {
                                        json!({"width": width, "height": height, "scale": scale})
                                    } else {
                                        json!({"width": width, "height": height, "scale": scale, "feed": feed})
                                    };
                                    wire::write_json(&mut *s, kind::VIEW, &v).await
                                }
                                Input::View { .. } => Ok(()),
                                Input::Show(feeds) if me.offers.iter().any(|o| o == "screens") => {
                                    wire::write_json(&mut *s, kind::SHOW, &json!({"feeds": feeds})).await
                                }
                                Input::Show(_) => Ok(()),
                                Input::Clipboard(t) if me.ours(me.copy_to()) => wire::write(&mut *s, kind::CLIPBOARD, t.as_bytes()).await,
                                Input::Clipboard(_) => Ok(()),
                                // (for work: only to a Zirah that said it does it)
                                Input::Layout { layout, variant, options } if me.desk.has(desk::LAYOUT) => {
                                    let mut v = json!({"layout": layout, "variant": variant});
                                    if !options.is_empty() {
                                        v["options"] = json!(options);
                                    }
                                    wire::write_json(&mut *s, kind::LAYOUT, &v).await
                                }
                                Input::Text(t) if me.ours(me.has(desk::TEXT)) => {
                                    let mut r = Ok(());
                                    for p in desk::pieces(&t) {
                                        r = wire::write(&mut *s, kind::TEXT, p.as_bytes()).await;
                                        if r.is_err() { break; }
                                    }
                                    r
                                }
                                Input::Power if me.has(desk::POWER) => wire::write_json(&mut *s, kind::ASK, &json!({"what": "power"})).await,
                                Input::MicAsk(on) if me.ours(me.has(desk::MIC)) => wire::write_json(&mut *s, kind::ASK, &json!({"what": "mic", "on": on})).await,
                                Input::Mic(opus) if me.ours(me.has(desk::MIC)) => {
                                    // (a datagram: never waited for; one too big is dropped)
                                    if let Some(d) = mic.datagram(sound::MIC, &opus, true, me.conn.max_datagram_size().unwrap_or(1200)) {
                                        let _ = me.conn.send_datagram(d);
                                    }
                                    Ok(())
                                }
                                Input::Clip { n, what, data } if me.ours(me.has(desk::PICTURES) && me.copy_to()) => {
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
                                Input::Refresh { feed } => wire::write(&mut *s, kind::REFRESH, &if feed == 0 { Vec::new() } else { vec![feed] }).await,
                                Input::Bye => { let _ = wire::write(&mut *s, kind::BYE, &[]).await; let _ = s.finish(); me.conn.close(0u32.into(), b"bye"); break; }
                            };
                            if r.is_err() { break; }
                        }
                        _ = wait => {
                            if let Some((f, x, y)) = pending.take() {
                                sent_at = Instant::now();
                                if wire::write(&mut *me.send.lock().await, kind::POINTER, &wire::pointer_on(f, x, y)).await.is_err() { break; }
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

    /// Lets the line go here at once (this computer slept past the Zirah's
    /// wait): the events end with "lost: …", as when the line drops
    pub fn drop_line(&self, why: &str) {
        self.conn.close(0u32.into(), why.as_bytes());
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
        if !self.ours(self.has(desk::FILES)) {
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
        // Until the Zirah has all of it, or stops it (not taken: its word, if
        // it asked the shell, comes as FileGot)
        match s.stopped().await {
            Ok(Some(_)) => Err("refused".into()),
            _ => Ok(()),
        }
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


#[cfg(test)]
mod tests {
    use super::relay_reach;

    #[test]
    fn a_relay_is_a_host_and_a_port() {
        for (said, kept) in [
            ("relay.example.com:443", Some("relay.example.com:443")),
            ("Relay.Example.COM:8443", Some("relay.example.com:8443")),
            ("203.0.113.5:443", Some("203.0.113.5:443")),
            ("[2001:db8::5]:443", Some("[2001:db8::5]:443")),
            ("relay-1.example.com.:443", Some("relay-1.example.com.:443")),
            ("", None),
            ("relay.example.com", None),
            ("relay.example.com:0", None),
            ("relay.example.com:70000", None),
            ("2001:db8::5:443", None),
            ("[nonsense]:443", None),
            ("-relay.example.com:443", None),
            ("relay_example.com:443", None),
            ("relay..example.com:443", None),
            ("999.1.1.1:443", None),
            ("relay.example.com:443/path", None),
            ("user@relay.example.com:443", None),
        ] {
            assert_eq!(relay_reach(said).as_deref(), kept, "{said}");
        }
    }
}
