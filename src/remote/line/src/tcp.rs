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
//! firewall sends TCP 443 there while Remote desktop is on, CONTRACT.md).
//! A connection's first packet must come within 2 seconds: a QUIC Initial
//! with a right knock tag, never seen before (knock::Replays, shared with
//! the UDP door). Anything else gets no answer, and the connection closes
//! when its 2 seconds are up, whatever was sent. After that, a packet
//! without its tag ends the connection at once, and the QUIC handshake must
//! be done within 10 seconds (the door says so: `settled`). At most 16
//! connections, 4 from one place (an IPv4 address, an IPv6 /64); when full,
//! the oldest connection that hasn't knocked yet, from the place with the
//! most of those, makes room. Ones that knocked are never pushed out.
//!
//! quinn sees each connection at an address of its own: its IP and a port
//! the server gives it (`as_quinn`), so two connections from one IP and
//! port (to two of the Zirah's addresses) are never one QUIC path. The
//! door reports the IP alone. The app's side (`Client`) is one connection
//! to one Zirah.
use crate::knock;
use quinn::udp::{RecvMeta, Transmit};
use quinn::{AsyncUdpSocket, UdpPoller};
use std::collections::HashMap;
use std::fmt;
use std::io::{self, IoSliceMut};
use std::net::{IpAddr, SocketAddr};
use std::pin::Pin;
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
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
pub(crate) const MOST_PACKET: usize = 1472;
/// … and the most a frame is, with the knock's tag
pub(crate) const MOST_FRAME: usize = MOST_PACKET + knock::TAG;
/// The most a relay's frame is (relay.rs: a packet, its tag or MAC, and the
/// relay's few bytes in front)
pub(crate) const MOST_RELAYED: usize = MOST_FRAME + 16;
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
/// Knocked, its handshake not done yet: at most this many from one place (an
/// app has one at a time; a few apps behind one router, a few)
pub const MOST_HALFWAY_FROM_ONE: usize = 2;
/// The first knocked packet, by then (the app sends it as soon as it's
/// connected: a round trip, and a slow one is well under a second)
const FIRST_WITHIN: Duration = Duration::from_secs(2);
/// The QUIC handshake done, by then (past the door's own 10 s, which starts
/// a little later: at the first packet)
#[cfg(not(test))]
const SETTLED_WITHIN: Duration = Duration::from_secs(12);
#[cfg(test)]
const SETTLED_WITHIN: Duration = Duration::from_secs(3);
/// Nothing at all for this long (QUIC keeps a live line busy every 4 s and
/// gives up after 20): the connection goes
const IDLE: Duration = Duration::from_secs(25);
/// What may wait to go on a relay's link (all its flows'): tcp::Client's when tapped
const LINK_QUEUE: usize = 512;
/// A write the other side doesn't take for this long: the connection is
/// dead for a picture (QUIC gave up on it long before)
const STUCK: Duration = Duration::from_secs(10);

/// quinn may always send: a full connection drops, it never waits
#[derive(Debug)]
pub(crate) struct AlwaysWritable;

impl UdpPoller for AlwaysWritable {
    fn poll_writable(self: Pin<&mut Self>, _cx: &mut Context) -> Poll<io::Result<()>> {
        Poll::Ready(Ok(()))
    }
}

pub(crate) fn tune(stream: &TcpStream) {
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
pub(crate) async fn read_frame<R: AsyncRead + Unpin>(r: &mut R, buf: &mut Vec<u8>, most: usize) -> io::Result<Option<()>> {
    let mut len = [0u8; 2];
    match r.read_exact(&mut len).await {
        Ok(_) => {}
        Err(e) if e.kind() == io::ErrorKind::UnexpectedEof => return Ok(None),
        Err(e) => return Err(e),
    }
    let n = u16::from_be_bytes(len) as usize;
    if n == 0 || n > most {
        return Err(io::Error::new(io::ErrorKind::InvalidData, "not a frame of the line"));
    }
    buf.resize(n, 0);
    r.read_exact(buf).await?;
    Ok(Some(()))
}

/// What's waiting to go, on the connection: in as few writes as it takes
pub(crate) async fn write_out<W: AsyncWrite + Unpin>(mut w: W, mut rx: mpsc::Receiver<Vec<u8>>) {
    let mut out = Vec::with_capacity(BATCH + MOST_RELAYED + 2);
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
pub(crate) fn place(ip: IpAddr) -> (bool, u128) {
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
pub(crate) fn datagrams<'a>(t: &'a Transmit<'a>) -> impl Iterator<Item = &'a [u8]> {
    let seg = t.segment_size.unwrap_or(t.contents.len()).max(1);
    t.contents.chunks(seg)
}

pub(crate) fn hand_over(bufs: &mut [IoSliceMut<'_>], meta: &mut [RecvMeta], i: usize, from: SocketAddr, p: &[u8]) {
    let n = p.len().min(bufs[i].len());
    bufs[i][..n].copy_from_slice(&p[..n]);
    meta[i] = RecvMeta { addr: from, len: n, stride: n, ecn: None, dst_ip: None };
}

// ---- The Zirah's side --------------------------------------------------------

enum Got {
    Frame(Vec<u8>),
    Nothing,
    End,
}

/// Before a connection knocked: nothing said, nothing done, until `at`
/// (so it ends the same way whatever was sent)
async fn quiet_until(at: tokio::time::Instant, off: &mut watch::Receiver<bool>, gone: &tokio::sync::Notify) {
    tokio::select! {
        _ = tokio::time::sleep_until(at) => {}
        _ = off.wait_for(|s| *s) => {}
        _ = gone.notified() => {}
    }
}

/// One connection, by the address quinn sees it at
struct Conn {
    /// Its number: one that ends removes only itself
    number: u64,
    /// Where it really comes from (for the limits)
    real: SocketAddr,
    out: mpsc::Sender<Vec<u8>>,
    /// What tells its reader to stop (close(), make_room(), stop())
    gone: Arc<tokio::sync::Notify>,
    /// Its first packet came, tagged and new
    knocked: Arc<AtomicBool>,
    /// Its QUIC handshake is done (the door said so)
    settled: Arc<AtomicBool>,
    /// What the key was that its first packet knocked with (matched())
    which: Option<knock::Which>,
}

type Outs = Mutex<HashMap<SocketAddr, Conn>>;

/// The address quinn sees a connection at: its IP, and a port of the
/// server's that no live connection has
fn as_quinn(o: &HashMap<SocketAddr, Conn>, real: SocketAddr, number: u64) -> SocketAddr {
    let mut port = (number % 65535) as u16 + 1;
    while o.contains_key(&SocketAddr::new(real.ip(), port)) {
        port = port % 65535 + 1;
    }
    SocketAddr::new(real.ip(), port)
}

/// Room for one more from `here`: when full, the oldest connection that
/// hasn't knocked, from the place with the most of those (here's own, when
/// it's here that has too many); with none of those, the same of those that
/// knocked but haven't finished their handshake. A line that's in (settled)
/// is never pushed out: false when every one in the way is.
fn make_room(o: &mut HashMap<SocketAddr, Conn>, here: (bool, u128)) -> bool {
    let same = o.values().filter(|c| place(c.real.ip()) == here).count();
    if same < MOST_FROM_ONE && o.len() < MOST_CONNECTIONS {
        return true;
    }
    for knocked in [false, true] {
        let waiting: Vec<(SocketAddr, (bool, u128), u64)> = o
            .iter()
            .filter(|(_, c)| c.knocked.load(Ordering::Relaxed) == knocked && !c.settled.load(Ordering::Relaxed))
            .map(|(a, c)| (*a, place(c.real.ip()), c.number))
            .filter(|w| same < MOST_FROM_ONE || w.1 == here)
            .collect();
        let count = |p: (bool, u128)| waiting.iter().filter(|w| w.1 == p).count();
        if let Some(out) = waiting.iter().max_by_key(|w| (count(w.1), std::cmp::Reverse(w.2))).map(|w| w.0) {
            if let Some(c) = o.remove(&out) {
                c.gone.notify_one();
            }
            return true;
        }
    }
    false
}

/// Knocked but not in yet, from `here` (but `but`)
fn halfway(o: &HashMap<SocketAddr, Conn>, here: (bool, u128), but: u64) -> usize {
    o.values()
        .filter(|c| c.number != but && place(c.real.ip()) == here && c.knocked.load(Ordering::Relaxed) && !c.settled.load(Ordering::Relaxed))
        .count()
}

/// The knock on one frame (packet and tag): a right tag, and a QUIC Initial
/// is one never seen before; the first frame must be such an Initial. The key
/// that tagged it (tried with `hint` first: where the connection's first one's
/// was; a later frame also with a key kept for what knocked as the first one
/// did, `knocked`: knock::Keys::find_after)
fn knocks(keys: &RwLock<knock::Keys>, replays: &knock::Replays, frame: &[u8], first: bool, hint: Option<usize>, knocked: Option<knock::Which>) -> Option<(usize, knock::Which)> {
    if frame.len() <= knock::TAG {
        return None;
    }
    let (p, t) = frame.split_at(frame.len() - knock::TAG);
    let by = keys.read().unwrap().find_from(p, t, hint, knocked, !first && !knock::is_initial(p))?;
    ((!first || knock::is_initial(p)) && (!knock::is_initial(p) || replays.first(t))).then_some(by)
}

/// What a connection sent before it was taken (already in the system's
/// buffer): its first frame when that's whole there, and what's after it
fn first_frame(pre: &[u8]) -> Option<(&[u8], &[u8])> {
    let n = u16::from_be_bytes([*pre.first()?, *pre.get(1)?]) as usize;
    if n == 0 || n > MOST_FRAME || pre.len() < 2 + n {
        return None;
    }
    Some((&pre[2..2 + n], &pre[2 + n..]))
}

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
    /// door takes, kept up to date by the door), and first packets not in
    /// `replays` (the UDP door's too)
    pub fn serve(listener: TcpListener, keys: Arc<RwLock<knock::Keys>>, replays: Arc<knock::Replays>) -> io::Result<Arc<Server>> {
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
                let Ok((stream, real)) = accepted else {
                    tokio::time::sleep(Duration::from_millis(100)).await;
                    continue;
                };
                let since = tokio::time::Instant::now();
                tune(&stream);
                // An app sends its first packet as soon as it's connected, so
                // it's usually here already: knocked from the start, so no
                // flood of strangers in the next moments can push it out
                let mut pre = vec![0u8; 2 + MOST_FRAME];
                let n = stream.try_read(&mut pre).unwrap_or(0);
                pre.truncate(n);
                let mut first_packet = None;
                let mut by = None;
                if let Some((f, rest)) = first_frame(&pre) {
                    if let Some(b) = knocks(&keys, &replays, f, true, None, None) {
                        first_packet = Some(f[..f.len() - knock::TAG].to_vec());
                        by = Some(b);
                        pre = rest.to_vec();
                    }
                }
                let (out_tx, out_rx) = mpsc::channel(QUEUE);
                number += 1;
                let mine = number;
                let gone = Arc::new(tokio::sync::Notify::new());
                let knocked = Arc::new(AtomicBool::new(first_packet.is_some()));
                let settled = Arc::new(AtomicBool::new(false));
                let from = {
                    let mut o = outs.lock().unwrap();
                    let here = place(real.ip());
                    if (first_packet.is_some() && halfway(&o, here, mine) >= MOST_HALFWAY_FROM_ONE) || !make_room(&mut o, here) {
                        drop(stream);
                        continue;
                    }
                    let from = as_quinn(&o, real, mine);
                    let c = Conn { number: mine, real, out: out_tx, gone: gone.clone(), knocked: knocked.clone(), settled: settled.clone(), which: by.map(|(_, w)| w) };
                    o.insert(from, c);
                    from
                };
                let already = first_packet.is_some();
                if let Some(p) = first_packet {
                    if tx.try_send((from, p)).is_err() {
                        dropped.fetch_add(1, Ordering::Relaxed);
                    }
                }
                let (r, w) = stream.into_split();
                // (what came after the first frame, or all that came, is read first)
                let mut r = tokio::io::AsyncReadExt::chain(std::io::Cursor::new(pre), r);
                let mut writer = tokio::spawn(write_out(w, out_rx));
                let (tx, outs, keys, replays, dropped) = (tx.clone(), outs.clone(), keys.clone(), replays.clone(), dropped.clone());
                let mut off = stopped.clone();
                tokio::spawn(async move {
                    // Frames are read by a task of their own, so a deadline
                    // never stops one half read (read_exact isn't cancel-safe)
                    let (ftx, mut frx) = mpsc::channel::<Vec<u8>>(4);
                    let reading = tokio::spawn(async move {
                        let mut buf = Vec::with_capacity(MOST_FRAME);
                        // (a stream that ends, or says what isn't a frame, ends here)
                        while let Ok(Some(())) = read_frame(&mut r, &mut buf, MOST_FRAME).await {
                            if ftx.send(buf.clone()).await.is_err() {
                                break;
                            }
                        }
                    });
                    let mut first = !already;
                    let (mut hint, mut knocked_with) = (by.map(|(at, _)| at), by.map(|(_, w)| w));
                    loop {
                        let by = if first { since + FIRST_WITHIN } else { tokio::time::Instant::now() + IDLE };
                        let got = tokio::select! {
                            f = tokio::time::timeout_at(by, frx.recv()) => match f {
                                Ok(Some(f)) => Got::Frame(f),
                                // (it ended, or sent what isn't a frame)
                                Ok(None) => Got::Nothing,
                                Err(_) => Got::End,
                            },
                            _ = off.wait_for(|s| *s) => Got::End,
                            _ = gone.notified() => Got::End,
                            // (a handshake that isn't done by now never will be; looked
                            // at under the lock, so settled() never says yes to it)
                            _ = tokio::time::sleep_until(since + SETTLED_WITHIN), if !settled.load(Ordering::Relaxed) => {
                                let mut o = outs.lock().unwrap();
                                if settled.load(Ordering::Relaxed) {
                                    continue;
                                }
                                if o.get(&from).is_some_and(|c| c.number == mine) {
                                    o.remove(&from);
                                }
                                Got::End
                            }
                        };
                        let mut buf = match got {
                            Got::Frame(f) => f,
                            Got::Nothing if first => {
                                quiet_until(since + FIRST_WITHIN, &mut off, &gone).await;
                                break;
                            }
                            _ => break,
                        };
                        // The knock: a packet without its tag ends the connection
                        // (the first must be a QUIC Initial not seen before), as
                        // does a first one from a place with enough halfway
                        let knocked_by = knocks(&keys, &replays, &buf, first, hint, knocked_with);
                        let ok = knocked_by.is_some() && (!first || {
                            let mut o = outs.lock().unwrap();
                            let room = halfway(&o, place(real.ip()), mine) < MOST_HALFWAY_FROM_ONE;
                            if let (true, Some(c)) = (room, o.get_mut(&from).filter(|c| c.number == mine)) {
                                c.which = knocked_by.map(|(_, w)| w);
                            }
                            room
                        });
                        if !ok {
                            dropped.fetch_add(1, Ordering::Relaxed);
                            // Before it knocked: no word at all, and the end only
                            // when its 2 seconds are up, whatever it sent
                            if first {
                                quiet_until(since + FIRST_WITHIN, &mut off, &gone).await;
                            }
                            break;
                        }
                        if first {
                            knocked.store(true, Ordering::Relaxed);
                            first = false;
                            hint = knocked_by.map(|(at, _)| at);
                            knocked_with = knocked_by.map(|(_, w)| w);
                        }
                        buf.truncate(buf.len() - knock::TAG);
                        if tx.try_send((from, buf)).is_err() {
                            dropped.fetch_add(1, Ordering::Relaxed);
                        }
                    }
                    reading.abort();
                    // Its writer ends once its sender goes, after what's left
                    // (QUIC's last word); one the other side doesn't read is stopped
                    {
                        let mut o = outs.lock().unwrap();
                        if o.get(&from).is_some_and(|c| c.number == mine) {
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

    /// What the key was that the connection at `addr` (as quinn sees it)
    /// knocked with: the door's check once it knows the app (door.rs)
    pub fn matched(&self, addr: &SocketAddr) -> Option<knock::Which> {
        self.outs.lock().unwrap().get(addr).and_then(|c| c.which)
    }

    /// The connection quinn sees at `addr` finished its QUIC handshake: it
    /// stays past SETTLED_WITHIN. Its number, for close().
    pub fn settled(&self, addr: &SocketAddr) -> Option<u64> {
        let o = self.outs.lock().unwrap();
        let c = o.get(addr)?;
        c.settled.store(true, Ordering::Relaxed);
        Some(c.number)
    }

    /// A connection QUIC is done with (its line ended): closed now, not when
    /// idle. Only that one (`number`, from settled()): never a later one
    /// that got the same address.
    pub fn close(&self, addr: &SocketAddr, number: u64) {
        let mut o = self.outs.lock().unwrap();
        if o.get(addr).is_some_and(|c| c.number == number) {
            if let Some(c) = o.remove(addr) {
                c.gone.notify_one();
            }
        }
    }

    /// The door is off: no more connections, and every one goes
    pub fn stop(&self) {
        let _ = self.stop.send(true);
        for (_, c) in self.outs.lock().unwrap().drain() {
            c.gone.notify_one();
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
        let out = self.outs.lock().unwrap().get(&t.destination).map(|c| c.out.clone());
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

/// Frames the other side sends that aren't QUIC packets for quinn (a
/// relay's, relay.rs): true when it took the frame
pub type Tap = Arc<dyn Fn(&[u8]) -> bool + Send + Sync>;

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
        Self::connect_tapped(peer, within, None).await
    }

    /// The same, with frames `tap` takes kept from quinn (a relay's link)
    pub async fn connect_tapped(peer: SocketAddr, within: Duration, tap: Option<Tap>) -> io::Result<Arc<Client>> {
        let stream = tokio::time::timeout(within, TcpStream::connect(peer))
            .await
            .map_err(|_| io::Error::new(io::ErrorKind::TimedOut, "no answer on TCP"))??;
        tune(&stream);
        let local = stream.local_addr()?;
        let (mut r, w) = stream.into_split();
        // (a link carries every flow's packets: room for more of them)
        let (out, out_rx) = mpsc::channel(if tap.is_some() { LINK_QUEUE } else { QUEUE });
        tokio::spawn(write_out(w, out_rx));
        let (tx, inbox) = mpsc::channel(INBOX);
        let other = Arc::new(std::sync::atomic::AtomicBool::new(false));
        let seen_other = other.clone();
        let reader = tokio::spawn(async move {
            let mut buf = Vec::with_capacity(MOST_RELAYED);
            // (the Zirah's packets carry no tag: the seal is what proves them)
            loop {
                let most = if tap.is_some() { MOST_RELAYED } else { MOST_FRAME };
                match tokio::time::timeout(IDLE, read_frame(&mut r, &mut buf, most)).await {
                    Ok(Ok(Some(()))) if tap.as_ref().is_some_and(|t| t(&buf)) => {}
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

    /// A frame as it is (a relay's link: relay.rs), dropped when the queue is full
    pub fn send_frame(&self, f: Vec<u8>) -> bool {
        let ok = self.out.try_send(f).is_ok();
        if !ok {
            self.dropped.fetch_add(1, Ordering::Relaxed);
        }
        ok
    }

    /// The connection ended (the other side closed it, or it went quiet)
    pub fn ended(&self) -> bool {
        self.reader.is_finished()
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
pub(crate) fn same_host(a: SocketAddr, b: SocketAddr) -> bool {
    let plain = |ip: IpAddr| match ip {
        IpAddr::V6(v6) => v6.to_ipv4_mapped().map(IpAddr::V4).unwrap_or(IpAddr::V6(v6)),
        v4 => v4,
    };
    a.port() == b.port() && plain(a.ip()) == plain(b.ip())
}

#[cfg(test)]
mod tests {
    use super::*;
    use ring::hmac;

    /// A QUIC Initial's first bytes (long header, type 0, version 1), then `n`
    fn initial(n: u8) -> Vec<u8> {
        let mut p = vec![0xc0, 0, 0, 0, 1, n];
        p.extend_from_slice(&[n; 30]);
        p
    }

    async fn send(s: &mut TcpStream, key: Option<&hmac::Key>, p: &[u8]) {
        let mut frame = p.to_vec();
        if let Some(k) = key {
            frame.extend_from_slice(&knock::tag(k, p));
        }
        s.write_all(&(frame.len() as u16).to_be_bytes()).await.unwrap();
        s.write_all(&frame).await.unwrap();
    }

    async fn next(server: &Server) -> (Vec<u8>, SocketAddr) {
        std::future::poll_fn(|cx| {
            let mut b = [0u8; 2048];
            let mut bufs = [IoSliceMut::new(&mut b)];
            let mut meta = [RecvMeta::default()];
            match server.poll_recv(cx, &mut bufs, &mut meta) {
                Poll::Ready(Ok(_)) => Poll::Ready((bufs[0][..meta[0].len].to_vec(), meta[0].addr)),
                Poll::Ready(Err(e)) => panic!("{e}"),
                Poll::Pending => Poll::Pending,
            }
        })
        .await
    }

    /// Seconds until the other side closed (None: it sent something)
    async fn closed_after(s: &mut TcpStream, within: u64) -> Option<f64> {
        let t = std::time::Instant::now();
        let mut one = [0u8; 1];
        let n = tokio::time::timeout(Duration::from_secs(within), s.read(&mut one)).await.expect("closed in time").unwrap_or(0);
        (n == 0).then(|| t.elapsed().as_secs_f64())
    }

    fn serving(seed: u8) -> (hmac::Key, Arc<RwLock<knock::Keys>>, Arc<knock::Replays>) {
        let keys = knock::Keys::new(vec![(knock::paired_key(&[seed; 32]), knock::Which::Public), (knock::own_key(&[seed; 32]), knock::Which::Own([seed; 32]))]);
        (knock::paired_key(&[seed; 32]), Arc::new(RwLock::new(keys)), knock::Replays::new())
    }

    #[tokio::test]
    async fn the_pairing_connection_finishes_after_pairing_closed() {
        // Pairing open, then closed (door.rs): the connection that knocked
        // with the pairing key goes on a while; a new one with it gets nothing
        let keys = Arc::new(RwLock::new(knock::Keys::new(vec![(knock::pairing_key(), knock::Which::Pairing)])));
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let addr = listener.local_addr().unwrap();
        let server = Server::serve(listener, keys.clone(), knock::Replays::new()).unwrap();
        let pairing = knock::pairing_key();
        let mut s = TcpStream::connect(addr).await.unwrap();
        send(&mut s, Some(&pairing), &initial(3)).await;
        let (_, from) = next(&server).await;
        assert_eq!(server.matched(&from), Some(knock::Which::Pairing));
        let until = std::time::Instant::now() + Duration::from_secs(20);
        *keys.write().unwrap() = knock::Keys::new(Vec::new()).with_after(knock::pairing_key(), knock::Which::Pairing, until);
        send(&mut s, Some(&pairing), b"\x41 still pairing").await;
        assert_eq!(next(&server).await.0, b"\x41 still pairing");
        let mut t = TcpStream::connect(addr).await.unwrap();
        send(&mut t, Some(&pairing), &initial(4)).await;
        assert!(closed_after(&mut t, 4).await.unwrap() > 1.8, "a new one: never a word");
    }

    #[tokio::test]
    async fn frames_both_ways_and_the_knock() {
        let (key, keys, replays) = serving(9);
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let addr = listener.local_addr().unwrap();
        let server = Server::serve(listener, keys, replays).unwrap();

        // A tagged first packet comes through without its tag, at an address
        // of the server's own (the same IP)
        let mut s = TcpStream::connect(addr).await.unwrap();
        let p = initial(1);
        send(&mut s, Some(&key), &p).await;
        let (got, from) = next(&server).await;
        assert_eq!(got, p);
        assert_eq!(from.ip(), s.local_addr().unwrap().ip());
        assert_ne!(from.port(), s.local_addr().unwrap().port());
        // What it knocked with, for the door: the public key here; another
        // connection with a pairing's own (its first frame read later, too)
        assert_eq!(server.matched(&from), Some(knock::Which::Public));
        let mut own = TcpStream::connect(addr).await.unwrap();
        tokio::time::sleep(Duration::from_millis(50)).await;
        send(&mut own, Some(&knock::own_key(&[9; 32])), &initial(2)).await;
        let (_, own_from) = next(&server).await;
        assert_eq!(server.matched(&own_from), Some(knock::Which::Own([9; 32])));
        // The answer goes back on the same connection, framed, untagged
        let back = Transmit { destination: from, ecn: None, contents: b"the answer", segment_size: None, src_ip: None };
        server.try_send(&back).unwrap();
        let mut len = [0u8; 2];
        s.read_exact(&mut len).await.unwrap();
        let mut b = vec![0u8; u16::from_be_bytes(len) as usize];
        s.read_exact(&mut b).await.unwrap();
        assert_eq!(&b, b"the answer");
        // Later packets need their tag too, and needn't be Initials: one
        // without ends the connection at once
        send(&mut s, Some(&key), b"\x41 a short header").await;
        assert_eq!(next(&server).await.0, b"\x41 a short header");
        send(&mut s, None, &[7u8; 20]).await;
        assert!(closed_after(&mut s, 2).await.unwrap() < 1.0);
        assert!(server.dropped() >= 1);

        // Before the knock nothing is said, and every way in ends the same:
        // after its 2 seconds, whatever was sent
        let ways: [&[u8]; 4] = [
            &[0, 20, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7], // untagged
            &[0x16, 0x03, 0x01, 0x02, 0x00, 0x01],                                 // a TLS hello
            b"GET / HTTP/1.1\r\n\r\n",                                             // a web page asked
            &[],                                                                   // nothing
        ];
        for w in ways {
            let mut t = TcpStream::connect(addr).await.unwrap();
            t.write_all(w).await.unwrap();
            let after = closed_after(&mut t, 4).await.expect("never a word");
            assert!((1.8..3.0).contains(&after), "closed after {after} s");
        }
        // A tagged packet that isn't an Initial can't be the first
        let mut t = TcpStream::connect(addr).await.unwrap();
        send(&mut t, Some(&key), b"\x41 not first").await;
        assert!(closed_after(&mut t, 4).await.unwrap() > 1.8);
        // An Initial seen before (recorded and sent again) gets nothing
        let mut t = TcpStream::connect(addr).await.unwrap();
        send(&mut t, Some(&key), &p).await;
        assert!(closed_after(&mut t, 4).await.unwrap() > 1.8);
        assert!(tokio::time::timeout(Duration::from_millis(200), next(&server)).await.is_err(), "nothing came through");
    }

    #[tokio::test]
    async fn at_most_four_from_one_address() {
        let (key, keys, replays) = serving(1);
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let addr = listener.local_addr().unwrap();
        let server = Server::serve(listener, keys, replays).unwrap();
        // Four that never knock: a fifth pushes out the oldest of them
        let mut quiet = Vec::new();
        for _ in 0..MOST_FROM_ONE {
            quiet.push(TcpStream::connect(addr).await.unwrap());
            tokio::time::sleep(Duration::from_millis(20)).await;
        }
        tokio::time::sleep(Duration::from_millis(100)).await;
        assert_eq!(server.connections(), MOST_FROM_ONE);
        let mut fifth = TcpStream::connect(addr).await.unwrap();
        assert!(closed_after(&mut quiet[0], 1).await.is_some(), "the oldest went");
        send(&mut fifth, Some(&key), &initial(50)).await;
        let (p, a) = next(&server).await;
        assert_eq!(p, initial(50), "the new one is in");
        assert_eq!(server.connections(), MOST_FROM_ONE);
        drop(quiet);
        tokio::time::sleep(Duration::from_millis(200)).await;
        // Four that are in (their handshakes done) stay: a fifth is closed at once
        server.settled(&a).unwrap();
        let mut held = vec![fifth];
        let mut ins = vec![a];
        for i in 0..MOST_FROM_ONE as u8 - 1 {
            let mut c = TcpStream::connect(addr).await.unwrap();
            send(&mut c, Some(&key), &initial(i)).await;
            let (_, a) = next_from(&server, &ins).await;
            server.settled(&a).unwrap();
            ins.push(a);
            held.push(c);
        }
        assert_eq!(server.connections(), MOST_FROM_ONE);
        let mut sixth = TcpStream::connect(addr).await.unwrap();
        assert!(closed_after(&mut sixth, 1).await.unwrap() < 0.5);
        assert_eq!(server.connections(), MOST_FROM_ONE);
    }

    /// The next packet from a connection not among `seen` (an earlier one's
    /// later packets are passed over)
    async fn next_from(server: &Server, seen: &[SocketAddr]) -> (Vec<u8>, SocketAddr) {
        loop {
            let (p, a) = tokio::time::timeout(Duration::from_secs(2), next(server)).await.expect("it came");
            if !seen.contains(&a) {
                return (p, a);
            }
        }
    }

    #[tokio::test]
    async fn two_halfway_from_one_place_at_most() {
        let (key, keys, replays) = serving(8);
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let addr = listener.local_addr().unwrap();
        let server = Server::serve(listener, keys, replays).unwrap();
        // Two knock and stay halfway; a third that knocks is let go (quietly)
        let mut held = Vec::new();
        let mut seen = Vec::new();
        for i in 0..MOST_HALFWAY_FROM_ONE as u8 {
            let mut c = TcpStream::connect(addr).await.unwrap();
            send(&mut c, Some(&key), &initial(i)).await;
            seen.push(next_from(&server, &seen).await.1);
            held.push(c);
        }
        let mut third = TcpStream::connect(addr).await.unwrap();
        send(&mut third, Some(&key), &initial(9)).await;
        assert!(closed_after(&mut third, 4).await.is_some());
        assert!(tokio::time::timeout(Duration::from_millis(300), next_from(&server, &seen)).await.is_err(), "nothing of the third came through");
        // Once one is in, another may come
        server.settled(&seen[0]).unwrap();
        let mut fourth = TcpStream::connect(addr).await.unwrap();
        send(&mut fourth, Some(&key), &initial(10)).await;
        assert_eq!(next_from(&server, &seen).await.0, initial(10));
    }

    #[test]
    fn a_first_frame_already_there() {
        let mut pre = vec![0, 3, 7, 8, 9, 1, 2];
        assert_eq!(first_frame(&pre), Some((&[7u8, 8, 9][..], &[1u8, 2][..])));
        pre.truncate(4);
        assert_eq!(first_frame(&pre), None, "not whole yet");
        assert_eq!(first_frame(&[0x16, 0x03, 0x01]), None, "not a frame");
        assert_eq!(first_frame(&[0, 0, 1]), None);
        assert_eq!(first_frame(&[]), None);
    }

    fn conn(real: &str, number: u64, knocked: bool) -> (SocketAddr, Conn) {
        let real: SocketAddr = real.parse().unwrap();
        let (out, _) = mpsc::channel(1);
        let c = Conn {
            number,
            real,
            out,
            gone: Arc::default(),
            knocked: Arc::new(AtomicBool::new(knocked)),
            settled: Arc::new(AtomicBool::new(knocked)),
            which: None,
        };
        (SocketAddr::new(real.ip(), number as u16), c)
    }

    #[test]
    fn room_is_made_by_the_place_with_most_waiting() {
        // Full: 3 places of strangers who never knock, 4, 4 and 3; one
        // waiting from 192.0.2.9 (just connected); four knocked
        let mut o = HashMap::new();
        let mut n = 0;
        for (ip, k, knocked) in [("198.51.100.1", 4, false), ("198.51.100.2", 4, false), ("198.51.100.3", 3, false), ("192.0.2.9", 1, false), ("203.0.113.5", 4, true)] {
            for _ in 0..k {
                n += 1;
                let (a, c) = conn(&format!("{ip}:1000"), n, knocked);
                o.insert(a, c);
            }
        }
        assert_eq!(o.len(), MOST_CONNECTIONS);
        let home = |s: &str| place(s.parse().unwrap());
        // Someone new: the oldest from a place with four waiting goes, never
        // the one waiting alone, never one that knocked
        assert!(make_room(&mut o, home("192.0.2.10")));
        assert_eq!(o.len(), MOST_CONNECTIONS - 1);
        assert!(!o.values().any(|c| c.number == 1), "198.51.100.1's oldest went");
        assert!(o.values().any(|c| c.real.ip().to_string() == "192.0.2.9"));
        assert_eq!(o.values().filter(|c| c.knocked.load(Ordering::Relaxed)).count(), 4);
        // From a place that has four already: its own oldest waiting one
        let (a, c) = conn("192.0.2.10:1000", 100, false);
        o.insert(a, c);
        assert!(make_room(&mut o, home("198.51.100.2")));
        assert!(!o.values().any(|c| c.number == 5), "198.51.100.2's oldest went");
        // A place of four that all knocked: no room for a fifth from it
        assert!(!make_room(&mut o, home("203.0.113.5")));
        // Knocked but halfway (their handshakes not done) go when nobody's
        // waiting: the oldest from the place with most; those that are in, never
        let mut halfway_ones = HashMap::new();
        for (i, (ip, settled)) in [("203.0.113.1", true), ("203.0.113.2", false), ("203.0.113.2", false), ("203.0.113.3", false)].iter().enumerate() {
            let (a, c) = conn(&format!("{ip}:1000"), i as u64 + 1, true);
            c.settled.store(*settled, Ordering::Relaxed);
            halfway_ones.insert(a, c);
        }
        for i in 0..(MOST_CONNECTIONS - 4) as u64 {
            let (a, c) = conn(&format!("198.51.100.{}:1000", i / 4), 100 + i, true);
            halfway_ones.insert(a, c);
        }
        assert!(make_room(&mut halfway_ones, home("192.0.2.1")));
        assert!(!halfway_ones.values().any(|c| c.number == 2), "203.0.113.2's oldest halfway went");
        assert!(halfway_ones.values().any(|c| c.number == 1));
        assert_eq!(halfway(&halfway_ones, home("203.0.113.2"), 0), 1);

        // Nobody waiting at all, and full: no room
        let mut full = HashMap::new();
        for i in 0..MOST_CONNECTIONS as u64 {
            let (a, c) = conn(&format!("203.0.113.{}:1000", i / 4), i + 1, true);
            full.insert(a, c);
        }
        assert!(!make_room(&mut full, home("192.0.2.1")));
    }

    #[tokio::test]
    async fn silent_connections_go() {
        let (_, keys, replays) = serving(2);
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let addr = listener.local_addr().unwrap();
        let server = Server::serve(listener, keys, replays).unwrap();
        let mut s = TcpStream::connect(addr).await.unwrap();
        // (no knocked packet within 2 s: closed)
        let after = closed_after(&mut s, 4).await.unwrap();
        assert!((1.8..3.0).contains(&after));
        tokio::time::sleep(Duration::from_millis(100)).await;
        assert_eq!(server.connections(), 0);
    }

    #[tokio::test]
    async fn a_handshake_not_done_in_time_ends() {
        let (key, keys, replays) = serving(6);
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let addr = listener.local_addr().unwrap();
        let server = Server::serve(listener, keys, replays).unwrap();
        // Knocked, then packets every half second, but never settled
        let mut s = TcpStream::connect(addr).await.unwrap();
        send(&mut s, Some(&key), &initial(1)).await;
        let from = next(&server).await.1;
        // Settled in time: stays past it
        let mut t = TcpStream::connect(addr).await.unwrap();
        send(&mut t, Some(&key), &initial(2)).await;
        let from_t = next(&server).await.1;
        assert!(server.settled(&from_t).is_some());
        let started = std::time::Instant::now();
        let mut one = [0u8; 1];
        let mut i = 0u8;
        let ended = loop {
            i += 1;
            send(&mut s, Some(&key), &[0x41, i, 1, 2, 3]).await;
            if let Ok(r) = tokio::time::timeout(Duration::from_millis(500), s.read(&mut one)).await {
                assert_eq!(r.unwrap_or(0), 0);
                break started.elapsed().as_secs_f64();
            }
            assert!(started.elapsed() < Duration::from_secs(6), "never ended");
        };
        assert!(ended > 2.0 && ended < 4.5, "ended after {ended} s");
        assert!(server.outs.lock().unwrap().get(&from).is_none());
        send(&mut t, Some(&key), b"\x41 still here").await;
        // (past what the other one sent before it ended)
        loop {
            let (p, a) = tokio::time::timeout(Duration::from_secs(2), next(&server)).await.expect("it came");
            if a == from_t {
                assert_eq!(p, b"\x41 still here");
                break;
            }
        }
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
        let (_, keys, replays) = serving(3);
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let addr = listener.local_addr().unwrap();
        let server = Server::serve(listener, keys, replays).unwrap();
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
        let (key, keys, replays) = serving(4);
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let addr = listener.local_addr().unwrap();
        let server = Server::serve(listener, keys, replays).unwrap();
        let mut s = TcpStream::connect(addr).await.unwrap();
        send(&mut s, Some(&key), &initial(1)).await;
        let from = next(&server).await.1;
        let number = server.settled(&from).unwrap();
        // (another connection's number: not this one)
        server.close(&from, number + 1);
        assert_eq!(server.connections(), 1);
        server.close(&from, number);
        assert!(closed_after(&mut s, 3).await.unwrap() < 1.0, "closed well before the 25 s");
        assert_eq!(server.connections(), 0);
    }

    #[test]
    fn every_connection_has_an_address_of_its_own() {
        let mut o = HashMap::new();
        let real: SocketAddr = "192.0.2.1:5000".parse().unwrap();
        let mut seen = std::collections::HashSet::new();
        for n in [1u64, 2, 65535, 65536, 65537] {
            let a = as_quinn(&o, real, n);
            assert_eq!(a.ip(), real.ip());
            assert!(a.port() != 0 && seen.insert(a), "{a}");
            let (_, c) = conn("192.0.2.1:5000", n, true);
            o.insert(a, c);
        }
    }

    #[test]
    fn same_host_with_mapped_addresses() {
        let a: SocketAddr = "127.0.0.1:443".parse().unwrap();
        let b: SocketAddr = "[::ffff:127.0.0.1]:443".parse().unwrap();
        assert!(same_host(a, b));
        assert!(!same_host(a, "127.0.0.2:443".parse().unwrap()));
    }
}
