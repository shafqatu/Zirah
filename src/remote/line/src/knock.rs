//! Silent to strangers (pick S4): every UDP datagram from the app ends in a
//! 16-byte tag, HMAC-SHA-256 of the datagram under a key only a computer
//! paired with this Zirah has. The Zirah drops anything else before QUIC
//! sees it, so a scan of the port gets no answer at all, and strangers cost
//! no handshake work. While the pairing window is open (5 minutes, started
//! on the Zirah), a second key that every app knows is taken as well: an app
//! that isn't paired yet has no other.
//!
//! The key (CONTRACT.md "A knock of its own"): from 0.1.2 each pairing's
//! own, from a secret the Zirah gives its app over the sealed line (own_key).
//! Before, and for an app from before until it has one, it was made from the
//! Zirah's Ed25519 key (paired_key), which is public: that one is taken only
//! while a pairing still knocks that way. Each key in a door's list says what
//! it is (Which), and the door, once the handshake says which app it is,
//! sends away one that knocked with what isn't its own (door.rs).
//!
//! A tag is the same each time the same datagram is sent, so a recorded one
//! can be sent again by anyone: a first packet (a QUIC Initial) already taken
//! is dropped when it comes again (Replays, over UDP and TCP), so nobody can
//! make the Zirah start handshakes with packets they only recorded.
//!
//! Which key a connection knocked with is kept for its first packet's source
//! and QUIC connection id together (Knock::matched), from datagrams QUIC
//! takes alone (1200 bytes at least): someone who sends from an app's
//! address, without its connection id, writes nothing over the app's.
//!
//! This is a gate in front of the seal; the seal never depends on it.
use quinn::udp::{RecvMeta, Transmit};
use quinn::{AsyncUdpSocket, UdpPoller};
use ring::hmac;
use std::fmt;
use std::io::{self, IoSliceMut};
use std::pin::Pin;
use std::sync::{Arc, RwLock};
use std::task::{ready, Context, Poll};

pub const TAG: usize = 16;

/// How long a first packet's tag is remembered: at least half of this, at
/// most all of it (less only under a flood of new first packets, and making
/// those takes the knock's key). One sent again later than that starts a
/// handshake that can't be finished without the app's own keys, and ends.
const REPLAY_WINDOW: std::time::Duration = std::time::Duration::from_secs(3600);
const MOST_REMEMBERED: usize = 1 << 16;

/// The smallest datagram with a client's Initial QUIC takes (RFC 9000 14.1):
/// a smaller one it drops, so it says nothing of how a connection knocked
pub const MIN_INITIAL: usize = 1200;

/// An Initial's destination connection id, as the client chose it (20 bytes at most)
pub fn initial_dcid(p: &[u8]) -> Option<&[u8]> {
    let n = *p.get(5)? as usize;
    if !is_initial(p) || n > 20 {
        return None;
    }
    p.get(6..6 + n)
}

/// A record with room for `most`: when full, the oldest goes (never all of
/// it at once, so a flood of new ones only pushes out the oldest)
pub struct Recent<K, V> {
    map: std::collections::HashMap<K, V>,
    order: std::collections::VecDeque<K>,
    most: usize,
}

impl<K: std::hash::Hash + Eq + Clone, V> Recent<K, V> {
    pub fn new(most: usize) -> Self {
        Self { map: Default::default(), order: Default::default(), most: most.max(1) }
    }

    pub fn get(&self, k: &K) -> Option<&V> {
        self.map.get(k)
    }

    /// `v` for `k`; one there already stays as it was when `first` (the
    /// first word wins), else takes `v` (its place in the order kept)
    pub fn put(&mut self, k: K, v: V, first: bool) {
        if let Some(had) = self.map.get_mut(&k) {
            if !first {
                *had = v;
            }
            return;
        }
        while self.map.len() >= self.most {
            let Some(old) = self.order.pop_front() else { break };
            self.map.remove(&old);
        }
        self.order.push_back(k.clone());
        self.map.insert(k, v);
    }

    pub fn len(&self) -> usize {
        self.map.len()
    }

    pub fn is_empty(&self) -> bool {
        self.map.is_empty()
    }
}

/// A QUIC version 1 Initial: a long header (its first bit, never greased),
/// type 0, version 1 (RFC 9000 17.2.2)
pub fn is_initial(p: &[u8]) -> bool {
    p.len() >= 5 && p[0] & 0x80 != 0 && p[0] & 0x30 == 0 && p[1..5] == [0, 0, 0, 1]
}

/// The tags of first packets taken lately (two halves, turned every half
/// window, or when the newer is full)
pub struct Replays {
    halves: std::sync::Mutex<(std::collections::HashSet<[u8; TAG]>, std::collections::HashSet<[u8; TAG]>, std::time::Instant)>,
}

impl Replays {
    pub fn new() -> Arc<Self> {
        Arc::new(Self { halves: std::sync::Mutex::new((Default::default(), Default::default(), std::time::Instant::now())) })
    }

    /// true the first time this tag comes; remembered from then on
    pub fn first(&self, tag: &[u8]) -> bool {
        let Ok(t) = <[u8; TAG]>::try_from(tag) else { return false };
        let mut g = self.halves.lock().unwrap();
        let (newer, older, since) = &mut *g;
        if since.elapsed() >= REPLAY_WINDOW / 2 || newer.len() >= MOST_REMEMBERED / 2 {
            *older = std::mem::take(newer);
            *since = std::time::Instant::now();
        }
        if newer.contains(&t) || older.contains(&t) {
            return false;
        }
        newer.insert(t);
        true
    }
}

fn derive_bytes(salt: &[u8], ikm: &[u8]) -> [u8; 32] {
    let prk = ring::hkdf::Salt::new(ring::hkdf::HKDF_SHA256, salt).extract(ikm);
    let mut k = [0u8; 32];
    prk.expand(&[b"zirah-remote knock key"], ring::hkdf::HKDF_SHA256)
        .and_then(|okm| okm.fill(&mut k))
        .expect("32 bytes from HKDF");
    k
}

fn derive(salt: &[u8], ikm: &[u8]) -> hmac::Key {
    key_of(&derive_bytes(salt, ikm))
}

/// A knock key from its 32 bytes (a relay's, as KEYS gives them: relay.rs)
pub fn key_of(bytes: &[u8; 32]) -> hmac::Key {
    hmac::Key::new(hmac::HMAC_SHA256, bytes)
}

/// The key of a paired app's knock: from the Zirah's own Ed25519 key
pub fn paired_key(zirah_ed25519: &[u8; 32]) -> hmac::Key {
    derive(b"zirah-remote knock v1", zirah_ed25519)
}

/// The key every app knows, taken only while pairing is open
pub fn pairing_key() -> hmac::Key {
    derive(b"zirah-remote knock pairing v1", b"")
}

/// A pairing's own knock key: from the secret the Zirah gave that app
pub fn own_key(secret: &[u8; 32]) -> hmac::Key {
    derive(b"zirah-remote knock own v1", secret)
}

/// A relay knock key's bytes (CONTRACT.md "Through a relay"): what tags an
/// app's packets through a relay (the relay checks them, so it knows it),
/// never what knocks on the Zirah directly, and the other way round. `ikm`
/// is the Zirah's Ed25519 key for now; a pairing's own secret once there is one.
pub fn relay_key_bytes(ikm: &[u8]) -> [u8; 32] {
    derive_bytes(b"zirah-remote knock relay v1", ikm)
}

pub fn relay_key(ikm: &[u8]) -> hmac::Key {
    key_of(&relay_key_bytes(ikm))
}

/// The knock on a Zirah's link to its relay: from the relay's Ed25519 key,
/// which only the Zirahs given it know, so the relay's port is silent to
/// everyone else (its link packets are tagged as an app's are)
pub fn link_key(relay_ed25519: &[u8; 32]) -> hmac::Key {
    derive(b"zirah-relay knock v1", relay_ed25519)
}

#[cfg(test)]
thread_local! {
    /// The tests: how many HMACs this thread made
    static SIGNED: std::cell::Cell<usize> = const { std::cell::Cell::new(0) };
}

pub(crate) fn tag(key: &hmac::Key, data: &[u8]) -> [u8; TAG] {
    #[cfg(test)]
    SIGNED.with(|c| c.set(c.get() + 1));
    let t = hmac::sign(key, data);
    let mut out = [0u8; TAG];
    out.copy_from_slice(&t.as_ref()[..TAG]);
    out
}

pub(crate) fn tagged(keys: &[hmac::Key], data: &[u8], t: &[u8]) -> bool {
    which(keys, data, t).is_some()
}

/// Which of `keys` tagged `data` (its place in the list), if one did
pub fn which(keys: &[hmac::Key], data: &[u8], t: &[u8]) -> Option<usize> {
    keys.iter().position(|k| crate::keys::same(&tag(k, data), t))
}

/// What a key in a door's list is
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Which {
    /// From the Zirah's public key (paired_key, or its relay key): taken
    /// only while a pairing still knocks the old way
    Public,
    /// The one every app knows: only while pairing is open
    Pairing,
    /// A pairing's own (own_key, or its relay key): that app's, by its Ed25519 key
    Own([u8; 32]),
}

/// The keys a door takes, each with what it is (door.rs makes the list)
#[derive(Default)]
pub struct Keys {
    keys: Vec<hmac::Key>,
    what: Vec<Which>,
    /// Keys that no longer take a first packet, only the later packets of
    /// the connections they're kept for (their addresses as QUIC sees them:
    /// a UDP source, a TCP connection's, a relay's flow), and only until
    /// then: the pairing key for a little while once pairing has closed, so
    /// the pairing connection can finish (its app says it kept its knock
    /// secret on it: door.rs knock_at_pairing); the public one for the
    /// connections it let in while a pairing still knocked that way
    after: Vec<(hmac::Key, Which, std::time::Instant, Vec<std::net::SocketAddr>)>,
}

impl Keys {
    pub fn new(list: Vec<(hmac::Key, Which)>) -> Self {
        let (keys, what) = list.into_iter().unzip();
        Self { keys, what, after: Vec::new() }
    }

    /// With `key` kept for the later packets of the connections at `at`
    /// alone, until `until` (none: for nobody)
    pub fn with_after(mut self, key: hmac::Key, which: Which, until: std::time::Instant, at: Vec<std::net::SocketAddr>) -> Self {
        if !at.is_empty() {
            self.after.push((key, which, until, at));
        }
        self
    }

    /// A later packet (never a first one: the caller says it isn't an
    /// Initial) from `from`: tried with a key kept for the connection there
    /// alone, while it's kept (none for anywhere else, so a stranger who
    /// knows the key gets nothing by it)
    pub fn find_after(&self, data: &[u8], t: &[u8], from: &std::net::SocketAddr) -> Option<Which> {
        let now = std::time::Instant::now();
        self.after
            .iter()
            .filter(|(_, _, until, at)| now < *until && at.contains(from))
            .find(|(k, _, _, _)| crate::keys::same(&tag(k, data), t))
            .map(|(_, w, _, _)| *w)
    }

    /// Which key tagged a packet from `from` (where its key was, likely:
    /// `hint`): find(), and for a later packet (`later`: not a QUIC Initial)
    /// a key kept for the connection there (find_after) first. A kept key's
    /// match has no place in the list (usize::MAX)
    pub fn find_from(&self, data: &[u8], t: &[u8], hint: Option<usize>, from: &std::net::SocketAddr, later: bool) -> Option<(usize, Which)> {
        if later {
            if let Some(w) = self.find_after(data, t, from) {
                return Some((usize::MAX, w));
            }
        }
        self.find(data, t, hint)
    }

    pub fn len(&self) -> usize {
        self.keys.len()
    }

    pub fn is_empty(&self) -> bool {
        self.keys.is_empty()
    }

    pub fn what(&self) -> &[Which] {
        &self.what
    }

    /// Which key tagged `data`: the one at `hint` first (where the key its
    /// source knocked with was), so a later packet costs one HMAC; every key
    /// only for a stranger's (at most 2 + one for each pairing)
    pub fn find(&self, data: &[u8], t: &[u8], hint: Option<usize>) -> Option<(usize, Which)> {
        if let Some(i) = hint.filter(|i| *i < self.keys.len()) {
            if crate::keys::same(&tag(&self.keys[i], data), t) {
                return Some((i, self.what[i]));
            }
        }
        let i = self.keys.iter().enumerate().position(|(j, k)| Some(j) != hint && crate::keys::same(&tag(k, data), t))?;
        Some((i, self.what[i]))
    }
}

/// How many first packets' keys a door remembers (Knock::matched), and
/// sources' places (hints): the oldest go first
const MOST_MATCHED: usize = 4096;

pub enum Side {
    /// The app: tags what it sends
    App(hmac::Key),
    /// The Zirah: drops what isn't tagged with one of these
    Zirah(Arc<RwLock<Keys>>),
}

pub struct Knock {
    inner: Arc<dyn AsyncUdpSocket>,
    side: Side,
    /// The Zirah's side: first packets already taken (shared with tcp.rs)
    replays: Option<Arc<Replays>>,
    /// The app's side through a relay: what goes in front of each datagram
    /// (relay.rs: the relay's mark and the Zirah's id; the tag is the packet's)
    prefix: Vec<u8>,
    dropped: std::sync::atomic::AtomicU64,
    /// The app's side: datagrams that came back (any at all: the way is open)
    received: std::sync::atomic::AtomicU64,
    /// The Zirah's side: for each first packet (QUIC Initial) QUIC takes, by
    /// its source and connection id, what the key it was tagged with is
    /// (matched()), the first said for those kept
    matched: std::sync::Mutex<Recent<(std::net::SocketAddr, Vec<u8>), Which>>,
    /// and for each source, that key's place in the list: its later packets
    /// are tried with that one first (only ever a cost: never a door's word)
    hints: std::sync::Mutex<Recent<std::net::SocketAddr, usize>>,
}

impl fmt::Debug for Knock {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str("Knock")
    }
}

impl Knock {
    pub fn new(inner: Arc<dyn AsyncUdpSocket>, side: Side) -> Arc<Self> {
        Arc::new(Self { inner, side, replays: None, prefix: Vec::new(), dropped: Default::default(), received: Default::default(), matched: std::sync::Mutex::new(Recent::new(MOST_MATCHED)), hints: std::sync::Mutex::new(Recent::new(MOST_MATCHED)) })
    }

    /// The app's side, to a relay: `prefix` before each tagged datagram
    pub fn app_via(inner: Arc<dyn AsyncUdpSocket>, key: hmac::Key, prefix: Vec<u8>) -> Arc<Self> {
        Arc::new(Self { inner, side: Side::App(key), replays: None, prefix, dropped: Default::default(), received: Default::default(), matched: std::sync::Mutex::new(Recent::new(MOST_MATCHED)), hints: std::sync::Mutex::new(Recent::new(MOST_MATCHED)) })
    }

    /// The Zirah's side, dropping a first packet that came before
    pub fn guarded(inner: Arc<dyn AsyncUdpSocket>, keys: Arc<RwLock<Keys>>, replays: Arc<Replays>) -> Arc<Self> {
        Arc::new(Self { inner, side: Side::Zirah(keys), replays: Some(replays), prefix: Vec::new(), dropped: Default::default(), received: Default::default(), matched: std::sync::Mutex::new(Recent::new(MOST_MATCHED)), hints: std::sync::Mutex::new(Recent::new(MOST_MATCHED)) })
    }

    pub fn dropped(&self) -> u64 {
        self.dropped.load(std::sync::atomic::Ordering::Relaxed)
    }

    /// The app's side: whether anything came back yet
    pub fn received(&self) -> u64 {
        self.received.load(std::sync::atomic::Ordering::Relaxed)
    }

    /// The Zirah's side: what the key was that tagged the first packet from
    /// `from` with the connection id `dcid` (quinn's Incoming::orig_dst_cid,
    /// so the client's own, after a Retry too), so a door can tell how a
    /// connection knocked (a pairing that holds a secret of its own must not
    /// knock with the public one, nor with another's). None: not known (the
    /// oldest go once 4096 are kept), and then the door doesn't say
    pub fn matched(&self, from: &std::net::SocketAddr, dcid: &[u8]) -> Option<Which> {
        self.matched.lock().unwrap().get(&(*from, dcid.to_vec())).copied()
    }
}

impl AsyncUdpSocket for Knock {
    fn create_io_poller(self: Arc<Self>) -> Pin<Box<dyn UdpPoller>> {
        self.inner.clone().create_io_poller()
    }

    fn try_send(&self, t: &Transmit) -> io::Result<()> {
        let key = match &self.side {
            Side::Zirah(_) => return self.inner.try_send(t),
            Side::App(k) => k,
        };
        // Each datagram of a batch (GSO) gets its own tag (and prefix): segments
        // grow by TAG (and the prefix's length)
        let seg = t.segment_size.unwrap_or(t.contents.len()).max(1);
        let more = TAG + self.prefix.len();
        let mut buf = Vec::with_capacity(t.contents.len() + (t.contents.len() / seg + 1) * more);
        for chunk in t.contents.chunks(seg) {
            buf.extend_from_slice(&self.prefix);
            buf.extend_from_slice(chunk);
            buf.extend_from_slice(&tag(key, chunk));
        }
        let out = Transmit {
            destination: t.destination,
            ecn: t.ecn,
            contents: &buf,
            segment_size: t.segment_size.map(|s| s + more),
            src_ip: t.src_ip,
        };
        self.inner.try_send(&out)
    }

    fn poll_recv(&self, cx: &mut Context, bufs: &mut [IoSliceMut<'_>], meta: &mut [RecvMeta]) -> Poll<io::Result<usize>> {
        let keys = match &self.side {
            Side::App(_) => {
                let r = self.inner.poll_recv(cx, bufs, meta);
                if let Poll::Ready(Ok(n)) = &r {
                    self.received.fetch_add(*n as u64, std::sync::atomic::Ordering::Relaxed);
                }
                return r;
            }
            Side::Zirah(k) => k,
        };
        loop {
            let n = ready!(self.inner.poll_recv(cx, bufs, meta))?;
            let keys = keys.read().unwrap();
            let mut kept = 0;
            for i in 0..n {
                let m = meta[i];
                let stride = m.stride.max(1);
                // (the key its source knocked with, tried first)
                let hint = self.hints.lock().unwrap().get(&m.addr).copied();
                let (w, first) = {
                    let buf = &mut bufs[i][..m.len];
                    // Datagrams of a batch (GRO) one by one: the tagged ones moved
                    // up, the rest dropped (all but the last are full size, so
                    // what's kept still is)
                    let (mut r, mut w, mut first) = (0usize, 0usize, 0usize);
                    while r < m.len {
                        let end = (r + stride).min(m.len);
                        let fresh = |p: &[u8], t: &[u8]| !is_initial(p) || self.replays.as_ref().is_none_or(|rp| rp.first(t));
                        let by = if end - r > TAG {
                            let p = &buf[r..end - TAG];
                            keys.find_from(p, &buf[end - TAG..end], hint, &m.addr, !is_initial(p))
                        } else {
                            None
                        };
                        if let Some(by) = by.filter(|_| fresh(&buf[r..end - TAG], &buf[end - TAG..end])) {
                            let len = end - r - TAG;
                            // (only what QUIC takes says how a connection knocked: a
                            // smaller one, anyone who has a key could send from
                            // anywhere, and no connection comes of it)
                            if let Some(dcid) = initial_dcid(&buf[r..end - TAG]).filter(|_| len >= MIN_INITIAL) {
                                self.matched.lock().unwrap().put((m.addr, dcid.to_vec()), by.1, true);
                                if by.0 != usize::MAX {
                                    self.hints.lock().unwrap().put(m.addr, by.0, false);
                                }
                            }
                            buf.copy_within(r..r + len, w);
                            if first == 0 {
                                first = len;
                            }
                            w += len;
                        } else {
                            self.dropped.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
                        }
                        r = end;
                    }
                    (w, first)
                };
                if w == 0 {
                    continue;
                }
                if kept != i {
                    let (a, b) = bufs.split_at_mut(i);
                    a[kept][..w].copy_from_slice(&b[0][..w]);
                }
                let mut mm = m;
                mm.len = w;
                mm.stride = first.max(1);
                meta[kept] = mm;
                kept += 1;
            }
            if kept > 0 {
                return Poll::Ready(Ok(kept));
            }
            // (all dropped: wait for more; the inner socket's poll registered us)
        }
    }

    fn local_addr(&self) -> io::Result<std::net::SocketAddr> {
        self.inner.local_addr()
    }

    fn max_transmit_segments(&self) -> usize {
        self.inner.max_transmit_segments()
    }

    fn max_receive_segments(&self) -> usize {
        self.inner.max_receive_segments()
    }

    fn may_fragment(&self) -> bool {
        self.inner.may_fragment()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_first_packet_only_once() {
        let r = Replays::new();
        let mut initial = vec![0xc3, 0, 0, 0, 1];
        initial.extend_from_slice(&[9u8; 40]);
        assert!(is_initial(&initial));
        // (greased: the fixed bit off is still an Initial)
        let mut greased = initial.clone();
        greased[0] &= !0x40;
        assert!(is_initial(&greased));
        assert!(!is_initial(&[0x43, 1, 2, 3, 4, 5]), "a short header");
        assert!(!is_initial(&[0xe3, 0, 0, 0, 1, 5]), "a Handshake packet");
        assert!(!is_initial(&[0xc3, 0, 0, 0, 2, 5]), "another version");
        let k = paired_key(&[5u8; 32]);
        let t = tag(&k, &initial);
        assert!(r.first(&t));
        assert!(!r.first(&t), "the same again");
        assert!(r.first(&tag(&k, &greased)));
        assert!(!r.first(&[1u8; 3]), "not a tag");
    }

    #[tokio::test]
    async fn the_udp_door_takes_a_first_packet_once() {
        let k = paired_key(&[6u8; 32]);
        let keys = Arc::new(RwLock::new(Keys::new(vec![(paired_key(&[6u8; 32]), Which::Public)])));
        let std_socket = std::net::UdpSocket::bind("127.0.0.1:0").unwrap();
        let at = std_socket.local_addr().unwrap();
        let inner = quinn::Runtime::wrap_udp_socket(&quinn::TokioRuntime, std_socket).unwrap();
        let door = Knock::guarded(inner, keys, Replays::new());
        let them = tokio::net::UdpSocket::bind("127.0.0.1:0").await.unwrap();
        let tagged_one = |p: &[u8]| [p, tag(&k, p).as_slice()].concat();
        let mut initial = vec![0xc0, 0, 0, 0, 1];
        initial.extend_from_slice(&[3u8; 40]);
        // The same Initial twice (recorded, sent again), the same short-header
        // packet twice (QUIC itself drops that one), and a new Initial
        for d in [&initial[..], &initial[..], b"\x41 a later packet", b"\x41 a later packet"] {
            them.send_to(&tagged_one(d), at).await.unwrap();
        }
        let mut second = initial.clone();
        second[6] = 4;
        them.send_to(&tagged_one(&second), at).await.unwrap();
        let mut got = Vec::new();
        while got.len() < 4 {
            let n = tokio::time::timeout(std::time::Duration::from_secs(2), std::future::poll_fn(|cx| {
                let mut b = [[0u8; 2048]; 4];
                let [b0, b1, b2, b3] = &mut b;
                let mut bufs = [IoSliceMut::new(b0), IoSliceMut::new(b1), IoSliceMut::new(b2), IoSliceMut::new(b3)];
                let mut meta = [RecvMeta::default(); 4];
                door.poll_recv(cx, &mut bufs, &mut meta).map(|r| {
                    let n = r.unwrap();
                    (0..n).map(|i| bufs[i][..meta[i].len].to_vec()).collect::<Vec<_>>()
                })
            }))
            .await
            .expect("they came");
            got.extend(n);
        }
        assert_eq!(got, vec![initial.clone(), b"\x41 a later packet".to_vec(), b"\x41 a later packet".to_vec(), second]);
        assert_eq!(door.dropped(), 1);
    }

    fn signed() -> usize {
        SIGNED.with(|c| c.get())
    }

    #[test]
    fn keys_say_what_they_are() {
        let (a, b) = ([1u8; 32], [2u8; 32]);
        let keys = Keys::new(vec![
            (paired_key(&[9u8; 32]), Which::Public),
            (pairing_key(), Which::Pairing),
            (own_key(&[11u8; 32]), Which::Own(a)),
            (own_key(&[12u8; 32]), Which::Own(b)),
        ]);
        let p = b"a packet";
        let t = tag(&own_key(&[12u8; 32]), p);
        // A stranger's tag tries every key; b's own is found, and by its place
        // next time with one HMAC (a place that's another key's now: all again)
        let n = signed();
        assert_eq!(keys.find(p, &[0u8; TAG], None), None);
        assert_eq!(signed() - n, 4);
        assert_eq!(keys.find(p, &t, None), Some((3, Which::Own(b))));
        let n = signed();
        assert_eq!(keys.find(p, &t, Some(3)), Some((3, Which::Own(b))));
        assert_eq!(signed() - n, 1);
        assert_eq!(keys.find(p, &t, Some(0)), Some((3, Which::Own(b))));
        assert_eq!(keys.find(p, &t, Some(99)), Some((3, Which::Own(b))));
        // The public key's and the pairing key's say so
        assert_eq!(keys.find(p, &tag(&paired_key(&[9u8; 32]), p), None), Some((0, Which::Public)));
        assert_eq!(keys.find(p, &tag(&pairing_key(), p), None), Some((1, Which::Pairing)));
        // Own keys differ from the public one made of the same bytes, and from the relay's
        assert_ne!(tag(&own_key(&[9u8; 32]), p), tag(&paired_key(&[9u8; 32]), p));
        assert_ne!(tag(&own_key(&[9u8; 32]), p), tag(&relay_key(&[9u8; 32]), p));
        // A list without the public key: its tag is nobody's
        let closed = Keys::new(vec![(own_key(&[11u8; 32]), Which::Own(a))]);
        assert_eq!(closed.find(p, &tag(&paired_key(&[9u8; 32]), p), None), None);
    }

    #[test]
    fn a_key_kept_for_later_packets_only() {
        // Pairing closed: the pairing key takes no first packet any more, and
        // only the later packets of the connection it's kept for, for a while
        let soon = std::time::Instant::now() + std::time::Duration::from_secs(20);
        let (here, there): (std::net::SocketAddr, std::net::SocketAddr) = ("127.0.0.1:5000".parse().unwrap(), "127.0.0.1:5001".parse().unwrap());
        let keys = Keys::new(vec![(paired_key(&[9u8; 32]), Which::Public)]).with_after(pairing_key(), Which::Pairing, soon, vec![here]);
        let p = b"a later packet";
        let t = tag(&pairing_key(), p);
        assert_eq!(keys.find(p, &t, None), None, "never in the list itself");
        assert_eq!(keys.find_from(p, &t, None, &here, true), Some((usize::MAX, Which::Pairing)));
        // Not for a first packet (an Initial), nor from anywhere else (whatever it knocked with)
        assert_eq!(keys.find_from(p, &t, None, &here, false), None);
        assert_eq!(keys.find_from(p, &t, None, &there, true), None);
        // Another's own key still works as before, and costs it one HMAC
        let pt = tag(&paired_key(&[9u8; 32]), p);
        let n = signed();
        assert_eq!(keys.find_from(p, &pt, Some(0), &there, true), Some((0, Which::Public)));
        assert_eq!(signed() - n, 1);
        // Once its time is over: nobody's; kept for no connection: nobody's
        let over = Keys::new(Vec::new()).with_after(pairing_key(), Which::Pairing, std::time::Instant::now(), vec![here]);
        assert_eq!(over.find_from(p, &t, None, &here, true), None);
        let none = Keys::new(Vec::new()).with_after(pairing_key(), Which::Pairing, soon, Vec::new());
        assert_eq!(none.find_from(p, &t, None, &here, true), None);
    }

    #[tokio::test]
    async fn the_udp_door_keeps_the_pairing_connection_after_closing() {
        let keys = Arc::new(RwLock::new(Keys::new(vec![(paired_key(&[6u8; 32]), Which::Public), (pairing_key(), Which::Pairing)])));
        let std_socket = std::net::UdpSocket::bind("127.0.0.1:0").unwrap();
        let at = std_socket.local_addr().unwrap();
        let inner = quinn::Runtime::wrap_udp_socket(&quinn::TokioRuntime, std_socket).unwrap();
        let door = Knock::guarded(inner, keys.clone(), Replays::new());
        let (app, stranger) = (tokio::net::UdpSocket::bind("127.0.0.1:0").await.unwrap(), tokio::net::UdpSocket::bind("127.0.0.1:0").await.unwrap());
        let next = || {
            tokio::time::timeout(std::time::Duration::from_millis(400), std::future::poll_fn(|cx| {
                let mut b = [0u8; 2048];
                let mut bufs = [IoSliceMut::new(&mut b)];
                let mut meta = [RecvMeta::default(); 1];
                door.poll_recv(cx, &mut bufs, &mut meta).map(|r| r.map(|_| meta[0].addr).unwrap())
            }))
        };
        let tagged = |p: &[u8]| [p, &tag(&pairing_key(), p)[..]].concat();
        let mut initial = vec![0xc0, 0, 0, 0, 1];
        initial.extend_from_slice(&[3u8; 40]);
        // The app pairs while pairing is open
        app.send_to(&tagged(&initial), at).await.unwrap();
        assert_eq!(next().await.ok(), Some(app.local_addr().unwrap()));
        // Pairing closed: the pairing key only for later packets of its connection
        let until = std::time::Instant::now() + std::time::Duration::from_secs(20);
        *keys.write().unwrap() = Keys::new(vec![(paired_key(&[6u8; 32]), Which::Public)]).with_after(pairing_key(), Which::Pairing, until, vec![app.local_addr().unwrap()]);
        let later = [0x41u8, 7, 7, 7, 7, 7, 7, 7, 7];
        app.send_to(&tagged(&later), at).await.unwrap();
        assert_eq!(next().await.ok(), Some(app.local_addr().unwrap()), "its connection goes on");
        // A new first packet with it: dropped, from the app or anyone; a stranger's later packet too
        let mut again = initial.clone();
        again[6] = 4;
        app.send_to(&tagged(&again), at).await.unwrap();
        stranger.send_to(&tagged(&later), at).await.unwrap();
        assert!(next().await.is_err(), "nothing taken");
        assert_eq!(door.dropped(), 2);
    }

    #[test]
    fn a_stranger_costs_one_hmac_a_key_at_most() {
        // 256 pairings, the public key and the pairing one: a stranger's
        // packet 258 HMACs, at most; a paired app's later packets one
        let mut list = vec![(paired_key(&[9u8; 32]), Which::Public), (pairing_key(), Which::Pairing)];
        for i in 0..256u32 {
            let mut s = [0u8; 32];
            s[..4].copy_from_slice(&i.to_be_bytes());
            list.push((own_key(&s), Which::Own(s)));
        }
        let keys = Keys::new(list);
        let p = vec![0xc0u8; 1200];
        let n = signed();
        let at = std::time::Instant::now();
        assert_eq!(keys.find(&p, &[7u8; TAG], None), None);
        let took = at.elapsed();
        assert_eq!(signed() - n, 258);
        let mut s = [0u8; 32];
        s[..4].copy_from_slice(&200u32.to_be_bytes());
        let t = tag(&own_key(&s), &p);
        let (i, w) = keys.find(&p, &t, None).unwrap();
        assert_eq!(w, Which::Own(s));
        let n = signed();
        assert_eq!(keys.find(&p, &t, Some(i)), Some((i, w)));
        assert_eq!(signed() - n, 1);
        // (a debug build's HMACs over 1200 bytes, all 258: well under a second)
        assert!(took < std::time::Duration::from_secs(1), "{took:?}");
    }

    #[test]
    fn one_replay_record_for_every_key() {
        // The record is of tags: a first packet sent again is dropped whichever
        // key tagged it, and whichever way in (UDP, TCP, the relay) took it first
        let r = Replays::new();
        let mut initial = vec![0xc3, 0, 0, 0, 1];
        initial.extend_from_slice(&[8u8; 40]);
        let own = tag(&own_key(&[3u8; 32]), &initial);
        let public = tag(&paired_key(&[3u8; 32]), &initial);
        assert!(r.first(&own));
        assert!(!r.first(&own));
        assert!(r.first(&public));
        assert!(!r.first(&public));
    }

    #[tokio::test]
    async fn the_udp_door_says_which_key_knocked() {
        let app = [4u8; 32];
        let keys = Arc::new(RwLock::new(Keys::new(vec![(paired_key(&[6u8; 32]), Which::Public), (own_key(&[5u8; 32]), Which::Own(app))])));
        let std_socket = std::net::UdpSocket::bind("127.0.0.1:0").unwrap();
        let at = std_socket.local_addr().unwrap();
        let inner = quinn::Runtime::wrap_udp_socket(&quinn::TokioRuntime, std_socket).unwrap();
        let door = Knock::guarded(inner, keys.clone(), Replays::new());
        let (one, two) = (tokio::net::UdpSocket::bind("127.0.0.1:0").await.unwrap(), tokio::net::UdpSocket::bind("127.0.0.1:0").await.unwrap());
        // (as QUIC sends them: 1200 bytes at least; a connection id of 3 bytes)
        let mut initial = vec![0xc0, 0, 0, 0, 1];
        initial.extend_from_slice(&[3u8; MIN_INITIAL]);
        let mut other = initial.clone();
        other[6] = 9;
        one.send_to(&[&initial[..], &tag(&own_key(&[5u8; 32]), &initial)].concat(), at).await.unwrap();
        two.send_to(&[&other[..], &tag(&paired_key(&[6u8; 32]), &other)].concat(), at).await.unwrap();
        for _ in 0..2 {
            tokio::time::timeout(std::time::Duration::from_secs(2), std::future::poll_fn(|cx| {
                let mut b = [0u8; 2048];
                let mut bufs = [IoSliceMut::new(&mut b)];
                let mut meta = [RecvMeta::default(); 1];
                door.poll_recv(cx, &mut bufs, &mut meta).map(|r| r.unwrap())
            }))
            .await
            .expect("it came");
        }
        assert_eq!(door.matched(&one.local_addr().unwrap(), &[3, 3, 3]), Some(Which::Own(app)));
        assert_eq!(door.matched(&two.local_addr().unwrap(), &[9, 3, 3]), Some(Which::Public));
        assert_eq!(door.matched(&two.local_addr().unwrap(), &[3, 3, 3]), None, "by its connection id too");
        // The public key gone from the list (no pairing knocks that way now): its packets are dropped
        *keys.write().unwrap() = Keys::new(vec![(own_key(&[5u8; 32]), Which::Own(app))]);
        let mut third = initial.clone();
        third[6] = 10;
        two.send_to(&[&third[..], &tag(&paired_key(&[6u8; 32]), &third)].concat(), at).await.unwrap();
        let got = tokio::time::timeout(std::time::Duration::from_millis(400), std::future::poll_fn(|cx| {
            let mut b = [0u8; 2048];
            let mut bufs = [IoSliceMut::new(&mut b)];
            let mut meta = [RecvMeta::default(); 1];
            door.poll_recv(cx, &mut bufs, &mut meta).map(|r| r.unwrap())
        }))
        .await;
        assert!(got.is_err(), "dropped");
        assert_eq!(door.dropped(), 1);
    }

    /// `want` datagrams through the door (2 s at most): all that were sent
    async fn drain(door: &Arc<Knock>, want: usize) -> usize {
        let mut n = 0;
        while n < want {
            let Ok(k) = tokio::time::timeout(std::time::Duration::from_secs(2), std::future::poll_fn(|cx| {
            let mut b = [0u8; 2048];
            let mut bufs = [IoSliceMut::new(&mut b)];
            let mut meta = [RecvMeta::default(); 1];
                door.poll_recv(cx, &mut bufs, &mut meta).map(|r| r.unwrap())
            }))
            .await
            else {
                break;
            };
            n += k;
        }
        n
    }

    #[tokio::test]
    async fn nobody_writes_over_how_an_app_knocked() {
        // All own, pairing open: the pairing key (everyone's) is in the list,
        // and another paired app has a key too (security review M1)
        let (app, other) = ([4u8; 32], [8u8; 32]);
        let (own, others) = (own_key(&[5u8; 32]), own_key(&[6u8; 32]));
        let keys = Arc::new(RwLock::new(Keys::new(vec![(own_key(&[5u8; 32]), Which::Own(app)), (own_key(&[6u8; 32]), Which::Own(other)), (pairing_key(), Which::Pairing)])));
        let std_socket = std::net::UdpSocket::bind("127.0.0.1:0").unwrap();
        let at = std_socket.local_addr().unwrap();
        let inner = quinn::Runtime::wrap_udp_socket(&quinn::TokioRuntime, std_socket).unwrap();
        let door = Knock::guarded(inner, keys.clone(), Replays::new());
        let victim = tokio::net::UdpSocket::bind("127.0.0.1:0").await.unwrap();
        let from = victim.local_addr().unwrap();
        // (an Initial with an 8-byte connection id, `n` in it, padded as QUIC's)
        let initial = |id: u64, size: usize| {
            let mut p = vec![0xc0u8, 0, 0, 0, 1, 8];
            p.extend_from_slice(&id.to_be_bytes());
            p.resize(size, 0);
            p
        };
        let dcid = 7u64.to_be_bytes();
        victim.send_to(&[&initial(7, 1200)[..], &tag(&own, &initial(7, 1200))].concat(), at).await.unwrap();
        assert_eq!(drain(&door, 1).await, 1);
        assert_eq!(door.matched(&from, &dcid), Some(Which::Own(app)));
        // (1) small Initials from its address, tagged with the pairing key: QUIC
        // takes none of them, and nothing is written (the reviewer's 21 bytes too)
        let mut tiny = vec![0xc0u8, 0, 0, 0, 1];
        tiny.extend_from_slice(&0u32.to_be_bytes());
        victim.send_to(&[&tiny[..], &tag(&pairing_key(), &tiny)].concat(), at).await.unwrap();
        for size in [21, 1199] {
            let p = initial(7, size);
            victim.send_to(&[&p[..], &tag(&pairing_key(), &p)].concat(), at).await.unwrap();
        }
        assert_eq!(drain(&door, 3).await, 3, "passed on: QUIC drops them");
        assert_eq!(door.matched(&from, &dcid), Some(Which::Own(app)), "small ones write nothing");
        // (2) whole ones from its address: with another connection id, a record
        // of their own; with its (seen on the way), the first word stays
        let p = initial(9, 1200);
        victim.send_to(&[&p[..], &tag(&pairing_key(), &p)].concat(), at).await.unwrap();
        let mut same = initial(7, 1250);
        same[20] = 1;
        victim.send_to(&[&same[..], &tag(&others, &same)].concat(), at).await.unwrap();
        assert_eq!(drain(&door, 2).await, 2);
        assert_eq!(door.matched(&from, &dcid), Some(Which::Own(app)), "its own stays");
        assert_eq!(door.matched(&from, &9u64.to_be_bytes()), Some(Which::Pairing));
        // (3) a flood of new ones past what's kept: the oldest go, the rest stay
        // (never all at once); its own one then unknown, never the flood's key
        let flood = tokio::net::UdpSocket::bind("127.0.0.1:0").await.unwrap();
        for n in 0..MOST_MATCHED as u64 {
            let p = initial(1_000_000 + n, 1200);
            flood.send_to(&[&p[..], &tag(&pairing_key(), &p)].concat(), at).await.unwrap();
            if n % 64 == 63 {
                assert_eq!(drain(&door, 64).await, 64);
            }
        }
        assert_eq!(door.matched(&from, &dcid), None, "the oldest went");
        let last = (1_000_000 + MOST_MATCHED as u64 - 1).to_be_bytes();
        assert_eq!(door.matched(&flood.local_addr().unwrap(), &last), Some(Which::Pairing), "the newest stay");
        let first = 1_000_000u64.to_be_bytes();
        assert_eq!(door.matched(&flood.local_addr().unwrap(), &first), Some(Which::Pairing), "not all cleared");
    }

    #[test]
    fn the_oldest_go_first() {
        let mut r = Recent::new(3);
        for k in 0..3 {
            r.put(k, k * 10, true);
        }
        r.put(0, 99, true);
        assert_eq!(r.get(&0), Some(&0), "the first word stays");
        r.put(1, 11, false);
        assert_eq!(r.get(&1), Some(&11), "or is replaced, when asked");
        r.put(3, 30, true);
        assert_eq!((r.get(&0), r.get(&1), r.get(&3), r.len()), (None, Some(&11), Some(&30), 3));
    }

    #[test]
    fn an_initials_connection_id() {
        let mut p = vec![0xc0u8, 0, 0, 0, 1, 4, 1, 2, 3, 4, 0];
        assert_eq!(initial_dcid(&p), Some(&[1u8, 2, 3, 4][..]));
        p[5] = 21;
        assert_eq!(initial_dcid(&p), None, "longer than QUIC's 20");
        p[5] = 9;
        assert_eq!(initial_dcid(&p), None, "cut short");
        assert_eq!(initial_dcid(&[0x40, 0, 0, 0, 1, 0]), None, "not an Initial");
    }

    #[test]
    fn tags() {
        let k = paired_key(&[7u8; 32]);
        let t = tag(&k, b"hello");
        assert!(tagged(&[pairing_key(), paired_key(&[7u8; 32])], b"hello", &t));
        assert!(!tagged(&[pairing_key()], b"hello", &t));
        assert!(!tagged(&[k], b"hellp", &t));
    }
}
