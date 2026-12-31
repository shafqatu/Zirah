//! Silent to strangers (pick S4): every UDP datagram from the app ends in a
//! 16-byte tag, HMAC-SHA-256 of the datagram under a key only a computer
//! paired with this Zirah has (made from the Zirah's own Ed25519 key, which
//! the app saved at pairing). The Zirah drops anything else before QUIC sees
//! it, so a scan of the port gets no answer at all, and strangers cost no
//! handshake work. While the pairing window is open (5 minutes, started on
//! the Zirah), a second key that every app knows is taken as well: an app
//! that isn't paired yet has no other.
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
        Arc::new(Self { inner, side, dropped: Default::default(), received: Default::default() })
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
                        if end - r > TAG && tagged(&keys, &buf[r..end - TAG], &buf[end - TAG..end]) {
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
    fn tags() {
        let k = paired_key(&[7u8; 32]);
        let t = tag(&k, b"hello");
        assert!(tagged(&[pairing_key(), paired_key(&[7u8; 32])], b"hello", &t));
        assert!(!tagged(&[pairing_key()], b"hello", &t));
        assert!(!tagged(&[k], b"hellp", &t));
    }
}
