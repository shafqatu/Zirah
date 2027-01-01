//! The whole line through a relay (CONTRACT.md "Through a relay"), in this
//! process: zirah-relay's own code (relay::serve) on 127.0.0.1, the door's
//! link to it over UDP and over TCP, apps through it over UDP and TCP to the
//! picture, and what it must never let through: strangers get nothing at
//! all, a Zirah not on its list and a relay whose key isn't the one given
//! are refused, a Zirah's packet without the link's MAC goes nowhere, a
//! first packet sent again is dropped, the direct knock key never works
//! through it (nor its key directly), its limits hold, and a Zirah's new
//! KEYS replace the old. The app knocks with its pairing's own relay key;
//! an app from before, with the one from the Zirah's public key.
use super::frame_bytes;
use crate::app::{Event, Input, Path, Refused, Session};
use crate::door::FromShell;
use crate::keys::{Identity, KnockSecret, Peer};
use crate::knock;
use crate::relay::serve::{Limits, Relay};
use crate::relay::{self, Report, Setting};
use crate::seal::{self, PairedApps, PinnedZirah};
use std::net::SocketAddr;
use std::sync::{Arc, Mutex, RwLock};
use std::time::{Duration, Instant};
use tokio::sync::{mpsc, watch};

type Out = Vec<(bool, String)>;

fn relay_on(limits: Limits) -> Option<(Arc<Relay>, [u8; 32])> {
    let id = Identity::generate().ok()?;
    let key = id.ed25519;
    let udp = std::net::UdpSocket::bind("127.0.0.1:0").ok()?;
    let tcp = std::net::TcpListener::bind("127.0.0.1:0").ok()?;
    Some((Relay::serve(id, udp, Some(tcp), limits, false).ok()?, key))
}

/// The first report that `want` takes, within `within`; else what came
async fn wait(links: &mut mpsc::Receiver<Report>, within: Duration, want: impl Fn(&Report) -> bool) -> Result<Report, String> {
    let until = tokio::time::Instant::now() + within;
    let mut seen = Vec::new();
    loop {
        match tokio::time::timeout_at(until, links.recv()).await {
            Ok(Some(r)) if want(&r) => return Ok(r),
            Ok(Some(r)) => seen.push(format!("{} {} {}", r.state, r.why, r.via)),
            _ => return Err(format!("nothing more in {} s; before: {}", within.as_secs(), if seen.is_empty() { "nothing".into() } else { seen.join(", ") })),
        }
    }
}

/// In with the right password, and the picture: whether it went, frames whole
pub(super) async fn picture(s: Session) -> (bool, u32, String) {
    let s = Arc::new(s);
    let _ = s.sign_in("right").await;
    let (mut ev, input) = s.clone().run().await;
    let (mut went, mut frames, mut why) = (false, 0, String::new());
    let again = super::Again::start();
    let mut within = super::Within::secs(30);
    while let Some(e) = within.next(&mut ev, Duration::from_secs(10)).await {
        match e {
            Event::Go { can, .. } => went = can == "use",
            Event::Frame { number, data, .. } => {
                frames += (data == frame_bytes(30_000 + number as usize)) as u32;
                if frames == 3 {
                    break;
                }
            }
            Event::Ended { why: w } => {
                why = w;
                break;
            }
            _ => {}
        }
    }
    let _ = input.send(Input::Bye).await;
    tokio::time::sleep(Duration::from_millis(300)).await;
    if why.is_empty() {
        why = within.note(&format!("3 whole frames ({frames} came{})", if went { "" } else { ", and no GO" }));
    }
    why.push_str(&again.note());
    (went, frames, why)
}

fn last_hello() -> Option<(String, String)> {
    super::HELLOS.lock().unwrap().last().cloned()
}

/// Each packet from a socket of its own
async fn send_each(to: SocketAddr, packets: &[Vec<u8>]) -> Vec<tokio::net::UdpSocket> {
    let mut socks = Vec::new();
    for p in packets {
        let s = tokio::net::UdpSocket::bind("127.0.0.1:0").await.unwrap();
        let _ = s.send_to(p, to).await;
        socks.push(s);
    }
    socks
}

/// Each packet from a socket of its own; true for each that got no answer at all
async fn unanswered(to: SocketAddr, packets: &[Vec<u8>]) -> Vec<bool> {
    let socks = send_each(to, packets).await;
    tokio::time::sleep(Duration::from_millis(1200)).await;
    socks.iter().map(|s| s.try_recv_from(&mut [0u8; 2048]).is_err()).collect()
}

/// A frame of "Over TCP": its length (u16) and it
fn frame(payload: &[u8]) -> Vec<u8> {
    [&(payload.len() as u16).to_be_bytes()[..], payload].concat()
}

/// A TCP stranger: what it sends, and whether it got nothing at all back and
/// the end came after 2 s (never at once: nothing to tell it apart by)
async fn tcp_stranger(to: SocketAddr, send: Vec<u8>) -> (bool, f32) {
    use tokio::io::{AsyncReadExt, AsyncWriteExt};
    let Ok(mut c) = tokio::net::TcpStream::connect(to).await else { return (false, 0.0) };
    let t = Instant::now();
    let _ = c.write_all(&send).await;
    let mut b = [0u8; 256];
    let got = match tokio::time::timeout(Duration::from_secs(5), c.read(&mut b)).await {
        Ok(Ok(0)) | Ok(Err(_)) => 0,
        Ok(Ok(n)) => n,
        Err(_) => 1,
    };
    let took = t.elapsed().as_secs_f32();
    (got == 0 && took >= 1.8, took)
}

/// A first packet as QUIC v1's look (long header, Initial), number n: what
/// makes a flow when tagged, though no Zirah makes anything of it
fn first_packet(n: u32) -> Vec<u8> {
    let mut p = vec![0xc0, 0, 0, 0, 1, 8];
    p.extend_from_slice(&n.to_be_bytes());
    p.resize(1200, 0x5a);
    p
}

/// An app's packet to a relay: naming relay knock key `named` of `zirah`'s by its id, tagged with `key`
fn to_relay(zirah: &[u8; 32], named: &[u8; 32], p: &[u8], key: &ring::hmac::Key) -> Vec<u8> {
    let mut d = relay::app_prefix(zirah, named);
    d.extend_from_slice(p);
    d.extend_from_slice(&knock::tag(key, p));
    d
}

/// A real first packet of the line or of a link (none tagged, or tagged
/// with `key`), as it leaves: caught on a socket that answers nothing
async fn caught_first(app: &Identity, pin: [u8; 32], link: bool, key: Option<ring::hmac::Key>) -> Option<Vec<u8>> {
    let catcher = tokio::net::UdpSocket::bind("127.0.0.1:0").await.ok()?;
    let to = catcher.local_addr().ok()?;
    let runtime: Arc<dyn quinn::Runtime> = Arc::new(quinn::TokioRuntime);
    let inner = runtime.wrap_udp_socket(std::net::UdpSocket::bind("127.0.0.1:0").ok()?).ok()?;
    let socket: Arc<dyn quinn::AsyncUdpSocket> = match key {
        Some(k) => knock::Knock::new(inner, knock::Side::App(k)),
        None => inner,
    };
    let config = if link { seal::link_endpoint_config() } else { quinn::EndpointConfig::default() };
    let ep = quinn::Endpoint::new_with_abstract_socket(config, None, socket, runtime).ok()?;
    let (client, name) = if link {
        (seal::link_client_config(app, PinnedZirah::new(Some(pin))).ok()?, seal::LINK_SERVER_NAME)
    } else {
        (seal::client_config(app, PinnedZirah::new(Some(pin))).ok()?, seal::SERVER_NAME)
    };
    let _connecting = ep.connect_with(client, to, name).ok()?;
    let mut b = vec![0u8; 2048];
    let (n, _) = tokio::time::timeout(Duration::from_secs(2), catcher.recv_from(&mut b)).await.ok()?.ok()?;
    b.truncate(n);
    ep.close(0u32.into(), b"");
    Some(b)
}

/// A handshake of the line to `to`, its packets tagged with `key` (through
/// a relay, naming relay knock key `named` by its id): whether it was done within 3 s
async fn handshake(app: &Identity, zirah: &[u8; 32], to: SocketAddr, key: ring::hmac::Key, named: Option<[u8; 32]>) -> bool {
    match kept(app, zirah, to, key, named).await {
        Some((ep, _c)) => {
            ep.close(0u32.into(), b"");
            true
        }
        None => false,
    }
}

/// A session that never signed in, let go so the Zirah hears it at once (it
/// would wait for the password meanwhile, one of the few it lets wait
/// through the relay: door.rs MOST_WAITING)
async fn gone(s: Session) {
    s.drop_line("bye");
    tokio::time::sleep(Duration::from_millis(300)).await;
}

/// The same, its connection kept (until the endpoint is closed or dropped)
async fn kept(app: &Identity, zirah: &[u8; 32], to: SocketAddr, key: ring::hmac::Key, named: Option<[u8; 32]>) -> Option<(quinn::Endpoint, quinn::Connection)> {
    let runtime: Arc<dyn quinn::Runtime> = Arc::new(quinn::TokioRuntime);
    let inner = runtime.wrap_udp_socket(std::net::UdpSocket::bind("127.0.0.1:0").ok()?).ok()?;
    let socket = match named {
        Some(n) => knock::Knock::app_via(inner, key, relay::app_prefix(zirah, &n)),
        None => knock::Knock::new(inner, knock::Side::App(key)),
    };
    let ep = quinn::Endpoint::new_with_abstract_socket(quinn::EndpointConfig::default(), None, socket, runtime).ok()?;
    let client = seal::client_config(app, PinnedZirah::new(Some(*zirah))).ok()?;
    let c = ep.connect_with(client, to, seal::SERVER_NAME).ok()?;
    match tokio::time::timeout(Duration::from_secs(3), c).await {
        Ok(Ok(c)) => Some((ep, c)),
        _ => {
            ep.close(0u32.into(), b"");
            None
        }
    }
}

/// Someone in between: takes every packet as it is, the last 16 bytes (the
/// knock's tag) cut off and never checked
#[derive(Debug)]
struct TakesAnyKnock(Arc<dyn quinn::AsyncUdpSocket>);

impl quinn::AsyncUdpSocket for TakesAnyKnock {
    fn create_io_poller(self: Arc<Self>) -> std::pin::Pin<Box<dyn quinn::UdpPoller>> {
        self.0.clone().create_io_poller()
    }

    fn try_send(&self, t: &quinn::udp::Transmit) -> std::io::Result<()> {
        self.0.try_send(t)
    }

    fn poll_recv(&self, cx: &mut std::task::Context, bufs: &mut [std::io::IoSliceMut<'_>], meta: &mut [quinn::udp::RecvMeta]) -> std::task::Poll<std::io::Result<usize>> {
        let n = std::task::ready!(self.0.poll_recv(cx, bufs, meta))?;
        for m in meta.iter_mut().take(n) {
            if m.len > knock::TAG && m.stride == m.len {
                m.len -= knock::TAG;
                m.stride = m.len;
            }
        }
        std::task::Poll::Ready(Ok(n))
    }

    fn local_addr(&self) -> std::io::Result<SocketAddr> {
        self.0.local_addr()
    }
}

async fn impostor() -> Option<(SocketAddr, quinn::Endpoint)> {
    let me = Identity::generate().ok()?;
    let runtime: Arc<dyn quinn::Runtime> = Arc::new(quinn::TokioRuntime);
    let inner = runtime.wrap_udp_socket(std::net::UdpSocket::bind("127.0.0.1:0").ok()?).ok()?;
    let server = seal::link_server_config(&me, Arc::new(PairedApps::default())).ok()?;
    let ep = quinn::Endpoint::new_with_abstract_socket(seal::link_endpoint_config(), Some(server), Arc::new(TakesAnyKnock(inner)), runtime).ok()?;
    let addr = ep.local_addr().ok()?;
    let e = ep.clone();
    tokio::spawn(async move {
        while let Some(i) = e.accept().await {
            tokio::spawn(async move {
                let _ = i.await;
            });
        }
    });
    Some((addr, ep))
}

/// Between an app and the relay: what each way carried
struct Between {
    addr: SocketAddr,
    socket: Arc<tokio::net::UdpSocket>,
    sent: Arc<Mutex<Vec<Vec<u8>>>>,
    back: Arc<Mutex<Vec<Vec<u8>>>>,
    task: tokio::task::JoinHandle<()>,
}

impl Drop for Between {
    fn drop(&mut self) {
        self.task.abort();
    }
}

async fn between(relay: SocketAddr) -> Between {
    let socket = Arc::new(tokio::net::UdpSocket::bind("127.0.0.1:0").await.unwrap());
    let addr = socket.local_addr().unwrap();
    let (sent, back) = (Arc::new(Mutex::new(Vec::new())), Arc::new(Mutex::new(Vec::new())));
    let (s, sn, bk) = (socket.clone(), sent.clone(), back.clone());
    let task = tokio::spawn(async move {
        let mut app = None;
        let mut b = vec![0u8; 2048];
        while let Ok((n, from)) = s.recv_from(&mut b).await {
            if from == relay {
                bk.lock().unwrap().push(b[..n].to_vec());
                if let Some(a) = app {
                    let _ = s.send_to(&b[..n], a).await;
                }
            } else {
                app = Some(from);
                sn.lock().unwrap().push(b[..n].to_vec());
                let _ = s.send_to(&b[..n], relay).await;
            }
        }
    });
    Between { addr, socket, sent, back, task }
}

pub(super) async fn run(app: &Identity, older: &Identity, zirah: &[u8; 32], door: SocketAddr, peer: &Peer, shell: &mpsc::Sender<FromShell>, links: &mut mpsc::Receiver<Report>) -> Out {
    let mut out = Vec::new();
    // The relay key the app tags with: its pairing's own (the relay knows
    // its flows by it); the older app's, the public one's (rk below)
    let ark = match peer.knock.bytes() {
        Some(mut s) => {
            let k = knock::relay_key_bytes(&s);
            crate::wipe::bytes(&mut s);
            k
        }
        None => knock::relay_key_bytes(zirah),
    };
    let plain = Peer { knock: KnockSecret::default(), ..peer.clone() };
    // (every app here is at 127.0.0.1, one place: room for all of them)
    let Some((a, a_key)) = relay_on(Limits { from_one_place: 64, new_a_minute: 100, ..Limits::default() }) else {
        return vec![(false, "a relay: no ports for it".into())];
    };
    let a_udp = a.udp_address();
    let a_tcp = a.tcp_address().unwrap();
    // (the relay's TCP port stands for 443, for the link and for apps)
    crate::tcp::reach_tcp_on(a_tcp.port());
    a.allow(&[(relay::sha256(zirah), "Check Zirah".into())]);
    let setting = Setting { name: "relay.check".into(), addresses: vec![a_udp], key: a_key };
    let _ = shell.send(FromShell::Relay(Some(setting.clone()))).await;
    match wait(links, Duration::from_secs(8), |r| r.state == "linked").await {
        Ok(r) => out.push((r.via == "udp" && r.address == a_udp.to_string() && a.links() == 1, format!("the link to the relay: up over {} ({})", r.via, r.address))),
        Err(e) => {
            out.push((false, format!("the link to the relay: {e}")));
            let _ = shell.send(FromShell::Relay(None)).await;
            crate::tcp::reach_tcp_on(crate::tcp::WEB_PORT);
            a.stop();
            return out;
        }
    }

    // Strangers at the relay: nothing comes back, whatever they send
    let rk = knock::relay_key_bytes(zirah);
    let id = relay::key_id(zirah, &rk);
    let p = first_packet(1);
    let mut other = vec![relay::FROM_APP, 9, 9, 9, 9, 9, 9, 9, 9];
    other.extend_from_slice(&p);
    other.extend_from_slice(&[7u8; 16]);
    let mut untagged = vec![relay::FROM_APP];
    untagged.extend_from_slice(&id);
    untagged.extend_from_slice(&p);
    untagged.extend_from_slice(&[0u8; 16]);
    let mut no_flow = vec![relay::RELAYED, 0, 0, 0, 1];
    no_flow.extend_from_slice(&[0x41; 100]);
    no_flow.extend_from_slice(&[0u8; 16]);
    let link_first = caught_first(app, a_key, true, None).await.unwrap_or_default();
    let line_first = caught_first(app, *zirah, false, None).await.unwrap_or_default();
    let tagged_direct = to_relay(zirah, &rk, &first_packet(2), &knock::paired_key(zirah));
    // (the relay key's tag, the Zirah's own id: a key no Zirah said)
    let mut own_id = vec![relay::FROM_APP];
    own_id.extend_from_slice(&relay::zirah_id(zirah));
    own_id.extend_from_slice(&first_packet(3));
    own_id.extend_from_slice(&knock::tag(&knock::key_of(&rk), &first_packet(3)));
    let strangers = [b"hello?".to_vec(), vec![0u8; 1200], other, untagged, no_flow, link_first.clone(), line_first, tagged_direct, own_id, Vec::new()];
    let quiet = unanswered(a_udp, &strangers).await;
    out.push((
        quiet.iter().all(|q| *q) && link_first.first().is_some_and(|b| *b >= 0x40) && a.flows() == 0,
         format!("strangers at the relay's UDP port: {} of {} kinds of packet answered (junk, zeros, another Zirah's, untagged, the direct key's, the Zirah's own id, no flow, a link's and the line's own first packets, empty)", quiet.iter().filter(|q| !**q).count(), quiet.len()),
    ));
    // A link's first packet, tagged: QUIC's Retry first (its address proved
    // before a handshake), smaller than what came; the same packet again: nothing
    match caught_first(app, a_key, true, Some(knock::link_key(&a_key))).await {
        Some(tagged) => {
            let socks = send_each(a_udp, std::slice::from_ref(&tagged)).await;
            let mut b = [0u8; 2048];
            let got = tokio::time::timeout(Duration::from_secs(1), socks[0].recv_from(&mut b)).await;
            let retry = matches!(got, Ok(Ok((n, _))) if n < tagged.len() / 2 && b[0] & 0xf0 == 0xf0);
            let again = unanswered(a_udp, std::slice::from_ref(&tagged)).await;
            out.push((retry && again[0], format!("a link's first packet: a Retry back first ({}), the same again nothing", match got { Ok(Ok((n, _))) => format!("{n} bytes for {}", tagged.len()), _ => "none".into() })));
        }
        None => out.push((false, "a link's first packet: not caught".into())),
    }
    // (all at once: each waits its 2 s side by side) nothing; a web
    // browser's words; an app's frame untagged; a link's first packet untagged
    let (t1, t2, t3, t4) = tokio::join!(
        tcp_stranger(a_tcp, Vec::new()),
        tcp_stranger(a_tcp, b"GET / HTTP/1.1\r\nHost: relay\r\n\r\n".to_vec()),
        tcp_stranger(a_tcp, frame(&strangers[3])),
        tcp_stranger(a_tcp, frame(&link_first)),
    );
    let tcp_said = [t1, t2, t3, t4];
    out.push((
        tcp_said.iter().all(|(ok, _)| *ok),
        format!("strangers at its TCP port: not a byte back, the end after {} s", tcp_said.iter().map(|(_, t)| format!("{t:.1}")).collect::<Vec<_>>().join(", ")),
    ));
    // More from one place than it holds (4 that haven't knocked): the oldest
    // goes at once, not 2 s on, so nobody can hold its files open
    {
        use tokio::io::AsyncReadExt;
        let mut held = Vec::new();
        for _ in 0..5 {
            if let Ok(c) = tokio::net::TcpStream::connect(a_tcp).await {
                held.push(c);
            }
            tokio::time::sleep(Duration::from_millis(30)).await;
        }
        let t = Instant::now();
        let ended = match held.first_mut() {
            Some(c) => matches!(tokio::time::timeout(Duration::from_millis(1500), c.read(&mut [0u8; 16])).await, Ok(Ok(0)) | Ok(Err(_))),
            None => false,
        };
        let took = t.elapsed().as_secs_f32();
        out.push((held.len() == 5 && ended && took < 1.0, format!("five that say nothing from one place: the oldest gone at once ({took:.2} s)")));
    }

    // An app through it over UDP, to the picture
    match Session::open_via(app, a_udp, peer, "Check App", "linux").await {
        Ok(s) => {
            let said = s.relay.clone();
            out.push((s.path == Path::Relay && s.group == "X25519MLKEM768", format!("an app through the relay over UDP: sealed end to end ({}, {})", s.group, s.path.name())));
            out.push((said.as_deref() == Some(setting.reach().as_str()), format!("the Zirah says its relay: {said:?}")));
            let (went, frames, why) = picture(s).await;
            out.push((went && frames == 3, format!("through the relay: in, the picture whole ({frames} frames){why}")));
            let hello = last_hello();
            out.push((hello == Some(("relay".into(), "127.0.0.1".into())), format!("the shell heard it came through the relay: {hello:?}")));
        }
        Err(e) => out.push((false, format!("an app through the relay over UDP: {e:?}"))),
    }
    // An app pairing (straight here): it isn't told the relay, only apps
    // paired already are
    let _ = shell.send(FromShell::PairOpen { code: super::CODE.into(), may: "use".into(), seconds: 30 }).await;
    tokio::time::sleep(Duration::from_millis(100)).await;
    match Session::open(&Identity::generate().unwrap(), door, None, "New App", "linux").await {
        Ok(s) => out.push((!s.paired && s.relay.is_none(), format!("an app pairing: the Zirah doesn't say its relay to it ({:?})", s.relay))),
        Err(e) => out.push((false, format!("an app pairing: {e:?}"))),
    }
    let _ = shell.send(FromShell::PairClose).await;

    // Through a socket that sees both ways: a first packet sent again is
    // dropped (from elsewhere: no flow; on the flow itself: not taken), and a
    // Zirah's packet without the link's MAC goes nowhere
    let b = between(a_udp).await;
    match Session::open_via(app, b.addr, peer, "Check App", "linux").await {
        Ok(s) => {
            let first = b.sent.lock().unwrap().first().cloned().unwrap_or_default();
            let elsewhere = send_each(a_udp, std::slice::from_ref(&first)).await;
            tokio::time::sleep(Duration::from_millis(1200)).await;
            let answered = elsewhere[0].try_recv_from(&mut [0u8; 2048]).is_ok();
            let flow = elsewhere[0].local_addr().ok().and_then(|at| a.flow_of(at, zirah, &ark));
            let initial = first.len() > 1 + relay::ID + knock::TAG && knock::is_initial(&first[1 + relay::ID..]);
            out.push((!answered && flow.is_none() && initial, format!("an app's first packet sent again from elsewhere: dropped (answered: {answered}, a flow: {flow:?})")));
            let _ = b.socket.send_to(&first, a_udp).await;
            const MARK: &[u8] = b"forged by a stranger";
            match a.flow_of(b.addr, zirah, &ark) {
                Some(flow) => {
                    let forged = |m: [u8; 16]| [&[relay::RELAYED][..], &flow.to_be_bytes(), b"\x41", MARK, &m].concat();
                    let made_up = relay::mac(&relay::mac_key(&[3u8; 32]), flow, &[b"\x41", MARK].concat());
                    let _ = unanswered(a_udp, &[forged([0u8; 16]), forged(made_up)]).await;
                    let reached = b.back.lock().unwrap().iter().any(|d| d.windows(MARK.len()).any(|w| w == MARK));
                    out.push((!reached, "a Zirah's packet without the link's MAC (none, a made-up key's): goes nowhere".into()));
                }
                None => out.push((false, "the relay has no flow for the app in between".into())),
            }
            let (went, frames, why) = picture(s).await;
            out.push((went && frames == 3, format!("and the line through it still whole ({frames} frames){why}")));
        }
        Err(e) => out.push((false, format!("an app through the relay, watched: {e:?}"))),
    }
    drop(b);
    // An app from before through it: the relay key from the Zirah's public
    // key, taken while its pairing knocks that way
    match Session::open_via_from_before(older, a_udp, &plain, "Older App", "linux").await {
        Ok(s) => {
            out.push((s.paired && s.path == Path::Relay, "an app from before through the relay: in, with the old relay key".into()));
            gone(s).await;
        }
        Err(e) => out.push((false, format!("an app from before through the relay: {e:?}"))),
    }

    // The knock keys: the direct one never through the relay, the relay's
    // never directly; and an app that isn't paired gets nowhere through it
    out.push((!handshake(app, zirah, a_udp, knock::paired_key(zirah), Some(rk)).await, "tagged with the key that knocks directly: nothing through the relay".into()));
    out.push((!handshake(app, zirah, door, knock::relay_key(zirah), None).await, "tagged with the relay's key: nothing on the Zirah's own port".into()));
    out.push((handshake(app, zirah, a_udp, knock::relay_key(zirah), Some(rk)).await, "tagged with the relay's key, through it: the handshake".into()));
    let stranger = Identity::generate().unwrap();
    match Session::open_via(&stranger, a_udp, peer, "Stranger", "linux").await {
        Err(Refused::NotPaired) | Err(Refused::Failed { .. }) | Err(Refused::NoAnswer) => out.push((true, "an app that isn't paired, through the relay: refused".into())),
        r => out.push((false, format!("an app that isn't paired, through the relay: {:?}", r.err()))),
    }

    // A network that lets no UDP through: the app over TCP 443 to the relay
    let hole = std::net::UdpSocket::bind("127.0.0.1:0").unwrap();
    let quiet_addr = hole.local_addr().unwrap();
    match Session::open_via(app, quiet_addr, peer, "Check App", "linux").await {
        Ok(s) => {
            out.push((s.path == Path::RelayTcp, format!("no UDP: an app through the relay over TCP ({})", s.path.name())));
            let (went, frames, why) = picture(s).await;
            out.push((went && frames == 3, format!("over TCP through the relay: the picture whole ({frames} frames){why}")));
            let hello = last_hello();
            out.push((hello.as_ref().is_some_and(|h| h.0 == "relay-tcp"), format!("the shell heard: {hello:?}")));
        }
        Err(e) => out.push((false, format!("an app through the relay over TCP: {e:?}"))),
    }

    // The Zirah where no UDP gets out: its link over TCP 443, and an app through it
    let _ = shell.send(FromShell::Relay(Some(Setting { addresses: vec![quiet_addr], ..setting.clone() }))).await;
    match wait(links, Duration::from_secs(12), |r| r.state == "linked").await {
        Ok(r) => {
            out.push((r.via == "tcp" && r.address == a_tcp.to_string(), format!("no UDP from the Zirah: its link over {} ({})", r.via, r.address)));
            match Session::open_via(app, a_udp, peer, "Check App", "linux").await {
                Ok(s) => {
                    let (went, frames, why) = picture(s).await;
                    out.push((went && frames == 3, format!("an app through a link over TCP: the picture whole ({frames} frames){why}")));
                }
                Err(e) => out.push((false, format!("an app through a link over TCP: {e:?}"))),
            }
        }
        Err(e) => out.push((false, format!("the link over TCP: {e}"))),
    }
    drop(hole);

    // Its addresses looked up again with the one it's linked to still there
    // (here every one is 127.0.0.1: TCP 443 to it is the same): the link stays
    let _ = shell.send(FromShell::Relay(Some(setting.clone()))).await;
    let stayed = wait(links, Duration::from_millis(1500), |_| true).await;
    out.push((stayed.is_err() && a.links() == 1, format!("looked up again, its address still there: the link stays ({})", stayed.err().unwrap_or_else(|| "it went".into()))));
    // None, then the relay again: the link again at once, UDP first
    let _ = shell.send(FromShell::Relay(None)).await;
    tokio::time::sleep(Duration::from_millis(300)).await;
    let _ = shell.send(FromShell::Relay(Some(setting.clone()))).await;
    let back = wait(links, Duration::from_secs(8), |r| r.state == "linked" && r.via == "udp").await;
    out.push((back.is_ok(), "no relay, then the relay again: the link again at once, over UDP".into()));
    // The same addresses in another order, or more of them: nothing changes
    let _ = shell.send(FromShell::Relay(Some(Setting { addresses: vec![quiet_addr, a_udp], ..setting.clone() }))).await;
    let _ = shell.send(FromShell::Relay(Some(Setting { addresses: vec![a_udp, quiet_addr], ..setting.clone() }))).await;
    let stayed = wait(links, Duration::from_millis(1500), |_| true).await;
    out.push((stayed.is_err() && a.links() == 1, "more addresses, in another order: the link stays".into()));
    a.allow(&[]);
    match wait(links, Duration::from_secs(6), |r| r.state == "refused").await {
        Ok(r) => {
            let t = Instant::now();
            while a.links() > 0 && t.elapsed() < Duration::from_secs(3) {
                tokio::time::sleep(Duration::from_millis(50)).await;
            }
            out.push((r.why == "not-allowed" && a.links() == 0, format!("forgotten at the relay: refused, {}; {} linked there", r.why, a.links())));
        }
        Err(e) => out.push((false, format!("forgotten at the relay: {e}"))),
    }
    a.allow(&[(relay::sha256(zirah), "Check Zirah".into())]);
    let again = wait(links, Duration::from_secs(12), |r| r.state == "linked").await;
    out.push((again.is_ok() && a.links() == 1, "on its list again: linked again by itself".into()));

    // Another key than the relay's: its port is as silent to this Zirah as
    // to any stranger, over UDP and TCP
    let t = Instant::now();
    let _ = shell.send(FromShell::Relay(Some(Setting { key: [0x42; 32], ..setting.clone() }))).await;
    match wait(links, Duration::from_secs(10), |r| r.state != "linking").await {
        Ok(r) => out.push((r.state == "unreachable", format!("another key than the relay's: {} after {:.1} s (it answers nobody without its key)", r.state, t.elapsed().as_secs_f32()))),
        Err(e) => out.push((false, format!("another key than the relay's: {e}"))),
    }
    // Someone else at the relay's address, with keys of its own (taking any
    // knock): refused, its key isn't the one given
    match impostor().await {
        Some((addr, _ep)) => {
            let _ = shell.send(FromShell::Relay(Some(Setting { addresses: vec![addr], ..setting.clone() }))).await;
            match wait(links, Duration::from_secs(6), |r| r.state == "refused").await {
                Ok(r) => {
                    out.push((r.why == "key-changed" && r.via == "udp", format!("someone else at the relay's address: said, {}", r.why)));
                    // (anyone between can answer with a key of its own: the
                    // other ways are still tried, and the relay itself is at TCP 443 there)
                    match wait(links, Duration::from_secs(12), |r| r.state == "linked").await {
                        Ok(r) => out.push((r.via == "tcp" && r.address == a_tcp.to_string(), format!("and the other ways still tried: linked over {} ({})", r.via, r.address))),
                        Err(e) => out.push((false, format!("someone else at the relay's address, the other ways: {e}"))),
                    }
                }
                Err(e) => out.push((false, format!("someone else at the relay's address: {e}"))),
            }
        }
        None => out.push((false, "someone else at the relay's address: couldn't stand in for one".into())),
    }
    // One that doesn't take this Zirah
    if let Some((b, b_key)) = relay_on(Limits::default()) {
        let _ = shell.send(FromShell::Relay(Some(Setting { name: "other.check".into(), addresses: vec![b.udp_address()], key: b_key }))).await;
        match wait(links, Duration::from_secs(6), |r| r.state == "refused").await {
            Ok(r) => out.push((r.why == "not-allowed" && b.links() == 0, format!("a relay that doesn't take this Zirah: refused, {}", r.why))),
            Err(e) => out.push((false, format!("a relay that doesn't take it: {e}"))),
        }
        b.stop();
    }

    // Another Zirah saying this one's relay key first: it gets none of its flows
    out.extend(claimed(app, older, zirah, peer, shell, links).await);
    // Limits: two flows a Zirah here (proven ones), forgotten after 2 s with nothing, one link
    out.extend(limits(app, zirah, shell, links).await);
    let _ = shell.send(FromShell::Relay(None)).await;
    a.stop();
    // KEYS replaced while linked (a stand-in Zirah: the door has one key yet)
    out.extend(keys_replaced(app).await);
    crate::tcp::reach_tcp_on(crate::tcp::WEB_PORT);
    out
}

/// Another Zirah on the relay's list, linked first, says this one's relay key
/// (until 0.1.1 anyone can work it out from this one's public key): the relay
/// takes it as that one's own, by an id of its own, so this Zirah's apps
/// still reach this Zirah through it, never the other
async fn claimed(app: &Identity, older: &Identity, zirah: &[u8; 32], peer: &Peer, shell: &mpsc::Sender<FromShell>, links: &mut mpsc::Receiver<Report>) -> Out {
    let mut out = Vec::new();
    let Some((e, e_key)) = relay_on(Limits { from_one_place: 64, new_a_minute: 100, ..Limits::default() }) else {
        return vec![(false, "a relay for a key said by another Zirah: no ports".into())];
    };
    let other = Identity::generate().unwrap();
    e.allow(&[(relay::sha256(zirah), "Check Zirah".into()), (relay::sha256(&other.ed25519), "Another".into())]);
    let setting = Setting { name: "claimed.check".into(), addresses: vec![e.udp_address()], key: e_key };
    let (_s, at) = watch::channel(Some(setting.clone()));
    let (_k, keys) = watch::channel(vec![knock::relay_key_bytes(zirah)]);
    let (tx, mut rx) = mpsc::channel(16);
    let first = tokio::spawn(relay::keep_up(Arc::new(other), at, keys, relay::Flows::new(), tx));
    let linked = wait(&mut rx, Duration::from_secs(8), |r| r.state == "linked").await;
    // (its KEYS in before this Zirah links)
    tokio::time::sleep(Duration::from_millis(300)).await;
    let _ = shell.send(FromShell::Relay(Some(setting))).await;
    match (linked, wait(links, Duration::from_secs(8), |r| r.state == "linked").await) {
        (Ok(_), Ok(_)) => match Session::open_via(app, e.udp_address(), peer, "Check App", "linux").await {
            Ok(s) => {
                let path = s.path;
                let (went, frames, why) = picture(s).await;
                out.push((path == Path::Relay && went && frames == 3 && e.links() == 2, format!("another Zirah saying this one's relay key first: an app still reaches this one through the relay ({frames} frames){why}")));
            }
            Err(err) => out.push((false, format!("another Zirah saying this one's relay key first: {err:?}"))),
        },
        (a, b) => out.push((false, format!("another Zirah saying this one's relay key first: links {:?} {:?}", a.err(), b.err()))),
    }
    // The key it said is the old one (from this Zirah's public key): an app
    // from before, knocking with it, still reaches this one, never the other
    let plain = Peer { knock: KnockSecret::default(), ..peer.clone() };
    match Session::open_via_from_before(older, e.udp_address(), &plain, "Older App", "linux").await {
        Ok(s) => {
            out.push((s.paired && s.path == Path::Relay, "and an app from before, with that old relay key: this one, through the relay".into()));
            gone(s).await;
        }
        Err(err) => out.push((false, format!("an app from before, the old relay key claimed by another Zirah: {err:?}"))),
    }
    first.abort();
    e.stop();
    out
}

async fn limits(app: &Identity, zirah: &[u8; 32], shell: &mpsc::Sender<FromShell>, links: &mut mpsc::Receiver<Report>) -> Out {
    let mut out = Vec::new();
    let Some((c, c_key)) = relay_on(Limits { links: 1, flows_per_zirah: 2, idle: Duration::from_secs(2), ..Limits::default() }) else {
        return vec![(false, "a relay with small limits: no ports".into())];
    };
    c.allow(&[(relay::sha256(zirah), String::new())]);
    let _ = shell.send(FromShell::Relay(Some(Setting { name: "small.check".into(), addresses: vec![c.udp_address()], key: c_key }))).await;
    if let Err(e) = wait(links, Duration::from_secs(8), |r| r.state == "linked").await {
        c.stop();
        return vec![(false, format!("a relay with small limits: {e}"))];
    }
    let rk = knock::relay_key_bytes(zirah);
    let key = knock::key_of(&rk);
    // First packets from addresses that never answer (as anyone with the
    // key could send, with any address on them): taken, none proven, so
    // none counts toward the 2
    let packets: Vec<Vec<u8>> = (10..13).map(|n| to_relay(zirah, &rk, &first_packet(n), &key)).collect();
    let socks = send_each(c.udp_address(), &packets).await;
    // Each sent again until the relay has a flow for it, as an app's QUIC
    // does: the Zirah says "linked" once its KEYS are written, and on a slow
    // computer a first packet can come before the relay has read them (not
    // linked yet: dropped). Within the relay's 2 s idle limit
    let until = tokio::time::Instant::now() + Duration::from_millis(1800);
    loop {
        tokio::time::sleep(Duration::from_millis(100)).await;
        let mut waiting = 0;
        for (s, p) in socks.iter().zip(&packets) {
            if c.flow_of(s.local_addr().unwrap(), zirah, &rk).is_none() {
                waiting += 1;
                let _ = s.send_to(p, c.udp_address()).await;
            }
        }
        if waiting == 0 || tokio::time::Instant::now() >= until {
            break;
        }
    }
    let (all, unproven) = (c.flows(), c.unproven());
    out.push((all == 3 && unproven == 3, format!("first packets from addresses that never answer: {all} flows, {unproven} of them not proven, counted toward nothing")));
    // Two apps: each proven by answering the Zirah's Retry, and counted
    let one = kept(app, zirah, c.udp_address(), key.clone(), Some(rk)).await;
    let two = kept(app, zirah, c.udp_address(), key.clone(), Some(rk)).await;
    let proven = c.flows() - c.unproven();
    let before = c.flows();
    let _b = send_each(c.udp_address(), &[to_relay(zirah, &rk, &first_packet(14), &key)]).await;
    tokio::time::sleep(Duration::from_millis(300)).await;
    out.push((
        one.is_some() && two.is_some() && proven == 2 && c.flows() <= before,
        format!("flows a Zirah: 2 apps' through the Zirah's Retry, {proven} proven, then a new first packet not taken ({before} flows, {} after)", c.flows()),
    ));
    // (the apps still there, saying nothing)
    let t = Instant::now();
    while c.flows() > 0 && t.elapsed() < Duration::from_secs(5) {
        tokio::time::sleep(Duration::from_millis(100)).await;
    }
    out.push((c.flows() == 0 && t.elapsed() >= Duration::from_millis(900), format!("nothing for 2 s: forgotten (GONE), after {:.1} s more", t.elapsed().as_secs_f32())));
    drop((one, two));
    let t = Instant::now();
    let again = handshake(app, zirah, c.udp_address(), key.clone(), Some(rk)).await;
    let took = t.elapsed().as_secs_f32();
    out.push((again, format!("then a new app's is taken ({took:.1} s; the relay has {} flows, {} not proven)", c.flows(), c.unproven())));
    // One link here at most: a second Zirah is refused as full
    let other = Identity::generate().unwrap();
    c.allow(&[(relay::sha256(zirah), String::new()), (relay::sha256(&other.ed25519), String::new())]);
    let (_s, setting) = watch::channel(Some(Setting { name: "small.check".into(), addresses: vec![c.udp_address()], key: c_key }));
    let (_k, keys) = watch::channel(vec![knock::relay_key_bytes(&other.ed25519)]);
    let (tx, mut rx) = mpsc::channel(16);
    let second = tokio::spawn(relay::keep_up(Arc::new(other), setting, keys, relay::Flows::new(), tx));
    match wait(&mut rx, Duration::from_secs(6), |r| r.state == "refused").await {
        Ok(r) => out.push((r.why == "full" && c.links() == 1, format!("more Zirahs than it takes: refused, {}", r.why))),
        Err(e) => out.push((false, format!("more Zirahs than it takes: {e}"))),
    }
    second.abort();
    c.stop();
    out
}

/// A Zirah's KEYS replaced while linked: the old key's flows go, it makes no
/// more, and the new one does
async fn keys_replaced(app: &Identity) -> Out {
    let mut out = Vec::new();
    let Some((d, d_key)) = relay_on(Limits { new_a_minute: 100, ..Limits::default() }) else {
        return vec![(false, "a relay for KEYS: no ports".into())];
    };
    let z = Identity::generate().unwrap();
    let zk = z.ed25519;
    d.allow(&[(relay::sha256(&zk), "Stand-in".into())]);
    let (k1, k2) = (knock::relay_key_bytes(b"one pairing's secret"), knock::relay_key_bytes(b"another's"));
    // The stand-in Zirah's third way in, as the door's: the same keys checked again
    let flows = relay::Flows::new();
    let apps = Arc::new(PairedApps::default());
    apps.known.write().unwrap().insert(app.ed25519);
    let guard = Arc::new(RwLock::new(knock::Keys::new(vec![(knock::key_of(&k1), knock::Which::Own(app.ed25519))])));
    let runtime: Arc<dyn quinn::Runtime> = Arc::new(quinn::TokioRuntime);
    let mut server = seal::server_config(&z, apps).unwrap();
    server.migration(false);
    let mut config = quinn::EndpointConfig::default();
    config.supported_versions(vec![1]);
    let ep = quinn::Endpoint::new_with_abstract_socket(config, Some(server), knock::Knock::guarded(flows.clone(), guard.clone(), knock::Replays::new()), runtime).unwrap();
    let accepting = {
        let ep = ep.clone();
        tokio::spawn(async move {
            while let Some(i) = ep.accept().await {
                tokio::spawn(async move {
                    if let Ok(c) = i.await {
                        tokio::time::sleep(Duration::from_secs(5)).await;
                        drop(c);
                    }
                });
            }
        })
    };
    let (_s, setting) = watch::channel(Some(Setting { name: "keys.check".into(), addresses: vec![d.udp_address()], key: d_key }));
    let (keys_tx, keys) = watch::channel(vec![k1]);
    let (tx, mut rx) = mpsc::channel(16);
    let link = tokio::spawn(relay::keep_up(Arc::new(z), setting, keys, flows.clone(), tx));
    if let Err(e) = wait(&mut rx, Duration::from_secs(8), |r| r.state == "linked").await {
        link.abort();
        d.stop();
        return vec![(false, format!("a stand-in Zirah's link: {e}"))];
    }
    let first = handshake(app, &zk, d.udp_address(), knock::key_of(&k1), Some(k1)).await;
    let made = d.flows();
    keys_tx.send_replace(vec![k2]);
    *guard.write().unwrap() = knock::Keys::new(vec![(knock::key_of(&k2), knock::Which::Own(app.ed25519))]);
    tokio::time::sleep(Duration::from_millis(500)).await;
    let gone = d.flows();
    let old = handshake(app, &zk, d.udp_address(), knock::key_of(&k1), Some(k1)).await;
    let new = handshake(app, &zk, d.udp_address(), knock::key_of(&k2), Some(k2)).await;
    out.push((first && made == 1, "KEYS: a handshake by the key the Zirah gave".into()));
    out.push((gone == 0 && !old && new, format!("KEYS replaced while linked: its flows forgotten ({made} → {gone}), the old key gets nothing, the new one a handshake")));
    link.abort();
    accepting.abort();
    ep.close(0u32.into(), b"");
    d.stop();
    out
}
