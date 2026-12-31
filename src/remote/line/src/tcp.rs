//! The same line over TCP (W1, the board "A network that blocks UDP"): for
//! networks that let through only what goes the web's way. Each QUIC packet
//! goes on one TCP connection after a 2-byte length (big-endian), tagged by
//! the knock exactly as on UDP, so the gate and the seal are the very same
//! ones: TLS 1.3 with X25519 + ML-KEM-768 and the keys saved at pairing,
//! inside QUIC. quinn sees a socket that sends and receives datagrams.
//!
//! On TCP a lost packet holds up the ones after it, so nothing waits behind
//! a full connection: when its queue is full (a few dozen packets, and on
//! Linux and macOS only a little unsent data in the system's own buffer:
//! TCP_NOTSENT_LOWAT) a packet is dropped, as a busy UDP path drops it.
//! QUIC's loss recovery and the line's rate then slow down: the picture
//! skips, never lags.
//!
//! The Zirah's side (`Server`) listens on a TCP port of its own (the
//! firewall sends TCP 443 there while Remote desktop is on, CONTRACT.md);
//! each connection's first packet must carry a knock tag within 5 seconds,
//! and any packet that doesn't ends that connection. At most 16 connections,
//! 4 from one address. The app's side (`Client`) is one connection to one
//! Zirah.
use crate::knock;
use quinn::udp::{RecvMeta, Transmit};
use quinn::{AsyncUdpSocket, UdpPoller};
use ring::hmac;
use std::collections::HashMap;
use std::fmt;
use std::io::{self, IoSliceMut};
use std::net::{IpAddr, SocketAddr};
use std::pin::Pin;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, Mutex, RwLock};
use std::task::{Context, Poll};
use std::time::Duration;
use tokio::io::{AsyncRead, AsyncReadExt, AsyncWrite, AsyncWriteExt};
use tokio::net::{TcpListener, TcpStream};
use tokio::sync::{mpsc, watch};

/// The port the app reaches (the web's): on the Zirah the firewall sends it
/// to the line's own TCP port
pub const WEB_PORT: u16 = 443;
static REACH_ON: std::sync::atomic::AtomicU16 = std::sync::atomic::AtomicU16::new(WEB_PORT);

/// The TCP port the app tries: WEB_PORT, but for the self-check (check.rs)
/// and the test probe, which reach a door on a port of their own
pub fn web_port() -> u16 {
    REACH_ON.load(Ordering::Relaxed)
}

#[doc(hidden)]
pub fn reach_tcp_on(port: u16) {
    REACH_ON.store(port, Ordering::Relaxed);
}
/// The most a QUIC packet is (quinn's largest UDP payload) …
const MOST_PACKET: usize = 1472;
/// … and the most a frame is, with the knock's tag
const MOST_FRAME: usize = MOST_PACKET + knock::TAG;
/// Packets waiting to go on one connection: past this they're dropped
const QUEUE: usize = 32;
/// Packets come in from all connections, waiting for QUIC
const INBOX: usize = 1024;
/// What one write takes from the queue at most
const BATCH: usize = 16 * 1024;
/// Unsent bytes the system keeps for a connection (TCP_NOTSENT_LOWAT)
const UNSENT: u32 = 16 * 1024;
pub const MOST_CONNECTIONS: usize = 16;
pub const MOST_FROM_ONE: usize = 4;
/// The first knocked packet, by then
const FIRST_WITHIN: Duration = Duration::from_secs(5);
/// Nothing at all for this long (QUIC keeps a live line busy every 4 s and
/// gives up after 20): the connection goes
const IDLE: Duration = Duration::from_secs(25);
/// A write the other side doesn't take for this long: the connection is
/// dead for a picture (QUIC gave up on it long before)
const STUCK: Duration = Duration::from_secs(10);

/// quinn may always send: a full connection drops, it never waits
#[derive(Debug)]
struct AlwaysWritable;

impl UdpPoller for AlwaysWritable {
    fn poll_writable(self: Pin<&mut Self>, _cx: &mut Context) -> Poll<io::Result<()>> {
        Poll::Ready(Ok(()))
    }
}

fn tune(stream: &TcpStream) {
    let _ = stream.set_nodelay(true);
    // Little unsent data in the system's buffer, so a full line shows here
    // (and drops) instead of queueing seconds of the picture there
    #[cfg(any(target_os = "linux", target_os = "macos"))]
    {
        use std::os::fd::AsRawFd;
        // (libc names it for Linux only; macOS's netinet/tcp.h says 0x201)
        #[cfg(target_os = "linux")]
        const TCP_NOTSENT_LOWAT: libc::c_int = libc::TCP_NOTSENT_LOWAT;
        #[cfg(target_os = "macos")]
        const TCP_NOTSENT_LOWAT: libc::c_int = 0x201;
        let v: libc::c_int = UNSENT as libc::c_int;
        // SAFETY: a valid socket and a c_int of the size given
        unsafe {
            libc::setsockopt(
                stream.as_raw_fd(),
                libc::IPPROTO_TCP,
                TCP_NOTSENT_LOWAT,
                &v as *const libc::c_int as *const libc::c_void,
                std::mem::size_of::<libc::c_int>() as libc::socklen_t,
            );
        }
    }
}

/// One frame from the stream: Ok(None) when it ended cleanly
async fn read_frame<R: AsyncRead + Unpin>(r: &mut R, buf: &mut Vec<u8>) -> io::Result<Option<()>> {
    let mut len = [0u8; 2];
    match r.read_exact(&mut len).await {
        Ok(_) => {}
        Err(e) if e.kind() == io::ErrorKind::UnexpectedEof => return Ok(None),
        Err(e) => return Err(e),
    }
    let n = u16::from_be_bytes(len) as usize;
    if n == 0 || n > MOST_FRAME {
        return Err(io::Error::new(io::ErrorKind::InvalidData, "not a frame of the line"));
    }
    buf.resize(n, 0);
    r.read_exact(buf).await?;
    Ok(Some(()))
}

/// What's waiting to go, on the connection: in as few writes as it takes
async fn write_out<W: AsyncWrite + Unpin>(mut w: W, mut rx: mpsc::Receiver<Vec<u8>>) {
    let mut out = Vec::with_capacity(BATCH + MOST_FRAME + 2);
    while let Some(p) = rx.recv().await {
        out.clear();
        out.extend_from_slice(&(p.len() as u16).to_be_bytes());
        out.extend_from_slice(&p);
        while out.len() < BATCH {
            match rx.try_recv() {
                Ok(p) => {
                    out.extend_from_slice(&(p.len() as u16).to_be_bytes());
                    out.extend_from_slice(&p);
                }
                Err(_) => break,
            }
        }
        if !matches!(tokio::time::timeout(STUCK, w.write_all(&out)).await, Ok(Ok(()))) {
            return;
        }
    }
    let _ = tokio::time::timeout(STUCK, w.shutdown()).await;
}

/// Who counts as one place for MOST_FROM_ONE: an IPv4 address, or an IPv6
/// /64 (one network has as many addresses in it as it likes)
fn place(ip: IpAddr) -> (bool, u128) {
    match ip {
        IpAddr::V4(v4) => (false, u32::from(v4) as u128),
        IpAddr::V6(v6) => match v6.to_ipv4_mapped() {
            Some(v4) => (false, u32::from(v4) as u128),
            None => (true, u128::from(v6) >> 64),
        },
    }
}

/// Each datagram of a transmit (one, as `max_transmit_segments` is 1; split
/// by its segment size all the same)
fn datagrams<'a>(t: &'a Transmit<'a>) -> impl Iterator<Item = &'a [u8]> {
    let seg = t.segment_size.unwrap_or(t.contents.len()).max(1);
    t.contents.chunks(seg)
}

fn hand_over(bufs: &mut [IoSliceMut<'_>], meta: &mut [RecvMeta], i: usize, from: SocketAddr, p: &[u8]) {
    let n = p.len().min(bufs[i].len());
    bufs[i][..n].copy_from_slice(&p[..n]);
    meta[i] = RecvMeta { addr: from, len: n, stride: n, ecn: None, dst_ip: None };
}

// ---- The Zirah's side --------------------------------------------------------

// (each with its connection's number: one that ends removes only itself; and
// what tells its reader to stop, for close())
type Outs = Mutex<HashMap<SocketAddr, (u64, mpsc::Sender<Vec<u8>>, Arc<tokio::sync::Notify>)>>;

pub struct Server {
    inbox: Mutex<mpsc::Receiver<(SocketAddr, Vec<u8>)>>,
    outs: Arc<Outs>,
    local: SocketAddr,
    dropped: Arc<AtomicU64>,
    /// true: the door is off, every connection goes
    stop: watch::Sender<bool>,
}

impl fmt::Debug for Server {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str("tcp::Server")
    }
}

impl Server {
    /// Listening on `listener` (a tokio one, from the line's runtime), taking
    /// packets tagged with one of `keys` (the knock's, the same list the UDP
    /// door takes, kept up to date by the door)
    pub fn serve(listener: TcpListener, keys: Arc<RwLock<Vec<hmac::Key>>>) -> io::Result<Arc<Server>> {
        let local = listener.local_addr()?;
        let (tx, rx) = mpsc::channel(INBOX);
        let outs: Arc<Outs> = Arc::default();
        let dropped = Arc::new(AtomicU64::new(0));
        let (stop, stopped) = watch::channel(false);
        let server = Arc::new(Server { inbox: Mutex::new(rx), outs: outs.clone(), local, dropped: dropped.clone(), stop });
        tokio::spawn(async move {
            let mut number = 0u64;
            let mut off = stopped.clone();
            loop {
                let accepted = tokio::select! {
                    a = listener.accept() => a,
                    _ = off.wait_for(|s| *s) => break,
                };
                let Ok((stream, from)) = accepted else {
                    tokio::time::sleep(Duration::from_millis(100)).await;
                    continue;
                };
                {
                    let o = outs.lock().unwrap();
                    let same = o.keys().filter(|a| place(a.ip()) == place(from.ip())).count();
                    if o.len() >= MOST_CONNECTIONS || same >= MOST_FROM_ONE {
                        drop(stream);
                        continue;
                    }
                }
                tune(&stream);
                let (out_tx, out_rx) = mpsc::channel(QUEUE);
                number += 1;
                let mine = number;
                let gone = Arc::new(tokio::sync::Notify::new());
                outs.lock().unwrap().insert(from, (mine, out_tx, gone.clone()));
                let (mut r, w) = stream.into_split();
                let mut writer = tokio::spawn(write_out(w, out_rx));
                let (tx, outs, keys, dropped) = (tx.clone(), outs.clone(), keys.clone(), dropped.clone());
                let mut off = stopped.clone();
                tokio::spawn(async move {
                    let mut buf = Vec::with_capacity(MOST_FRAME);
                    let mut first = true;
                    loop {
                        let wait = if first { FIRST_WITHIN } else { IDLE };
                        tokio::select! {
                            r = tokio::time::timeout(wait, read_frame(&mut r, &mut buf)) => match r {
                                Ok(Ok(Some(()))) => {}
                                _ => break,
                            },
                            _ = off.wait_for(|s| *s) => break,
                            _ = gone.notified() => break,
                        }
                        // The knock: a packet without its tag ends the connection
                        let ok = buf.len() > knock::TAG && {
                            let keys = keys.read().unwrap();
                            let (p, t) = buf.split_at(buf.len() - knock::TAG);
                            knock::tagged(&keys, p, t)
                        };
                        if !ok {
                            dropped.fetch_add(1, Ordering::Relaxed);
                            break;
                        }
                        first = false;
                        buf.truncate(buf.len() - knock::TAG);
                        if tx.try_send((from, buf.clone())).is_err() {
                            dropped.fetch_add(1, Ordering::Relaxed);
                        }
                    }
                    // Its writer ends once its sender goes, after what's left
                    // (QUIC's last word); one the other side doesn't read is stopped
                    {
                        let mut o = outs.lock().unwrap();
                        if o.get(&from).is_some_and(|(n, _, _)| *n == mine) {
                            o.remove(&from);
                        }
                    }
                    if tokio::time::timeout(Duration::from_secs(2), &mut writer).await.is_err() {
                        writer.abort();
                    }
                });
            }
        });
        Ok(server)
    }

    /// A connection QUIC is done with (its line ended): closed now, not when idle
    pub fn close(&self, addr: &SocketAddr) {
        if let Some((_, _, gone)) = self.outs.lock().unwrap().remove(addr) {
            gone.notify_one();
        }
    }

    /// The door is off: no more connections, and every one goes
    pub fn stop(&self) {
        let _ = self.stop.send(true);
        for (_, (_, _, gone)) in self.outs.lock().unwrap().drain() {
            gone.notify_one();
        }
    }

    /// Packets dropped: not knocked, or a full queue
    pub fn dropped(&self) -> u64 {
        self.dropped.load(Ordering::Relaxed)
    }

    pub fn connections(&self) -> usize {
        self.outs.lock().unwrap().len()
    }
}

impl AsyncUdpSocket for Server {
    fn create_io_poller(self: Arc<Self>) -> Pin<Box<dyn UdpPoller>> {
        Box::pin(AlwaysWritable)
    }

    fn try_send(&self, t: &Transmit) -> io::Result<()> {
        let out = self.outs.lock().unwrap().get(&t.destination).map(|(_, s, _)| s.clone());
        let Some(out) = out else { return Ok(()) };   // (gone: as a UDP packet to nobody)
        for d in datagrams(t) {
            if out.try_send(d.to_vec()).is_err() {
                self.dropped.fetch_add(1, Ordering::Relaxed);
            }
        }
        Ok(())
    }

    fn poll_recv(&self, cx: &mut Context, bufs: &mut [IoSliceMut<'_>], meta: &mut [RecvMeta]) -> Poll<io::Result<usize>> {
        let mut inbox = self.inbox.lock().unwrap();
        let Some((from, p)) = std::task::ready!(inbox.poll_recv(cx)) else { return Poll::Pending };
        hand_over(bufs, meta, 0, from, &p);
        let mut n = 1;
        while n < bufs.len().min(meta.len()) {
            match inbox.try_recv() {
                Ok((from, p)) => {
                    hand_over(bufs, meta, n, from, &p);
                    n += 1;
                }
                Err(_) => break,
            }
        }
        Poll::Ready(Ok(n))
    }

    fn local_addr(&self) -> io::Result<SocketAddr> {
        Ok(self.local)
    }

    fn may_fragment(&self) -> bool {
        false
    }
}

/// The line's own TCP port, for IPv6 and IPv4 at once where it can (as the
/// UDP door's), else IPv4 alone
pub fn bind_both(port: u16) -> io::Result<std::net::TcpListener> {
    use socket2::{Domain, Protocol, SockAddr, Socket, Type};
    let make = |domain: Domain, addr: SocketAddr, v6only: Option<bool>| -> io::Result<Socket> {
        let s = Socket::new(domain, Type::STREAM, Some(Protocol::TCP))?;
        if let Some(v) = v6only {
            s.set_only_v6(v)?;
        }
        s.set_reuse_address(true)?;
        s.bind(&SockAddr::from(addr))?;
        s.listen(64)?;
        s.set_nonblocking(true)?;
        Ok(s)
    };
    match make(Domain::IPV6, SocketAddr::from((std::net::Ipv6Addr::UNSPECIFIED, port)), Some(false)) {
        Ok(s) => Ok(s.into()),
        Err(_) => make(Domain::IPV4, SocketAddr::from((std::net::Ipv4Addr::UNSPECIFIED, port)), None).map(Into::into),
    }
}

// ---- The app's side ----------------------------------------------------------

pub struct Client {
    inbox: Mutex<mpsc::Receiver<Vec<u8>>>,
    out: mpsc::Sender<Vec<u8>>,
    peer: SocketAddr,
    local: SocketAddr,
    dropped: AtomicU64,
    /// Something answered that isn't the line (looks_inside)
    other: Arc<std::sync::atomic::AtomicBool>,
    reader: tokio::task::JoinHandle<()>,
}

impl Drop for Client {
    fn drop(&mut self) {
        // (the writer ends by itself once `out` goes, after what's left)
        self.reader.abort();
    }
}

impl fmt::Debug for Client {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str("tcp::Client")
    }
}

impl Client {
    /// One TCP connection to the Zirah at `peer` (its web port): quinn then
    /// connects to that same address over it
    pub async fn connect(peer: SocketAddr, within: Duration) -> io::Result<Arc<Client>> {
        let stream = tokio::time::timeout(within, TcpStream::connect(peer))
            .await
            .map_err(|_| io::Error::new(io::ErrorKind::TimedOut, "no answer on TCP"))??;
        tune(&stream);
        let local = stream.local_addr()?;
        let (mut r, w) = stream.into_split();
        let (out, out_rx) = mpsc::channel(QUEUE);
        tokio::spawn(write_out(w, out_rx));
        let (tx, inbox) = mpsc::channel(INBOX);
        let other = Arc::new(std::sync::atomic::AtomicBool::new(false));
        let seen_other = other.clone();
        let reader = tokio::spawn(async move {
            let mut buf = Vec::with_capacity(MOST_FRAME);
            // (the Zirah's packets carry no tag: the seal is what proves them)
            loop {
                match tokio::time::timeout(IDLE, read_frame(&mut r, &mut buf)).await {
                    Ok(Ok(Some(()))) if buf.len() <= MOST_PACKET => {
                        if tx.send(buf.clone()).await.is_err() {
                            break;
                        }
                    }
                    // Bytes that aren't the line's frames: something on the
                    // way answered for the Zirah (a proxy that opens sealed
                    // lines speaks TLS or HTTP first: 0x1603…, "HT…" read as
                    // a length are far past a frame's). (Not the first bit
                    // of a QUIC packet: quinn greases it, RFC 9287.)
                    Ok(Ok(Some(()))) => {
                        seen_other.store(true, Ordering::Relaxed);
                        break;
                    }
                    Ok(Err(e)) if e.kind() == io::ErrorKind::InvalidData => {
                        seen_other.store(true, Ordering::Relaxed);
                        break;
                    }
                    _ => break,
                }
            }
        });
        Ok(Arc::new(Client { inbox: Mutex::new(inbox), out, peer, local, dropped: AtomicU64::new(0), other, reader }))
    }

    pub fn dropped(&self) -> u64 {
        self.dropped.load(Ordering::Relaxed)
    }

    /// Whether something other than a Zirah answered on this connection: a
    /// network that opens sealed lines to look inside, or a web server
    pub fn looks_inside(&self) -> bool {
        self.other.load(Ordering::Relaxed)
    }
}


impl AsyncUdpSocket for Client {
    fn create_io_poller(self: Arc<Self>) -> Pin<Box<dyn UdpPoller>> {
        Box::pin(AlwaysWritable)
    }

    fn try_send(&self, t: &Transmit) -> io::Result<()> {
        // (only to its Zirah: there's no other on this connection)
        if t.destination != self.peer && !same_host(t.destination, self.peer) {
            return Ok(());
        }
        for d in datagrams(t) {
            if self.out.try_send(d.to_vec()).is_err() {
                self.dropped.fetch_add(1, Ordering::Relaxed);
            }
        }
        Ok(())
    }

    fn poll_recv(&self, cx: &mut Context, bufs: &mut [IoSliceMut<'_>], meta: &mut [RecvMeta]) -> Poll<io::Result<usize>> {
        let mut inbox = self.inbox.lock().unwrap();
        // (the connection ended: nothing more ever comes, and QUIC's own
        // timeout says the line is lost, as on UDP)
        let Some(p) = std::task::ready!(inbox.poll_recv(cx)) else { return Poll::Pending };
        hand_over(bufs, meta, 0, self.peer, &p);
        let mut n = 1;
        while n < bufs.len().min(meta.len()) {
            match inbox.try_recv() {
                Ok(p) => {
                    hand_over(bufs, meta, n, self.peer, &p);
                    n += 1;
                }
                Err(_) => break,
            }
        }
        Poll::Ready(Ok(n))
    }

    fn local_addr(&self) -> io::Result<SocketAddr> {
        Ok(self.local)
    }

    fn may_fragment(&self) -> bool {
        false
    }
}

/// The same address but for IPv4 written as IPv6 (::ffff:a.b.c.d) or not
fn same_host(a: SocketAddr, b: SocketAddr) -> bool {
    let plain = |ip: IpAddr| match ip {
        IpAddr::V6(v6) => v6.to_ipv4_mapped().map(IpAddr::V4).unwrap_or(IpAddr::V6(v6)),
        v4 => v4,
    };
    a.port() == b.port() && plain(a.ip()) == plain(b.ip())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[tokio::test]
    async fn frames_both_ways_and_the_knock() {
        let key = knock::paired_key(&[9u8; 32]);
        let keys = Arc::new(RwLock::new(vec![knock::paired_key(&[9u8; 32])]));
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let addr = listener.local_addr().unwrap();
        let server = Server::serve(listener, keys).unwrap();

        // A tagged packet comes through without its tag
        let mut s = TcpStream::connect(addr).await.unwrap();
        let p = b"a QUIC packet";
        let mut frame = p.to_vec();
        frame.extend_from_slice(&knock::tag(&key, p));
        s.write_all(&(frame.len() as u16).to_be_bytes()).await.unwrap();
        s.write_all(&frame).await.unwrap();
        let got = std::future::poll_fn(|cx| {
            let mut b = [0u8; 2048];
            let mut bufs = [IoSliceMut::new(&mut b)];
            let mut meta = [RecvMeta::default()];
            match server.poll_recv(cx, &mut bufs, &mut meta) {
                Poll::Ready(Ok(n)) => Poll::Ready((n, bufs[0][..meta[0].len].to_vec(), meta[0].addr)),
                Poll::Ready(Err(e)) => panic!("{e}"),
                Poll::Pending => Poll::Pending,
            }
        })
        .await;
        assert_eq!(got.0, 1);
        assert_eq!(&got.1, p);
        // The answer goes back on the same connection, framed, untagged
        let back = Transmit { destination: got.2, ecn: None, contents: b"the answer", segment_size: None, src_ip: None };
        server.try_send(&back).unwrap();
        let mut len = [0u8; 2];
        s.read_exact(&mut len).await.unwrap();
        let mut b = vec![0u8; u16::from_be_bytes(len) as usize];
        s.read_exact(&mut b).await.unwrap();
        assert_eq!(&b, b"the answer");

        // An untagged one ends its connection
        let mut t = TcpStream::connect(addr).await.unwrap();
        t.write_all(&20u16.to_be_bytes()).await.unwrap();
        t.write_all(&[7u8; 20]).await.unwrap();
        let mut one = [0u8; 1];
        let n = tokio::time::timeout(Duration::from_secs(3), t.read(&mut one)).await.unwrap().unwrap_or(0);
        assert_eq!(n, 0, "closed");
        assert!(server.dropped() >= 1);

        // A frame too long for the line ends it too
        let mut u = TcpStream::connect(addr).await.unwrap();
        u.write_all(&(MOST_FRAME as u16 + 1).to_be_bytes()).await.unwrap();
        let n = tokio::time::timeout(Duration::from_secs(3), u.read(&mut one)).await.unwrap().unwrap_or(0);
        assert_eq!(n, 0, "closed");
    }

    #[tokio::test]
    async fn at_most_four_from_one_address() {
        let keys = Arc::new(RwLock::new(vec![knock::paired_key(&[1u8; 32])]));
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let addr = listener.local_addr().unwrap();
        let server = Server::serve(listener, keys).unwrap();
        let mut held = Vec::new();
        for _ in 0..MOST_FROM_ONE {
            held.push(TcpStream::connect(addr).await.unwrap());
        }
        tokio::time::sleep(Duration::from_millis(200)).await;
        assert_eq!(server.connections(), MOST_FROM_ONE);
        let mut fifth = TcpStream::connect(addr).await.unwrap();
        let mut one = [0u8; 1];
        let n = tokio::time::timeout(Duration::from_secs(3), fifth.read(&mut one)).await.unwrap().unwrap_or(0);
        assert_eq!(n, 0, "the fifth is closed at once");
        assert_eq!(server.connections(), MOST_FROM_ONE);
    }

    #[tokio::test]
    async fn silent_connections_go() {
        let keys = Arc::new(RwLock::new(vec![knock::paired_key(&[2u8; 32])]));
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let addr = listener.local_addr().unwrap();
        let server = Server::serve(listener, keys).unwrap();
        let mut s = TcpStream::connect(addr).await.unwrap();
        let mut one = [0u8; 1];
        // (no knocked packet within 5 s: closed)
        let n = tokio::time::timeout(Duration::from_secs(8), s.read(&mut one)).await.unwrap().unwrap_or(0);
        assert_eq!(n, 0);
        tokio::time::sleep(Duration::from_millis(100)).await;
        assert_eq!(server.connections(), 0);
    }

    #[tokio::test]
    async fn something_else_answering_is_noticed() {
        // A proxy that opens sealed lines answers with its own TLS alert
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let addr = listener.local_addr().unwrap();
        tokio::spawn(async move {
            let (mut s, _) = listener.accept().await.unwrap();
            let _ = s.write_all(&[0x15, 0x03, 0x03, 0x00, 0x02, 0x02, 0x28]).await;
            tokio::time::sleep(Duration::from_secs(1)).await;
        });
        let c = Client::connect(addr, Duration::from_secs(3)).await.unwrap();
        tokio::time::sleep(Duration::from_millis(300)).await;
        assert!(c.looks_inside());

        // A connection that only closes is just no answer
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let addr = listener.local_addr().unwrap();
        tokio::spawn(async move {
            let (s, _) = listener.accept().await.unwrap();
            drop(s);
        });
        let c = Client::connect(addr, Duration::from_secs(3)).await.unwrap();
        tokio::time::sleep(Duration::from_millis(300)).await;
        assert!(!c.looks_inside());
    }

    #[tokio::test]
    async fn stop_ends_every_connection() {
        let keys = Arc::new(RwLock::new(vec![knock::paired_key(&[3u8; 32])]));
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let addr = listener.local_addr().unwrap();
        let server = Server::serve(listener, keys).unwrap();
        let mut s = TcpStream::connect(addr).await.unwrap();
        tokio::time::sleep(Duration::from_millis(100)).await;
        server.stop();
        let mut one = [0u8; 1];
        let n = tokio::time::timeout(Duration::from_secs(2), s.read(&mut one)).await.unwrap().unwrap_or(0);
        assert_eq!(n, 0);
        tokio::time::sleep(Duration::from_millis(100)).await;
        assert!(TcpStream::connect(addr).await.is_err() || server.connections() == 0);
    }

    #[test]
    fn one_place_is_an_ipv4_address_or_an_ipv6_network() {
        let p = |s: &str| place(s.parse().unwrap());
        assert_eq!(p("2001:db8:1:2::1"), p("2001:db8:1:2:ffff::9"));
        assert_ne!(p("2001:db8:1:2::1"), p("2001:db8:1:3::1"));
        assert_eq!(p("192.0.2.1"), p("::ffff:192.0.2.1"));
        assert_ne!(p("192.0.2.1"), p("192.0.2.2"));
        assert_ne!(p("0.0.0.1"), p("::1"));
    }

    #[tokio::test]
    async fn close_ends_a_connection_at_once() {
        let key = knock::paired_key(&[4u8; 32]);
        let keys = Arc::new(RwLock::new(vec![knock::paired_key(&[4u8; 32])]));
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let addr = listener.local_addr().unwrap();
        let server = Server::serve(listener, keys).unwrap();
        let mut s = TcpStream::connect(addr).await.unwrap();
        let p = b"one";
        let mut frame = p.to_vec();
        frame.extend_from_slice(&knock::tag(&key, p));
        s.write_all(&(frame.len() as u16).to_be_bytes()).await.unwrap();
        s.write_all(&frame).await.unwrap();
        let from = std::future::poll_fn(|cx| {
            let mut b = [0u8; 64];
            let mut bufs = [IoSliceMut::new(&mut b)];
            let mut meta = [RecvMeta::default()];
            server.poll_recv(cx, &mut bufs, &mut meta).map(|_| meta[0].addr)
        })
        .await;
        server.close(&from);
        let mut one = [0u8; 1];
        let n = tokio::time::timeout(Duration::from_secs(3), s.read(&mut one)).await.unwrap().unwrap_or(0);
        assert_eq!(n, 0, "closed well before the 25 s");
        assert_eq!(server.connections(), 0);
    }

    #[test]
    fn same_host_with_mapped_addresses() {
        let a: SocketAddr = "127.0.0.1:443".parse().unwrap();
        let b: SocketAddr = "[::ffff:127.0.0.1]:443".parse().unwrap();
        assert!(same_host(a, b));
        assert!(!same_host(a, "127.0.0.2:443".parse().unwrap()));
    }
}
