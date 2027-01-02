//! Through a relay (W2, CONTRACT.md "Through a relay"): for a Zirah nobody
//! can reach directly, a relay its company runs itself (`zirah-relay`,
//! relay/serve.rs) carries the sealed line between apps and the Zirah. It
//! sees nothing inside: the seal, the keys pinned at pairing and the proofs
//! are end to end, between the app and the Zirah.
//!
//! Here: the wire both ends of a relay agree on, and the Zirah's side of it.
//! The Zirah keeps a link to its relay (`keep_up`): QUIC with the same seal
//! as the line (the relay's key given in full and pinned, the Zirah's key on
//! the relay's list), ALPN `zirah-relay/1`, over UDP to the relay's port, or
//! TCP 443 when UDP gets nowhere in 3 s. Its packets end in a knock tag
//! (knock::link_key, from the relay's own key), so the relay's port is
//! silent to everyone else. The link's control stream says HELLO and KEYS
//! (the relay knock keys, knock::relay_key, never the direct ones) and hears
//! OK, END, FLOW and GONE.
//!
//! Each app the relay carries is a flow: its packets come over the link's
//! own UDP socket (or TCP connection) as `0x02`, the flow, the packet, the
//! app's knock tag and the relay's MAC under the link's key (the exporter),
//! and go back as `0x02`, the flow, the packet and the Zirah's MAC. `Flows`
//! is what the door's third endpoint reads them from: each flow at an
//! address of its own, `[100::link:flow]:443` (RFC 6666's discard prefix,
//! never a real address), the tags checked again there (knock::Knock::guarded,
//! with the relay keys and the door's own replay record).
use crate::keys::{hex, unhex32, Identity};
use crate::knock;
use crate::seal::{self, PinnedZirah};
use crate::tcp;
use crate::wire;
use quinn::udp::{RecvMeta, Transmit};
use quinn::{AsyncUdpSocket, UdpPoller};
use ring::hmac;
use serde_json::json;
use std::collections::HashMap;
use std::fmt;
use std::io::{self, IoSliceMut};
use std::net::{IpAddr, Ipv6Addr, SocketAddr};
use std::pin::Pin;
use std::sync::atomic::{AtomicU32, AtomicU64, Ordering};
use std::sync::{Arc, Mutex, RwLock};
use std::task::{Context, Poll};
use std::time::{Duration, Instant};
use tokio::sync::{mpsc, watch};

pub mod serve;
/// zirah-relay's own files (its program is for Linux; the app never needs them)
#[cfg(unix)]
pub mod setup;

// ---- The wire --------------------------------------------------------------------

/// An app's packet to the relay: this, the id of the relay knock key it's
/// tagged with (key_id), the packet, its tag
pub const FROM_APP: u8 = 0x01;
/// Between the relay and a Zirah: this, the flow (u32), the packet, then the
/// app's tag and the relay's MAC (to the Zirah), or the Zirah's MAC (from it)
pub const RELAYED: u8 = 0x02;
/// A relay knock key's id, and a Zirah's on the relay's list and in its log: 8 bytes
pub const ID: usize = 8;
/// The Zirah's MAC on its packets to the relay
pub const MAC: usize = 16;
/// The relay's MAC on its packets to the Zirah (after the app's 16-byte tag)
pub const MAC_TO_ZIRAH: usize = 8;
/// The link's own version (HELLO)
pub const VERSION: u64 = 1;
/// KEYS holds this many at most
pub const MOST_KEYS: usize = 256;
/// The relay's port unless its address says another
pub const DEFAULT_PORT: u16 = 443;
/// The longest control message (KEYS with 256 keys is about 17 KB)
pub const MAX_CONTROL: usize = 32 * 1024;

/// The link's control stream: wire.rs framing (a u32 length, a kind, JSON)
pub mod ctl {
    /// Zirah → relay {"v": 1}
    pub const HELLO: u8 = 0x01;
    /// relay → Zirah {"flows": n}: the most flows it carries for this Zirah
    pub const OK: u8 = 0x02;
    /// relay → Zirah {"why": "other-version"|"full"|"forgotten"}
    pub const END: u8 = 0x03;
    /// relay → Zirah {"flow", "from": "ip:port", "via": "udp"|"tcp"}, before its first packet
    pub const FLOW: u8 = 0x04;
    /// either way {"flow"}: forgotten (idle, its TCP connection closed) or closed
    pub const GONE: u8 = 0x05;
    /// Zirah → relay {"keys": [64 hex…]}: the relay knock keys apps' tags are
    /// checked with, at most 256; each list replaces the one before
    pub const KEYS: u8 = 0x06;
}

/// A Zirah's id on the relay's list and in its log: the first 8 bytes of
/// SHA-256 of its Ed25519 key (keys::key_id's), so of the list's hash too
pub fn zirah_id(ed25519: &[u8; 32]) -> [u8; ID] {
    let mut id = [0u8; ID];
    id.copy_from_slice(&sha256(ed25519)[..ID]);
    id
}

pub fn sha256(b: &[u8]) -> [u8; 32] {
    let mut out = [0u8; 32];
    out.copy_from_slice(ring::digest::digest(&ring::digest::SHA256, b).as_ref());
    out
}

/// A relay knock key's id, as an app's packets name it: the first 8 bytes of
/// SHA-256("zirah-relay id v2" ‖ the Zirah's Ed25519 key ‖ the key). The
/// relay finds the key (and its Zirah) by it, so one tag is checked for each
/// packet; nobody learns the key from it, and each pairing's key (0.1.1) has
/// an id of its own. It's bound to the Zirah: the relay works each id out
/// from the key the Zirah's link proved (TLS), the app from the one it
/// pinned at pairing, so a Zirah that says another's key (it can work it
/// out from that one's public key until 0.1.1, or learn it) gets an id of
/// its own for it, never the other's, nor its flows.
pub fn key_id(zirah: &[u8; 32], relay_key: &[u8; 32]) -> [u8; ID] {
    let mut id = [0u8; ID];
    id.copy_from_slice(&sha256(&[&b"zirah-relay id v2"[..], zirah, relay_key].concat())[..ID]);
    id
}

/// What goes in front of each of an app's packets to a relay: the first
/// byte and the id of the relay knock key (knock::relay_key_bytes) it tags
/// them with, for the Zirah with that Ed25519 key
pub fn app_prefix(zirah: &[u8; 32], relay_key: &[u8; 32]) -> Vec<u8> {
    let mut p = vec![FROM_APP];
    p.extend_from_slice(&key_id(zirah, relay_key));
    p
}

/// The link's two MAC keys, each way its own, from TLS's exporter
/// (EXPORTER-zirah-relay-link-1): HMAC-SHA256(exporter, "zirah-relay from
/// zirah") and HMAC-SHA256(exporter, "zirah-relay to zirah")
#[derive(Clone)]
pub struct LinkMac {
    pub from_zirah: hmac::Key,
    pub to_zirah: hmac::Key,
}

pub fn mac_key(exporter: &[u8; 32]) -> LinkMac {
    let k = hmac::Key::new(hmac::HMAC_SHA256, exporter);
    let derive = |label: &[u8]| hmac::Key::new(hmac::HMAC_SHA256, hmac::sign(&k, label).as_ref());
    LinkMac { from_zirah: derive(b"zirah-relay from zirah"), to_zirah: derive(b"zirah-relay to zirah") }
}

fn hmac_of(key: &hmac::Key, flow: u32, parts: &[&[u8]]) -> hmac::Tag {
    let mut c = hmac::Context::with_key(key);
    c.update(&flow.to_be_bytes());
    for p in parts {
        c.update(p);
    }
    c.sign()
}

/// A Zirah's packet's MAC: HMAC-SHA256(from-zirah key, flow ‖ packet), its first 16 bytes
pub fn mac(keys: &LinkMac, flow: u32, packet: &[u8]) -> [u8; MAC] {
    let mut out = [0u8; MAC];
    out.copy_from_slice(&hmac_of(&keys.from_zirah, flow, &[packet]).as_ref()[..MAC]);
    out
}

/// The relay's MAC on a packet it carries to the Zirah: HMAC-SHA256(to-zirah
/// key, flow ‖ packet ‖ the app's tag), its first 8 bytes. Nobody but the
/// relay can send the Zirah packets for its flows, whatever address they
/// say they're from.
pub fn mac_to_zirah(keys: &LinkMac, flow: u32, packet: &[u8], tag: &[u8]) -> [u8; MAC_TO_ZIRAH] {
    let mut out = [0u8; MAC_TO_ZIRAH];
    out.copy_from_slice(&hmac_of(&keys.to_zirah, flow, &[packet, tag]).as_ref()[..MAC_TO_ZIRAH]);
    out
}

/// Where the door's QUIC sees a flow: 100::/64 (RFC 6666, discard only), the
/// link's number and the flow's in the rest, port 443. A new link's flows
/// never share an address with an old one's that QUIC may still hold.
pub fn flow_address(link: u32, flow: u32) -> SocketAddr {
    let ip = Ipv6Addr::new(0x0100, 0, 0, 0, (link >> 16) as u16, link as u16, (flow >> 16) as u16, flow as u16);
    SocketAddr::new(IpAddr::V6(ip), 443)
}

/// The link and the flow of a flow's address
pub fn flow_of(a: &SocketAddr) -> Option<(u32, u32)> {
    let IpAddr::V6(v6) = a.ip() else { return None };
    let s = v6.segments();
    if s[..4] != [0x0100, 0, 0, 0] || a.port() != 443 {
        return None;
    }
    Some(((s[4] as u32) << 16 | s[5] as u32, (s[6] as u32) << 16 | s[7] as u32))
}

/// An address as people read it: IPv4 plain, not as IPv6 (::ffff:a.b.c.d)
pub fn plain(a: SocketAddr) -> SocketAddr {
    match a.ip() {
        IpAddr::V6(v6) => v6.to_ipv4_mapped().map(|v4| SocketAddr::new(IpAddr::V4(v4), a.port())).unwrap_or(a),
        _ => a,
    }
}

// ---- The setting -----------------------------------------------------------------

/// The relay, as the shell gives it (`start`'s and `relay`'s `relay`): its
/// name as the administrator typed it (for HELLO_BACK and the log), the
/// addresses the security service looked up (the line never looks up a
/// name), and its Ed25519 key in full
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Setting {
    pub name: String,
    pub addresses: Vec<SocketAddr>,
    pub key: [u8; 32],
}

impl Setting {
    /// None for `{}`, null or anything without a key of 64 hex digits
    pub fn from_json(v: &serde_json::Value) -> Option<Setting> {
        let key = unhex32(v.get("key")?.as_str()?)?;
        let name: String = v["name"].as_str().unwrap_or("").chars().filter(|c| !c.is_control() && !c.is_whitespace()).take(253).collect();
        let mut addresses: Vec<SocketAddr> = Vec::new();
        for a in v["addresses"].as_array().map(|a| a.as_slice()).unwrap_or(&[]).iter().take(16) {
            if let Some(a) = a.as_str().and_then(|s| s.parse::<SocketAddr>().ok()).map(plain) {
                if a.port() != 0 && !addresses.contains(&a) {
                    addresses.push(a);
                }
            }
        }
        Some(Setting { name, addresses, key })
    }

    /// How apps reach it, as HELLO_BACK says it: the name given (never an
    /// address looked up) and the port, "host:port"
    pub fn reach(&self) -> String {
        let port = self.addresses.first().map(|a| a.port()).unwrap_or(DEFAULT_PORT);
        let name = if self.name.is_empty() { self.addresses.first().map(|a| a.ip().to_string()).unwrap_or_default() } else { self.name.clone() };
        if name.is_empty() {
            return String::new();
        }
        // (given with its port already: as it is)
        if let Some((h, p)) = name.rsplit_once(':') {
            if !h.contains(':') && p.parse::<u16>().is_ok() || name.parse::<SocketAddr>().is_ok() {
                return name;
            }
        }
        match name.parse::<Ipv6Addr>() {
            Ok(_) => format!("[{name}]:{port}"),
            Err(_) => format!("{name}:{port}"),
        }
    }
}

/// The link's state, for the shell (`relay` from the line)
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Report {
    /// linking, linked, refused, unreachable
    pub state: &'static str,
    /// for refused: not-allowed, key-changed, other-version, full
    pub why: String,
    /// udp or tcp: the way it's linked, or the one that was refused ("" otherwise)
    pub via: &'static str,
    /// the relay's address it's linked to or was refused at, "ip:port" ("" otherwise)
    pub address: String,
}

impl Report {
    fn new(state: &'static str) -> Self {
        Report { state, why: String::new(), via: "", address: String::new() }
    }
}

/// 1, 2, 4 … 60 s
pub fn backoff(fails: u32) -> Duration {
    Duration::from_secs((1u64 << fails.min(6)).min(60))
}

// ---- The Zirah's flows -----------------------------------------------------------

/// A flow the relay said (FLOW): where the app is, and how it reached the relay
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Known {
    pub from: SocketAddr,
    /// "relay" (UDP to the relay) or "relay-tcp" (TCP 443 to it): the door's `path`
    pub via: &'static str,
}

/// How the link's packets leave: its UDP socket, or its TCP connection
#[derive(Clone)]
enum Out {
    Udp(Arc<dyn AsyncUdpSocket>),
    Tcp(Arc<tcp::Client>),
}

struct Current {
    number: u32,
    mac: LinkMac,
    out: Out,
    relay: SocketAddr,
}

/// Packets of a flow not said yet (FLOW is on the link's stream, the packets
/// beside it: one may come first), handed over when it is
struct Held {
    since: Instant,
    packets: Vec<Vec<u8>>,
}

const HOLD_FOR: Duration = Duration::from_secs(3);
const MOST_HELD_FLOWS: usize = 64;
const MOST_HELD_PACKETS: usize = 8;
/// Flows said and not gone (a relay carries 64 for a Zirah; one that says more is ignored past this)
const MOST_KNOWN: usize = 1024;

#[derive(Default)]
struct Table {
    known: HashMap<SocketAddr, Known>,
    held: HashMap<SocketAddr, Held>,
}

/// The door's third way in: a socket for quinn whose packets are the relay's
/// flows, each at its own address (flow_address)
pub struct Flows {
    inbox: Mutex<mpsc::Receiver<(SocketAddr, Vec<u8>)>>,
    to_inbox: mpsc::Sender<(SocketAddr, Vec<u8>)>,
    now: RwLock<Option<Current>>,
    table: Mutex<Table>,
    gone_tx: mpsc::Sender<(u32, u32)>,
    gone_rx: tokio::sync::Mutex<mpsc::Receiver<(u32, u32)>>,
    links: AtomicU32,
    dropped: AtomicU64,
}

impl fmt::Debug for Flows {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str("relay::Flows")
    }
}

impl Flows {
    pub fn new() -> Arc<Self> {
        let (to_inbox, inbox) = mpsc::channel(1024);
        let (gone_tx, gone_rx) = mpsc::channel(256);
        Arc::new(Flows {
            inbox: Mutex::new(inbox),
            to_inbox,
            now: RwLock::new(None),
            table: Mutex::default(),
            gone_tx,
            gone_rx: tokio::sync::Mutex::new(gone_rx),
            links: AtomicU32::new(0),
            dropped: AtomicU64::new(0),
        })
    }

    fn next_link(&self) -> u32 {
        loop {
            let n = self.links.fetch_add(1, Ordering::Relaxed).wrapping_add(1);
            if n != 0 {
                return n;
            }
        }
    }

    fn current(&self) -> Option<u32> {
        self.now.read().unwrap().as_ref().map(|c| c.number)
    }

    /// A `0x02` packet from the relay on link `link`: with the relay's MAC,
    /// the app's packet and tag go to the door at the flow's address (once
    /// the flow is said)
    pub(crate) fn got(&self, link: u32, d: &[u8]) {
        let fine = d.len() >= 1 + 4 + 1 + knock::TAG + MAC_TO_ZIRAH && d[0] == RELAYED && {
            let now = self.now.read().unwrap();
            now.as_ref().filter(|c| c.number == link).is_some_and(|c| {
                let (rest, m) = d[5..].split_at(d.len() - 5 - MAC_TO_ZIRAH);
                let (p, t) = rest.split_at(rest.len() - knock::TAG);
                crate::keys::same(&mac_to_zirah(&c.mac, u32::from_be_bytes([d[1], d[2], d[3], d[4]]), p, t), m)
            })
        };
        if !fine {
            self.dropped.fetch_add(1, Ordering::Relaxed);
            return;
        }
        let flow = u32::from_be_bytes([d[1], d[2], d[3], d[4]]);
        let at = flow_address(link, flow);
        let p = d[5..d.len() - MAC_TO_ZIRAH].to_vec();
        let mut t = self.table.lock().unwrap();
        if t.known.contains_key(&at) {
            drop(t);
            self.deliver(at, p);
            return;
        }
        if !t.held.contains_key(&at) && t.held.len() >= MOST_HELD_FLOWS {
            t.held.retain(|_, h| h.since.elapsed() < HOLD_FOR);
            if t.held.len() >= MOST_HELD_FLOWS {
                self.dropped.fetch_add(1, Ordering::Relaxed);
                return;
            }
        }
        let h = t.held.entry(at).or_insert_with(|| Held { since: Instant::now(), packets: Vec::new() });
        if h.packets.len() < MOST_HELD_PACKETS && h.since.elapsed() < HOLD_FOR {
            h.packets.push(p);
        } else {
            self.dropped.fetch_add(1, Ordering::Relaxed);
        }
    }

    fn deliver(&self, at: SocketAddr, p: Vec<u8>) {
        if self.to_inbox.try_send((at, p)).is_err() {
            self.dropped.fetch_add(1, Ordering::Relaxed);
        }
    }

    /// FLOW: the relay carries a new flow; what came of it already goes on
    pub(crate) fn announce(&self, link: u32, flow: u32, from: SocketAddr, via: &'static str) {
        if self.current() != Some(link) {
            return;
        }
        let at = flow_address(link, flow);
        let held = {
            let mut t = self.table.lock().unwrap();
            if t.known.len() >= MOST_KNOWN && !t.known.contains_key(&at) {
                return;
            }
            t.known.insert(at, Known { from: plain(from), via });
            t.held.remove(&at)
        };
        if let Some(h) = held.filter(|h| h.since.elapsed() < HOLD_FOR) {
            for p in h.packets {
                self.deliver(at, p);
            }
        }
    }

    /// GONE from the relay: nothing more of that flow is taken
    pub(crate) fn forget(&self, link: u32, flow: u32) {
        let at = flow_address(link, flow);
        let mut t = self.table.lock().unwrap();
        t.known.remove(&at);
        t.held.remove(&at);
    }

    fn link_up(&self, c: Current) {
        *self.now.write().unwrap() = Some(c);
    }

    /// The link went: its flows with it (their QUIC connections time out)
    fn unlink(&self, link: u32) {
        {
            let mut now = self.now.write().unwrap();
            if now.as_ref().is_some_and(|c| c.number == link) {
                *now = None;
            }
        }
        let mut t = self.table.lock().unwrap();
        t.known.retain(|a, _| flow_of(a).is_none_or(|(l, _)| l != link));
        t.held.retain(|a, _| flow_of(a).is_none_or(|(l, _)| l != link));
    }

    /// The door is done with the connection at `at`: the relay is told (GONE)
    pub fn close(&self, at: &SocketAddr) {
        let Some((link, flow)) = flow_of(at) else { return };
        self.table.lock().unwrap().known.remove(at);
        if self.current() == Some(link) {
            let _ = self.gone_tx.try_send((link, flow));
        }
    }

    /// Where the app at `at` is, and its way to the relay (FLOW)
    pub fn info(&self, at: &SocketAddr) -> Option<Known> {
        self.table.lock().unwrap().known.get(at).cloned()
    }

    /// Flows said and not gone
    pub fn announced(&self) -> usize {
        self.table.lock().unwrap().known.len()
    }

    /// Whether a link is up now
    pub fn linked(&self) -> bool {
        self.current().is_some()
    }

    /// The relay's address the link is up to now
    fn linked_at(&self) -> Option<SocketAddr> {
        self.now.read().unwrap().as_ref().map(|c| c.relay)
    }

    pub fn dropped(&self) -> u64 {
        self.dropped.load(Ordering::Relaxed)
    }
}

impl AsyncUdpSocket for Flows {
    fn create_io_poller(self: Arc<Self>) -> Pin<Box<dyn UdpPoller>> {
        Box::pin(tcp::AlwaysWritable)
    }

    fn try_send(&self, t: &Transmit) -> io::Result<()> {
        let Some((link, flow)) = flow_of(&t.destination) else { return Ok(()) };
        let now = self.now.read().unwrap();
        // (an old link's flow: as a UDP packet to nobody)
        let Some(c) = now.as_ref().filter(|c| c.number == link) else { return Ok(()) };
        for d in tcp::datagrams(t) {
            let mut f = Vec::with_capacity(1 + 4 + d.len() + MAC);
            f.push(RELAYED);
            f.extend_from_slice(&flow.to_be_bytes());
            f.extend_from_slice(d);
            f.extend_from_slice(&mac(&c.mac, flow, d));
            let sent = match &c.out {
                Out::Udp(s) => s.try_send(&Transmit { destination: c.relay, ecn: None, contents: &f, segment_size: None, src_ip: None }).is_ok(),
                Out::Tcp(client) => client.send_frame(f),
            };
            if !sent {
                self.dropped.fetch_add(1, Ordering::Relaxed);
            }
        }
        Ok(())
    }

    fn poll_recv(&self, cx: &mut Context, bufs: &mut [IoSliceMut<'_>], meta: &mut [RecvMeta]) -> Poll<io::Result<usize>> {
        let mut inbox = self.inbox.lock().unwrap();
        let Some((from, p)) = std::task::ready!(inbox.poll_recv(cx)) else { return Poll::Pending };
        tcp::hand_over(bufs, meta, 0, from, &p);
        let mut n = 1;
        while n < bufs.len().min(meta.len()) {
            match inbox.try_recv() {
                Ok((from, p)) => {
                    tcp::hand_over(bufs, meta, n, from, &p);
                    n += 1;
                }
                Err(_) => break,
            }
        }
        Poll::Ready(Ok(n))
    }

    fn local_addr(&self) -> io::Result<SocketAddr> {
        Ok(SocketAddr::new(IpAddr::V6(Ipv6Addr::new(0x0100, 0, 0, 0, 0, 0, 0, 0)), 443))
    }

    fn may_fragment(&self) -> bool {
        false
    }
}

// ---- The Zirah's link ------------------------------------------------------------

/// The link's QUIC on its UDP socket, beside the relay's 0x02 packets: what
/// the reader (read_udp) sorted out as the link's
struct LinkUdp {
    base: Arc<dyn AsyncUdpSocket>,
    inbox: Mutex<mpsc::Receiver<Vec<u8>>>,
    relay: SocketAddr,
}

impl fmt::Debug for LinkUdp {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str("relay::LinkUdp")
    }
}

impl AsyncUdpSocket for LinkUdp {
    fn create_io_poller(self: Arc<Self>) -> Pin<Box<dyn UdpPoller>> {
        self.base.clone().create_io_poller()
    }

    fn try_send(&self, t: &Transmit) -> io::Result<()> {
        // (only to the relay: the link has no one else)
        if !tcp::same_host(t.destination, self.relay) {
            return Ok(());
        }
        self.base.try_send(t)
    }

    fn poll_recv(&self, cx: &mut Context, bufs: &mut [IoSliceMut<'_>], meta: &mut [RecvMeta]) -> Poll<io::Result<usize>> {
        let mut inbox = self.inbox.lock().unwrap();
        let Some(p) = std::task::ready!(inbox.poll_recv(cx)) else { return Poll::Pending };
        tcp::hand_over(bufs, meta, 0, self.relay, &p);
        let mut n = 1;
        while n < bufs.len().min(meta.len()) {
            match inbox.try_recv() {
                Ok(p) => {
                    tcp::hand_over(bufs, meta, n, self.relay, &p);
                    n += 1;
                }
                Err(_) => break,
            }
        }
        Poll::Ready(Ok(n))
    }

    fn local_addr(&self) -> io::Result<SocketAddr> {
        self.base.local_addr()
    }

    fn may_fragment(&self) -> bool {
        self.base.may_fragment()
    }
}

/// Datagrams on a UDP socket, as many at a time as it gives (each buffer
/// split by its stride, GRO): `each` gets the sender and one datagram
pub(crate) async fn each_datagram(base: &Arc<dyn AsyncUdpSocket>, mut each: impl FnMut(SocketAddr, &[u8])) {
    const BATCH: usize = 16;
    let size = 1500 * base.max_receive_segments().clamp(1, 64);
    let mut store: Vec<Vec<u8>> = (0..BATCH).map(|_| vec![0u8; size]).collect();
    let mut meta = vec![RecvMeta::default(); BATCH];
    loop {
        let got = std::future::poll_fn(|cx| {
            let mut bufs: Vec<IoSliceMut<'_>> = store.iter_mut().map(|b| IoSliceMut::new(b)).collect();
            base.poll_recv(cx, &mut bufs, &mut meta)
        })
        .await;
        let n = match got {
            Ok(n) => n,
            // (an ICMP error, a buffer gone: the next ones still come)
            Err(_) => {
                tokio::time::sleep(Duration::from_millis(5)).await;
                continue;
            }
        };
        for i in 0..n.min(BATCH) {
            let m = meta[i];
            let len = m.len.min(store[i].len());
            for d in store[i][..len].chunks(m.stride.max(1)) {
                each(m.addr, d);
            }
        }
    }
}

/// The link's UDP socket: from the relay only, its 0x02 packets to the
/// flows, its QUIC (0x40 or more) to the link's endpoint
async fn read_udp(base: Arc<dyn AsyncUdpSocket>, relay: SocketAddr, link: mpsc::Sender<Vec<u8>>, flows: Arc<Flows>, number: u32) {
    each_datagram(&base, |from, d| {
        if !tcp::same_host(from, relay) || d.is_empty() {
            return;
        }
        match d[0] {
            RELAYED => flows.got(number, d),
            x if x >= 0x40 => {
                let _ = link.try_send(d.to_vec());
            }
            _ => {}
        }
    })
    .await
}

/// A task that ends with its handle (a link given up halfway leaves nothing running)
struct Task(tokio::task::JoinHandle<()>);

impl Drop for Task {
    fn drop(&mut self) {
        self.0.abort();
    }
}

/// The link's flows go with it, however it ends (dropped halfway too)
struct Unlink(Arc<Flows>, u32);

impl Drop for Unlink {
    fn drop(&mut self) {
        self.0.unlink(self.1);
    }
}

enum Failed {
    /// Nothing that says why: the next way, or the next address
    NoAnswer,
    /// Another key than the relay's answered: said (key-changed), and the
    /// other ways still tried, as anyone between can answer with a key of its own
    KeyChanged,
    /// A clear answer from the relay itself, its key proved first (TLS 1.3's
    /// CertificateVerify): not-allowed, other-version, full
    Refused(String),
}

enum Outcome {
    /// It was up, and went (run's own)
    Dropped,
    /// It was up for this long, and went
    Went(Duration),
    Unreachable,
    Refused(String, &'static str, SocketAddr),
}

/// A link up at least this long that goes is tried again after 1 s; one that
/// went sooner waits longer each time, as one that never came up
const STAYED: Duration = Duration::from_secs(30);

/// A link done with its HELLO: up from here
struct Up {
    conn: quinn::Connection,
    endpoint: quinn::Endpoint,
    number: u32,
    mac: LinkMac,
    out: Out,
    address: SocketAddr,
    via: &'static str,
    send: quinn::SendStream,
    recv: quinn::RecvStream,
    _reader: Option<Task>,
    client: Option<Arc<tcp::Client>>,
}

/// UDP to the relay: no handshake within this, and it's TCP 443
const UDP_WITHIN: Duration = Duration::from_secs(3);
const TCP_WITHIN: Duration = Duration::from_secs(8);

/// What END and the relay's close say, as the line tells the shell
fn refused_word(why: &str) -> String {
    match why {
        "full" => "full",
        "other-version" => "other-version",
        // (forgotten: no longer on its list)
        _ => "not-allowed",
    }
    .to_string()
}

/// Why the relay closed the link, if it said: its own word, or TLS's alert
/// for a key it doesn't take (bad or unknown certificate, access denied).
/// Only once it proved its key (`proved`): a close before that can be
/// anyone's (an Initial's keys are no secret), so it says nothing.
fn closed_why(why: &quinn::ConnectionError, proved: bool) -> Option<String> {
    if !proved {
        return None;
    }
    match why {
        quinn::ConnectionError::ApplicationClosed(c) => match &c.reason[..] {
            b"full" | b"other-version" | b"forgotten" | b"not-allowed" => Some(refused_word(&String::from_utf8_lossy(&c.reason))),
            _ => None,
        },
        quinn::ConnectionError::ConnectionClosed(c)
            if matches!(u64::from(c.error_code), 0x100..=0x1ff) && matches!(u64::from(c.error_code) - 0x100, 42 | 46 | 48 | 49) =>
        {
            Some("not-allowed".into())
        }
        _ => None,
    }
}

/// The handshake, the relay's key pinned: the connection, and whether the
/// relay proved its key
async fn handshake(identity: &Identity, s: &Setting, endpoint: &quinn::Endpoint, to: SocketAddr, within: Duration) -> Result<(quinn::Connection, Arc<PinnedZirah>), Failed> {
    let pinned = PinnedZirah::new(Some(s.key));
    let config = seal::link_client_config(identity, pinned.clone()).map_err(|_| Failed::NoAnswer)?;
    let connecting = endpoint.connect_with(config, to, seal::LINK_SERVER_NAME).map_err(|_| Failed::NoAnswer)?;
    match tokio::time::timeout(within, connecting).await {
        Err(_) => Err(Failed::NoAnswer),
        Ok(Err(e)) => {
            let seen = *pinned.seen.lock().unwrap();
            if seen.is_some_and(|k| !crate::keys::same(&k, &s.key)) {
                Err(Failed::KeyChanged)
            } else {
                Err(closed_why(&e, pinned.proved()).map(Failed::Refused).unwrap_or(Failed::NoAnswer))
            }
        }
        Ok(Ok(c)) => Ok((c, pinned)),
    }
}

/// HELLO, and the relay's OK (or END)
async fn hello(conn: &quinn::Connection, pinned: &PinnedZirah) -> Result<(quinn::SendStream, quinn::RecvStream), Failed> {
    // (the handshake done, the relay proved its key: what it says is its own)
    let said = |conn: &quinn::Connection| conn.close_reason().and_then(|e| closed_why(&e, pinned.proved())).map(Failed::Refused).unwrap_or(Failed::NoAnswer);
    if !seal::link_settled(conn) {
        return Err(Failed::Refused("other-version".into()));
    }
    let (mut send, mut recv) = match tokio::time::timeout(Duration::from_secs(10), conn.open_bi()).await {
        Ok(Ok(s)) => s,
        _ => return Err(said(conn)),
    };
    if wire::write_json(&mut send, ctl::HELLO, &json!({"v": VERSION})).await.is_err() {
        return Err(said(conn));
    }
    match tokio::time::timeout(Duration::from_secs(10), wire::read(&mut recv, MAX_CONTROL)).await {
        Ok(Ok(Some((ctl::OK, _)))) => Ok((send, recv)),
        Ok(Ok(Some((ctl::END, b)))) => {
            let v: serde_json::Value = serde_json::from_slice(&b).unwrap_or_default();
            Err(Failed::Refused(refused_word(v["why"].as_str().unwrap_or(""))))
        }
        Ok(Ok(Some(_))) => Err(Failed::Refused("other-version".into())),
        Ok(_) => {
            // (the relay's close may come a moment after the stream's end)
            let _ = tokio::time::timeout(Duration::from_millis(500), conn.closed()).await;
            Err(said(conn))
        }
        Err(_) => Err(said(conn)),
    }
}

async fn udp_up(identity: &Identity, s: &Setting, to: SocketAddr, flows: &Arc<Flows>) -> Result<Up, Failed> {
    let bind: SocketAddr = if to.is_ipv4() { "0.0.0.0:0".parse().unwrap() } else { "[::]:0".parse().unwrap() };
    let socket = std::net::UdpSocket::bind(bind).map_err(|_| Failed::NoAnswer)?;
    let runtime: Arc<dyn quinn::Runtime> = Arc::new(quinn::TokioRuntime);
    let base = runtime.wrap_udp_socket(socket).map_err(|_| Failed::NoAnswer)?;
    let number = flows.next_link();
    let (tx, rx) = mpsc::channel(256);
    let reader = Task(tokio::spawn(read_udp(base.clone(), to, tx, flows.clone(), number)));
    let link = Arc::new(LinkUdp { base: base.clone(), inbox: Mutex::new(rx), relay: to });
    let knocked = knock::Knock::new(link, knock::Side::App(knock::link_key(&s.key)));
    let endpoint = quinn::Endpoint::new_with_abstract_socket(seal::link_endpoint_config(), None, knocked, runtime).map_err(|_| Failed::NoAnswer)?;
    let (conn, pinned) = handshake(identity, s, &endpoint, to, UDP_WITHIN).await?;
    let (send, recv) = hello(&conn, &pinned).await?;
    let mac = mac_key(&seal::link_exporter(&conn).map_err(|_| Failed::NoAnswer)?);
    Ok(Up { conn, endpoint, number, mac, out: Out::Udp(base), address: to, via: "udp", send, recv, _reader: Some(reader), client: None })
}

async fn tcp_up(identity: &Identity, s: &Setting, ip: IpAddr, flows: &Arc<Flows>) -> Result<Up, Failed> {
    let to = SocketAddr::new(ip, tcp::web_port());
    let number = flows.next_link();
    let f = flows.clone();
    let tap: tcp::Tap = Arc::new(move |frame: &[u8]| {
        if frame.first() == Some(&RELAYED) {
            f.got(number, frame);
            true
        } else {
            false
        }
    });
    let client = tcp::Client::connect_tapped(to, Duration::from_secs(4), Some(tap)).await.map_err(|_| Failed::NoAnswer)?;
    let runtime: Arc<dyn quinn::Runtime> = Arc::new(quinn::TokioRuntime);
    let knocked = knock::Knock::new(client.clone(), knock::Side::App(knock::link_key(&s.key)));
    let endpoint = quinn::Endpoint::new_with_abstract_socket(seal::link_endpoint_config(), None, knocked, runtime).map_err(|_| Failed::NoAnswer)?;
    // A relay that didn't take the knock (another key than this one's) closes
    // the connection after 2 s without a word: no answer, then, not 8 s on
    let (conn, pinned) = {
        let hs = handshake(identity, s, &endpoint, to, TCP_WITHIN);
        tokio::pin!(hs);
        tokio::select! {
            r = &mut hs => r?,
            _ = ended(&client) => match tokio::time::timeout(Duration::from_millis(500), &mut hs).await {
                Ok(r) => r?,
                Err(_) => return Err(Failed::NoAnswer),
            },
        }
    };
    let (send, recv) = hello(&conn, &pinned).await?;
    let mac = mac_key(&seal::link_exporter(&conn).map_err(|_| Failed::NoAnswer)?);
    Ok(Up { conn, endpoint, number, mac, out: Out::Tcp(client.clone()), address: to, via: "tcp", send, recv, _reader: None, client: Some(client) })
}

async fn ended(c: &tcp::Client) {
    while !c.ended() {
        tokio::time::sleep(Duration::from_millis(100)).await;
    }
}

async fn write_keys(send: &mut quinn::SendStream, keys: &[[u8; 32]]) -> io::Result<()> {
    let list: Vec<String> = keys.iter().take(MOST_KEYS).map(|k| hex(k)).collect();
    wire::write_json(send, ctl::KEYS, &json!({"keys": list})).await
}

enum Event {
    Control(Option<(u8, Vec<u8>)>),
    Keys(bool),
    Gone(Option<(u32, u32)>),
    Closed,
    Tick,
}

/// One link, from its OK until it goes
async fn run(up: Up, keys: &mut watch::Receiver<Vec<[u8; 32]>>, flows: &Arc<Flows>, tell: &mut impl FnMut(Report)) -> Outcome {
    let Up { conn, endpoint, number, mac, out, address, via, mut send, mut recv, _reader, client } = up;
    let _unlink = Unlink(flows.clone(), number);
    // (however it ends, given up halfway too: closed, so the relay knows at once)
    struct Close(quinn::Connection, quinn::Endpoint);
    impl Drop for Close {
        fn drop(&mut self) {
            self.0.close(0u32.into(), b"bye");
            self.1.close(0u32.into(), b"bye");
        }
    }
    let _close = Close(conn.clone(), endpoint);
    let list = keys.borrow_and_update().clone();
    let mut linked = None;
    let outcome = if write_keys(&mut send, &list).await.is_err() {
        Outcome::Dropped
    } else {
        flows.link_up(Current { number, mac, out, relay: address });
        linked = Some(Instant::now());
        tell(Report { state: "linked", why: String::new(), via, address: address.to_string() });
        let (ctx, mut crx) = mpsc::channel(64);
        let _control = Task(tokio::spawn(async move {
            loop {
                let m = wire::read(&mut recv, MAX_CONTROL).await.ok().flatten();
                let end = m.is_none();
                if ctx.send(m).await.is_err() || end {
                    break;
                }
            }
        }));
        let mut gone = flows.gone_rx.lock().await;
        // (an older link's: its flows went with it)
        while gone.try_recv().is_ok() {}
        let mut tick = tokio::time::interval(Duration::from_secs(1));
        let outcome = loop {
            let ev = tokio::select! {
                m = crx.recv() => Event::Control(m.flatten()),
                k = keys.changed() => Event::Keys(k.is_ok()),
                g = gone.recv() => Event::Gone(g),
                _ = conn.closed() => Event::Closed,
                _ = tick.tick() => Event::Tick,
            };
            match ev {
                Event::Control(Some((ctl::FLOW, b))) => {
                    let v: serde_json::Value = serde_json::from_slice(&b).unwrap_or_default();
                    let flow = v["flow"].as_u64().and_then(|f| u32::try_from(f).ok());
                    let from = v["from"].as_str().and_then(|f| f.parse::<SocketAddr>().ok());
                    let way = match v["via"].as_str() {
                        Some("udp") => Some("relay"),
                        Some("tcp") => Some("relay-tcp"),
                        _ => None,
                    };
                    if let (Some(flow), Some(from), Some(way)) = (flow, from, way) {
                        flows.announce(number, flow, from, way);
                    }
                }
                Event::Control(Some((ctl::GONE, b))) => {
                    let v: serde_json::Value = serde_json::from_slice(&b).unwrap_or_default();
                    if let Some(flow) = v["flow"].as_u64().and_then(|f| u32::try_from(f).ok()) {
                        flows.forget(number, flow);
                    }
                }
                Event::Control(Some((ctl::END, b))) => {
                    let v: serde_json::Value = serde_json::from_slice(&b).unwrap_or_default();
                    break Outcome::Refused(refused_word(v["why"].as_str().unwrap_or("")), via, address);
                }
                Event::Control(Some(_)) => {}
                Event::Control(None) | Event::Closed => {
                    let _ = tokio::time::timeout(Duration::from_millis(300), conn.closed()).await;
                    // (linked: the relay proved its key in the handshake)
                    break match conn.close_reason().and_then(|e| closed_why(&e, true)) {
                        Some(why) => Outcome::Refused(why, via, address),
                        None => Outcome::Dropped,
                    };
                }
                Event::Keys(true) => {
                    let list = keys.borrow_and_update().clone();
                    if write_keys(&mut send, &list).await.is_err() {
                        break Outcome::Dropped;
                    }
                }
                // (the door is gone: so is this)
                Event::Keys(false) => break Outcome::Dropped,
                Event::Gone(Some((link, flow))) => {
                    if link == number && wire::write_json(&mut send, ctl::GONE, &json!({"flow": flow})).await.is_err() {
                        break Outcome::Dropped;
                    }
                }
                Event::Gone(None) => break Outcome::Dropped,
                Event::Tick => {
                    if client.as_ref().is_some_and(|c| c.ended()) {
                        break Outcome::Dropped;
                    }
                }
            }
        };
        outcome
    };
    match outcome {
        Outcome::Dropped => Outcome::Went(linked.map(|t| t.elapsed()).unwrap_or_default()),
        o => o,
    }
}

/// One try: UDP to each address (3 s each), then TCP 443 to each, until one
/// links; then the link, until it goes. Only the relay itself, its key
/// proved, ends the try with a refusal; another key answering is said
/// (key-changed) and the other ways are still tried, and it's the outcome if
/// none links.
async fn link_once(identity: &Identity, s: &Setting, keys: &mut watch::Receiver<Vec<[u8; 32]>>, flows: &Arc<Flows>, tell: &mut impl FnMut(Report)) -> Outcome {
    let mut changed: Option<(&'static str, SocketAddr)> = None;
    for &a in s.addresses.iter().take(4) {
        match udp_up(identity, s, a, flows).await {
            Ok(up) => return run(up, keys, flows, tell).await,
            Err(Failed::Refused(why)) => return Outcome::Refused(why, "udp", a),
            Err(Failed::KeyChanged) => {
                if changed.is_none() {
                    tell(Report { state: "refused", why: "key-changed".into(), via: "udp", address: a.to_string() });
                }
                changed.get_or_insert(("udp", a));
            }
            Err(Failed::NoAnswer) => {}
        }
    }
    let mut ips: Vec<IpAddr> = Vec::new();
    for a in s.addresses.iter().take(4) {
        if !ips.contains(&a.ip()) {
            ips.push(a.ip());
        }
    }
    for ip in ips {
        let at = SocketAddr::new(ip, tcp::web_port());
        match tcp_up(identity, s, ip, flows).await {
            Ok(up) => return run(up, keys, flows, tell).await,
            Err(Failed::Refused(why)) => return Outcome::Refused(why, "tcp", at),
            Err(Failed::KeyChanged) => {
                if changed.is_none() {
                    tell(Report { state: "refused", why: "key-changed".into(), via: "tcp", address: at.to_string() });
                }
                changed.get_or_insert(("tcp", at));
            }
            Err(Failed::NoAnswer) => {}
        }
    }
    match changed {
        Some((via, at)) => Outcome::Refused("key-changed".into(), via, at),
        None => Outcome::Unreachable,
    }
}

/// Whether a new setting leaves the link up at `at` as it is: the same relay
/// (name and key), and `at` still one of its addresses (over TCP, its IP)
fn keeps_link(old: &Setting, new: Option<&Setting>, at: Option<SocketAddr>) -> bool {
    let (Some(new), Some(at)) = (new, at) else { return false };
    new.name == old.name
        && crate::keys::same(&new.key, &old.key)
        && new.addresses.iter().take(4).any(|a| *a == at || (at.port() == tcp::web_port() && a.ip() == at.ip()))
}

/// The same relay at the same addresses, whatever their order
pub fn same_setting(a: Option<&Setting>, b: Option<&Setting>) -> bool {
    match (a, b) {
        (None, None) => true,
        (Some(a), Some(b)) => {
            let mut x = a.addresses.clone();
            let mut y = b.addresses.clone();
            x.sort();
            y.sort();
            a.name == b.name && a.key == b.key && x == y
        }
        _ => false,
    }
}

/// The Zirah's link to its relay, kept up for as long as the door runs: tried
/// again after 1, 2, 4 … 60 s when it drops or gets nowhere, and at once
/// when the setting changes (new addresses: the network changed). `keys`:
/// the relay knock keys, sent as KEYS each time they change. Each state is
/// said once, as it changes.
pub async fn keep_up(
    identity: Arc<Identity>,
    mut setting: watch::Receiver<Option<Setting>>,
    mut keys: watch::Receiver<Vec<[u8; 32]>>,
    flows: Arc<Flows>,
    reports: mpsc::Sender<Report>,
) {
    let mut said: Option<Report> = None;
    let mut tell = move |r: Report| {
        if said.as_ref() != Some(&r) {
            said = Some(r.clone());
            let _ = reports.try_send(r);
        }
    };
    let mut fails = 0u32;
    loop {
        let now = setting.borrow_and_update().clone();
        let Some(s) = now else {
            if setting.changed().await.is_err() {
                return;
            }
            fails = 0;
            continue;
        };
        if fails == 0 {
            tell(Report::new("linking"));
        }
        let outcome = {
            let once = link_once(&identity, &s, &mut keys, &flows, &mut tell);
            tokio::pin!(once);
            loop {
                tokio::select! {
                    o = &mut once => break Some(o),
                    c = setting.changed() => {
                        if c.is_err() {
                            return;
                        }
                        // (the same relay, its addresses looked up again: a link up to
                        // one that's still among them stays, and its flows with it)
                        if keeps_link(&s, setting.borrow().as_ref(), flows.linked_at()) {
                            continue;
                        }
                        break None;
                    }
                }
            }
        };
        match outcome {
            None => {
                fails = 0;
                continue;
            }
            Some(Outcome::Dropped) | Some(Outcome::Went(_)) => {
                if !matches!(outcome, Some(Outcome::Went(t)) if t < STAYED) {
                    fails = 0;
                }
                tell(Report::new("linking"));
            }
            Some(Outcome::Unreachable) => tell(Report::new("unreachable")),
            Some(Outcome::Refused(why, via, address)) => tell(Report { state: "refused", why, via, address: address.to_string() }),
        }
        let wait = backoff(fails);
        fails = fails.saturating_add(1);
        tokio::select! {
            _ = tokio::time::sleep(wait) => {}
            c = setting.changed() => {
                if c.is_err() {
                    return;
                }
                fails = 0;
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn refusals_only_once_the_relay_proved_its_key() {
        let app = |r: &[u8]| quinn::ConnectionError::ApplicationClosed(quinn::ApplicationClose { error_code: quinn::VarInt::from_u32(0), reason: r.to_vec().into() });
        let tls = |alert: u8| {
            quinn::ConnectionError::ConnectionClosed(quinn::ConnectionClose { error_code: quinn::TransportErrorCode::crypto(alert), frame_type: None, reason: Vec::new().into() })
        };
        // Its key proved: its own words, and TLS's for a key it doesn't take
        assert_eq!(closed_why(&app(b"full"), true).as_deref(), Some("full"));
        assert_eq!(closed_why(&app(b"other-version"), true).as_deref(), Some("other-version"));
        assert_eq!(closed_why(&app(b"forgotten"), true).as_deref(), Some("not-allowed"));
        for alert in [42, 46, 48, 49] {
            assert_eq!(closed_why(&tls(alert), true).as_deref(), Some("not-allowed"));
        }
        assert_eq!(closed_why(&tls(40), true), None);
        assert_eq!(closed_why(&app(b"bye"), true), None);
        assert_eq!(closed_why(&quinn::ConnectionError::TimedOut, true), None);
        // Before that, a close can be anyone's (an Initial's keys are no
        // secret): it says nothing, and the other ways are tried
        for e in [app(b"full"), app(b"not-allowed"), app(b"forgotten"), tls(42), tls(48), tls(49)] {
            assert_eq!(closed_why(&e, false), None);
        }
    }

    #[test]
    fn the_wire() {
        let k = [7u8; 32];
        // A Zirah's id on the list is key_id's digest, as bytes
        assert_eq!(hex(&zirah_id(&k)), crate::keys::key_id(&k));
        // An app's packets name the relay knock key, never the Zirah's key
        let relay_key = knock::relay_key_bytes(&k);
        let p = app_prefix(&k, &relay_key);
        assert_eq!(p.len(), 1 + ID);
        assert_eq!(p[0], FROM_APP);
        assert_eq!(&p[1..], &key_id(&k, &relay_key));
        assert_ne!(&p[1..], &zirah_id(&k));
        assert_ne!(key_id(&k, &relay_key), key_id(&k, &knock::relay_key_bytes(&[8u8; 32])));
        let digest = ring::digest::digest(&ring::digest::SHA256, &[&b"zirah-relay id v2"[..], &k, &relay_key].concat());
        assert_eq!(&key_id(&k, &relay_key)[..], &digest.as_ref()[..ID]);
        // Bound to the Zirah: the same key said by another has an id of its own
        assert_ne!(key_id(&k, &relay_key), key_id(&[8u8; 32], &relay_key));
        // At IPv6's least MTU: an app's 1200-byte first packet goes as 1225 and
        // on to the Zirah as 1229; the Zirah's come back as 1221: all within 1232
        assert_eq!(p.len() + 1200 + knock::TAG, 1225);
        assert_eq!(1 + 4 + 1200 + knock::TAG + MAC_TO_ZIRAH, 1229);
        assert_eq!(1 + 4 + 1200 + MAC, 1221);
        // Each way's MAC is over the flow and the packet (and the tag), under a key of its own
        let exporter = [3u8; 32];
        let key = mac_key(&exporter);
        let m = mac(&key, 5, b"packet");
        assert_ne!(m, mac(&key, 6, b"packet"));
        assert_ne!(m, mac(&key, 5, b"packeu"));
        assert_ne!(m, mac(&mac_key(&[4u8; 32]), 5, b"packet"));
        let k0 = hmac::Key::new(hmac::HMAC_SHA256, &exporter);
        let from = hmac::Key::new(hmac::HMAC_SHA256, hmac::sign(&k0, b"zirah-relay from zirah").as_ref());
        let to = hmac::Key::new(hmac::HMAC_SHA256, hmac::sign(&k0, b"zirah-relay to zirah").as_ref());
        assert_eq!(&m[..], &hmac::sign(&from, &[&5u32.to_be_bytes()[..], b"packet"].concat()).as_ref()[..MAC]);
        let r = mac_to_zirah(&key, 5, b"packet", b"tag");
        assert_eq!(&r[..], &hmac::sign(&to, &[&5u32.to_be_bytes()[..], b"packet", b"tag"].concat()).as_ref()[..MAC_TO_ZIRAH]);
        assert_ne!(&r[..], &m[..MAC_TO_ZIRAH], "each way its own key");
        assert_ne!(r, mac_to_zirah(&key, 5, b"packet", b"tah"));
    }

    #[test]
    fn a_new_lookup_of_the_same_relay_keeps_its_link() {
        let s = Setting::from_json(&json!({"name": "relay.example.com", "addresses": ["203.0.113.5:443", "[2001:db8::5]:443"], "key": hex(&[9u8; 32])})).unwrap();
        let mut swapped = s.clone();
        swapped.addresses.reverse();
        assert!(same_setting(Some(&s), Some(&swapped)), "the same addresses in another order");
        assert!(!same_setting(Some(&s), None));
        assert!(same_setting(None, None));
        let mut other = s.clone();
        other.addresses.push("198.51.100.7:443".parse().unwrap());
        assert!(!same_setting(Some(&s), Some(&other)));
        // Linked to one still there (UDP, or TCP 443 to its IP): the link stays
        let mut fewer = s.clone();
        fewer.addresses = vec!["[2001:db8::5]:443".parse().unwrap(), "198.51.100.7:443".parse().unwrap()];
        assert!(keeps_link(&s, Some(&fewer), Some("[2001:db8::5]:443".parse().unwrap())));
        assert!(!keeps_link(&s, Some(&fewer), Some("203.0.113.5:443".parse().unwrap())), "its address is gone");
        let mut port = s.clone();
        port.addresses = vec!["203.0.113.5:4741".parse().unwrap()];
        assert!(keeps_link(&port, Some(&port.clone()), Some(SocketAddr::new("203.0.113.5".parse().unwrap(), tcp::web_port()))));
        assert!(!keeps_link(&s, Some(&fewer), None), "not linked: tried again at once");
        let mut renamed = fewer.clone();
        renamed.key = [8u8; 32];
        assert!(!keeps_link(&s, Some(&renamed), Some("[2001:db8::5]:443".parse().unwrap())), "another relay");
    }

    #[test]
    fn flow_addresses() {
        for (l, f) in [(1u32, 1u32), (0xdead_beef, 0x1234_5678), (u32::MAX, u32::MAX), (7, 0)] {
            let a = flow_address(l, f);
            assert_eq!(flow_of(&a), Some((l, f)));
            assert!(a.to_string().starts_with("[100::"));
        }
        assert_ne!(flow_address(1, 2), flow_address(2, 2), "a new link's flows never at an old one's address");
        assert_eq!(flow_of(&"[100::1]:444".parse().unwrap()), None);
        assert_eq!(flow_of(&"[2001:db8::1]:443".parse().unwrap()), None);
        assert_eq!(flow_of(&"192.0.2.1:443".parse().unwrap()), None);
    }

    #[test]
    fn settings_from_the_shell() {
        let key = hex(&[9u8; 32]);
        let s = Setting::from_json(&json!({"name": "relay.example.com", "addresses": ["203.0.113.5:443", "[2001:db8::5]:443", "nonsense", "[::ffff:198.51.100.1]:4741"], "key": key})).unwrap();
        assert_eq!(s.addresses, vec!["203.0.113.5:443".parse().unwrap(), "[2001:db8::5]:443".parse().unwrap(), "198.51.100.1:4741".parse().unwrap()]);
        assert_eq!(s.key, [9u8; 32]);
        assert_eq!(s.reach(), "relay.example.com:443");
        assert!(Setting::from_json(&json!({})).is_none());
        assert!(Setting::from_json(&serde_json::Value::Null).is_none());
        assert!(Setting::from_json(&json!({"name": "x", "key": "abcd"})).is_none(), "the key in full, never a short print");
        // The name as given; its port from the addresses, else 443
        let mut t = s.clone();
        t.addresses = vec!["203.0.113.5:4741".parse().unwrap()];
        assert_eq!(t.reach(), "relay.example.com:4741");
        t.addresses.clear();
        assert_eq!(t.reach(), "relay.example.com:443");
        t.name = "2001:db8::5".into();
        assert_eq!(t.reach(), "[2001:db8::5]:443");
        t.name = "relay.example.com:8443".into();
        assert_eq!(t.reach(), "relay.example.com:8443");
    }

    #[test]
    fn tried_again_after_1_2_4_to_60_seconds() {
        let secs: Vec<u64> = (0..9).map(|n| backoff(n).as_secs()).collect();
        assert_eq!(secs, vec![1, 2, 4, 8, 16, 32, 60, 60, 60]);
    }

    fn relayed_with(flow: u32, packet: &[u8], key: &hmac::Key, link: &LinkMac) -> Vec<u8> {
        let t = knock::tag(key, packet);
        let mut d = vec![RELAYED];
        d.extend_from_slice(&flow.to_be_bytes());
        d.extend_from_slice(packet);
        d.extend_from_slice(&t);
        d.extend_from_slice(&mac_to_zirah(link, flow, packet, &t));
        d
    }

    fn link_mac() -> LinkMac {
        mac_key(&[1u8; 32])
    }

    fn relayed(flow: u32, packet: &[u8], key: &hmac::Key) -> Vec<u8> {
        relayed_with(flow, packet, key, &link_mac())
    }

    async fn next(s: &dyn AsyncUdpSocket) -> Option<(SocketAddr, Vec<u8>)> {
        tokio::time::timeout(
            Duration::from_millis(300),
            std::future::poll_fn(|cx| {
                let mut b = [0u8; 2048];
                let mut bufs = [IoSliceMut::new(&mut b)];
                let mut meta = [RecvMeta::default()];
                s.poll_recv(cx, &mut bufs, &mut meta).map(|r| {
                    r.unwrap();
                    (meta[0].addr, bufs[0][..meta[0].len].to_vec())
                })
            }),
        )
        .await
        .ok()
    }

    #[tokio::test]
    async fn flows_wait_for_flow_and_take_relay_keys_only() {
        let zirah = [5u8; 32];
        let relay_key = knock::relay_key(&zirah);
        let direct = knock::paired_key(&zirah);
        let flows = Flows::new();
        let number = flows.next_link();
        // (a link whose packets go to the discard port: nobody)
        let sock = std::net::UdpSocket::bind("127.0.0.1:0").unwrap();
        let base = quinn::Runtime::wrap_udp_socket(&quinn::TokioRuntime, sock).unwrap();
        flows.link_up(Current { number, mac: link_mac(), out: Out::Udp(base), relay: "127.0.0.1:9".parse().unwrap() });
        let keys = Arc::new(RwLock::new(knock::Keys::new(vec![(relay_key.clone(), knock::Which::Public)])));
        let door = knock::Knock::guarded(flows.clone(), keys, knock::Replays::new());
        let mut initial = vec![0xc0, 0, 0, 0, 1];
        initial.extend_from_slice(&[4u8; 60]);
        // Before FLOW: held, not handed over
        flows.got(number, &relayed(7, &initial, &relay_key));
        assert!(next(&*door).await.is_none());
        // FLOW: what was held goes on, at the flow's own address, untagged
        flows.announce(number, 7, "198.51.100.9:5000".parse().unwrap(), "relay");
        let (at, p) = next(&*door).await.expect("handed over");
        assert_eq!(at, flow_address(number, 7));
        assert_eq!(p, initial);
        assert_eq!(flows.info(&at), Some(Known { from: "198.51.100.9:5000".parse().unwrap(), via: "relay" }));
        // A packet tagged with the direct key never through the relay
        let mut other = initial.clone();
        other[6] = 9;
        flows.got(number, &relayed(7, &other, &direct));
        assert!(next(&*door).await.is_none(), "a direct key's tag: dropped");
        flows.got(number, &relayed(7, &other, &relay_key));
        assert_eq!(next(&*door).await.unwrap().1, other);
        // The same first packet again: the replay record drops it
        flows.got(number, &relayed(7, &other, &relay_key));
        assert!(next(&*door).await.is_none());
        // An old link's packets: nothing
        flows.got(number + 1, &relayed(7, b"\x41 later", &relay_key));
        assert!(next(&*door).await.is_none());
        // Without the relay's MAC (anyone writing the relay's address on a
        // packet), or with another link's: nothing, held or handed over
        let short = b"\x41 short header".to_vec();
        let mut forged = relayed(7, &short, &relay_key);
        let n = forged.len();
        forged[n - 1] ^= 1;
        flows.got(number, &forged);
        flows.got(number, &relayed_with(7, &short, &relay_key, &mac_key(&[2u8; 32])));
        let mut bare = vec![RELAYED];
        bare.extend_from_slice(&7u32.to_be_bytes());
        bare.extend_from_slice(&short);
        bare.extend_from_slice(&knock::tag(&relay_key, &short));
        flows.got(number, &bare);
        assert!(next(&*door).await.is_none(), "no relay's MAC: dropped");
        flows.got(number, &relayed(9, &initial, &relay_key));
        flows.got(number, &relayed_with(10, &initial, &relay_key, &mac_key(&[2u8; 32])));
        assert_eq!(flows.table.lock().unwrap().held.len(), 1, "only the right MAC's is held");
        flows.got(number, &relayed(7, &short, &relay_key));
        assert_eq!(next(&*door).await.unwrap().1, short);
        // GONE: nothing more of it
        flows.forget(number, 7);
        flows.got(number, &relayed(7, b"\x41 after gone", &relay_key));
        assert!(next(&*door).await.is_none());
        assert_eq!(flows.announced(), 0);
        // Too short to be one: dropped
        flows.got(number, &[RELAYED, 0, 0, 0, 7]);
        // The link going takes its flows
        flows.announce(number, 8, "198.51.100.9:5001".parse().unwrap(), "relay-tcp");
        assert_eq!(flows.announced(), 1);
        flows.unlink(number);
        assert_eq!(flows.announced(), 0);
        assert!(!flows.linked());
    }

    #[tokio::test]
    async fn packets_out_carry_the_flow_and_the_mac() {
        let flows = Flows::new();
        let number = flows.next_link();
        let relay = tokio::net::UdpSocket::bind("127.0.0.1:0").await.unwrap();
        let sock = std::net::UdpSocket::bind("127.0.0.1:0").unwrap();
        let base = quinn::Runtime::wrap_udp_socket(&quinn::TokioRuntime, sock).unwrap();
        // (as quinn does: a new socket sends once the system said it may)
        let mut writable = base.clone().create_io_poller();
        std::future::poll_fn(|cx| writable.as_mut().poll_writable(cx)).await.unwrap();
        let key = mac_key(&[2u8; 32]);
        flows.link_up(Current { number, mac: key.clone(), out: Out::Udp(base), relay: relay.local_addr().unwrap() });
        let t = Transmit { destination: flow_address(number, 3), ecn: None, contents: b"\x41 to the app", segment_size: None, src_ip: None };
        flows.try_send(&t).unwrap();
        let mut b = [0u8; 2048];
        let (n, _) = tokio::time::timeout(Duration::from_secs(1), relay.recv_from(&mut b)).await.unwrap().unwrap();
        let d = &b[..n];
        assert_eq!(d[0], RELAYED);
        assert_eq!(&d[1..5], &3u32.to_be_bytes());
        assert_eq!(&d[5..n - MAC], b"\x41 to the app");
        assert_eq!(&d[n - MAC..], &mac(&key, 3, b"\x41 to the app"));
        // To an old link's flow: nothing goes
        let t = Transmit { destination: flow_address(number + 1, 3), ecn: None, contents: b"\x41 old", segment_size: None, src_ip: None };
        flows.try_send(&t).unwrap();
        assert!(tokio::time::timeout(Duration::from_millis(200), relay.recv_from(&mut b)).await.is_err());
        // Closed by the door: the relay is told, once, on this link
        flows.announce(number, 3, "192.0.2.1:1".parse().unwrap(), "relay");
        flows.close(&flow_address(number, 3));
        assert_eq!(flows.gone_rx.lock().await.try_recv().ok(), Some((number, 3)));
        assert!(flows.info(&flow_address(number, 3)).is_none());
    }
}
