//! The whole line tried in one process: a door with a stand-in shell and a
//! stand-in screen, and the app's side against it: pairing, a wrong and a
//! right password, the picture, the sound both ways, a second connection by
//! the saved keys, and what must be refused (an unknown key, a changed key,
//! X25519 alone).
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

const CODE: &str = "482913";

fn frame_bytes(n: usize) -> Vec<u8> {
    (0..n).map(|i| (i * 7 % 253) as u8).collect()
}

/// A stand-in for zirah-remote-desktop: its hello, then a frame for each credit, and tiles once;
/// once the line says the app takes the sound, a packet of it; the microphone on when asked,
/// and what came from it back as sound (desk.rs, sound.rs)
async fn screen(stream: tokio::io::DuplexStream) {
    let (mut r, mut w) = tokio::io::split(stream);
    let _ = wire::write_json(&mut w, from_screen::HELLO, &json!({"width": 1280, "height": 800, "encoder": "check", "codec": "avc1.640033", "fps": 30})).await;
    let mut n = 0u32;
    while let Ok(Some((k, b))) = wire::read(&mut r, wire::MAX_MEDIA).await {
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
            to_screen::SOUND => { let _ = wire::write(&mut w, from_screen::SOUND, b"opus-from-the-zirah").await; }
            to_screen::ASK if b == [crate::desk::ask::MIC_ON] => { let _ = wire::write_json(&mut w, from_screen::MIC, &json!({"on": true, "why": "asked"})).await; }
            to_screen::MIC => {
                if let Some((_, opus, _)) = crate::sound::read(crate::sound::MIC, &b) {
                    let mut back = b"heard:".to_vec();
                    back.extend_from_slice(opus);
                    let _ = wire::write(&mut w, from_screen::SOUND, &back).await;
                }
            }
            to_screen::STOP => break,
            _ => {}
        }
    }
}

/// A stand-in for the shell: opens pairing, says yes to Pair, takes "right" as the password
async fn shell(mut from: mpsc::Receiver<ToShell>, to: mpsc::Sender<FromShell>, port: mpsc::Sender<u16>, log: mpsc::Sender<String>) {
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
            ToShell::Password { id, password } => {
                let ok = password == b"right";
                let _ = to.send(FromShell::PasswordResult { id: id.clone(), ok, left: if ok { 3 } else { 2 } }).await;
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
            ToShell::Live { group, cipher, .. } => {
                let _ = log.send(format!("live {group} {cipher}")).await;
            }
            _ => {}
        }
    }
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
    // (this app's page can play sound and use the microphone)
    crate::desk::app_can(true, true);
    let zirah = Identity::generate().unwrap();
    let zirah_key = zirah.ed25519;
    let app = Identity::generate().unwrap();
    let (tsx, tsr) = mpsc::channel(64);
    let (fsx, fsr) = mpsc::channel(64);
    let (psx, mut psr) = mpsc::channel(1);
    let (lsx, mut lsr) = mpsc::channel::<String>(64);
    tokio::spawn(shell(tsr, fsx.clone(), psx, lsx));
    let cfg = door::Config { port: 0, name: "Check Zirah".into(), look: "frosted".into(), announce: false, identity: zirah, peers: vec![] };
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
    out.push((session.desk.has(crate::desk::SOUND) && session.desk.has(crate::desk::MIC), format!("for work: {}", session.desk.names().join(", "))));
    let session = Arc::new(session);
    let _ = session.sign_in("wrong").await;
    let (mut ev, input) = session.clone().run().await;
    let mut wrong_said = false;
    let mut frames = Vec::new();
    let mut tiles = false;
    let mut went = false;
    let mut signed = false;
    let (mut sound, mut mic, mut heard) = (false, false, false);
    let done = |frames: &Vec<bool>, tiles: bool, heard: bool| frames.len() >= 3 && tiles && heard;
    while let Ok(Some(e)) = tokio::time::timeout(Duration::from_secs(10), ev.recv()).await {
        match e {
            Event::SignIn { ok: false, .. } if !signed => {
                wrong_said = true;
                let _ = session.sign_in("right").await;
            }
            Event::SignIn { ok: true, .. } => signed = true,
            Event::Go { can, width, height, .. } => {
                went = can == "use" && width == 1280 && height == 800;
                let _ = input.send(Input::MicAsk(true)).await;
            }
            Event::Frame { number, data, .. } => {
                frames.push(data == frame_bytes(30_000 + number as usize));
                if done(&frames, tiles, heard) {
                    break;
                }
            }
            Event::Tiles(_) => {
                tiles = true;
                if done(&frames, tiles, heard) {
                    break;
                }
            }
            Event::Sound(d) => match crate::sound::read(crate::sound::SOUND, &d) {
                Some((_, b"opus-from-the-zirah", _)) => sound = true,
                Some((_, b"heard:opus-from-the-app", _)) => {
                    heard = true;
                    if done(&frames, tiles, heard) {
                        break;
                    }
                }
                _ => {}
            },
            Event::Mic { on: true, .. } => {
                mic = true;
                let _ = input.send(Input::Mic(b"opus-from-the-app".to_vec())).await;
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
    out.push((sound, "the Zirah's sound, as a datagram".into()));
    out.push((mic && heard, "this computer's microphone: asked, on, and its packets there".into()));
    let _ = input.send(Input::Bye).await;
    tokio::time::sleep(Duration::from_millis(300)).await;

    // 2. Again, by the saved keys
    match Session::open(&app, addr, Some(&saved.peer), "Check App", "linux").await {
        Ok(s) => out.push((s.paired, "again later: by the keys saved at pairing".into())),
        Err(e) => out.push((false, format!("again later: {e:?}"))),
    }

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

