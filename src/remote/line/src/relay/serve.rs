//! The relay itself (`zirah-relay`, CONTRACT.md "Through a relay"): one UDP
//! port and TCP 443, told apart by each packet's first byte (on TCP, by a
//! connection's first frame):
//!
//!   0x01      an app's packet: its relay knock key's id, the QUIC packet, its knock tag
//!   0x02      a Zirah's packet for one of its flows, with the link's MAC
//!   0x40…     a Zirah's link (QUIC, never greased), with the link's knock tag
//!
//! Nothing untagged gets an answer, so to strangers the UDP port looks closed
//! and TCP 443 takes a connection and says nothing (closing it 2 s later,
//! whatever was sent). A link is taken only from a Zirah whose key is on the
//! list (`allow`; the list keeps their SHA-256, never the keys), with the
//! seal of the line itself, its address proved first (QUIC's Retry). A flow
//! is made only by a QUIC v1 Initial tagged with one of the Zirah's relay
//! keys (its KEYS: the packet names the key by its id, so one tag is
//! checked), never seen before (the relay's own replay record), within the
//! limits; each flow keeps the key it was made with. Over UDP it counts
//! toward the limits once its app proves its address (a packet to the
//! Zirah's connection id, which only reaches that address); till then it's
//! one of the Zirah's 16 unproven ones at most. Only packets with the
//! link's MAC go to apps, and the relay's to the Zirah carry its own. The
//! relay keeps no packets, and logs links coming and going and how many
//! flows they carried, never what's in them nor who the apps are.
use super::{ctl, each_datagram, key_id, mac, mac_key, mac_to_zirah, plain, sha256, zirah_id, LinkMac, FROM_APP, ID, MAC, MAC_TO_ZIRAH, MAX_CONTROL, MOST_KEYS, RELAYED, VERSION};
use crate::keys::{hex, unhex32, Identity};
use crate::knock;
use crate::seal;
use crate::tcp;
use crate::wire;
use quinn::udp::{RecvMeta, Transmit};
use quinn::{AsyncUdpSocket, UdpPoller};
use ring::hmac;
use serde_json::json;
use std::collections::{HashMap, HashSet, VecDeque};
use std::fmt;
use std::io::{self, IoSliceMut};
use std::net::{IpAddr, Ipv6Addr, SocketAddr};
use std::pin::Pin;
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::sync::{Arc, Mutex, RwLock};
use std::task::{Context, Poll};
use std::time::{Duration, Instant};
use tokio::io::AsyncReadExt;
use tokio::net::{TcpListener, TcpStream};
use tokio::sync::{mpsc, watch, Notify};

/// What the relay takes at most (relay.json): CONTRACT.md's numbers by default
#[derive(Clone, Debug, PartialEq)]
pub struct Limits {
    /// Zirahs linked at once
    pub links: usize,
    /// Flows one Zirah has at once (OK says it)
    pub flows_per_zirah: usize,
    /// Flows from one place (an IPv4 address, an IPv6 /64) at once …
    pub from_one_place: usize,
    /// … and new ones from it a minute
    pub new_a_minute: u32,
    /// Each flow, each way
    pub flow_kbps: u64,
    /// A flow with nothing either way for this long is forgotten (GONE)
    pub idle: Duration,
}

impl Default for Limits {
    fn default() -> Self {
        Limits { links: 1000, flows_per_zirah: 64, from_one_place: 8, new_a_minute: 10, flow_kbps: 60_000, idle: Duration::from_secs(30) }
    }
}

/// TCP connections that haven't knocked yet: from one place, and in all
const WAITING_FROM_ONE: usize = 4;
const MOST_WAITING: usize = 256;
/// Links knocked whose handshake isn't done: from one place (UDP and TCP
/// each), and over UDP in all
const HALFWAY_FROM_ONE: usize = 2;
const MOST_HALFWAY: usize = 64;
/// TCP connections in all, knocked or not (each a file: the unit lets it have 65536)
const MOST_TCP: usize = 16384;
/// A control message to a Zirah that can't go in this long: the link goes
const CTL_WITHIN: Duration = Duration::from_secs(10);
/// The first frame, by then (as tcp.rs)
const FIRST_WITHIN: Duration = Duration::from_secs(2);
/// A link's handshake over TCP, done by then
const SETTLED_WITHIN: Duration = Duration::from_secs(12);
/// A link's TCP connection with nothing for this long goes (QUIC speaks every 15 s on it)
const LINK_IDLE: Duration = Duration::from_secs(25);
/// Packets waiting on a connection: an app's (as tcp.rs), a link's (all its flows)
const APP_QUEUE: usize = 32;
const LINK_QUEUE: usize = 512;
/// UDP flows whose app's address isn't proven yet, a Zirah's at most (the
/// oldest goes for a new one), and how long one may take to be proven
const MOST_UNPROVEN: usize = 16;
const PROVE_WITHIN: Duration = Duration::from_secs(10);
/// Until then, what goes to its address at most: 3 times what came from it (QUIC's own limit)
const UNPROVEN_TIMES: usize = 3;
/// The Zirah's connection ids kept for a flow until it's proven, and the
/// shortest taken (quinn's are 8 bytes: nobody guesses one)
const MOST_CIDS: usize = 4;
const LEAST_CID: usize = 8;

/// To a link's control task
enum Ctl {
    Flow { flow: u32, from: SocketAddr, via: &'static str },
    Gone(u32),
    /// Its TCP connection ended, or it was let go (forgotten, or the Zirah linked again)
    Dropped,
}

#[derive(Clone)]
enum LinkWay {
    Udp(quinn::Connection),
    Tcp { number: u64, out: mpsc::Sender<Vec<u8>> },
}

/// A packet to send, once the lock is let go
enum Send {
    Udp(SocketAddr, Vec<u8>),
    Tcp(mpsc::Sender<Vec<u8>>, Vec<u8>),
}

impl LinkWay {
    fn send(&self, d: Vec<u8>) -> Send {
        match self {
            LinkWay::Udp(c) => Send::Udp(c.remote_address(), d),
            LinkWay::Tcp { out, .. } => Send::Tcp(out.clone(), d),
        }
    }
}

struct Link {
    number: u64,
    id: [u8; ID],
    mac: LinkMac,
    way: LinkWay,
    /// Its QUIC connection (the tests' links have none)
    conn: Option<quinn::Connection>,
    ctl: mpsc::Sender<Ctl>,
    /// Its relay knock keys (KEYS), those taken: none until they come, and no flows till then
    keys: Vec<[u8; 32]>,
    flows: HashSet<u32>,
    /// Those of them not proven yet, oldest first (none counts toward its flows)
    unproven: VecDeque<u32>,
    /// Flows it carried, for the log
    carried: u64,
    since: Instant,
}

enum AppWay {
    Udp(SocketAddr),
    Tcp { out: mpsc::Sender<Vec<u8>>, gone: Arc<Notify> },
}

/// Bytes a second at most, with a tenth of a second (64 KB at least) ahead
struct Bucket {
    bytes: f64,
    at: Instant,
}

impl Bucket {
    fn new(now: Instant) -> Self {
        Bucket { bytes: 64.0 * 1024.0, at: now }
    }

    fn take(&mut self, n: usize, rate: f64, now: Instant) -> bool {
        let burst = (rate * 0.1).max(64.0 * 1024.0);
        self.bytes = (self.bytes + rate * now.saturating_duration_since(self.at).as_secs_f64()).min(burst);
        self.at = now;
        if self.bytes >= n as f64 {
            self.bytes -= n as f64;
            true
        } else {
            false
        }
    }
}

/// A relay knock key, by its id (key_id): whose it is
struct KeyOf {
    zirah: [u8; 32],
    link: u64,
    key: [u8; 32],
    hkey: hmac::Key,
}

struct Flow {
    zirah: [u8; 32],
    link: u64,
    /// Its key's id, as its packets say it
    id: [u8; ID],
    /// The relay key it was made with: its later packets are checked with it alone
    key: [u8; 32],
    hkey: hmac::Key,
    app: AppWay,
    place: (bool, u128),
    last: Instant,
    up: Bucket,
    down: Bucket,
    /// Its app's address proved: over TCP from the start, over UDP once it
    /// sends a packet to a connection id the Zirah gave it there (proves).
    /// Until then it counts toward no limit, its packets don't keep it, and
    /// what goes back is 3 times what came at most
    proven: bool,
    /// The Zirah's own connection ids on it (its long headers' source ids), until proven
    cids: Vec<Vec<u8>>,
    /// Bytes of QUIC from the app and to it, until proven
    came: usize,
    went: usize,
}

/// One place's flows now, and its new ones a minute (a bucket of that many)
struct Place {
    flows: usize,
    tokens: f64,
    at: Instant,
}

impl Place {
    fn refill(&mut self, cap: u32, now: Instant) {
        let cap = cap as f64;
        self.tokens = (self.tokens + cap * now.saturating_duration_since(self.at).as_secs_f64() / 60.0).min(cap);
        self.at = now;
    }
}

/// Why a packet made no flow (the tests' only: nobody is told)
#[derive(Debug, PartialEq, Eq)]
enum NoFlow {
    /// No linked Zirah has a relay key of that id (none before its KEYS)
    NotLinked,
    Untagged,
    NotInitial,
    ZirahFull,
    PlaceFull,
    TooMany,
    Replayed,
    Busy,
}

/// How a Zirah's packet came: on UDP from that address, or on that TCP connection
#[derive(Clone, Copy)]
enum Over {
    Udp(SocketAddr),
    Tcp(u64),
}

/// What an app's packet on its flow came to
enum Taken {
    Send(Send),
    /// Over its speed, or its Zirah's link is gone: this one is dropped
    Dropped,
    /// Not its tag, an Initial again, or a flow that's gone: the end of a TCP one
    Wrong,
}

#[derive(Default)]
struct Inner {
    links: HashMap<[u8; 32], Link>,
    by_id: HashMap<[u8; ID], [u8; 32]>,
    /// The linked Zirahs' relay knock keys, by id
    by_key: HashMap<[u8; ID], KeyOf>,
    flows: HashMap<u32, Flow>,
    udp_flows: HashMap<(SocketAddr, [u8; ID]), u32>,
    places: HashMap<(bool, u128), Place>,
    next_flow: u32,
    next_link: u64,
}

impl Inner {
    /// May this packet make a flow for the app at `from`? (the knock first:
    /// strangers cost one look-up and one tag at most)
    #[allow(clippy::too_many_arguments)]
    fn admit(&mut self, limits: &Limits, id: &[u8; ID], p: &[u8], t: &[u8], from: SocketAddr, now: Instant, replays: &knock::Replays) -> Result<([u8; 32], [u8; 32], hmac::Key), NoFlow> {
        let k = self.by_key.get(id).ok_or(NoFlow::NotLinked)?;
        let link = self.links.get(&k.zirah).filter(|l| l.number == k.link).ok_or(NoFlow::NotLinked)?;
        if !crate::keys::same(&knock::tag(&k.hkey, p), t) {
            return Err(NoFlow::Untagged);
        }
        let found = (k.zirah, k.key, k.hkey.clone());
        if !knock::is_initial(p) {
            return Err(NoFlow::NotInitial);
        }
        // (proven flows only: one not proven yet counts once it is, and is
        // forgotten then if there's no room. A place isn't made here: anyone
        // can write any address on a packet)
        if link.flows.len() - link.unproven.len() >= limits.flows_per_zirah {
            return Err(NoFlow::ZirahFull);
        }
        if let Some(place) = self.places.get_mut(&tcp::place(from.ip())) {
            place.refill(limits.new_a_minute, now);
            if place.flows >= limits.from_one_place {
                return Err(NoFlow::PlaceFull);
            }
            if place.tokens < 1.0 {
                return Err(NoFlow::TooMany);
            }
        }
        if !replays.first(t) {
            return Err(NoFlow::Replayed);
        }
        Ok(found)
    }

    /// A new flow's number: random (and none in use), so a Zirah's say
    /// nothing of how many the relay carried for others, and none is guessed
    fn next_flow(&mut self) -> u32 {
        let rng = ring::rand::SystemRandom::new();
        loop {
            let mut b = [0u8; 4];
            let n = match ring::rand::SecureRandom::fill(&rng, &mut b) {
                Ok(()) => u32::from_be_bytes(b),
                // (the system's random numbers failing: one after another, as before)
                Err(_) => {
                    self.next_flow = self.next_flow.wrapping_add(1);
                    self.next_flow
                }
            };
            if n != 0 && !self.flows.contains_key(&n) {
                return n;
            }
        }
    }

    /// A new flow, said to the Zirah (FLOW) before its first packet (`first`
    /// bytes) goes. Over TCP it's proven (its address is) and counted at
    /// once; over UDP once its app proves its address (prove), and till then
    /// it's one of its Zirah's unproven ones, the oldest of which goes when
    /// there are too many.
    #[allow(clippy::too_many_arguments)]
    fn add(&mut self, (zirah, key, hkey): ([u8; 32], [u8; 32], hmac::Key), id: [u8; ID], app: AppWay, from: SocketAddr, via: &'static str, first: usize, limits: &Limits, now: Instant) -> Result<(u32, LinkWay, LinkMac), NoFlow> {
        let proven = !matches!(app, AppWay::Udp(_));
        let place = tcp::place(from.ip());
        if proven && !self.room_at(place, limits, now) {
            return Err(NoFlow::TooMany);
        }
        let flow = self.next_flow();
        let link = self.links.get_mut(&zirah).ok_or(NoFlow::NotLinked)?;
        link.ctl.try_send(Ctl::Flow { flow, from, via }).map_err(|_| NoFlow::Busy)?;
        link.flows.insert(flow);
        let mut evicted = None;
        if proven {
            link.carried += 1;
        } else {
            link.unproven.push_back(flow);
            if link.unproven.len() > MOST_UNPROVEN {
                evicted = link.unproven.pop_front();
            }
        }
        let (link_number, way, link_mac) = (link.number, link.way.clone(), link.mac.clone());
        if proven {
            self.count_at(place, limits, now);
        }
        if let AppWay::Udp(a) = &app {
            self.udp_flows.insert((*a, id), flow);
        }
        self.flows.insert(
            flow,
            Flow { zirah, link: link_number, id, key, hkey, app, place, last: now, up: Bucket::new(now), down: Bucket::new(now), proven, cids: Vec::new(), came: first, went: 0 },
        );
        if let Some(old) = evicted {
            self.forget(old, true);
        }
        Ok((flow, way, link_mac))
    }

    /// Whether a place may have one more flow now
    fn room_at(&mut self, place: (bool, u128), limits: &Limits, now: Instant) -> bool {
        let p = self.places.entry(place).or_insert(Place { flows: 0, tokens: limits.new_a_minute as f64, at: now });
        p.refill(limits.new_a_minute, now);
        p.flows < limits.from_one_place && p.tokens >= 1.0
    }

    fn count_at(&mut self, place: (bool, u128), limits: &Limits, now: Instant) {
        let p = self.places.entry(place).or_insert(Place { flows: 0, tokens: limits.new_a_minute as f64, at: now });
        p.flows += 1;
        p.tokens -= 1.0;
    }

    /// A UDP flow's app proved its address: from now on the flow counts
    /// (toward its place's limits and its Zirah's), and its packets keep it.
    /// false, and forgotten, when there's no room for it then.
    fn prove(&mut self, flow: u32, limits: &Limits, now: Instant) -> bool {
        let Some(f) = self.flows.get(&flow) else { return false };
        let (zirah, number, place) = (f.zirah, f.link, f.place);
        let zirah_full = self.links.get(&zirah).filter(|l| l.number == number).is_none_or(|l| l.flows.len() - l.unproven.len() >= limits.flows_per_zirah);
        if zirah_full || !self.room_at(place, limits, now) {
            self.forget(flow, true);
            return false;
        }
        self.count_at(place, limits, now);
        if let Some(l) = self.links.get_mut(&zirah) {
            l.unproven.retain(|u| *u != flow);
            l.carried += 1;
        }
        if let Some(f) = self.flows.get_mut(&flow) {
            f.proven = true;
            f.cids = Vec::new();
            f.last = now;
        }
        true
    }

    /// The app's next packet on its flow
    #[allow(clippy::too_many_arguments)]
    fn app_packet(&mut self, flow: u32, p: &[u8], t: &[u8], now: Instant, replays: &knock::Replays, rate: f64, limits: &Limits) -> Taken {
        let proving = {
            let Some(f) = self.flows.get(&flow) else { return Taken::Wrong };
            if !crate::keys::same(&knock::tag(&f.hkey, p), t) || (knock::is_initial(p) && !replays.first(t)) {
                return Taken::Wrong;
            }
            !f.proven && proves(&f.cids, p)
        };
        if proving && !self.prove(flow, limits, now) {
            return Taken::Dropped;
        }
        let Inner { flows, links, .. } = self;
        let Some(f) = flows.get_mut(&flow) else { return Taken::Dropped };
        let Some(link) = links.get(&f.zirah).filter(|l| l.number == f.link) else { return Taken::Dropped };
        if !f.up.take(1 + 4 + p.len() + t.len() + MAC_TO_ZIRAH, rate, now) {
            return Taken::Dropped;
        }
        // (one not proven: its packets go on, but don't keep it)
        if f.proven {
            f.last = now;
        } else {
            f.came = f.came.saturating_add(p.len());
        }
        Taken::Send(link.way.send(to_zirah(&link.mac, flow, p, t)))
    }

    /// A Zirah's packet for flow `d[1..5]`, if its MAC is right and it came
    /// the link's way: from the link's own address (UDP), or on its TCP
    /// connection. (It doesn't keep the flow from going idle: only the app's do.)
    fn zirah_packet(&mut self, d: &[u8], over: Over, now: Instant, rate: f64) -> Option<Send> {
        if d.len() < 1 + 4 + 1 + MAC {
            return None;
        }
        let flow = u32::from_be_bytes([d[1], d[2], d[3], d[4]]);
        let (p, m) = d[5..].split_at(d.len() - 5 - MAC);
        let Inner { flows, links, .. } = self;
        let f = flows.get_mut(&flow)?;
        let link = links.get(&f.zirah).filter(|l| l.number == f.link)?;
        let way_ok = match (&link.way, over) {
            (LinkWay::Udp(c), Over::Udp(from)) => tcp::same_host(c.remote_address(), from),
            (LinkWay::Tcp { number, .. }, Over::Tcp(n)) => *number == n,
            _ => false,
        };
        if !way_ok || !crate::keys::same(&mac(&link.mac, flow, p), m) {
            return None;
        }
        // Not proven yet: no more than 3 times what came from its address goes
        // there (it may not be the app's), and the Zirah's connection id is kept
        if !f.proven {
            if f.went.saturating_add(p.len()) > UNPROVEN_TIMES.saturating_mul(f.came) {
                return None;
            }
            if let Some(cid) = source_cid(p) {
                if f.cids.len() < MOST_CIDS && !f.cids.contains(&cid) {
                    f.cids.push(cid);
                }
            }
        }
        if !f.down.take(p.len(), rate, now) {
            return None;
        }
        if !f.proven {
            f.went += p.len();
        }
        Some(match &f.app {
            AppWay::Udp(a) => Send::Udp(*a, p.to_vec()),
            AppWay::Tcp { out, .. } => Send::Tcp(out.clone(), p.to_vec()),
        })
    }

    /// A flow forgotten: its Zirah told (GONE) if `tell`, a TCP one's connection closed
    fn forget(&mut self, flow: u32, tell: bool) {
        let Some(f) = self.flows.remove(&flow) else { return };
        match &f.app {
            AppWay::Udp(a) => {
                self.udp_flows.remove(&(*a, f.id));
            }
            AppWay::Tcp { gone, .. } => gone.notify_one(),
        }
        if f.proven {
            if let Some(p) = self.places.get_mut(&f.place) {
                p.flows = p.flows.saturating_sub(1);
            }
        }
        if let Some(l) = self.links.get_mut(&f.zirah).filter(|l| l.number == f.link) {
            l.flows.remove(&flow);
            if !f.proven {
                l.unproven.retain(|u| *u != flow);
            }
            if tell {
                let _ = l.ctl.try_send(Ctl::Gone(flow));
            }
        }
    }

    /// A link gone: it and its flows (nobody to tell)
    fn unlink(&mut self, zirah: &[u8; 32], number: u64) -> Option<Link> {
        if self.links.get(zirah).is_none_or(|l| l.number != number) {
            return None;
        }
        let link = self.links.remove(zirah)?;
        if self.by_id.get(&link.id) == Some(zirah) {
            self.by_id.remove(&link.id);
        }
        self.by_key.retain(|_, k| !(k.zirah == *zirah && k.link == number));
        for flow in link.flows.iter().copied().collect::<Vec<_>>() {
            self.forget(flow, false);
        }
        Some(link)
    }

    /// A Zirah's new KEYS, in place of the ones before: its flows made with a
    /// key no longer there are forgotten. Each key's id is worked out here
    /// from `zirah`, the key its link proved (key_id), so no Zirah can say
    /// one that names another's flows. An id another linked Zirah has
    /// already (two the same: 2^64 to one) isn't taken: the number of those
    fn set_keys(&mut self, zirah: &[u8; 32], number: u64, keys: Vec<[u8; 32]>) -> usize {
        if self.links.get(zirah).is_none_or(|l| l.number != number) {
            return 0;
        }
        self.by_key.retain(|_, k| !(k.zirah == *zirah && k.link == number));
        let mut taken = Vec::new();
        let mut clashes = 0;
        for key in keys {
            let id = key_id(zirah, &key);
            if self.by_key.contains_key(&id) {
                clashes += 1;
                continue;
            }
            self.by_key.insert(id, KeyOf { zirah: *zirah, link: number, key, hkey: knock::key_of(&key) });
            taken.push(key);
        }
        let Inner { links, flows, .. } = self;
        let Some(link) = links.get_mut(zirah) else { return clashes };
        let stale: Vec<u32> = link.flows.iter().copied().filter(|f| flows.get(f).is_some_and(|f| !taken.contains(&f.key))).collect();
        link.keys = taken;
        for f in stale {
            self.forget(f, true);
        }
        clashes
    }
}

/// A packet the relay carries to a Zirah: 0x02, the flow, the app's packet
/// and tag, the relay's MAC
fn to_zirah(link: &LinkMac, flow: u32, p: &[u8], t: &[u8]) -> Vec<u8> {
    let mut d = Vec::with_capacity(1 + 4 + p.len() + t.len() + MAC_TO_ZIRAH);
    d.push(RELAYED);
    d.extend_from_slice(&flow.to_be_bytes());
    d.extend_from_slice(p);
    d.extend_from_slice(t);
    d.extend_from_slice(&mac_to_zirah(link, flow, p, t));
    d
}

/// The Zirah's own connection id on a packet it sends: a QUIC v1 long
/// header's source id (Initial, Handshake, Retry), when it's one nobody guesses
fn source_cid(p: &[u8]) -> Option<Vec<u8>> {
    if p.len() < 7 || p[0] & 0x80 == 0 || p[1..5] != [0, 0, 0, 1] {
        return None;
    }
    let dcid = p[5] as usize;
    let n = *p.get(6 + dcid)? as usize;
    if !(LEAST_CID..=20).contains(&n) {
        return None;
    }
    p.get(7 + dcid..7 + dcid + n).map(|c| c.to_vec())
}

/// Whether an app's packet goes to one of the connection ids the Zirah gave
/// on its flow (`cids`): only what got the Zirah's packets at that address
/// knows them, so its address is proved. A long header's destination id, or
/// a short one's first bytes.
fn proves(cids: &[Vec<u8>], p: &[u8]) -> bool {
    match p.first() {
        Some(b) if b & 0x80 != 0 => {
            if p.len() < 6 || p[1..5] != [0, 0, 0, 1] {
                return false;
            }
            let n = p[5] as usize;
            p.get(6..6 + n).is_some_and(|d| cids.iter().any(|c| c.as_slice() == d))
        }
        Some(_) => cids.iter().any(|c| p.get(1..1 + c.len()) == Some(c.as_slice())),
        None => false,
    }
}

/// The keys in a KEYS message: 64 hex each, at most MOST_KEYS (more: the first that many)
fn keys_of(body: &[u8]) -> Option<Vec<[u8; 32]>> {
    let v: serde_json::Value = serde_json::from_slice(body).ok()?;
    let mut out: Vec<[u8; 32]> = Vec::new();
    for k in v["keys"].as_array()?.iter().take(MOST_KEYS) {
        if let Some(k) = k.as_str().and_then(unhex32) {
            if !out.contains(&k) {
                out.push(k);
            }
        }
    }
    Some(out)
}

// ---- The links' sockets, for quinn -------------------------------------------------

/// UDP links: their QUIC packets, knocked and untagged by the reader; sent
/// back on the relay's own socket
struct UdpLinks {
    base: Arc<dyn AsyncUdpSocket>,
    inbox: Mutex<mpsc::Receiver<(SocketAddr, Vec<u8>)>>,
}

impl fmt::Debug for UdpLinks {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str("relay::UdpLinks")
    }
}

fn hand_all(inbox: &mut mpsc::Receiver<(SocketAddr, Vec<u8>)>, cx: &mut Context, bufs: &mut [IoSliceMut<'_>], meta: &mut [RecvMeta]) -> Poll<io::Result<usize>> {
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

impl AsyncUdpSocket for UdpLinks {
    fn create_io_poller(self: Arc<Self>) -> Pin<Box<dyn UdpPoller>> {
        self.base.clone().create_io_poller()
    }

    fn try_send(&self, t: &Transmit) -> io::Result<()> {
        self.base.try_send(t)
    }

    fn poll_recv(&self, cx: &mut Context, bufs: &mut [IoSliceMut<'_>], meta: &mut [RecvMeta]) -> Poll<io::Result<usize>> {
        hand_all(&mut self.inbox.lock().unwrap(), cx, bufs, meta)
    }

    fn local_addr(&self) -> io::Result<SocketAddr> {
        self.base.local_addr()
    }

    fn may_fragment(&self) -> bool {
        self.base.may_fragment()
    }
}

struct TcpLink {
    number: u64,
    out: mpsc::Sender<Vec<u8>>,
    settled: Arc<AtomicBool>,
}

/// TCP links: each connection at an address of its own (its IP, a port given
/// here, as tcp.rs), never moved to another
struct TcpLinks {
    inbox: Mutex<mpsc::Receiver<(SocketAddr, Vec<u8>)>>,
    to_inbox: mpsc::Sender<(SocketAddr, Vec<u8>)>,
    outs: Mutex<HashMap<SocketAddr, TcpLink>>,
    local: SocketAddr,
}

impl fmt::Debug for TcpLinks {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str("relay::TcpLinks")
    }
}

impl TcpLinks {
    fn add(&self, real: SocketAddr, number: u64, out: mpsc::Sender<Vec<u8>>, settled: Arc<AtomicBool>) -> SocketAddr {
        let mut o = self.outs.lock().unwrap();
        let mut port = (number % 65535) as u16 + 1;
        while o.contains_key(&SocketAddr::new(real.ip(), port)) {
            port = port % 65535 + 1;
        }
        let at = SocketAddr::new(real.ip(), port);
        o.insert(at, TcpLink { number, out, settled });
        at
    }

    fn push(&self, at: SocketAddr, p: Vec<u8>) -> bool {
        self.to_inbox.try_send((at, p)).is_ok()
    }

    fn remove(&self, at: &SocketAddr, number: u64) {
        let mut o = self.outs.lock().unwrap();
        if o.get(at).is_some_and(|c| c.number == number) {
            o.remove(at);
        }
    }

    /// Its handshake is done: its connection's number and way out
    fn settled(&self, at: &SocketAddr) -> Option<(u64, mpsc::Sender<Vec<u8>>)> {
        let o = self.outs.lock().unwrap();
        let c = o.get(at)?;
        c.settled.store(true, Ordering::Relaxed);
        Some((c.number, c.out.clone()))
    }
}

impl AsyncUdpSocket for TcpLinks {
    fn create_io_poller(self: Arc<Self>) -> Pin<Box<dyn UdpPoller>> {
        Box::pin(tcp::AlwaysWritable)
    }

    fn try_send(&self, t: &Transmit) -> io::Result<()> {
        let out = self.outs.lock().unwrap().get(&t.destination).map(|c| c.out.clone());
        let Some(out) = out else { return Ok(()) };
        for d in tcp::datagrams(t) {
            let _ = out.try_send(d.to_vec());
        }
        Ok(())
    }

    fn poll_recv(&self, cx: &mut Context, bufs: &mut [IoSliceMut<'_>], meta: &mut [RecvMeta]) -> Poll<io::Result<usize>> {
        hand_all(&mut self.inbox.lock().unwrap(), cx, bufs, meta)
    }

    fn local_addr(&self) -> io::Result<SocketAddr> {
        Ok(self.local)
    }

    fn may_fragment(&self) -> bool {
        false
    }
}

// ---- The relay --------------------------------------------------------------------

/// A TCP connection, for the limits on those not in yet
struct Conn {
    number: u64,
    real: SocketAddr,
    /// Its first frame came and was taken
    knocked: bool,
    /// A link's: whether its handshake is done (halfway till then)
    link: Option<Arc<AtomicBool>>,
    gone: Arc<Notify>,
}

/// The TCP connections, and by place those not knocked yet (oldest first:
/// numbers only grow) and links' (for those halfway), so nothing taken or
/// let go under the lock looks at all of them
#[derive(Default)]
struct Conns {
    all: HashMap<u64, Conn>,
    waiting: HashMap<(bool, u128), VecDeque<u64>>,
    waiting_n: usize,
    links: HashMap<(bool, u128), Vec<u64>>,
}

impl Conns {
    fn len(&self) -> usize {
        self.all.len()
    }

    fn get(&self, n: &u64) -> Option<&Conn> {
        self.all.get(n)
    }

    /// One more, not knocked yet
    fn insert(&mut self, c: Conn) {
        let n = c.number;
        if let Some(old) = self.all.insert(n, Conn { knocked: false, link: None, ..c }) {
            self.unlist(&old);
        }
        self.waiting.entry(tcp::place(self.all[&n].real.ip())).or_default().push_back(n);
        self.waiting_n += 1;
    }

    /// Its first frame came and was taken (a link's: `link`, its handshake done or not)
    fn knocked(&mut self, n: u64, link: Option<Arc<AtomicBool>>) {
        let Some(c) = self.all.get(&n) else { return };
        if c.knocked {
            return;
        }
        let place = tcp::place(c.real.ip());
        self.unwait(place, n);
        let c = self.all.get_mut(&n).unwrap();
        c.knocked = true;
        if link.is_some() {
            c.link = link;
            self.links.entry(place).or_default().push(n);
        }
    }

    fn remove(&mut self, n: &u64) -> Option<Conn> {
        let c = self.all.remove(n)?;
        self.unlist(&c);
        Some(c)
    }

    fn drain(&mut self) -> Vec<Conn> {
        self.waiting.clear();
        self.waiting_n = 0;
        self.links.clear();
        self.all.drain().map(|(_, c)| c).collect()
    }

    fn unlist(&mut self, c: &Conn) {
        let place = tcp::place(c.real.ip());
        if !c.knocked {
            self.unwait(place, c.number);
        }
        if c.link.is_some() {
            if let Some(l) = self.links.get_mut(&place) {
                l.retain(|x| *x != c.number);
                if l.is_empty() {
                    self.links.remove(&place);
                }
            }
        }
    }

    fn unwait(&mut self, place: (bool, u128), n: u64) {
        if let Some(q) = self.waiting.get_mut(&place) {
            let before = q.len();
            q.retain(|x| *x != n);
            self.waiting_n -= before - q.len();
            if q.is_empty() {
                self.waiting.remove(&place);
            }
        }
    }

    /// Room for one more not knocked yet from `here`: when there are too
    /// many, the oldest of those from the place with most of them goes
    /// (here's own, when it's here that has too many). One that knocked
    /// never goes for it.
    fn make_room(&mut self, here: (bool, u128)) -> bool {
        let here_n = self.waiting.get(&here).map_or(0, |q| q.len());
        if here_n < WAITING_FROM_ONE && self.waiting_n < MOST_WAITING {
            return true;
        }
        // (the places looked at: those with one waiting, MOST_WAITING at most)
        let from = if here_n >= WAITING_FROM_ONE {
            Some(here)
        } else {
            self.waiting.iter().max_by_key(|(_, q)| (q.len(), std::cmp::Reverse(q.front().copied().unwrap_or(u64::MAX)))).map(|(p, _)| *p)
        };
        match from.and_then(|p| self.waiting.get(&p)).and_then(|q| q.front().copied()) {
            Some(n) => {
                if let Some(c) = self.remove(&n) {
                    c.gone.notify_one();
                }
                true
            }
            None => false,
        }
    }

    /// Links over TCP from `here` knocked but not done with their handshake
    fn halfway(&self, here: (bool, u128)) -> usize {
        self.links
            .get(&here)
            .map_or(0, |l| l.iter().filter(|n| self.all.get(n).and_then(|c| c.link.as_ref()).is_some_and(|s| !s.load(Ordering::Relaxed))).count())
    }
}

enum TcpKind {
    App { flow: u32, id: [u8; ID] },
    Link { at: SocketAddr, settled: Arc<AtomicBool> },
}

/// A UDP link's handshake under way, from that place (its room back when it's done)
struct Halfway(Arc<Relay>, (bool, u128));

impl Drop for Halfway {
    fn drop(&mut self) {
        let mut h = self.0.halfway.lock().unwrap();
        if let Some(n) = h.get_mut(&self.1) {
            *n = n.saturating_sub(1);
            if *n == 0 {
                h.remove(&self.1);
            }
        }
    }
}

/// A link over TCP: its connection goes when the link does
struct EndTcp(Arc<Relay>, u64);

impl Drop for EndTcp {
    fn drop(&mut self) {
        if let Some(c) = self.0.tcp.lock().unwrap().get(&self.1) {
            c.gone.notify_one();
        }
    }
}

pub struct Relay {
    inner: Mutex<Inner>,
    udp: Arc<dyn AsyncUdpSocket>,
    /// The Zirahs it takes (the SHA-256 of their Ed25519 keys): the links' TLS check
    zirahs: Arc<seal::PairedApps>,
    /// Their names, by the same
    names: RwLock<HashMap<[u8; 32], String>>,
    /// UDP links halfway through their handshake, by place
    halfway: Mutex<HashMap<(bool, u128), usize>>,
    limits: Limits,
    link_knock: hmac::Key,
    /// First packets taken: apps' and links'
    replays: Arc<knock::Replays>,
    link_replays: Arc<knock::Replays>,
    udp_links_tx: mpsc::Sender<(SocketAddr, Vec<u8>)>,
    tcp_links: Arc<TcpLinks>,
    tcp: Mutex<Conns>,
    endpoints: Mutex<Vec<quinn::Endpoint>>,
    dropped: AtomicU64,
    local_udp: SocketAddr,
    local_tcp: Option<SocketAddr>,
    stop: watch::Sender<bool>,
    log: bool,
}

impl fmt::Debug for Relay {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str("relay::Relay")
    }
}

impl Relay {
    /// The relay on `udp` and `tcp` (443), with its keys; nobody allowed
    /// until `allow`. `log`: links coming and going, on stderr.
    pub fn serve(identity: Identity, udp: std::net::UdpSocket, tcp: Option<std::net::TcpListener>, limits: Limits, log: bool) -> io::Result<Arc<Relay>> {
        {
            let s = socket2::SockRef::from(&udp);
            let _ = s.set_recv_buffer_size(4 << 20);
            let _ = s.set_send_buffer_size(4 << 20);
        }
        let runtime: Arc<dyn quinn::Runtime> = Arc::new(quinn::TokioRuntime);
        let base = runtime.wrap_udp_socket(udp)?;
        let local_udp = base.local_addr()?;
        let tcp = match tcp {
            Some(l) => {
                l.set_nonblocking(true)?;
                Some(TcpListener::from_std(l)?)
            }
            None => None,
        };
        let local_tcp = tcp.as_ref().and_then(|l| l.local_addr().ok());
        let (udp_links_tx, rx) = mpsc::channel(1024);
        let udp_links = Arc::new(UdpLinks { base: base.clone(), inbox: Mutex::new(rx) });
        let (to_inbox, rx) = mpsc::channel(1024);
        let tcp_links = Arc::new(TcpLinks {
            inbox: Mutex::new(rx),
            to_inbox,
            outs: Mutex::default(),
            local: local_tcp.unwrap_or(SocketAddr::new(IpAddr::V6(Ipv6Addr::UNSPECIFIED), 0)),
        });
        let zirahs = Arc::new(seal::PairedApps { hashed: true, ..Default::default() });
        let link_knock = knock::link_key(&identity.ed25519);
        let mut server = seal::link_server_config(&identity, zirahs.clone()).map_err(io::Error::other)?;
        // (a link never moves: a packet from another address isn't its, whatever
        // it says, and a Zirah whose NAT changed links again)
        server.migration(false);
        let on_udp = quinn::Endpoint::new_with_abstract_socket(seal::link_endpoint_config(), Some(server.clone()), udp_links.clone(), runtime.clone())?;
        let on_tcp = quinn::Endpoint::new_with_abstract_socket(seal::link_endpoint_config(), Some(server), tcp_links.clone(), runtime)?;
        let (stop, _) = watch::channel(false);
        let relay = Arc::new(Relay {
            inner: Mutex::default(),
            udp: base,
            zirahs,
            names: RwLock::default(),
            halfway: Mutex::default(),
            limits,
            link_knock,
            replays: knock::Replays::new(),
            link_replays: knock::Replays::new(),
            udp_links_tx,
            tcp_links,
            tcp: Mutex::default(),
            endpoints: Mutex::new(vec![on_udp.clone(), on_tcp.clone()]),
            dropped: AtomicU64::new(0),
            local_udp,
            local_tcp,
            stop,
            log,
        });
        for (endpoint, over_tcp) in [(on_udp, false), (on_tcp, true)] {
            let r = relay.clone();
            tokio::spawn(async move {
                while let Some(incoming) = endpoint.accept().await {
                    if over_tcp {
                        // (TCP proved the address; its halfway ones are counted by connection)
                        tokio::spawn(r.clone().link(incoming, true, None));
                        continue;
                    }
                    // Over UDP its address proved first (QUIC's Retry: nothing bigger
                    // than what came goes to an address that may not be its), then
                    // at most 2 handshakes under way from one place, 64 in all
                    // (no may_retry() in Debian's quinn 0.11.6: a Retry refused is ignored)
                    if !incoming.remote_address_validated() {
                        if let Err(e) = incoming.retry() {
                            e.into_incoming().ignore();
                        }
                        continue;
                    }
                    match r.clone().halfway_room(tcp::place(incoming.remote_address().ip())) {
                        Some(room) => {
                            tokio::spawn(r.clone().link(incoming, false, Some(room)));
                        }
                        None => incoming.ignore(),
                    }
                }
            });
        }
        {
            let r = relay.clone();
            let mut off = relay.stop.subscribe();
            tokio::spawn(async move {
                let base = r.udp.clone();
                tokio::select! {
                    _ = each_datagram(&base, |from, d| r.datagram(from, d)) => {}
                    _ = off.wait_for(|s| *s) => {}
                }
            });
        }
        if let Some(l) = tcp {
            tokio::spawn(relay.clone().accept_tcp(l));
        }
        tokio::spawn(relay.clone().sweep());
        Ok(relay)
    }

    fn halfway_room(self: Arc<Self>, place: (bool, u128)) -> Option<Halfway> {
        {
            let mut h = self.halfway.lock().unwrap();
            let all: usize = h.values().sum();
            let here = h.entry(place).or_insert(0);
            if *here >= HALFWAY_FROM_ONE || all >= MOST_HALFWAY {
                if *here == 0 {
                    h.remove(&place);
                }
                return None;
            }
            *here += 1;
        }
        Some(Halfway(self, place))
    }

    fn say(&self, what: String) {
        if self.log {
            eprintln!("zirah-relay: {what}");
        }
    }

    fn rate(&self) -> f64 {
        self.limits.flow_kbps as f64 * 1000.0 / 8.0
    }

    fn drop_one(&self) {
        self.dropped.fetch_add(1, Ordering::Relaxed);
    }

    fn go(&self, s: Send) {
        let sent = match s {
            Send::Udp(to, d) => self.udp.try_send(&Transmit { destination: to, ecn: None, contents: &d, segment_size: None, src_ip: None }).is_ok(),
            Send::Tcp(out, d) => out.try_send(d).is_ok(),
        };
        if !sent {
            self.drop_one();
        }
    }

    /// The Zirahs it takes (the SHA-256 of each one's key), with their names
    /// (the list's file changed). A linked one no longer there is let go at
    /// once, its link closed with the word `forgotten`, whatever its control
    /// stream is doing.
    pub fn allow(&self, list: &[([u8; 32], String)]) {
        let hashes: HashSet<[u8; 32]> = list.iter().map(|(h, _)| *h).collect();
        *self.zirahs.known.write().unwrap() = hashes.clone();
        let names_before = std::mem::replace(&mut *self.names.write().unwrap(), list.iter().cloned().collect());
        // (after the list: a link that registers meanwhile looks at the new one)
        let gone: Vec<([u8; 32], Link)> = {
            let mut g = self.inner.lock().unwrap();
            let out: Vec<([u8; 32], u64)> = g.links.iter().filter(|(k, _)| !hashes.contains(&sha256(&k[..]))).map(|(k, l)| (*k, l.number)).collect();
            out.into_iter().filter_map(|(k, n)| g.unlink(&k, n).map(|l| (k, l))).collect()
        };
        for (k, l) in gone {
            if let Some(c) = &l.conn {
                c.close(0u32.into(), b"forgotten");
            }
            let _ = l.ctl.try_send(Ctl::Dropped);
            let links = self.links();
            self.say(format!("link down: {}: no longer on the list, after {} s, {} flows carried; {links} linked", named(&names_before, &k), l.since.elapsed().as_secs(), l.carried));
        }
    }

    fn name_of(&self, key: &[u8; 32]) -> String {
        named(&self.names.read().unwrap(), key)
    }

    /// One datagram on the UDP port, by its first byte
    fn datagram(&self, from: SocketAddr, d: &[u8]) {
        match d.first() {
            Some(&FROM_APP) => self.app_udp(from, d),
            Some(&RELAYED) => {
                let s = self.inner.lock().unwrap().zirah_packet(d, Over::Udp(from), Instant::now(), self.rate());
                match s {
                    Some(s) => self.go(s),
                    None => self.drop_one(),
                }
            }
            Some(x) if *x >= 0x40 => self.link_udp(from, d),
            _ => self.drop_one(),
        }
    }

    fn app_udp(&self, from: SocketAddr, d: &[u8]) {
        if d.len() < 1 + ID + 1 + knock::TAG {
            return self.drop_one();
        }
        let mut id = [0u8; ID];
        id.copy_from_slice(&d[1..1 + ID]);
        let (p, t) = d[1 + ID..].split_at(d.len() - 1 - ID - knock::TAG);
        let now = Instant::now();
        let s = {
            let mut g = self.inner.lock().unwrap();
            match g.udp_flows.get(&(from, id)).copied() {
                Some(flow) => match g.app_packet(flow, p, t, now, &self.replays, self.rate(), &self.limits) {
                    Taken::Send(s) => Some(s),
                    _ => None,
                },
                None => self.new_flow(&mut g, id, p, t, from, AppWay::Udp(from), "udp", now).ok().map(|(_, s)| s),
            }
        };
        match s {
            Some(s) => self.go(s),
            None => self.drop_one(),
        }
    }

    /// A first packet that may make a flow; its way to the Zirah if it does
    #[allow(clippy::too_many_arguments)]
    fn new_flow(&self, g: &mut Inner, id: [u8; ID], p: &[u8], t: &[u8], from: SocketAddr, app: AppWay, via: &'static str, now: Instant) -> Result<(u32, Send), NoFlow> {
        let found = g.admit(&self.limits, &id, p, t, from, now, &self.replays)?;
        let (flow, way, link_mac) = g.add(found, id, app, plain(from), via, p.len(), &self.limits, now)?;
        Ok((flow, way.send(to_zirah(&link_mac, flow, p, t))))
    }

    /// A link's QUIC on UDP: tagged with the link's knock, a first packet once
    fn link_udp(&self, from: SocketAddr, d: &[u8]) {
        if !self.link_knocks(d) || self.udp_links_tx.try_send((from, d[..d.len() - knock::TAG].to_vec())).is_err() {
            self.drop_one();
        }
    }

    fn link_knocks(&self, d: &[u8]) -> bool {
        d.len() > knock::TAG && {
            let (p, t) = d.split_at(d.len() - knock::TAG);
            knock::tagged(std::slice::from_ref(&self.link_knock), p, t) && (!knock::is_initial(p) || self.link_replays.first(t))
        }
    }

    /// A Zirah's link, from its handshake until it goes. `room`: a UDP one's
    /// place among those halfway, given back once it's registered (or not)
    async fn link(self: Arc<Self>, incoming: quinn::Incoming, over_tcp: bool, room: Option<Halfway>) {
        let from = incoming.remote_address();
        let Ok(Ok(conn)) = tokio::time::timeout(Duration::from_secs(10), incoming).await else { return };
        let mut _tcp_end = None;
        let tcp_way = if over_tcp {
            match self.tcp_links.settled(&from) {
                Some((number, out)) => {
                    _tcp_end = Some(EndTcp(self.clone(), number));
                    Some(LinkWay::Tcp { number, out })
                }
                None => return conn.close(0u32.into(), b"gone"),
            }
        } else {
            None
        };
        let Some(key) = seal::peer_key(&conn).filter(|_| seal::link_settled(&conn)) else {
            return conn.close(0u32.into(), b"other-version");
        };
        let Ok(exporter) = seal::link_exporter(&conn) else { return };
        let Ok(Ok((mut send, mut recv))) = tokio::time::timeout(Duration::from_secs(10), conn.accept_bi()).await else {
            return conn.close(0u32.into(), b"");
        };
        let hello = match tokio::time::timeout(Duration::from_secs(10), wire::read(&mut recv, MAX_CONTROL)).await {
            Ok(Ok(Some((ctl::HELLO, b)))) => serde_json::from_slice::<serde_json::Value>(&b).unwrap_or_default(),
            _ => return conn.close(0u32.into(), b""),
        };
        if hello["v"].as_u64() != Some(VERSION) {
            return end(&conn, &mut send, "other-version").await;
        }
        let id = zirah_id(&key);
        let (ctl_tx, mut ctl_rx) = mpsc::channel::<Ctl>(1024);
        let way = tcp_way.unwrap_or(LinkWay::Udp(conn.clone()));
        let registered = {
            let mut g = self.inner.lock().unwrap();
            let now = Instant::now();
            if !self.zirahs.known.read().unwrap().contains(&sha256(&key)) {
                Err("forgotten")
            } else if !g.links.contains_key(&key) && g.links.len() >= self.limits.links {
                Err("full")
            } else if g.by_id.get(&id).is_some_and(|k| *k != key) {
                // (two Zirahs of one id: 2^64 to one, and never taken)
                Err("full")
            } else {
                // A Zirah linking again (its old link dead to it): the new one is
                // the one, the old one closed at once
                if let Some(old) = g.links.get(&key).map(|l| l.number) {
                    if let Some(l) = g.unlink(&key, old) {
                        if let Some(c) = &l.conn {
                            c.close(0u32.into(), b"forgotten");
                        }
                        let _ = l.ctl.try_send(Ctl::Dropped);
                    }
                }
                g.next_link += 1;
                let number = g.next_link;
                let link = Link {
                    number,
                    id,
                    mac: mac_key(&exporter),
                    way,
                    conn: Some(conn.clone()),
                    ctl: ctl_tx,
                    keys: Vec::new(),
                    flows: HashSet::new(),
                    unproven: VecDeque::new(),
                    carried: 0,
                    since: now,
                };
                g.links.insert(key, link);
                g.by_id.insert(id, key);
                Ok((number, g.links.len()))
            }
        };
        drop(room);
        let (number, links) = match registered {
            Ok(r) => r,
            Err(why) => return end(&conn, &mut send, why).await,
        };
        let name = self.name_of(&key);
        self.say(format!("link up: {name} over {}; {links} linked", if over_tcp { "TCP" } else { "UDP" }));
        let ok = say(&mut send, ctl::OK, json!({"flows": self.limits.flows_per_zirah})).await.is_ok();
        let (rtx, mut rrx) = mpsc::channel(64);
        let reader = tokio::spawn(async move {
            loop {
                let m = wire::read(&mut recv, MAX_CONTROL).await.ok().flatten();
                let end = m.is_none();
                if rtx.send(m).await.is_err() || end {
                    break;
                }
            }
        });
        let mut off = self.stop.subscribe();
        enum Ev {
            From(Option<(u8, Vec<u8>)>),
            To(Option<Ctl>),
            Closed,
            Off,
        }
        let mut why = "gone";
        while ok {
            let ev = tokio::select! {
                m = rrx.recv() => Ev::From(m.flatten()),
                c = ctl_rx.recv() => Ev::To(c),
                _ = conn.closed() => Ev::Closed,
                _ = off.wait_for(|s| *s) => Ev::Off,
            };
            let wrote = match ev {
                Ev::From(Some((ctl::GONE, b))) => {
                    let v: serde_json::Value = serde_json::from_slice(&b).unwrap_or_default();
                    if let Some(flow) = v["flow"].as_u64().and_then(|f| u32::try_from(f).ok()) {
                        let mut g = self.inner.lock().unwrap();
                        if g.flows.get(&flow).is_some_and(|f| f.zirah == key && f.link == number) {
                            g.forget(flow, false);
                        }
                    }
                    Ok(())
                }
                Ev::From(Some((ctl::KEYS, b))) => {
                    if let Some(keys) = keys_of(&b) {
                        let clashes = self.inner.lock().unwrap().set_keys(&key, number, keys);
                        if clashes > 0 {
                            self.say(format!("{name}: {clashes} of its relay keys have the id of another linked Zirah's; not taken"));
                        }
                    }
                    Ok(())
                }
                Ev::From(Some(_)) => Ok(()),
                Ev::From(None) | Ev::Closed | Ev::To(None) | Ev::To(Some(Ctl::Dropped)) => break,
                // (the relay stopping or restarting: no END, so its Zirahs link again)
                Ev::Off => {
                    why = "off";
                    break;
                }
                Ev::To(Some(Ctl::Flow { flow, from, via })) => say(&mut send, ctl::FLOW, json!({"flow": flow, "from": from.to_string(), "via": via})).await,
                Ev::To(Some(Ctl::Gone(flow))) => say(&mut send, ctl::GONE, json!({"flow": flow})).await,
            };
            if wrote.is_err() {
                break;
            }
        }
        reader.abort();
        let gone = self.inner.lock().unwrap().unlink(&key, number);
        conn.close(0u32.into(), why.as_bytes());
        if let Some(l) = gone {
            let links = self.inner.lock().unwrap().links.len();
            self.say(format!("link down: {name} after {} s, {} flows carried; {links} linked", l.since.elapsed().as_secs(), l.carried));
        }
    }

    /// Flows with nothing either way for the idle time are forgotten (GONE)
    async fn sweep(self: Arc<Self>) {
        let every = (self.limits.idle / 4).clamp(Duration::from_millis(100), Duration::from_secs(1));
        let mut tick = tokio::time::interval(every);
        let mut off = self.stop.subscribe();
        let mut summary = Instant::now();
        loop {
            tokio::select! {
                _ = tick.tick() => {}
                _ = off.wait_for(|s| *s) => return,
            }
            let now = Instant::now();
            let mut g = self.inner.lock().unwrap();
            // (one not proven: from when it came, its packets never kept it)
            let unproven_for = PROVE_WITHIN.min(self.limits.idle);
            let idle: Vec<u32> = g
                .flows
                .iter()
                .filter(|(_, f)| {
                    let quiet = now.saturating_duration_since(f.last);
                    quiet >= self.limits.idle || (!f.proven && quiet >= unproven_for)
                })
                .map(|(n, _)| *n)
                .collect();
            for f in idle {
                g.forget(f, true);
            }
            let cap = self.limits.new_a_minute;
            g.places.retain(|_, p| {
                p.refill(cap, now);
                p.flows > 0 || p.tokens < cap as f64
            });
            if self.log && summary.elapsed() >= Duration::from_secs(600) && !g.links.is_empty() {
                summary = now;
                let each: Vec<String> = g.links.iter().map(|(k, l)| format!("{} {}", hex(&zirah_id(k)), l.flows.len())).collect();
                eprintln!("zirah-relay: {} linked, {} flows ({})", g.links.len(), g.flows.len(), each.join(", "));
            }
        }
    }

    // ---- TCP 443 --------------------------------------------------------------------

    async fn accept_tcp(self: Arc<Self>, listener: TcpListener) {
        let mut number = 0u64;
        let mut off = self.stop.subscribe();
        loop {
            let accepted = tokio::select! {
                a = listener.accept() => a,
                _ = off.wait_for(|s| *s) => return,
            };
            let Ok((stream, real)) = accepted else {
                tokio::time::sleep(Duration::from_millis(100)).await;
                continue;
            };
            let since = tokio::time::Instant::now();
            tcp::tune(&stream);
            // (what's here already: a first frame read at once)
            let mut pre = vec![0u8; 2 + tcp::MOST_RELAYED];
            let n = stream.try_read(&mut pre).unwrap_or(0);
            pre.truncate(n);
            number += 1;
            let gone = Arc::new(Notify::new());
            {
                // (one pushed out to make room goes at once; with every one in
                // knocked and the most there are, this one goes at once)
                let mut o = self.tcp.lock().unwrap();
                if !o.make_room(tcp::place(real.ip())) || o.len() >= MOST_TCP {
                    continue;
                }
                o.insert(Conn { number, real, knocked: false, link: None, gone: gone.clone() });
            }
            tokio::spawn(self.clone().tcp_conn(stream, real, number, since, pre, gone));
        }
    }

    /// A connection's first frame: an app's, or a link's; None: nothing is said
    fn tcp_first(&self, d: &[u8], real: SocketAddr, number: u64, out: &mpsc::Sender<Vec<u8>>, gone: &Arc<Notify>) -> Option<TcpKind> {
        match d.first()? {
            &FROM_APP => {
                if d.len() < 1 + ID + 1 + knock::TAG {
                    return None;
                }
                let mut id = [0u8; ID];
                id.copy_from_slice(&d[1..1 + ID]);
                let (p, t) = d[1 + ID..].split_at(d.len() - 1 - ID - knock::TAG);
                let (flow, s) = {
                    let mut g = self.inner.lock().unwrap();
                    self.new_flow(&mut g, id, p, t, real, AppWay::Tcp { out: out.clone(), gone: gone.clone() }, "tcp", Instant::now()).ok()?
                };
                self.tcp.lock().unwrap().knocked(number, None);
                self.go(s);
                Some(TcpKind::App { flow, id })
            }
            x if *x >= 0x40 => {
                let (p, t) = d.split_at(d.len().checked_sub(knock::TAG).filter(|n| *n > 0)?);
                if !knock::tagged(std::slice::from_ref(&self.link_knock), p, t) || !knock::is_initial(p) {
                    return None;
                }
                let settled = Arc::new(AtomicBool::new(false));
                {
                    let mut o = self.tcp.lock().unwrap();
                    if o.halfway(tcp::place(real.ip())) >= HALFWAY_FROM_ONE || !self.link_replays.first(t) {
                        return None;
                    }
                    o.knocked(number, Some(settled.clone()));
                }
                let at = self.tcp_links.add(real, number, out.clone(), settled.clone());
                if !self.tcp_links.push(at, p.to_vec()) {
                    self.drop_one();
                }
                Some(TcpKind::Link { at, settled })
            }
            _ => None,
        }
    }

    async fn tcp_conn(self: Arc<Self>, stream: TcpStream, real: SocketAddr, number: u64, since: tokio::time::Instant, pre: Vec<u8>, gone: Arc<Notify>) {
        let (r, w) = stream.into_split();
        let mut r = AsyncReadExt::chain(std::io::Cursor::new(pre), r);
        let (ftx, mut frx) = mpsc::channel::<Vec<u8>>(4);
        // (frames read by a task of their own: a deadline never stops one half read)
        let reading = tokio::spawn(async move {
            let mut buf = Vec::with_capacity(tcp::MOST_RELAYED);
            while let Ok(Some(())) = tcp::read_frame(&mut r, &mut buf, tcp::MOST_RELAYED).await {
                if ftx.send(buf.clone()).await.is_err() {
                    break;
                }
            }
        });
        let mut off = self.stop.subscribe();
        // (None: pushed out to make room, or the relay stopping: it goes at once)
        let first = tokio::select! {
            f = tokio::time::timeout_at(since + FIRST_WITHIN, frx.recv()) => Some(f.ok().flatten()),
            _ = gone.notified() => None,
            _ = off.wait_for(|s| *s) => None,
        };
        let pushed_out = first.is_none();
        let first = first.flatten();
        let cap = match first.as_ref().and_then(|f| f.first()) {
            Some(&FROM_APP) => APP_QUEUE,
            Some(x) if *x >= 0x40 => LINK_QUEUE,
            _ => 1,
        };
        let (out, out_rx) = mpsc::channel(cap);
        let kind = first.as_ref().and_then(|f| self.tcp_first(f, real, number, &out, &gone));
        let Some(kind) = kind else {
            self.drop_one();
            // Before it knocked: no word at all, and the end only when its 2
            // seconds are up, whatever it sent (or at once, pushed out)
            if !pushed_out {
                tokio::select! {
                    _ = tokio::time::sleep_until(since + FIRST_WITHIN) => {}
                    _ = gone.notified() => {}
                    _ = off.wait_for(|s| *s) => {}
                }
            }
            reading.abort();
            drop(w);
            self.tcp.lock().unwrap().remove(&number);
            return;
        };
        drop(out);
        let mut writer = tokio::spawn(tcp::write_out(w, out_rx));
        match kind {
            TcpKind::App { flow, id } => {
                loop {
                    let got = tokio::select! {
                        f = tokio::time::timeout(self.limits.idle, frx.recv()) => f.ok().flatten(),
                        _ = gone.notified() => None,
                        _ = off.wait_for(|s| *s) => None,
                    };
                    // (every frame an app's for the same Zirah, with its tag: else the end)
                    let Some(d) = got.filter(|d| d.len() >= 1 + ID + 1 + knock::TAG && d[0] == FROM_APP && d[1..1 + ID] == id) else { break };
                    let (p, t) = d[1 + ID..].split_at(d.len() - 1 - ID - knock::TAG);
                    let taken = self.inner.lock().unwrap().app_packet(flow, p, t, Instant::now(), &self.replays, self.rate(), &self.limits);
                    match taken {
                        Taken::Send(s) => self.go(s),
                        Taken::Dropped => self.drop_one(),
                        Taken::Wrong => {
                            self.drop_one();
                            break;
                        }
                    }
                }
                self.inner.lock().unwrap().forget(flow, true);
            }
            TcpKind::Link { at, settled } => {
                loop {
                    let got = tokio::select! {
                        f = tokio::time::timeout(LINK_IDLE, frx.recv()) => f.ok().flatten(),
                        _ = gone.notified() => None,
                        _ = off.wait_for(|s| *s) => None,
                        _ = tokio::time::sleep_until(since + SETTLED_WITHIN), if !settled.load(Ordering::Relaxed) => {
                            if settled.load(Ordering::Relaxed) { continue; }
                            None
                        }
                    };
                    let Some(d) = got else { break };
                    match d[0] {
                        x if x >= 0x40 => {
                            if !self.link_knocks(&d) {
                                self.drop_one();
                                break;
                            }
                            if !self.tcp_links.push(at, d[..d.len() - knock::TAG].to_vec()) {
                                self.drop_one();
                            }
                        }
                        RELAYED => {
                            let s = self.inner.lock().unwrap().zirah_packet(&d, Over::Tcp(number), Instant::now(), self.rate());
                            match s {
                                Some(s) => self.go(s),
                                None => self.drop_one(),
                            }
                        }
                        _ => break,
                    }
                }
                self.tcp_links.remove(&at, number);
                let ctl = self
                    .inner
                    .lock()
                    .unwrap()
                    .links
                    .values()
                    .find(|l| matches!(l.way, LinkWay::Tcp { number: n, .. } if n == number))
                    .map(|l| l.ctl.clone());
                if let Some(c) = ctl {
                    let _ = c.try_send(Ctl::Dropped);
                }
            }
        }
        reading.abort();
        self.tcp.lock().unwrap().remove(&number);
        if tokio::time::timeout(Duration::from_secs(2), &mut writer).await.is_err() {
            writer.abort();
        }
    }

    // ---- For the log and the checks ----------------------------------------------------

    pub fn udp_address(&self) -> SocketAddr {
        self.local_udp
    }

    pub fn tcp_address(&self) -> Option<SocketAddr> {
        self.local_tcp
    }

    pub fn links(&self) -> usize {
        self.inner.lock().unwrap().links.len()
    }

    pub fn flows(&self) -> usize {
        self.inner.lock().unwrap().flows.len()
    }

    /// Those of them whose app's address isn't proven yet (counted toward no limit)
    pub fn unproven(&self) -> usize {
        self.inner.lock().unwrap().flows.values().filter(|f| !f.proven).count()
    }

    /// Packets it dropped (strangers', untagged, over the limits, wrong MACs)
    pub fn dropped(&self) -> u64 {
        self.dropped.load(Ordering::Relaxed)
    }

    /// The flow of the app at `app` (UDP) tagged with that relay knock key of
    /// that Zirah's (the checks')
    #[doc(hidden)]
    pub fn flow_of(&self, app: SocketAddr, zirah: &[u8; 32], relay_key: &[u8; 32]) -> Option<u32> {
        self.inner.lock().unwrap().udp_flows.get(&(app, key_id(zirah, relay_key))).copied()
    }

    /// Off: every link and connection goes
    pub fn stop(&self) {
        let _ = self.stop.send(true);
        for e in self.endpoints.lock().unwrap().iter() {
            e.close(0u32.into(), b"off");
        }
        for c in self.tcp.lock().unwrap().drain() {
            c.gone.notify_one();
        }
    }
}

/// A control message to the Zirah, within CTL_WITHIN (a Zirah that takes
/// none, its stream's window shut, is let go)
async fn say(send: &mut quinn::SendStream, kind: u8, v: serde_json::Value) -> io::Result<()> {
    match tokio::time::timeout(CTL_WITHIN, wire::write_json(send, kind, &v)).await {
        Ok(r) => r,
        Err(_) => Err(io::ErrorKind::TimedOut.into()),
    }
}

/// END, then the close with the same word once the Zirah has read it (1 s at most)
async fn end(conn: &quinn::Connection, send: &mut quinn::SendStream, why: &str) {
    let _ = tokio::time::timeout(Duration::from_secs(1), wire::write_json(send, ctl::END, &json!({"why": why}))).await;
    let _ = send.finish();
    let _ = tokio::time::timeout(Duration::from_secs(1), conn.closed()).await;
    conn.close(0u32.into(), why.as_bytes());
}

/// "Office PC (4773d12e2371bb93)", or the id alone
fn named(names: &HashMap<[u8; 32], String>, key: &[u8; 32]) -> String {
    let id = hex(&zirah_id(key));
    match names.get(&sha256(key)).filter(|n| !n.is_empty()) {
        Some(n) => format!("{n} ({id})"),
        None => id,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn initial(n: u8) -> Vec<u8> {
        let mut p = vec![0xc0, 0, 0, 0, 1, n];
        p.extend_from_slice(&[n; 40]);
        p
    }

    /// One more Zirah linked (over a TCP stand-in, link `number`), its KEYS given or not
    fn link_one(g: &mut Inner, zirah: [u8; 32], number: u64, keys: Option<Vec<[u8; 32]>>) -> mpsc::Receiver<Ctl> {
        let (ctl, rx) = mpsc::channel(256);
        let (out, _) = mpsc::channel(4);
        let link = Link {
            number,
            id: zirah_id(&zirah),
            mac: mac_key(&[1u8; 32]),
            way: LinkWay::Tcp { number: 8 + number, out },
            conn: None,
            ctl,
            keys: Vec::new(),
            flows: HashSet::new(),
            unproven: VecDeque::new(),
            carried: 0,
            since: Instant::now(),
        };
        g.links.insert(zirah, link);
        g.by_id.insert(zirah_id(&zirah), zirah);
        if let Some(k) = keys {
            assert_eq!(g.set_keys(&zirah, number, k), 0);
        }
        rx
    }

    /// A relay's state with one Zirah linked (link 1, over TCP connection 9)
    fn linked(zirah: [u8; 32], keys: Option<Vec<[u8; 32]>>) -> (Inner, mpsc::Receiver<Ctl>) {
        let mut g = Inner::default();
        let rx = link_one(&mut g, zirah, 1, keys);
        (g, rx)
    }

    /// An app's first packet, tagged with `key` and naming relay key `named`
    /// of `zirah`'s by its id: its flow, not proven yet
    #[allow(clippy::too_many_arguments)]
    fn try_named(g: &mut Inner, limits: &Limits, zirah: &[u8; 32], named: &[u8; 32], key: &hmac::Key, from: &str, n: u8, replays: &knock::Replays) -> Result<u32, NoFlow> {
        let p = initial(n);
        let t = knock::tag(key, &p);
        let from: SocketAddr = from.parse().unwrap();
        let now = Instant::now();
        let id = key_id(zirah, named);
        let found = g.admit(limits, &id, &p, &t, from, now, replays)?;
        g.add(found, id, AppWay::Udp(from), from, "udp", p.len(), limits, now).map(|(f, _, _)| f)
    }

    /// A flow tagged with the key it names, its app's address proved (as by
    /// a packet to the Zirah's connection id: flows_are_proven_by_the_zirahs_connection_ids)
    fn try_flow(g: &mut Inner, limits: &Limits, zirah: &[u8; 32], relay_key: &[u8; 32], from: &str, n: u8, replays: &knock::Replays) -> Result<u32, NoFlow> {
        let f = try_named(g, limits, zirah, relay_key, &knock::key_of(relay_key), from, n, replays)?;
        if g.prove(f, limits, Instant::now()) {
            Ok(f)
        } else {
            Err(NoFlow::Busy)
        }
    }

    #[test]
    fn flows_only_by_the_zirahs_relay_keys_and_never_before_them() {
        let zirah = [3u8; 32];
        let relay = knock::relay_key_bytes(&zirah);
        let limits = Limits::default();
        let replays = knock::Replays::new();
        // Before KEYS: no flows at all
        let (mut g, _rx) = linked(zirah, None);
        assert_eq!(try_flow(&mut g, &limits, &zirah, &relay, "192.0.2.1:1000", 1, &replays), Err(NoFlow::NotLinked));
        let (mut g, mut rx) = linked(zirah, Some(vec![relay]));
        // The direct key (the one that knocks on the Zirah itself): never,
        // named by its own id or the relay key's
        assert_eq!(try_named(&mut g, &limits, &zirah, &relay, &knock::paired_key(&zirah), "192.0.2.1:1000", 1, &replays), Err(NoFlow::Untagged));
        assert_eq!(try_named(&mut g, &limits, &zirah, &relay, &knock::pairing_key(), "192.0.2.1:1000", 1, &replays), Err(NoFlow::Untagged));
        // (nor the Zirah's own id, as the list and log know it)
        let p = initial(1);
        let t = knock::tag(&knock::key_of(&relay), &p);
        assert_eq!(g.admit(&limits, &zirah_id(&zirah), &p, &t, "192.0.2.1:1000".parse().unwrap(), Instant::now(), &replays).err(), Some(NoFlow::NotLinked));
        // A Zirah that isn't linked: nothing; nor this one's key under another's id
        assert_eq!(try_flow(&mut g, &limits, &[4u8; 32], &knock::relay_key_bytes(&[4u8; 32]), "192.0.2.1:1000", 1, &replays), Err(NoFlow::NotLinked));
        assert_eq!(try_flow(&mut g, &limits, &[4u8; 32], &relay, "192.0.2.1:1000", 1, &replays), Err(NoFlow::NotLinked));
        // The relay key: a flow, said first (FLOW), and the Zirah gets it with the relay's MAC
        let f = try_flow(&mut g, &limits, &zirah, &relay, "192.0.2.1:1000", 1, &replays).unwrap();
        assert!(matches!(rx.try_recv(), Ok(Ctl::Flow { flow, via: "udp", .. }) if flow == f));
        // The same Initial again (recorded and sent again): no
        assert_eq!(try_flow(&mut g, &limits, &zirah, &relay, "192.0.2.2:1000", 1, &replays), Err(NoFlow::Replayed));
        // A packet that isn't an Initial makes no flow
        let p = b"\x41 later".to_vec();
        let t = knock::tag(&knock::key_of(&relay), &p);
        assert_eq!(g.admit(&limits, &key_id(&zirah, &relay), &p, &t, "192.0.2.3:1".parse().unwrap(), Instant::now(), &replays).err(), Some(NoFlow::NotInitial));
        // Its later packets: its own key, once each Initial; on to the Zirah as
        // 0x02, the flow, the packet, the tag and the relay's MAC
        let key = knock::key_of(&relay);
        match g.app_packet(f, &p, &knock::tag(&key, &p), Instant::now(), &replays, 1e9, &limits) {
            Taken::Send(Send::Tcp(_, d)) => {
                assert_eq!(d, [&[RELAYED][..], &f.to_be_bytes(), &p, &knock::tag(&key, &p), &mac_to_zirah(&mac_key(&[1u8; 32]), f, &p, &knock::tag(&key, &p))].concat());
            }
            _ => panic!("not sent on"),
        }
        assert!(matches!(g.app_packet(f, &p, &knock::tag(&knock::paired_key(&zirah), &p), Instant::now(), &replays, 1e9, &limits), Taken::Wrong));
        let again = initial(1);
        assert!(matches!(g.app_packet(f, &again, &knock::tag(&key, &again), Instant::now(), &replays, 1e9, &limits), Taken::Wrong), "a first packet seen before");
    }

    #[test]
    fn keys_replaced_mid_run() {
        let zirah = [5u8; 32];
        let (k1, k2) = (knock::relay_key_bytes(b"one"), knock::relay_key_bytes(b"two"));
        let limits = Limits::default();
        let replays = knock::Replays::new();
        let (mut g, mut rx) = linked(zirah, Some(vec![k1]));
        let f1 = try_flow(&mut g, &limits, &zirah, &k1, "192.0.2.1:1", 1, &replays).unwrap();
        let _ = rx.try_recv();
        // New keys: the flow made with the one gone is forgotten (GONE), and
        // that key makes no more
        g.set_keys(&zirah, 1, vec![k2]);
        assert!(!g.flows.contains_key(&f1));
        assert!(matches!(rx.try_recv(), Ok(Ctl::Gone(f)) if f == f1));
        assert_eq!(try_flow(&mut g, &limits, &zirah, &k1, "192.0.2.1:2", 2, &replays), Err(NoFlow::NotLinked));
        let f2 = try_flow(&mut g, &limits, &zirah, &k2, "192.0.2.1:2", 3, &replays).unwrap();
        // Keys that stay keep their flows
        g.set_keys(&zirah, 1, vec![k1, k2]);
        assert!(g.flows.contains_key(&f2));
        // (another link's number: nothing changes)
        g.set_keys(&zirah, 2, vec![]);
        assert!(g.flows.contains_key(&f2));
        // Another Zirah saying a key this one has (until 0.1.1 anyone can work
        // it out from this one's public key): its own, by an id of its own, so
        // this one's flows and new ones stay this one's
        let other = [6u8; 32];
        let _rx2 = link_one(&mut g, other, 2, None);
        let three = knock::relay_key_bytes(b"three");
        assert_eq!(g.set_keys(&other, 2, vec![k2, three]), 0);
        assert!(g.flows.contains_key(&f2));
        let f3 = try_flow(&mut g, &limits, &zirah, &k2, "192.0.2.1:3", 4, &replays).unwrap();
        assert_eq!(g.flows[&f3].zirah, zirah);
        let f4 = try_flow(&mut g, &limits, &other, &three, "192.0.2.1:4", 5, &replays).unwrap();
        assert_eq!(g.flows[&f4].zirah, other);
        let f5 = try_flow(&mut g, &limits, &other, &k2, "192.0.2.1:5", 6, &replays).unwrap();
        assert_eq!(g.flows[&f5].zirah, other);
        assert_eq!(try_flow(&mut g, &limits, &zirah, &three, "192.0.2.1:6", 7, &replays), Err(NoFlow::NotLinked), "the other's key under this one's id");
        // Two ids the same (2^64 to one: made by hand here): the second isn't taken, and is said
        let four = knock::relay_key_bytes(b"four");
        g.by_key.insert(key_id(&zirah, &four), KeyOf { zirah: other, link: 2, key: four, hkey: knock::key_of(&four) });
        assert_eq!(g.set_keys(&zirah, 1, vec![k1, k2, four]), 1);
        assert!(g.flows.contains_key(&f3) && g.flows.contains_key(&f2));
        assert_eq!(g.by_key[&key_id(&zirah, &four)].zirah, other);
        // Its link gone: its keys with it, and the other's flows stay
        g.unlink(&zirah, 1);
        assert_eq!(try_flow(&mut g, &limits, &zirah, &k2, "192.0.2.1:7", 8, &replays), Err(NoFlow::NotLinked));
        assert!(g.flows.contains_key(&f4) && g.flows.contains_key(&f5) && !g.flows.contains_key(&f3));
        assert!(g.by_key.values().all(|k| k.zirah == other));
        assert_eq!(keys_of(br#"{"keys": ["zz", "0000000000000000000000000000000000000000000000000000000000000001"]}"#).unwrap().len(), 1);
        let many: Vec<String> = (0..300u32).map(|i| hex(&knock::relay_key_bytes(&i.to_be_bytes()))).collect();
        assert_eq!(keys_of(json!({"keys": many}).to_string().as_bytes()).unwrap().len(), MOST_KEYS);
        assert!(keys_of(b"not json").is_none());
    }

    #[test]
    fn another_zirah_saying_its_key_first_takes_none_of_its_flows() {
        // Zirah A links first and says B's relay key (made from B's public
        // key until 0.1.1); then B links and says it too
        let (a, b) = ([0x0au8; 32], [0x0bu8; 32]);
        let kb = knock::relay_key_bytes(&b);
        let limits = Limits::default();
        let replays = knock::Replays::new();
        let mut g = Inner::default();
        let _ra = link_one(&mut g, a, 1, Some(vec![kb]));
        let mut rb = link_one(&mut g, b, 2, None);
        assert_eq!(g.set_keys(&b, 2, vec![kb]), 0, "nothing of B's taken already");
        // An app of B's (its packets name B's key by B's id): B's flow, said to B
        let f = try_flow(&mut g, &limits, &b, &kb, "192.0.2.1:1000", 1, &replays).unwrap();
        assert_eq!(g.flows[&f].zirah, b);
        assert!(matches!(rb.try_recv(), Ok(Ctl::Flow { flow, .. }) if flow == f));
        // What A gets is only what names A's own id for the key: no app of B's sends that
        let fa = try_flow(&mut g, &limits, &a, &kb, "192.0.2.1:1001", 2, &replays).unwrap();
        assert_eq!(g.flows[&fa].zirah, a);
        // A's link gone, or A saying other keys: B's flows stay B's
        g.set_keys(&a, 1, vec![]);
        g.unlink(&a, 1);
        assert!(g.flows.contains_key(&f));
        assert_eq!(try_flow(&mut g, &limits, &b, &kb, "192.0.2.1:1002", 3, &replays).map(|f| g.flows[&f].zirah), Ok(b));
    }

    /// A QUIC v1 long header of `kind` (0 Initial, 2 Handshake, 3 Retry) to `dcid` from `scid`, then `rest` bytes
    fn long(kind: u8, dcid: &[u8], scid: &[u8], rest: usize) -> Vec<u8> {
        let mut p = vec![0xc0 | (kind << 4), 0, 0, 0, 1, dcid.len() as u8];
        p.extend_from_slice(dcid);
        p.push(scid.len() as u8);
        p.extend_from_slice(scid);
        p.resize(p.len() + rest, 0x33);
        p
    }

    #[test]
    fn flow_numbers_say_nothing() {
        // Random, never 0: not one after another, as a count of all the relay carried would be
        let mut g = Inner::default();
        let made: Vec<u32> = (0..64).map(|_| g.next_flow()).collect();
        assert!(made.iter().all(|n| *n != 0));
        assert!(made.windows(2).filter(|w| w[1] == w[0].wrapping_add(1)).count() < 2, "{made:?}");
        assert_eq!(made.iter().collect::<HashSet<_>>().len(), made.len());
        // Two Zirahs' flows, one after the other: nothing in common
        let (z1, z2) = ([1u8; 32], [2u8; 32]);
        let (k1, k2) = (knock::relay_key_bytes(&z1), knock::relay_key_bytes(&z2));
        let (mut g, _r1) = linked(z1, Some(vec![k1]));
        let _r2 = link_one(&mut g, z2, 2, Some(vec![k2]));
        let limits = Limits { from_one_place: 64, new_a_minute: 100, ..Limits::default() };
        let replays = knock::Replays::new();
        let a = try_flow(&mut g, &limits, &z1, &k1, "192.0.2.1:1", 1, &replays).unwrap();
        let b = try_flow(&mut g, &limits, &z2, &k2, "192.0.2.1:2", 2, &replays).unwrap();
        let c = try_flow(&mut g, &limits, &z1, &k1, "192.0.2.1:3", 3, &replays).unwrap();
        assert!(b != a.wrapping_add(1) && c != b.wrapping_add(1) && c != a.wrapping_add(1));
    }

    #[test]
    fn connection_ids_on_the_wire() {
        let z = [7u8; 8];
        assert_eq!(source_cid(&long(0, &[1; 8], &z, 20)), Some(z.to_vec()));
        assert_eq!(source_cid(&long(3, &[1; 8], &z, 20)), Some(z.to_vec()), "a Retry's");
        assert_eq!(source_cid(&long(0, &[1; 8], &[7; 4], 20)), None, "too short to be one nobody guesses");
        assert_eq!(source_cid(&long(0, &[1; 8], &[], 20)), None);
        let mut v0 = long(0, &[1; 8], &z, 20);
        v0[1..5].copy_from_slice(&[0, 0, 0, 0]);
        assert_eq!(source_cid(&v0), None, "version negotiation");
        assert_eq!(source_cid(b"\x41 short"), None);
        assert_eq!(source_cid(&long(0, &[1; 8], &z, 0)[..12]), None, "cut short");
        let cids = vec![z.to_vec()];
        assert!(proves(&cids, &long(2, &z, &[2; 8], 30)));
        assert!(proves(&cids, &long(0, &z, &[2; 8], 30)), "an Initial after a Retry");
        assert!(proves(&cids, &[&[0x41][..], &z, b"short header"].concat()));
        assert!(!proves(&cids, &long(2, &[8; 8], &[2; 8], 30)));
        assert!(!proves(&cids, &[&[0x41][..], &z[..7]].concat()));
        assert!(!proves(&[], &long(2, &[], &[2; 8], 30)));
        assert!(!proves(&cids, &[]));
    }

    #[test]
    fn flows_are_proven_by_the_zirahs_connection_ids() {
        let zirah = [8u8; 32];
        let k = knock::relay_key_bytes(&zirah);
        let key = knock::key_of(&k);
        let replays = knock::Replays::new();
        let limits = Limits { flows_per_zirah: 2, ..Limits::default() };
        let (mut g, mut rx) = linked(zirah, Some(vec![k]));
        let link_mac = mac_key(&[1u8; 32]);
        let from_zirah = |f: u32, p: &[u8]| [&[RELAYED][..], &f.to_be_bytes(), p, &mac(&link_mac, f, p)].concat();
        // A flow by a tagged Initial (from anyone, at any address): not proven,
        // counted toward nothing (no place made), its packets not keeping it
        let f = try_named(&mut g, &limits, &zirah, &k, &key, "192.0.2.1:1000", 1, &replays).unwrap();
        assert!(matches!(rx.try_recv(), Ok(Ctl::Flow { flow, .. }) if flow == f));
        assert!(!g.flows[&f].proven && g.places.is_empty() && g.links[&zirah].unproven == [f]);
        let made = g.flows[&f].last;
        std::thread::sleep(Duration::from_millis(5));
        let junk = long(2, &[9; 8], &[1; 8], 40);
        assert!(matches!(g.app_packet(f, &junk, &knock::tag(&key, &junk), Instant::now(), &replays, 1e9, &limits), Taken::Send(_)));
        assert!(!g.flows[&f].proven && g.flows[&f].last == made, "a packet to no id the Zirah gave");
        // Back to its address: 3 times what came from it at most (46 + 59 bytes came)
        let came = g.flows[&f].came;
        assert_eq!(came, initial(1).len() + junk.len());
        assert!(g.zirah_packet(&from_zirah(f, &long(0, &[1; 8], &[5; 8], 3 * came)), Over::Tcp(9), Instant::now(), 1e9).is_none(), "more than 3 times");
        let retry = long(3, &[1; 8], &[5; 8], 40);
        assert!(g.zirah_packet(&from_zirah(f, &retry), Over::Tcp(9), Instant::now(), 1e9).is_some());
        assert_eq!(g.flows[&f].cids, vec![vec![5u8; 8]]);
        // The app's next packet to that id: proven, counted from now, and kept by its packets
        let again = long(0, &[5; 8], &[1; 8], 40);
        assert!(matches!(g.app_packet(f, &again, &knock::tag(&key, &again), Instant::now(), &replays, 1e9, &limits), Taken::Send(_)));
        let fl = &g.flows[&f];
        assert!(fl.proven && fl.cids.is_empty() && fl.last > made);
        assert!(g.links[&zirah].unproven.is_empty() && g.links[&zirah].carried == 1);
        assert_eq!(g.places[&tcp::place("192.0.2.1".parse().unwrap())].flows, 1);
        // (then what goes back isn't held to 3 times)
        assert!(g.zirah_packet(&from_zirah(f, &[0x41; 1200]), Over::Tcp(9), Instant::now(), 1e9).is_some());
        // A short header to the id proves too
        let f2 = try_named(&mut g, &limits, &zirah, &k, &key, "192.0.2.2:1000", 2, &replays).unwrap();
        assert!(g.zirah_packet(&from_zirah(f2, &long(0, &[1; 8], &[6; 8], 40)), Over::Tcp(9), Instant::now(), 1e9).is_some());
        let short = [&[0x41][..], &[6; 8], b"1-RTT"].concat();
        assert!(matches!(g.app_packet(f2, &short, &knock::tag(&key, &short), Instant::now(), &replays, 1e9, &limits), Taken::Send(_)));
        assert!(g.flows[&f2].proven);
        // Unproven ones never fill the Zirah's flows (2 here): taken while
        // they wait, and one proven with no room left is forgotten (GONE)
        let f3 = try_named(&mut g, &limits, &zirah, &k, &key, "192.0.2.3:1000", 3, &replays);
        assert_eq!(f3, Err(NoFlow::ZirahFull), "2 proven: no more");
        g.forget(f2, true);
        let f3 = try_named(&mut g, &limits, &zirah, &k, &key, "192.0.2.3:1000", 4, &replays).unwrap();
        let f4 = try_named(&mut g, &limits, &zirah, &k, &key, "192.0.2.4:1000", 5, &replays).unwrap();
        assert!(g.prove(f3, &limits, Instant::now()));
        while rx.try_recv().is_ok() {}
        assert!(!g.prove(f4, &limits, Instant::now()) && !g.flows.contains_key(&f4));
        assert!(matches!(rx.try_recv(), Ok(Ctl::Gone(x)) if x == f4));
        // TCP: proven at once (its connection proved the address)
        let (mut t, _trx) = linked(zirah, Some(vec![k]));
        let p = initial(9);
        let tag = knock::tag(&key, &p);
        let at: SocketAddr = "198.51.100.1:5000".parse().unwrap();
        let found = t.admit(&limits, &key_id(&zirah, &k), &p, &tag, at, Instant::now(), &replays).unwrap();
        let (out, _orx) = mpsc::channel(4);
        let (tf, _, _) = t.add(found, key_id(&zirah, &k), AppWay::Tcp { out, gone: Arc::new(Notify::new()) }, at, "tcp", p.len(), &limits, Instant::now()).unwrap();
        assert!(t.flows[&tf].proven && t.links[&zirah].unproven.is_empty() && t.places[&tcp::place(at.ip())].flows == 1);
    }

    #[test]
    fn a_zirahs_unproven_flows_oldest_first() {
        // Spoofed first packets (each from an address that never answers):
        // MOST_UNPROVEN of them for a Zirah at most, the oldest going for the next
        let zirah = [9u8; 32];
        let k = knock::relay_key_bytes(&zirah);
        let key = knock::key_of(&k);
        let replays = knock::Replays::new();
        let limits = Limits::default();
        let (mut g, mut rx) = linked(zirah, Some(vec![k]));
        // (all from one place: one that's no limit to them, nor they to it)
        let made: Vec<u32> = (0..MOST_UNPROVEN as u16).map(|i| try_named(&mut g, &limits, &zirah, &k, &key, &format!("203.0.113.9:{}", 1000 + i), i as u8, &replays).unwrap()).collect();
        assert_eq!(g.links[&zirah].unproven.len(), MOST_UNPROVEN);
        while rx.try_recv().is_ok() {}
        let next = try_named(&mut g, &limits, &zirah, &k, &key, "203.0.113.9:2000", 200, &replays).unwrap();
        assert!(!g.flows.contains_key(&made[0]) && g.flows.contains_key(&made[1]) && g.flows.contains_key(&next));
        assert_eq!(g.links[&zirah].unproven.len(), MOST_UNPROVEN);
        assert!(matches!(rx.try_recv(), Ok(Ctl::Flow { flow, .. }) if flow == next));
        assert!(matches!(rx.try_recv(), Ok(Ctl::Gone(x)) if x == made[0]));
        assert!(g.udp_flows.get(&("203.0.113.9:1000".parse().unwrap(), key_id(&zirah, &k))).is_none());
        // The real app from that place still gets its flow, and it counts
        let real = try_flow(&mut g, &limits, &zirah, &k, "203.0.113.9:3000", 201, &replays).unwrap();
        assert!(g.flows[&real].proven);
        assert_eq!(g.places[&tcp::place("203.0.113.9".parse().unwrap())].flows, 1);
    }

    #[test]
    fn flow_limits() {
        let zirah = [6u8; 32];
        let k = knock::relay_key_bytes(&zirah);
        let key = knock::key_of(&k);
        let replays = knock::Replays::new();
        // From one place: 8 at once, IPv6 by its /64
        let limits = Limits { new_a_minute: 100, ..Limits::default() };
        let (mut g, _rx) = linked(zirah, Some(vec![k]));
        for i in 0..8u8 {
            try_flow(&mut g, &limits, &zirah, &k, &format!("[2001:db8:1:2::{}]:1000", i + 1), i, &replays).unwrap();
        }
        assert_eq!(try_flow(&mut g, &limits, &zirah, &k, "[2001:db8:1:2:ffff::9]:1000", 50, &replays), Err(NoFlow::PlaceFull));
        try_flow(&mut g, &limits, &zirah, &k, "[2001:db8:1:3::1]:1000", 51, &replays).unwrap();
        // One gone makes room
        let one = *g.udp_flows.get(&("[2001:db8:1:2::1]:1000".parse().unwrap(), key_id(&zirah, &k))).unwrap();
        g.forget(one, true);
        try_flow(&mut g, &limits, &zirah, &k, "[2001:db8:1:2::77]:1000", 52, &replays).unwrap();
        let _ = key;
        // Ten new a minute from one place, even with room
        let limits = Limits::default();
        let (mut g, _rx) = linked(zirah, Some(vec![k]));
        for i in 0..10u8 {
            let f = try_flow(&mut g, &limits, &zirah, &k, &format!("198.51.100.7:{}", 1000 + i as u16), 100 + i, &replays).unwrap();
            g.forget(f, true);
        }
        assert_eq!(try_flow(&mut g, &limits, &zirah, &k, "198.51.100.7:2000", 120, &replays), Err(NoFlow::TooMany));
        try_flow(&mut g, &limits, &zirah, &k, "198.51.100.8:2000", 121, &replays).unwrap();
        // 64 a Zirah
        let limits = Limits { from_one_place: 1000, new_a_minute: 1000, ..Limits::default() };
        let (mut g, _rx) = linked(zirah, Some(vec![k]));
        for i in 0..64u16 {
            try_flow(&mut g, &limits, &zirah, &k, &format!("203.0.113.1:{}", 1000 + i), (i % 200) as u8 ^ 0x55, &knock::Replays::new()).unwrap();
        }
        assert_eq!(try_flow(&mut g, &limits, &zirah, &k, "203.0.113.2:1", 9, &replays), Err(NoFlow::ZirahFull));
    }

    #[test]
    fn a_zirahs_packets_need_the_links_mac_and_way() {
        let zirah = [7u8; 32];
        let k = knock::relay_key_bytes(&zirah);
        let (mut g, _rx) = linked(zirah, Some(vec![k]));
        let f = try_flow(&mut g, &Limits::default(), &zirah, &k, "192.0.2.5:4000", 1, &knock::Replays::new()).unwrap();
        let link_mac = mac_key(&[1u8; 32]);
        let packet = b"\x41 to the app".to_vec();
        let make = |m: [u8; MAC]| [&[RELAYED][..], &f.to_be_bytes(), &packet, &m].concat();
        // Right MAC, on the link's own way (its TCP connection, 9): to the app, as it is
        match g.zirah_packet(&make(mac(&link_mac, f, &packet)), Over::Tcp(9), Instant::now(), 1e9) {
            Some(Send::Udp(to, d)) => {
                assert_eq!(to, "192.0.2.5:4000".parse().unwrap());
                assert_eq!(d, packet);
            }
            _ => panic!("not sent"),
        }
        // A wrong MAC, another key's, another flow's, or another way: nowhere
        assert!(g.zirah_packet(&make([0u8; MAC]), Over::Tcp(9), Instant::now(), 1e9).is_none());
        assert!(g.zirah_packet(&make(mac(&mac_key(&[2u8; 32]), f, &packet)), Over::Tcp(9), Instant::now(), 1e9).is_none());
        assert!(g.zirah_packet(&make(mac(&link_mac, f.wrapping_add(1), &packet)), Over::Tcp(9), Instant::now(), 1e9).is_none());
        assert!(g.zirah_packet(&make(mac(&link_mac, f, &packet)), Over::Udp("192.0.2.9:1".parse().unwrap()), Instant::now(), 1e9).is_none(), "the link is over TCP: not taken on UDP");
        assert!(g.zirah_packet(&make(mac(&link_mac, f, &packet)), Over::Tcp(8), Instant::now(), 1e9).is_none());
        assert!(g.zirah_packet(&[RELAYED, 0, 0, 0], Over::Tcp(9), Instant::now(), 1e9).is_none());
        // The Zirah's packets don't keep a flow from going idle: only the app's
        let before = g.flows[&f].last;
        std::thread::sleep(Duration::from_millis(5));
        assert!(g.zirah_packet(&make(mac(&link_mac, f, &packet)), Over::Tcp(9), Instant::now(), 1e9).is_some());
        assert_eq!(g.flows[&f].last, before);
    }

    #[test]
    fn each_flow_at_its_speed() {
        let now = Instant::now();
        let mut b = Bucket::new(now);
        let rate = 60_000.0 * 1000.0 / 8.0;
        // A tenth of a second ahead at most (750 KB at 60 Mbit/s), then only as fast as the rate
        let mut sent = 0usize;
        let later = now + Duration::from_secs(1);
        while b.take(1200, rate, later) {
            sent += 1200;
        }
        assert!(sent <= (rate * 0.1) as usize && sent > (rate * 0.09) as usize, "{sent}");
        assert!(!b.take(1200, rate, later));
        assert!(b.take(1200, rate, later + Duration::from_millis(1)));
    }

    fn conn(n: u64, real: &str, gone: &Arc<Notify>) -> Conn {
        Conn { number: n, real: real.parse().unwrap(), knocked: false, link: None, gone: gone.clone() }
    }

    #[test]
    fn room_for_strangers_is_made_by_strangers() {
        let mut o = Conns::default();
        let gone = Arc::new(Notify::new());
        for n in 1..=WAITING_FROM_ONE as u64 {
            o.insert(conn(n, "198.51.100.1:1", &gone));
        }
        o.insert(conn(99, "198.51.100.1:2", &gone));
        o.knocked(99, None);
        // A fifth from the same place: its own oldest goes; the one in stays
        let here = tcp::place("198.51.100.1".parse().unwrap());
        assert!(o.make_room(here));
        assert!(o.get(&1).is_none() && o.get(&99).is_some());
        assert_eq!((o.waiting_n, o.waiting[&here].len()), (WAITING_FROM_ONE - 1, WAITING_FROM_ONE - 1));
        // From elsewhere: room at once
        assert!(o.make_room(tcp::place("192.0.2.1".parse().unwrap())));
        assert_eq!(o.len(), WAITING_FROM_ONE);
        // Links halfway: counted by place
        let s = Arc::new(AtomicBool::new(false));
        o.insert(conn(100, "203.0.113.1:1", &gone));
        o.knocked(100, Some(s.clone()));
        let there = tcp::place("203.0.113.1".parse().unwrap());
        assert_eq!(o.halfway(there), 1);
        s.store(true, Ordering::Relaxed);
        assert_eq!(o.halfway(there), 0);
        assert!(o.remove(&100).is_some() && o.links.is_empty() && !o.waiting.contains_key(&there));
    }

    #[test]
    fn room_for_strangers_when_all_are_full() {
        // MOST_WAITING from many places: the oldest of the place with most goes
        let mut o = Conns::default();
        let gone = Arc::new(Notify::new());
        let mut n = 0u64;
        for i in 0..MOST_WAITING as u64 {
            n += 1;
            // (203.0.113.7 has 4, every other place 1)
            let at = if i < 4 { "203.0.113.7:1".to_string() } else { format!("198.51.{}.{}:1", 100 + i / 200, i % 200 + 1) };
            o.insert(conn(n, &at, &gone));
        }
        assert_eq!(o.waiting_n, MOST_WAITING);
        let new = tcp::place("192.0.2.9".parse().unwrap());
        assert!(o.make_room(new));
        assert!(o.get(&1).is_none() && o.get(&2).is_some(), "the oldest of the place with most");
        assert_eq!(o.waiting_n, MOST_WAITING - 1);
        // Between places with as many, the oldest goes
        let mut t = Conns::default();
        for (n, at) in [(5, "198.51.100.1:1"), (3, "198.51.100.2:1"), (9, "198.51.100.1:2"), (4, "198.51.100.2:2")] {
            t.insert(conn(n, at, &gone));
        }
        t.waiting_n = MOST_WAITING;   // (as if full)
        assert!(t.make_room(new));
        assert!(t.get(&3).is_none() && t.get(&5).is_some());
        // Knocked ones and links never go for it, and nothing's left over when they go
        let mut k = Conns::default();
        k.insert(conn(1, "198.51.100.1:1", &gone));
        k.knocked(1, Some(Arc::new(AtomicBool::new(true))));
        k.knocked(1, None);
        assert_eq!(k.waiting_n, 0);
        assert!(k.make_room(new));
        assert!(k.get(&1).is_some());
        assert_eq!(k.drain().len(), 1);
        assert!(k.links.is_empty() && k.waiting.is_empty() && k.len() == 0);
    }
}
