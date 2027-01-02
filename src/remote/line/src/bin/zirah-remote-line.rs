//! zirah-remote-line: Zirah Remote's door on the Zirah (CONTRACT.md). The
//! shell starts it behind zirah-seal's walls (spec "remote-line": the network
//! and nothing else) while Zirah Remote is on, with its line to the shell on
//! stdin (a SOCK_SEQPACKET socket, one message a packet: its kind, a space,
//! JSON; zirah-seal lets nothing above fd 2 through). The screen's program's socket for each connection comes on that
//! line too (SCM_RIGHTS, with "media"), and for work the file keeper's ("files")
//! and what goes to the app's computer ("print-out": pages printed to it and
//! files sent from Files).
//!
//!   zirah-remote-line            the door (the shell starts it)
//!   zirah-remote-line --check    the seal tried here, both ends in this
//!                                process: what it settles on, and that X25519
//!                                alone gets nothing
use std::os::fd::{AsRawFd, FromRawFd, OwnedFd, RawFd};
use std::time::Duration;
use tokio::io::unix::AsyncFd;
use tokio::sync::mpsc;
use zirah_remote::door::{self, FromShell, PairedPeer, ToShell};
use zirah_remote::keys::{Identity, KnockSecret, Peer};

fn recv_packet(fd: RawFd) -> std::io::Result<(Vec<u8>, Option<OwnedFd>)> {
    let mut buf = vec![0u8; 256 * 1024];
    let mut cmsg = [0u8; 64];
    let mut iov = libc::iovec { iov_base: buf.as_mut_ptr().cast(), iov_len: buf.len() };
    let mut msg: libc::msghdr = unsafe { std::mem::zeroed() };
    msg.msg_iov = &mut iov;
    msg.msg_iovlen = 1;
    msg.msg_control = cmsg.as_mut_ptr().cast();
    msg.msg_controllen = cmsg.len() as _;
    #[cfg(target_os = "linux")]
    let flags = libc::MSG_DONTWAIT | libc::MSG_CMSG_CLOEXEC;
    #[cfg(not(target_os = "linux"))]
    let flags = libc::MSG_DONTWAIT;
    let n = unsafe { libc::recvmsg(fd, &mut msg, flags) };
    if n < 0 {
        return Err(std::io::Error::last_os_error());
    }
    buf.truncate(n as usize);
    let mut passed = None;
    unsafe {
        let mut c = libc::CMSG_FIRSTHDR(&msg);
        while !c.is_null() {
            if (*c).cmsg_level == libc::SOL_SOCKET && (*c).cmsg_type == libc::SCM_RIGHTS {
                let fd = std::ptr::read_unaligned(libc::CMSG_DATA(c) as *const RawFd);
                if passed.is_none() {
                    passed = Some(OwnedFd::from_raw_fd(fd));
                } else {
                    libc::close(fd);
                }
            }
            c = libc::CMSG_NXTHDR(&msg, c);
        }
    }
    Ok((buf, passed))
}

fn send_packet(fd: RawFd, data: &[u8]) -> std::io::Result<()> {
    #[cfg(target_os = "linux")]
    let flags = libc::MSG_NOSIGNAL;
    #[cfg(not(target_os = "linux"))]
    let flags = 0;
    let n = unsafe { libc::send(fd, data.as_ptr().cast(), data.len(), flags) };
    if n < 0 {
        Err(std::io::Error::last_os_error())
    } else {
        Ok(())
    }
}

fn text(kind: &str, v: serde_json::Value) -> Vec<u8> {
    let mut out = kind.as_bytes().to_vec();
    out.push(b' ');
    out.extend_from_slice(v.to_string().as_bytes());
    out
}

/// The shell's app list: each app's keys, name, may, and its pairing's knock
/// secret with whether it holds it ("knockSecret", "own"). The secrets are
/// moved out of the JSON, so the copy that goes with it holds none.
fn peers_of(v: &mut serde_json::Value) -> Vec<PairedPeer> {
    let Some(a) = v.as_array_mut() else { return Vec::new() };
    a.iter_mut()
        .filter_map(|p| {
            let may = p["may"].as_str().unwrap_or("use").to_string();
            let own = p["own"] == true;
            let secret = match p.get_mut("knockSecret") {
                Some(serde_json::Value::String(s)) => KnockSecret(std::mem::take(s)),
                _ => KnockSecret::default(),
            };
            if let Some(o) = p.as_object_mut() {
                o.remove("knockSecret");
            }
            let mut peer = serde_json::from_value::<Peer>(p.clone()).ok()?;
            peer.knock = if secret.bytes().is_some() { secret } else { KnockSecret::default() };
            Some(PairedPeer { peer, may, own })
        })
        .collect()
}

fn to_shell_bytes(m: ToShell) -> Vec<u8> {
    use serde_json::json;
    match m {
        ToShell::Ready { port, id, print, tcp } => text("ready", json!({"port": port, "id": id, "print": print, "tcp": tcp})),
        ToShell::Refused { address, why, path } => text("refused", json!({"address": address, "why": why, "path": path})),
        ToShell::Hello { id, address, name, system, key, offers, path } => {
            text("hello", json!({"id": id, "address": address, "name": name, "system": system, "key": key, "offers": offers, "path": path}))
        }
        ToShell::PairAsk { id, address, name, system, words } => text("pair-ask", json!({"id": id, "address": address, "name": name, "system": system, "words": words})),
        ToShell::Paired { id, peer, may } => {
            let mut p = serde_json::to_value(&peer).unwrap_or_default();
            p["may"] = json!(may);
            p["id"] = json!(id);
            text("paired", p)
        }
        ToShell::PairClosed { why } => text("pair-closed", json!({"why": why})),
        ToShell::Password { id, mut password } => {
            // The password alone after a newline, as typed, so it's in as few places as can be
            let mut out = text("password", json!({"id": id}));
            out.push(b'\n');
            out.extend_from_slice(&password);
            password.fill(0);
            out
        }
        ToShell::Code { id, mut code } => {
            // As the password goes: the numbers alone after a newline
            let mut out = text("code", json!({"id": id}));
            out.push(b'\n');
            out.extend_from_slice(&code);
            code.fill(0);
            out
        }
        ToShell::ComeBack { id, mut key, leave } => {
            // As the password goes: the key alone after a newline, in hex
            let mut out = text("come-back", json!({"id": id, "leave": leave}));
            out.push(b'\n');
            const HEX: &[u8; 16] = b"0123456789abcdef";
            for k in &key {
                out.push(HEX[(k >> 4) as usize]);
                out.push(HEX[(k & 15) as usize]);
            }
            zirah_remote::wipe::bytes(&mut key);
            out
        }
        ToShell::ComeBackGot { id } => text("come-back-got", json!({"id": id})),
        ToShell::Live { id, group, cipher, desk } => text("live", json!({"id": id, "group": group, "cipher": cipher, "desk": desk})),
        ToShell::Stats { id, stats } => text("stats", json!({"id": id, "stats": stats})),
        ToShell::Bye { id, why } => text("bye", json!({"id": id, "why": why})),
        ToShell::Relay(r) => text("relay", json!({"state": r.state, "why": r.why, "via": r.via, "address": r.address})),
        ToShell::KnockHeld { key } => text("knock-held", json!({"key": key})),
    }
}

async fn check() -> i32 {
    let (version, new_enough) = zirah_remote::ossl::version();
    println!("libcrypto: {version}{}", if new_enough { "" } else { " (too old: needs 3.5)" });
    let report = zirah_remote::check::run().await;
    for (ok, line) in &report {
        println!("  {}  {line}", if *ok { "ok" } else { "NO" });
    }
    if new_enough && report.iter().all(|(ok, _)| *ok) {
        0
    } else {
        1
    }
}

/// SIGTERM, heard on a thread of its own, blocked first, before the
/// runtime's threads start, so all of them leave it to that one. From the
/// shell (its parent, the one that started it) it's "service-away": the
/// shell lets the line go while this computer's security service starts
/// again (CONTRACT.md "Coming back"), and the apps that offer it come back.
/// From anyone else (a kill by hand; the kernel's when the shell goes, as
/// the line was reparented by then) it's "off", as a SIGTERM always was
fn told_to_go() -> mpsc::Receiver<&'static str> {
    let (tx, rx) = mpsc::channel(1);
    let set = unsafe {
        let mut set: libc::sigset_t = std::mem::zeroed();
        libc::sigemptyset(&mut set);
        libc::sigaddset(&mut set, libc::SIGTERM);
        libc::pthread_sigmask(libc::SIG_BLOCK, &set, std::ptr::null_mut());
        set
    };
    std::thread::spawn(move || loop {
        let Some(why) = sent_by(&set) else { continue };
        if tx.try_send(why).is_err() && tx.is_closed() {
            return;
        }
    });
    rx
}

/// Whose SIGTERM it was (told_to_go): the parent's is "service-away", any
/// other "off"; None for a wait that was cut short
#[cfg(target_os = "linux")]
fn sent_by(set: &libc::sigset_t) -> Option<&'static str> {
    // (the kernel's SI_USER, a kill(): Debian's libc crate hasn't its name)
    const SI_USER: libc::c_int = 0;
    let mut info: libc::siginfo_t = unsafe { std::mem::zeroed() };
    if unsafe { libc::sigwaitinfo(set, &mut info) } != libc::SIGTERM {
        return None;
    }
    // (the parent now: once the shell is gone, the line's parent is another;
    // and by kill(), whose sender the kernel writes: rt_sigqueueinfo lets
    // anyone say any sender, with a code of its own)
    let from_parent = info.si_code == SI_USER && unsafe { info.si_pid() } == unsafe { libc::getppid() };
    Some(if from_parent { "service-away" } else { "off" })
}
#[cfg(not(target_os = "linux"))]
fn sent_by(set: &libc::sigset_t) -> Option<&'static str> {
    // (no sender to read here: never "service-away")
    let mut sig: libc::c_int = 0;
    (unsafe { libc::sigwait(set, &mut sig) } == 0 && sig == libc::SIGTERM).then_some("off")
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let check_only = args.iter().any(|a| a == "--check");
    let told = (!check_only).then(told_to_go);
    let rt = tokio::runtime::Builder::new_multi_thread().worker_threads(2).enable_all().build().expect("tokio");
    if check_only {
        std::process::exit(rt.block_on(check()));
    }
    // The line to the shell: stdin, a SOCK_SEQPACKET socket
    let mut kind: libc::c_int = 0;
    let mut len = std::mem::size_of::<libc::c_int>() as libc::socklen_t;
    let seqpacket = unsafe { libc::getsockopt(0, libc::SOL_SOCKET, libc::SO_TYPE, (&mut kind as *mut libc::c_int).cast(), &mut len) } == 0
        && kind == libc::SOCK_SEQPACKET;
    if !seqpacket {
        eprintln!("zirah-remote-line: the shell starts this, with its line on stdin");
        std::process::exit(2);
    }
    let line_fd = unsafe { libc::fcntl(0, libc::F_DUPFD_CLOEXEC, 3) };
    if line_fd < 0 {
        std::process::exit(2);
    }
    // (stdin itself: nothing from now on)
    unsafe {
        let null = libc::open(c"/dev/null".as_ptr(), libc::O_RDONLY | libc::O_CLOEXEC);
        if null >= 0 {
            libc::dup2(null, 0);
            libc::close(null);
        }
        libc::fcntl(line_fd, libc::F_SETFL, libc::fcntl(line_fd, libc::F_GETFL) | libc::O_NONBLOCK);
    }
    let code = rt.block_on(async {
        #[allow(deprecated)]
        let line = AsyncFd::new(unsafe { OwnedFd::from_raw_fd(line_fd) }).expect("its line");
        // First the shell's "start"
        let mut start = loop {
            let mut g = line.readable().await.expect("its line");
            match g.try_io(|f| recv_packet(f.get_ref().as_raw_fd())) {
                Ok(Ok((p, _))) if p.is_empty() => return 0,
                Ok(Ok((p, _))) => break p,
                Ok(Err(e)) => {
                    eprintln!("zirah-remote-line: {e}");
                    return 3;
                }
                Err(_) => continue,
            }
        };
        let (k, body) = split(&start);
        if k != "start" {
            eprintln!("zirah-remote-line: the shell said {k} first");
            return 3;
        }
        let mut v: serde_json::Value = serde_json::from_slice(body).unwrap_or_default();
        let identity = match v["keys"].as_str().filter(|s| !s.is_empty()).map(Identity::from_json) {
            Some(Ok(i)) => i,
            Some(Err(e)) => {
                eprintln!("zirah-remote-line: its keys: {e}");
                return 4;
            }
            None => {
                // The first time: this Zirah's keys, made here and kept by the shell
                let i = match Identity::generate() {
                    Ok(i) => i,
                    Err(e) => {
                        eprintln!("zirah-remote-line: can't make keys: {e}");
                        return 4;
                    }
                };
                let made = text("keys", serde_json::json!({"keys": i.to_json().unwrap_or_default()}));
                let _ = send_packet(line.get_ref().as_raw_fd(), &made);
                i
            }
        };
        let cfg = door::Config {
            port: v["port"].as_u64().map(|p| p as u16).unwrap_or(zirah_remote::PORT),
            name: v["name"].as_str().unwrap_or("Zirah").to_string(),
            look: v["look"].as_str().unwrap_or("").to_string(),
            announce: v["announce"].as_bool().unwrap_or(false),
            tcp: v["tcp"].as_bool().unwrap_or(false),
            identity,
            peers: peers_of(&mut v["peers"]),
            relay: zirah_remote::relay::Setting::from_json(&v["relay"]),
            // (the Zirah's rules: what's off; none said, none: an older shell)
            off: zirah_remote::desk::ruled(&v["off"]),
        };
        // (its keys and the pairings' knock secrets were in it: not left about)
        if let Some(serde_json::Value::String(k)) = v.get_mut("keys") {
            zirah_remote::wipe::string(k);
        }
        drop(v);
        zirah_remote::wipe::bytes(&mut start);
        let (tsx, mut tsr) = mpsc::channel::<ToShell>(64);
        let (fsx, fsr) = mpsc::channel::<FromShell>(64);
        let door = tokio::spawn(door::run(cfg, tsx, fsr));
        let mut go = told.unwrap_or_else(|| mpsc::channel(1).1);
        let mut leaving: Option<tokio::time::Instant> = None;
        loop {
            let until = leaving;
            tokio::select! {
                // Told to go: every app told first (door.rs stop_all), each
                // has up to 1.5 s to read it, then out
                Some(why) = go.recv(), if leaving.is_none() => {
                    if fsx.send(FromShell::StopAll { why: why.into() }).await.is_err() { break; }
                    leaving = Some(tokio::time::Instant::now() + Duration::from_secs(2));
                }
                _ = async move { match until { Some(t) => tokio::time::sleep_until(t).await, None => std::future::pending().await } } => break,
                m = tsr.recv() => {
                    let Some(m) = m else { break };
                    // (wiped once sent: a password or a come-back key may be in it)
                    let mut out = to_shell_bytes(m);
                    let sent = send_packet(line.get_ref().as_raw_fd(), &out);
                    zirah_remote::wipe::bytes(&mut out);
                    if sent.is_err() { break; }
                }
                g = line.readable() => {
                    let Ok(mut g) = g else { break };
                    let (p, fd) = match g.try_io(|f| recv_packet(f.get_ref().as_raw_fd())) {
                        Ok(Ok(x)) => x,
                        Ok(Err(_)) => break,
                        Err(_) => continue,
                    };
                    if p.is_empty() { break; }   // the shell went
                    // (wiped when done with: a come-back key may be in it)
                    struct Wiped(Vec<u8>);
                    impl Drop for Wiped { fn drop(&mut self) { zirah_remote::wipe::bytes(&mut self.0); } }
                    let p = Wiped(p);
                    let (k, body) = split(&p.0);
                    // (a secret comes after a newline, after the JSON: the come-back key)
                    let (body, secret) = match body.iter().position(|&b| b == b'\n') {
                        Some(n) => (&body[..n], &body[n + 1..]),
                        None => (body, &[][..]),
                    };
                    let mut v: serde_json::Value = serde_json::from_slice(body).unwrap_or_default();
                    // (their knock secrets moved out first)
                    let peers = if k == "peers" { peers_of(&mut v["peers"]) } else { Vec::new() };
                    let s = |n: &str| v[n].as_str().unwrap_or("").to_string();
                    let m = match k {
                        "peers" => FromShell::Peers(peers),
                        "pair-open" => FromShell::PairOpen { code: s("code"), may: s("may"), seconds: v["seconds"].as_u64().unwrap_or(300) },
                        "pair-close" => FromShell::PairClose,
                        "pair-answer" => FromShell::PairAnswer { id: s("id"), ok: v["ok"] == true },
                        "password-result" => FromShell::PasswordResult { id: s("id"), ok: v["ok"] == true, left: v["left"].as_u64().unwrap_or(0) as u32, next: s("next") },
                        "asking" => FromShell::Asking { id: s("id"), seconds: v["seconds"].as_u64().unwrap_or(30) as u32 },
                        "media" => {
                            let Some(fd) = fd else { continue };
                            let std = std::os::unix::net::UnixStream::from(fd);
                            if std.set_nonblocking(true).is_err() { continue; }
                            let Ok(stream) = tokio::net::UnixStream::from_std(std) else { continue };
                            FromShell::Media { id: s("id"), can: s("can"), stream: Box::new(stream) }
                        }
                        "come-back-key" => {
                            let key = std::str::from_utf8(secret).unwrap_or("");
                            if key.len() != 64 || !key.bytes().all(|b| b.is_ascii_hexdigit()) { continue; }
                            FromShell::ComeBackKey { id: s("id"), key: zirah_remote::wipe::Secret(key.to_string()), seconds: v["seconds"].as_u64().unwrap_or(600).min(8 * 3600) as u32 }
                        }
                        "come-back-result" => FromShell::ComeBackResult { id: s("id"), ok: v["ok"] == true, why: s("why") },
                        "files" => {
                            let Some(fd) = fd else { continue };
                            let std = std::os::unix::net::UnixStream::from(fd);
                            if std.set_nonblocking(true).is_err() { continue; }
                            let Ok(stream) = tokio::net::UnixStream::from_std(std) else { continue };
                            FromShell::Files { id: s("id"), stream: Box::new(stream) }
                        }
                        "print-out" => {
                            let Some(fd) = fd else { continue };
                            let std = std::os::unix::net::UnixStream::from(fd);
                            if std.set_nonblocking(true).is_err() { continue; }
                            let Ok(stream) = tokio::net::UnixStream::from_std(std) else { continue };
                            FromShell::PrintOut { id: s("id"), stream: Box::new(stream) }
                        }
                        "no" => FromShell::No { id: s("id"), why: s("why") },
                        "stop" => FromShell::Stop { id: s("id"), why: s("why") },
                        "ends" => FromShell::Ends { id: s("id"), seconds: v["in"].as_u64().unwrap_or(0).min(48 * 3600) as u32 },
                        "stop-all" => FromShell::StopAll { why: s("why") },
                        // (the same object as start's: {} or none for no relay)
                        "relay" => FromShell::Relay(zirah_remote::relay::Setting::from_json(v.get("relay").unwrap_or(&v))),
                        "rules" => FromShell::Rules { off: zirah_remote::desk::ruled(&v["off"]) },
                        "off" => FromShell::Off,
                        _ => continue,
                    };
                    if fsx.send(m).await.is_err() { break; }
                }
            }
        }
        drop(fsx);
        match tokio::time::timeout(Duration::from_secs(2), door).await {
            Ok(Ok(Err(e))) => {
                eprintln!("zirah-remote-line: {e}");
                5
            }
            _ => 0,
        }
    });
    std::process::exit(code);
}

fn split(p: &[u8]) -> (&str, &[u8]) {
    let end = p.iter().position(|&b| b == b' ').unwrap_or(p.len());
    (std::str::from_utf8(&p[..end]).unwrap_or(""), if end < p.len() { &p[end + 1..] } else { &[] })
}

#[cfg(all(test, target_os = "linux"))]
mod tests {
    use super::sent_by;

    #[derive(Clone, Copy, PartialEq)]
    enum Sender {
        /// the parent, by kill()
        Parent,
        /// the child itself, by kill()
        Itself,
        /// the parent, by rt_sigqueueinfo, saying it's the parent
        ParentQueued,
    }

    /// In a child of its own (SIGTERM blocked there), whose SIGTERM it
    /// heard: 0 "service-away", 1 "off", 2 anything else
    fn child_hears(from: Sender) -> i32 {
        unsafe {
            let mut set: libc::sigset_t = std::mem::zeroed();
            libc::sigemptyset(&mut set);
            libc::sigaddset(&mut set, libc::SIGTERM);
            libc::pthread_sigmask(libc::SIG_BLOCK, &set, std::ptr::null_mut());
            let pid = libc::fork();
            assert!(pid >= 0);
            if pid == 0 {
                // (the child: only calls that are safe after fork)
                if from == Sender::Itself {
                    libc::kill(libc::getpid(), libc::SIGTERM);
                }
                let code = match sent_by(&set) {
                    Some("service-away") => 0,
                    Some("off") => 1,
                    _ => 2,
                };
                libc::_exit(code);
            }
            libc::pthread_sigmask(libc::SIG_UNBLOCK, &set, std::ptr::null_mut());
            if from == Sender::Parent {
                libc::kill(pid, libc::SIGTERM);
            }
            if from == Sender::ParentQueued {
                // (the kernel's siginfo: signo, errno, code, then on 64 bits
                // after 4 bytes more, the sender's pid and uid; SI_QUEUE is -1)
                let mut info = [0 as libc::c_int; 32];
                let at = if cfg!(target_pointer_width = "64") { 4 } else { 3 };
                info[0] = libc::SIGTERM;
                info[2] = -1;
                info[at] = libc::getpid();
                info[at + 1] = libc::getuid() as libc::c_int;
                assert_eq!(libc::syscall(libc::SYS_rt_sigqueueinfo, pid, libc::SIGTERM, info.as_ptr()), 0);
            }
            let mut status = 0;
            libc::waitpid(pid, &mut status, 0);
            assert!(libc::WIFEXITED(status));
            libc::WEXITSTATUS(status)
        }
    }

    #[test]
    fn only_the_shells_sigterm_is_service_away() {
        // The shell, its parent, letting it go while the security service
        // starts again: the apps that offer it are told so, and come back
        assert_eq!(child_hears(Sender::Parent), 0);
        // Anyone else's (here its own; a kill by hand, the kernel's when the
        // shell goes): "off", as a SIGTERM always was
        assert_eq!(child_hears(Sender::Itself), 1);
        // One that only says it's the parent's (rt_sigqueueinfo, which
        // another program of the person's could send, saying the shell's
        // pid): "off" too, even from the parent itself
        assert_eq!(child_hears(Sender::ParentQueued), 1);
    }
}
