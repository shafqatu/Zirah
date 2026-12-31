//! The whole line tried in one process: a door with a stand-in shell and a
//! stand-in screen, and the app's side against it: pairing, a wrong and a
//! right password, the picture, the sound both ways, copies on the clipboard
//! both ways and dropped files (carry.rs), a second connection by
//! the saved keys, and what must be refused (an unknown key, a changed key,
//! X25519 alone).
//! `zirah-remote-line --check` prints it; `cargo test` runs it too.
use crate::app::{Event, Input, Refused, Session};
use crate::door::{self, FromShell, ToShell};
use crate::keys::{hex, spki_of, Identity, Peer};
use crate::media::{from_screen, to_screen};
use crate::wire::{self, kind};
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
            // A copy from the app: held (CLIP_SET), and back as the Zirah's own copy
            to_screen::CLIP => {
                if let Some((n, what, data)) = crate::carry::read_clip(&b) {
                    let mut set = n.to_be_bytes().to_vec();
                    set.push(1);
                    let _ = wire::write(&mut w, from_screen::CLIP_SET, &set).await;
                    if what == crate::carry::TEXT {
                        let _ = wire::write(&mut w, from_screen::CLIPBOARD, data).await;
                    } else {
                        let mut back = vec![what];
                        back.extend_from_slice(data);
                        let _ = wire::write(&mut w, from_screen::CLIP, &back).await;
                    }
                }
            }
            to_screen::STOP => break,
            _ => {}
        }
    }
}

/// A stand-in for zirah-remote-files: says yes to each file but "refuse-me",
/// and that it's there once all its bytes came as they should (a pattern)
async fn keeper(stream: tokio::io::DuplexStream) {
    use crate::carry::keeper;
    let (mut r, mut w) = tokio::io::split(stream);
    let mut files: std::collections::HashMap<u32, (u64, u64, bool)> = Default::default();
    while let Ok(Some((k, b))) = wire::read(&mut r, keeper::PIECE + 16).await {
        if b.len() < 4 {
            continue;
        }
        let n = wire::u32_at(&b, 0);
        match k {
            keeper::FILE => {
                let h: serde_json::Value = serde_json::from_slice(&b[4..]).unwrap_or_default();
                if h["name"] == "refuse-me.bin" {
                    let _ = wire::write(&mut w, keeper::GOT, &keeper::numbered(n, b"\0room")).await;
                } else {
                    files.insert(n, (h["size"].as_u64().unwrap_or(0), 0, true));
                    let _ = wire::write(&mut w, keeper::READY, &keeper::numbered(n, &[])).await;
                }
            }
            keeper::DATA => {
                if let Some(f) = files.get_mut(&n) {
                    for (i, x) in b[4..].iter().enumerate() {
                        f.2 &= *x == ((f.1 + i as u64) % 251) as u8;
                    }
                    f.1 += (b.len() - 4) as u64;
                }
            }
            keeper::END => {
                let ok = files.remove(&n).is_some_and(|(size, got, same)| size == got && same);
                let _ = wire::write(&mut w, keeper::GOT, &keeper::numbered(n, if ok { &b"\x01"[..] } else { &b"\0error"[..] })).await;
            }
            _ => {}
        }
    }
}

/// A small PDF, whole
fn a_pdf() -> Vec<u8> {
    let mut v = b"%PDF-1.7\n%\xe2\xe3\xcf\xd3\n".to_vec();
    v.extend_from_slice(&frame_bytes(40_000));
    v.extend_from_slice(b"\nstartxref\n116\n%%EOF\n");
    v
}

/// A stand-in for the shell's side of "print-out": pages printed (2 copies),
/// a file sent, pages cut short on the way, and the word on each logged
async fn printer(stream: tokio::io::DuplexStream, log: mpsc::Sender<String>) {
    use crate::carry::back;
    let (mut r, mut w) = tokio::io::split(stream);
    async fn send(w: &mut tokio::io::WriteHalf<tokio::io::DuplexStream>, n: u32, head: serde_json::Value, data: Vec<u8>, end: bool) {
        use crate::carry::{back, keeper::numbered};
        let mut out = vec![(back::START, numbered(n, head.to_string().as_bytes()))];
        for p in data.chunks(back::PIECE) {
            out.push((back::DATA, numbered(n, p)));
        }
        out.push((if end { back::END } else { back::DROP }, numbered(n, &[])));
        for (k, b) in out {
            if wire::write(w, k, &b).await.is_err() {
                break;
            }
        }
    }
    let mut cut = a_pdf();
    cut.truncate(cut.len() - 9);
    let writer = async {
        send(&mut w, 1, json!({"what": "print", "title": "Quarterly report", "copies": 2}), a_pdf(), true).await;
        send(&mut w, 2, json!({"what": "send", "name": "notes for the app.txt", "size": 300_000}), pattern(300_000), true).await;
        send(&mut w, 3, json!({"what": "print", "title": "Cut short", "copies": 1}), cut, true).await;
        // (a path from the Zirah is never a name at the app's end)
        send(&mut w, 4, json!({"what": "send", "name": "../../.profile", "size": 3}), pattern(3), true).await;
        // (one the app stops as it starts, its word coming while the line reads
        // the shell's next piece; the one after it still whole)
        send(&mut w, 5, json!({"what": "send", "name": "stop this.bin", "size": 8 << 20}), pattern(8 << 20), true).await;
        send(&mut w, 6, json!({"what": "send", "name": "after.txt", "size": 1000}), pattern(1000), true).await;
        std::future::pending::<()>().await;
    };
    let reader = async {
        while let Ok(Some((k, b))) = wire::read(&mut r, 64).await {
            if k == back::GOT && b.len() >= 5 {
                let _ = log.send(format!("back {} {} {}", wire::u32_at(&b, 0), b[4] == 1, String::from_utf8_lossy(&b[5..]))).await;
            }
        }
    };
    tokio::select! { _ = writer => {}, _ = reader => {} }
}

fn pattern(n: usize) -> Vec<u8> {
    (0..n).map(|i| (i % 251) as u8).collect()
}

fn a_png() -> Vec<u8> {
    let mut v = b"\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR\0\0\x01\0\0\0\0\x80\x08\x06\0\0\0".to_vec();
    v.extend_from_slice(&frame_bytes(5000));
    v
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
                    let _ = to.send(FromShell::Media { id: id.clone(), can: "use".into(), stream: Box::new(a) }).await;
                    let (a, b) = tokio::io::duplex(1 << 20);
                    tokio::spawn(keeper(b));
                    let _ = to.send(FromShell::Files { id: id.clone(), stream: Box::new(a) }).await;
                    // (smaller than a piece, as a socket's buffer may be: the shell's pieces come in parts)
                    let (a, b) = tokio::io::duplex(48 << 10);
                    tokio::spawn(printer(b, log.clone()));
                    let _ = to.send(FromShell::PrintOut { id, stream: Box::new(a) }).await;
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
    // Copies both ways (a picture, and text too long for the control stream), two files
    let long_text = "Zirah ".repeat(12_000);
    let (mut set, mut picture_back, mut text_back) = (Vec::new(), false, false);
    let mut files_got: Vec<(u32, bool, String)> = Vec::new();
    // Pages and files from the Zirah: what came here, read whole
    let (btx, mut brx) = mpsc::channel::<String>(8);
    let mut came: Vec<String> = Vec::new();
    let done = |frames: &Vec<bool>, tiles: bool, heard: bool, set: &Vec<u32>, picture: bool, text: bool, files: &Vec<(u32, bool, String)>, came: &Vec<String>| {
        frames.len() >= 3 && tiles && heard && set.len() == 2 && picture && text && files.len() == 2 && came.iter().any(|c| c.starts_with("send 6 "))
    };
    loop {
        let e = tokio::select! {
            e = tokio::time::timeout(Duration::from_secs(10), ev.recv()) => match e {
                Ok(Some(e)) => e,
                _ => break,
            },
            Some(c) = brx.recv() => {
                came.push(c);
                if done(&frames, tiles, heard, &set, picture_back, text_back, &files_got, &came) {
                    break;
                }
                continue;
            }
        };
        match e {
            Event::SignIn { ok: false, .. } if !signed => {
                wrong_said = true;
                let _ = session.sign_in("right").await;
            }
            Event::SignIn { ok: true, .. } => signed = true,
            Event::Go { can, width, height, .. } => {
                went = can == "use" && width == 1280 && height == 800;
                let _ = input.send(Input::MicAsk(true)).await;
                let _ = input.send(Input::Clip { n: 1, what: crate::carry::PNG, data: a_png() }).await;
                let _ = input.send(Input::Clip { n: 2, what: crate::carry::TEXT, data: long_text.clone().into_bytes() }).await;
                // (one after another, as the app sends them: each one's number higher)
                let s = session.clone();
                tokio::spawn(async move {
                    for (n, name, size) in [(5u32, "notes.txt", 700_000usize), (6, "refuse-me.bin", 10)] {
                        let stop = std::sync::atomic::AtomicBool::new(false);
                        let _ = s.send_file(n, name, size as u64, &pattern(size)[..], |_| {}, &stop).await;
                    }
                });
            }
            Event::ClipSet { n, ok: true } => {
                set.push(n);
                if done(&frames, tiles, heard, &set, picture_back, text_back, &files_got, &came) {
                    break;
                }
            }
            Event::Picture(p) => {
                picture_back = p == a_png();
                if done(&frames, tiles, heard, &set, picture_back, text_back, &files_got, &came) {
                    break;
                }
            }
            Event::Clipboard(t) => {
                text_back = t == long_text;
                if done(&frames, tiles, heard, &set, picture_back, text_back, &files_got, &came) {
                    break;
                }
            }
            Event::FileGot { n, ok, why } => {
                files_got.push((n, ok, why));
                if done(&frames, tiles, heard, &set, picture_back, text_back, &files_got, &came) {
                    break;
                }
            }
            Event::Frame { number, data, .. } => {
                frames.push(data == frame_bytes(30_000 + number as usize));
                if done(&frames, tiles, heard, &set, picture_back, text_back, &files_got, &came) {
                    break;
                }
            }
            Event::Tiles(_) => {
                tiles = true;
                if done(&frames, tiles, heard, &set, picture_back, text_back, &files_got, &came) {
                    break;
                }
            }
            Event::Sound(d) => match crate::sound::read(crate::sound::SOUND, &d) {
                Some((_, b"opus-from-the-zirah", _)) => sound = true,
                Some((_, b"heard:opus-from-the-app", _)) => {
                    heard = true;
                    if done(&frames, tiles, heard, &set, picture_back, text_back, &files_got, &came) {
                        break;
                    }
                }
                _ => {}
            },
            Event::Mic { on: true, .. } => {
                mic = true;
                let _ = input.send(Input::Mic(b"opus-from-the-app".to_vec())).await;
            }
            // (read apart, as the app does, so the picture goes on meanwhile)
            Event::Print { n, title, copies, mut from } => {
                let (s, btx) = (session.clone(), btx.clone());
                tokio::spawn(async move {
                    let (mut all, mut buf) = (Vec::new(), vec![0u8; 65536]);
                    let ended = loop {
                        match from.read(&mut buf).await {
                            Ok(Some(k)) => all.extend_from_slice(&buf[..k]),
                            Ok(None) => break true,
                            Err(_) => break false,
                        }
                    };
                    let whole = ended && crate::carry::whole_pdf(&all, &all);
                    let _ = s.got(kind::PRINT_GOT, n, whole, if whole { "" } else { "short" }).await;
                    let _ = btx.send(format!("print {n} {title} x{copies} {}", if whole && all == a_pdf() { "whole" } else { "not whole" })).await;
                });
            }
            Event::Sent { n, name, size, mut from } => {
                let (s, btx) = (session.clone(), btx.clone());
                tokio::spawn(async move {
                    let (mut all, mut buf) = (Vec::new(), vec![0u8; 65536]);
                    if name.starts_with("stop") {
                        let _ = from.read(&mut buf).await;
                        from.stop();
                        let _ = s.got(kind::SEND_GOT, n, false, "stopped").await;
                        let _ = btx.send(format!("send {n} {name} stopped")).await;
                        return;
                    }
                    while let Ok(Some(k)) = from.read(&mut buf).await {
                        all.extend_from_slice(&buf[..k]);
                    }
                    let whole = all.len() as u64 == size && all == pattern(size as usize);
                    let _ = s.got(kind::SEND_GOT, n, whole, if whole { "" } else { "short" }).await;
                    let _ = btx.send(format!("send {n} {name} {}", if whole { "whole" } else { "not whole" })).await;
                });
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
    set.sort();
    out.push((set == [1, 2], format!("this computer's copies held on the Zirah (CLIP_SET {set:?})")));
    out.push((picture_back, "a picture copied on the Zirah, on a stream of its own".into()));
    out.push((text_back, "text too long for the control stream, on a stream of its own".into()));
    files_got.sort_by_key(|f| f.0);
    out.push((
        files_got == [(5, true, String::new()), (6, false, "room".into())],
        format!("dropped files: one there whole, one refused ({files_got:?})"),
    ));
    came.sort();
    // (the one cut short may come here or not, as the line stops it: never as whole)
    out.push((
        came.iter().any(|c| c == "print 1 Quarterly report x2 whole") && came.iter().any(|c| c == "send 2 notes for the app.txt whole")
            && !came.iter().any(|c| c == "print 3 Cut short x1 whole") && came.iter().any(|c| c == "send 4 .profile whole")
            && came.iter().any(|c| c == "send 6 after.txt whole"),
        format!("pages printed there and files sent from there, here whole ({came:?})"),
    ));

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
    // The shell heard what became of each, once: the app's word, or the line's on one cut short
    let mut backs: Vec<&String> = logs.iter().filter(|l| l.starts_with("back ")).collect();
    backs.sort();
    out.push((
        backs == ["back 1 true ", "back 2 true ", "back 3 false short", "back 4 true ", "back 5 false stopped", "back 6 true "],
        format!("the shell told of each, once ({backs:?})"),
    ));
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

