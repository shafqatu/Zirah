//! The whole line tried in one process: a door with a stand-in shell and a
//! stand-in screen, and the app's side against it: pairing, a wrong and a
//! right password, the picture, a second connection by the saved keys, the
//! same line over TCP where UDP gets no answer, through a relay (check/relay.rs),
//! and what must be refused (an unknown key, a changed key, X25519 alone,
//! something else on TCP).
//! `zirah-remote-line --check` prints it; `cargo test` runs it too.
use crate::app::{Event, Input, Refused, Session};
use crate::door::{self, FromShell, ToShell};
use crate::keys::{hex, spki_of, Identity, Peer};
use crate::media::{from_screen, to_screen};
use crate::wire;
use serde_json::json;
use std::net::SocketAddr;
use std::sync::Arc;
use std::time::Duration;
use tokio::sync::mpsc;

mod relay;

const CODE: &str = "482913";

/// The paths and addresses the stand-in shell heard in each hello
static HELLOS: std::sync::Mutex<Vec<(String, String)>> = std::sync::Mutex::new(Vec::new());

fn frame_bytes(n: usize) -> Vec<u8> {
    (0..n).map(|i| (i * 7 % 253) as u8).collect()
}

/// A stand-in for zirah-remote-desktop: its hello, then a frame for each credit, and tiles once
async fn screen(stream: tokio::io::DuplexStream) {
    let (mut r, mut w) = tokio::io::split(stream);
    let _ = wire::write_json(&mut w, from_screen::HELLO, &json!({"width": 1280, "height": 800, "encoder": "check", "codec": "avc1.640033", "fps": 30})).await;
    let mut n = 0u32;
    while let Ok(Some((k, _))) = wire::read(&mut r, wire::MAX_MEDIA).await {
        match k {
            to_screen::CREDIT if n < 3 => {
                n += 1;
                let mut body = n.to_be_bytes().to_vec();
                body.push((n == 1) as u8);
                body.extend_from_slice(&frame_bytes(30_000 + n as usize));
                let _ = wire::write(&mut w, from_screen::FRAME, &body).await;
                if n == 3 {
                    let mut t = 3u32.to_be_bytes().to_vec();
                    t.extend_from_slice(&0u16.to_be_bytes());
                    let _ = wire::write(&mut w, from_screen::TILES, &t).await;
                }
            }
            to_screen::STOP => break,
            _ => {}
        }
    }
}

/// The come-back key the stand-in shell gives (the real shell makes a random one each time)
/// The stand-in shell heard the app say it has the key (COME_BACK_GOT)
static GOT_KEY: std::sync::atomic::AtomicBool = std::sync::atomic::AtomicBool::new(false);
const BACK_KEY: &str = "6b6579206f6e65206b6579206f6e65206b6579206f6e65206b6579206f6e6521";
/// The stand-in shell's second step: "second" as the password asks for these six numbers next
const NUMBERS: &[u8] = b"135790";
/// How many sets of six numbers reached the stand-in shell (only ones it asked for may)
static CODES: std::sync::atomic::AtomicUsize = std::sync::atomic::AtomicUsize::new(0);

/// A stand-in for the shell: opens pairing, says yes to Pair, takes "right" as
/// the password, or "second" and then NUMBERS (the second step), gives
/// BACK_KEY once in and takes it to come back
async fn shell(mut from: mpsc::Receiver<ToShell>, to: mpsc::Sender<FromShell>, port: mpsc::Sender<u16>, log: mpsc::Sender<String>, links: mpsc::Sender<crate::relay::Report>) {
    while let Some(m) = from.recv().await {
        match m {
            ToShell::Ready { port: p, .. } => {
                let _ = to.send(FromShell::PairOpen { code: CODE.into(), may: "use".into(), seconds: 60 }).await;
                let _ = port.send(p).await;
            }
            ToShell::PairAsk { id, words, .. } => {
                let _ = log.send(format!("words {}", words.join(" "))).await;
                let _ = to.send(FromShell::PairAnswer { id, ok: true }).await;
            }
            ToShell::Password { id, password } if password == b"second" => {
                let _ = to.send(FromShell::PasswordResult { id, ok: true, left: 0, next: "code".into() }).await;
            }
            ToShell::Code { id, code } => {
                CODES.fetch_add(1, std::sync::atomic::Ordering::SeqCst);
                let ok = code == NUMBERS;
                let _ = to.send(FromShell::PasswordResult { id: id.clone(), ok, left: if ok { 0 } else { 2 }, next: if ok { String::new() } else { "code".into() } }).await;
                if ok {
                    let (a, b) = tokio::io::duplex(1 << 20);
                    tokio::spawn(screen(b));
                    let _ = to.send(FromShell::Media { id, can: "use".into(), stream: Box::new(a) }).await;
                }
            }
            ToShell::Password { id, password } => {
                let ok = password == b"right";
                let _ = to.send(FromShell::PasswordResult { id: id.clone(), ok, left: if ok { 3 } else { 2 }, next: String::new() }).await;
                if ok {
                    let _ = to.send(FromShell::Asking { id: id.clone(), seconds: 30 }).await;
                    let (a, b) = tokio::io::duplex(1 << 20);
                    tokio::spawn(screen(b));
                    let _ = to.send(FromShell::Media { id, can: "use".into(), stream: Box::new(a) }).await;
                }
            }
            ToShell::Refused { why, .. } => {
                let _ = log.send(format!("refused {why}")).await;
            }
            ToShell::Live { id, group, cipher } => {
                let _ = log.send(format!("live {group} {cipher}")).await;
                let _ = to.send(FromShell::ComeBackKey { id, key: crate::wipe::Secret(BACK_KEY.into()), seconds: 600 }).await;
            }
            ToShell::ComeBackGot { .. } => GOT_KEY.store(true, std::sync::atomic::Ordering::SeqCst),
            ToShell::Hello { path, address, .. } => HELLOS.lock().unwrap().push((path, address)),
            ToShell::Relay(r) => {
                let _ = links.try_send(r);
            }
            ToShell::ComeBack { id, key, leave } => {
                let ok = hex(&key) == BACK_KEY && !leave;
                let _ = to.send(FromShell::ComeBackResult { id: id.clone(), ok, why: if ok { String::new() } else { "wrong".into() } }).await;
                if ok {
                    let (a, b) = tokio::io::duplex(1 << 20);
                    tokio::spawn(screen(b));
                    let _ = to.send(FromShell::Media { id, can: "use".into(), stream: Box::new(a) }).await;
                }
            }
            _ => {}
        }
    }
}

/// A new connection that comes back with a key: Some(true) when it got in and
/// a frame came, Some(false) when the key was refused, None on anything else
async fn come_back(app: &Identity, addr: SocketAddr, zirah: &Peer, key: &str) -> Option<bool> {
    let s = Arc::new(Session::open(app, addr, Some(zirah), "Check App", "linux").await.ok()?);
    s.come_back(key, false).await.ok()?;
    let (mut ev, input) = s.clone().run().await;
    let mut answer = None;
    while let Ok(Some(e)) = tokio::time::timeout(Duration::from_secs(10), ev.recv()).await {
        match e {
            Event::ComeBack { ok: false, .. } => {
                answer = Some(false);
                break;
            }
            Event::ComeBack { ok: true, .. } => answer = Some(true),
            Event::Frame { .. } if answer == Some(true) => break,
            Event::Ended { .. } => break,
            _ => {}
        }
    }
    let _ = input.send(Input::Bye).await;
    answer
}

async fn over_tcp(app: &Identity, door: u16, zirah: &Peer) -> Vec<(bool, String)> {
    let mut out = Vec::new();
    // (a UDP port that takes everything and answers nothing)
    let Ok(hole) = std::net::UdpSocket::bind("127.0.0.1:0") else {
        return vec![(false, "over TCP: no UDP port to stand for a closed one".into())];
    };
    let Ok(quiet) = hole.local_addr() else { return vec![(false, "over TCP: no address".into())] };
    crate::tcp::reach_tcp_on(door);
    let started = std::time::Instant::now();
    match Session::open(app, quiet, Some(zirah), "Check App", "linux").await {
        Ok(s) => {
            let took = started.elapsed();
            out.push((s.path == crate::app::Path::Tcp && s.group == "X25519MLKEM768",
                      format!("UDP gets no answer: over TCP after {:.1} s, sealed the same ({})", took.as_secs_f32(), s.group)));
            out.push((took >= Duration::from_millis(1400), "TCP only once UDP had 1.5 s".into()));
            let s = Arc::new(s);
            let _ = s.sign_in("right").await;
            let (mut ev, input) = s.clone().run().await;
            let (mut went, mut frames) = (false, 0);
            while let Ok(Some(e)) = tokio::time::timeout(Duration::from_secs(10), ev.recv()).await {
                match e {
                    Event::Go { can, .. } => went = can == "use",
                    Event::Frame { number, data, .. } => {
                        frames += (data == frame_bytes(30_000 + number as usize)) as u32;
                        if frames == 3 {
                            break;
                        }
                    }
                    Event::Ended { why } => {
                        out.push((false, format!("over TCP: ended: {why}")));
                        break;
                    }
                    _ => {}
                }
            }
            out.push((went && frames == 3, format!("over TCP: in, the picture whole ({frames} frames)")));
            let _ = input.send(Input::Bye).await;
            tokio::time::sleep(Duration::from_millis(300)).await;
        }
        Err(e) => out.push((false, format!("over TCP: {e:?}"))),
    }
    // Something else on that TCP port: a proxy that opens sealed lines, with
    // its own TLS alert. Never taken: said as such.
    if let Ok(l) = tokio::net::TcpListener::bind("127.0.0.1:0").await {
        let fake = l.local_addr().map(|a| a.port()).unwrap_or(0);
        tokio::spawn(async move {
            while let Ok((mut c, _)) = l.accept().await {
                use tokio::io::AsyncWriteExt;
                let _ = c.write_all(&[0x15, 0x03, 0x03, 0x00, 0x02, 0x02, 0x28]).await;
                tokio::time::sleep(Duration::from_secs(2)).await;
            }
        });
        crate::tcp::reach_tcp_on(fake);
        match Session::open(app, quiet, Some(zirah), "Check App", "linux").await {
            Err(Refused::LooksInside) => out.push((true, "something else answering on TCP: refused, said as a network that looks inside".into())),
            r => out.push((false, format!("something else on TCP: {:?}", r.err()))),
        }
    }
    crate::tcp::reach_tcp_on(crate::tcp::WEB_PORT);
    drop(hole);
    out
}

async fn second_step(app: &Identity, addr: SocketAddr, zirah: &Peer) -> Vec<(bool, String)> {
    let mut out = Vec::new();
    let Ok(s) = Session::open(app, addr, Some(zirah), "Check App", "linux").await else {
        return vec![(false, "a second step: no connection".into())];
    };
    let s = Arc::new(s);
    let before = CODES.load(std::sync::atomic::Ordering::SeqCst);
    let _ = s.code("135790").await;   // (not asked for yet)
    tokio::time::sleep(Duration::from_millis(200)).await;
    out.push((CODES.load(std::sync::atomic::Ordering::SeqCst) == before, "six numbers before the password: not passed on".into()));
    out.push((s.code("12345").await.is_err() && s.code("12345a").await.is_err(), "the app sends only six numbers".into()));
    let _ = s.sign_in("second").await;
    let (mut ev, input) = s.clone().run().await;
    let (mut asked, mut wrong, mut went) = (false, false, false);
    while let Ok(Some(e)) = tokio::time::timeout(Duration::from_secs(10), ev.recv()).await {
        match e {
            Event::SignIn { ok: true, next, .. } if next == "code" && !asked => {
                asked = true;
                let _ = s.code("000 000").await;
            }
            Event::SignIn { ok: false, left, next, .. } if asked && next == "code" && left == 2 => {
                wrong = true;
                let _ = s.code("135 790").await;
            }
            Event::Go { .. } => {}
            Event::Frame { .. } => {
                went = true;
                break;
            }
            Event::Ended { .. } => break,
            _ => {}
        }
    }
    let _ = input.send(Input::Bye).await;
    tokio::time::sleep(Duration::from_millis(300)).await;
    out.push((asked, "a second step: the right password asks for six numbers".into()));
    out.push((wrong, "wrong numbers: refused, tries left, asked again".into()));
    out.push((went && CODES.load(std::sync::atomic::Ordering::SeqCst) == before + 2, "the right ones: in, a picture".into()));
    out
}

/// An app that offers what the seal doesn't take (X25519 alone, or AES-128
/// alone): must get nothing
#[allow(deprecated)]
async fn odd_app(addr: SocketAddr, zirah: &[u8; 32], me: &Identity, aes128_only: bool) -> bool {
    use rustls::client::danger::{HandshakeSignatureValid, ServerCertVerified, ServerCertVerifier};
    #[derive(Debug)]
    struct Any;
    impl ServerCertVerifier for Any {
        fn verify_server_cert(&self, _: &rustls::pki_types::CertificateDer<'_>, _: &[rustls::pki_types::CertificateDer<'_>], _: &rustls::pki_types::ServerName<'_>, _: &[u8], _: rustls::pki_types::UnixTime) -> Result<ServerCertVerified, rustls::Error> {
            Ok(ServerCertVerified::assertion())
        }
        fn verify_tls12_signature(&self, _: &[u8], _: &rustls::pki_types::CertificateDer<'_>, _: &rustls::DigitallySignedStruct) -> Result<HandshakeSignatureValid, rustls::Error> {
            Ok(HandshakeSignatureValid::assertion())
        }
        fn verify_tls13_signature(&self, _: &[u8], _: &rustls::pki_types::CertificateDer<'_>, _: &rustls::DigitallySignedStruct) -> Result<HandshakeSignatureValid, rustls::Error> {
            Ok(HandshakeSignatureValid::assertion())
        }
        fn supported_verify_schemes(&self) -> Vec<rustls::SignatureScheme> {
            vec![rustls::SignatureScheme::ED25519]
        }
        fn requires_raw_public_keys(&self) -> bool {
            true
        }
    }
    let provider = if aes128_only {
        let mut p = (*crate::seal::provider()).clone();
        p.cipher_suites = vec![rustls::crypto::ring::cipher_suite::TLS13_AES_128_GCM_SHA256];
        Arc::new(p)
    } else {
        Arc::new(rustls::crypto::ring::default_provider())
    };
    let der = rustls::pki_types::PrivateKeyDer::Pkcs8(rustls::pki_types::PrivatePkcs8KeyDer::from(me.pkcs8().to_vec()));
    let key = provider.key_provider.load_private_key(der).unwrap();
    let ck = Arc::new(rustls::sign::CertifiedKey::new(vec![rustls::pki_types::CertificateDer::from(spki_of(&me.ed25519))], key));
    let mut tls = rustls::ClientConfig::builder_with_provider(provider)
        .with_protocol_versions(&[&rustls::version::TLS13])
        .unwrap()
        .dangerous()
        .with_custom_certificate_verifier(Arc::new(Any))
        .with_client_cert_resolver(Arc::new(rustls::client::AlwaysResolvesClientRawPublicKeys::new(ck)));
    tls.alpn_protocols = vec![crate::seal::ALPN.to_vec()];
    let Ok(quic) = quinn::crypto::rustls::QuicClientConfig::try_from(tls) else { return true };
    let socket = std::net::UdpSocket::bind(if addr.is_ipv4() { "0.0.0.0:0" } else { "[::]:0" }).unwrap();   // as app.rs
    let runtime: Arc<dyn quinn::Runtime> = Arc::new(quinn::TokioRuntime);
    let inner = runtime.wrap_udp_socket(socket).unwrap();
    let s = crate::knock::Knock::new(inner, crate::knock::Side::App(crate::knock::paired_key(zirah)));
    let ep = quinn::Endpoint::new_with_abstract_socket(quinn::EndpointConfig::default(), None, s, runtime).unwrap();
    let Ok(c) = ep.connect_with(quinn::ClientConfig::new(Arc::new(quic)), addr, crate::seal::SERVER_NAME) else { return true };
    !matches!(tokio::time::timeout(Duration::from_secs(5), c).await, Ok(Ok(_)))
}

pub async fn run() -> Vec<(bool, String)> {
    let mut out = Vec::new();
    let zirah = Identity::generate().unwrap();
    let zirah_key = zirah.ed25519;
    let app = Identity::generate().unwrap();
    let (tsx, tsr) = mpsc::channel(64);
    let (fsx, fsr) = mpsc::channel(64);
    let (psx, mut psr) = mpsc::channel(1);
    let (lsx, mut lsr) = mpsc::channel::<String>(64);
    let (rsx, mut rsr) = mpsc::channel(64);
    tokio::spawn(shell(tsr, fsx.clone(), psx, lsx, rsx));
    let cfg = door::Config { port: 0, name: "Check Zirah".into(), look: "frosted".into(), announce: false, tcp: true, identity: zirah, peers: vec![], relay: None };
    tokio::spawn(door::run(cfg, tsx, fsr));
    let Some(port) = psr.recv().await else {
        out.push((false, "the door didn't open".into()));
        return out;
    };
    // Over 127.0.0.1, not ::1: on a Zirah the outgoing filter (OpenSnitch 1.6)
    // can't tell which program sends ECN-marked UDP over ::1, as QUIC sends it,
    // so its default answer drops it; IPv4 loopback it knows (tested 30 Dec on
    // the x86-64 image). The door takes both: it listens on [::] with IPV6_V6ONLY
    // off (door::bind_both), on Windows too.
    let addr: SocketAddr = format!("127.0.0.1:{port}").parse().unwrap();
    let mut logs = Vec::new();

    // 1. Pairing, then in on the same connection
    let session = match Session::open(&app, addr, None, "Check App", "linux").await {
        Ok(s) => s,
        Err(e) => {
            out.push((false, format!("reaching it to pair: {e:?}")));
            return out;
        }
    };
    out.push((session.group == "X25519MLKEM768", format!("sealed: TLS 1.3, {}, {}", session.group, session.cipher)));
    let words = session.pair(CODE).await;
    out.push((words.is_ok(), format!("six numbers (SPAKE2): {}", words.as_ref().map(|w| w.join(" ")).unwrap_or_else(|e| e.clone()))));
    let saved = session.pair_done().await;
    out.push((saved.is_ok(), "Pair pressed: both keys saved".to_string()));
    let Ok(saved) = saved else { return out };
    drop(session);
    let session = match Session::open(&app, addr, Some(&saved.peer), "Check App", "linux").await {
        Ok(s) => s,
        Err(e) => {
            out.push((false, format!("back by the saved keys: {e:?}")));
            return out;
        }
    };
    out.push((session.paired, "back by the keys saved at pairing".into()));
    let session = Arc::new(session);
    let _ = session.sign_in("wrong").await;
    let (mut ev, input) = session.clone().run().await;
    let mut wrong_said = false;
    let mut frames = Vec::new();
    let mut tiles = false;
    let mut went = false;
    let mut signed = false;
    let mut back_key = None;
    while let Ok(Some(e)) = tokio::time::timeout(Duration::from_secs(10), ev.recv()).await {
        match e {
            Event::SignIn { ok: false, .. } if !signed => {
                wrong_said = true;
                let _ = session.sign_in("right").await;
            }
            Event::SignIn { ok: true, .. } => signed = true,
            Event::Go { can, width, height, .. } => went = can == "use" && width == 1280 && height == 800,
            Event::Frame { number, data, .. } => {
                frames.push(data == frame_bytes(30_000 + number as usize));
                if frames.len() == 3 && tiles && back_key.is_some() {
                    break;
                }
            }
            Event::Tiles(_) => {
                tiles = true;
                if frames.len() == 3 && back_key.is_some() {
                    break;
                }
            }
            Event::ComeBackKey { key, seconds } => {
                back_key = Some((key, seconds));
                if frames.len() == 3 && tiles {
                    break;
                }
            }
            Event::Ended { why } => {
                out.push((false, format!("ended: {why}")));
                break;
            }
            _ => {}
        }
    }
    out.push((wrong_said, "a wrong password: refused, tries left".into()));
    out.push((signed && went, "the right one: in, to see and use".into()));
    out.push((frames.len() == 3 && frames.iter().all(|f| *f), format!("the picture: {} frames whole", frames.iter().filter(|f| **f).count())));
    out.push((tiles, "exact tiles on a stream of their own".into()));
    out.push((session.offers("come-back") && back_key.as_ref().is_some_and(|(k, s)| k.0 == BACK_KEY && *s == 600), "a one-time key for coming back, once in".into()));
    if back_key.is_some() {
        let said = session.got_back_key().await.is_ok();
        tokio::time::sleep(Duration::from_millis(300)).await;
        out.push((said && GOT_KEY.load(std::sync::atomic::Ordering::SeqCst), "the app says it has the key: the Zirah takes that one from now on".into()));
    }

    // 1b. Coming back after a drop: a wrong key is refused (the password then),
    // the right one lets it in again with a fresh picture
    if let Some((key, _)) = back_key {
        let wrong = "00".repeat(32);
        out.push((come_back(&app, addr, &saved.peer, &wrong).await == Some(false), "coming back with a wrong key: refused".into()));
        out.push((come_back(&app, addr, &saved.peer, &key.0).await == Some(true), "coming back with its key: in again, a fresh picture".into()));
    }
    let _ = input.send(Input::Bye).await;
    tokio::time::sleep(Duration::from_millis(300)).await;

    // 1c. A second step: six numbers sent before they're asked for go nowhere;
    // after the password they do: wrong ones are refused with tries left, the
    // right ones let it in
    out.extend(second_step(&app, addr, &saved.peer).await);

    // 2. Again, by the saved keys
    match Session::open(&app, addr, Some(&saved.peer), "Check App", "linux").await {
        Ok(s) => out.push((s.paired, "again later: by the keys saved at pairing".into())),
        Err(e) => out.push((false, format!("again later: {e:?}"))),
    }

    // 2b. A network that lets no UDP through: UDP to a port where nothing
    // answers, then the same line over TCP (the door's own TCP port here, 443
    // on a Zirah), sealed the same, all the way to the picture
    out.extend(over_tcp(&app, port, &saved.peer).await);

    // 2c. Through a relay: the door's link to it over UDP and TCP, apps
    // through it over UDP and TCP, and what it must never let through
    out.extend(relay::run(&app, &zirah_key, addr, &saved.peer, &fsx, &mut rsr).await);

    // 3. What must be refused
    let stranger = Identity::generate().unwrap();
    let fake = Peer { ed25519: hex(&zirah_key), mldsa: saved.peer.mldsa.clone(), name: "x".into(), system: String::new() };
    match Session::open(&stranger, addr, Some(&fake), "Stranger", "linux").await {
        Err(Refused::NotPaired) | Err(Refused::Failed { .. }) => out.push((true, "a key it doesn't know: refused".into())),
        r => out.push((false, format!("a key it doesn't know: {:?}", r.err()))),
    }
    // (its Ed25519 key as saved, its ML-DSA key not: someone with only half of its keys)
    let other = Identity::generate().unwrap();
    let changed = Peer { ed25519: hex(&zirah_key), mldsa: hex(&other.mldsa_public), name: "x".into(), system: String::new() };
    match Session::open(&app, addr, Some(&changed), "Check App", "linux").await {
        Err(Refused::KeyChanged) => out.push((true, "a Zirah whose key changed: refused, warned".into())),
        r => out.push((false, format!("a Zirah whose key changed: {:?}", r.err()))),
    }
    out.push((odd_app(addr, &zirah_key, &app, false).await, "a paired app with X25519 alone: no connection".into()));
    out.push((odd_app(addr, &zirah_key, &app, true).await, "a paired app with AES-128 alone: no connection".into()));
    let _ = fsx.send(FromShell::Off).await;
    while let Ok(l) = lsr.try_recv() {
        logs.push(l);
    }
    for l in logs {
        out.push((true, format!("(door) {l}")));
    }
    out
}

#[cfg(test)]
mod tests {
    #[tokio::test(flavor = "multi_thread", worker_threads = 2)]
    async fn the_whole_line() {
        let report = super::run().await;
        for (ok, l) in &report {
            eprintln!("{} {l}", if *ok { "ok" } else { "NO" });
        }
        assert!(report.iter().all(|(ok, _)| *ok));
    }
}

