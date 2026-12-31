//! Silent to strangers (pick S4): every UDP datagram from the app ends in a
//! 16-byte tag, HMAC-SHA-256 of the datagram under a key only a computer
//! paired with this Zirah has (made from the Zirah's own Ed25519 key, which
//! the app saved at pairing). The Zirah drops anything else before QUIC sees
//! it, so a scan of the port gets no answer at all, and strangers cost no
//! handshake work. While the pairing window is open (5 minutes, started on
//! the Zirah), a second key that every app knows is taken as well: an app
//! that isn't paired yet has no other.
//!
//! A tag is the same each time the same datagram is sent, so a recorded one
//! can be sent again by anyone: a first packet (a QUIC Initial) already taken
//! is dropped when it comes again (Replays, over UDP and TCP), so nobody can
//! make the Zirah start handshakes with packets they only recorded.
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

fn derive(salt: &[u8], ikm: &[u8]) -> hmac::Key {
    let prk = ring::hkdf::Salt::new(ring::hkdf::HKDF_SHA256, salt).extract(ikm);
    let mut k = [0u8; 32];
    prk.expand(&[b"zirah-remote knock key"], ring::hkdf::HKDF_SHA256)
        .and_then(|okm| okm.fill(&mut k))
        .expect("32 bytes from HKDF");
    hmac::Key::new(hmac::HMAC_SHA256, &k)
}

/// The key of a paired app's knock: from the Zirah's own Ed25519 key
pub fn paired_key(zirah_ed25519: &[u8; 32]) -> hmac::Key {
    derive(b"zirah-remote knock v1", zirah_ed25519)
}

/// The key every app knows, taken only while pairing is open
pub fn pairing_key() -> hmac::Key {
    derive(b"zirah-remote knock pairing v1", b"")
}

pub(crate) fn tag(key: &hmac::Key, data: &[u8]) -> [u8; TAG] {
    let t = hmac::sign(key, data);
    let mut out = [0u8; TAG];
    out.copy_from_slice(&t.as_ref()[..TAG]);
    out
}

pub(crate) fn tagged(keys: &[hmac::Key], data: &[u8], t: &[u8]) -> bool {
    keys.iter().any(|k| crate::keys::same(&tag(k, data), t))
}

pub enum Side {
    /// The app: tags what it sends
    App(hmac::Key),
    /// The Zirah: drops what isn't tagged with one of these
    Zirah(Arc<RwLock<Vec<hmac::Key>>>),
}

pub struct Knock {
    inner: Arc<dyn AsyncUdpSocket>,
    side: Side,
    /// The Zirah's side: first packets already taken (shared with tcp.rs)
    replays: Option<Arc<Replays>>,
    dropped: std::sync::atomic::AtomicU64,
    /// The app's side: datagrams that came back (any at all: the way is open)
    received: std::sync::atomic::AtomicU64,
}

impl fmt::Debug for Knock {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str("Knock")
    }
}

impl Knock {
    pub fn new(inner: Arc<dyn AsyncUdpSocket>, side: Side) -> Arc<Self> {
        Arc::new(Self { inner, side, replays: None, dropped: Default::default(), received: Default::default() })
    }

    /// The Zirah's side, dropping a first packet that came before
    pub fn guarded(inner: Arc<dyn AsyncUdpSocket>, keys: Arc<RwLock<Vec<hmac::Key>>>, replays: Arc<Replays>) -> Arc<Self> {
        Arc::new(Self { inner, side: Side::Zirah(keys), replays: Some(replays), dropped: Default::default(), received: Default::default() })
    }

    pub fn dropped(&self) -> u64 {
        self.dropped.load(std::sync::atomic::Ordering::Relaxed)
    }

    /// The app's side: whether anything came back yet
    pub fn received(&self) -> u64 {
        self.received.load(std::sync::atomic::Ordering::Relaxed)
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
        // Each datagram of a batch (GSO) gets its own tag: segments grow by TAG
        let seg = t.segment_size.unwrap_or(t.contents.len()).max(1);
        let mut buf = Vec::with_capacity(t.contents.len() + (t.contents.len() / seg + 1) * TAG);
        for chunk in t.contents.chunks(seg) {
            buf.extend_from_slice(chunk);
            buf.extend_from_slice(&tag(key, chunk));
        }
        let out = Transmit {
            destination: t.destination,
            ecn: t.ecn,
            contents: &buf,
            segment_size: t.segment_size.map(|s| s + TAG),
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
                let (w, first) = {
                    let buf = &mut bufs[i][..m.len];
                    // Datagrams of a batch (GRO) one by one: the tagged ones moved
                    // up, the rest dropped (all but the last are full size, so
                    // what's kept still is)
                    let (mut r, mut w, mut first) = (0usize, 0usize, 0usize);
                    while r < m.len {
                        let end = (r + stride).min(m.len);
                        let fresh = |p: &[u8], t: &[u8]| !is_initial(p) || self.replays.as_ref().is_none_or(|rp| rp.first(t));
                        if end - r > TAG && tagged(&keys, &buf[r..end - TAG], &buf[end - TAG..end]) && fresh(&buf[r..end - TAG], &buf[end - TAG..end]) {
                            let len = end - r - TAG;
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
        let keys = Arc::new(RwLock::new(vec![paired_key(&[6u8; 32])]));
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

    #[test]
    fn tags() {
        let k = paired_key(&[7u8; 32]);
        let t = tag(&k, b"hello");
        assert!(tagged(&[pairing_key(), paired_key(&[7u8; 32])], b"hello", &t));
        assert!(!tagged(&[pairing_key()], b"hello", &t));
        assert!(!tagged(&[k], b"hellp", &t));
    }
}
