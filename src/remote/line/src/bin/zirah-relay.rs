//! zirah-relay: a relay a company runs itself, for Zirah Remote's lines to
//! Zirahs nobody can reach directly (CONTRACT.md "Through a relay",
//! src/remote/relay/README.md). It carries sealed packets and sees nothing
//! inside them.
//!
//!   zirah-relay run              the relay (systemd: zirah-relay.service)
//!   zirah-relay key              its key, for each Zirah's Control Panel (made the first time)
//!   zirah-relay allow KEY [NAME] take the Zirah with that key (its Control Panel shows it)
//!   zirah-relay forget KEY       no longer (its key, or its id as `list` shows it)
//!   zirah-relay list             the Zirahs it takes
//!
//! `--config FILE` (before the command) reads another relay.json than
//! /etc/zirah-relay/relay.json.
use std::net::SocketAddr;
use std::path::PathBuf;
use std::time::{Duration, SystemTime, UNIX_EPOCH};
use zirah_remote::keys::{hex, unhex32, weak_ed25519};
use zirah_remote::relay::serve::Relay;
use zirah_remote::relay::setup::{self, Allowed, Config};
use zirah_remote::relay::zirah_id;

const USAGE: &str = "zirah-relay: a relay for Zirah Remote, run by the company itself

  zirah-relay run               the relay (systemctl enable --now zirah-relay)
  zirah-relay key               its key: give it to each Zirah (Control Panel > Remote access > Reach it through)
  zirah-relay allow KEY [NAME]  take the Zirah with that key (its Control Panel shows it)
  zirah-relay forget KEY        no longer take it (its key, or its id as list shows it)
  zirah-relay list              the Zirahs it takes

  --config FILE                 another relay.json than /etc/zirah-relay/relay.json
";

fn fail(what: impl std::fmt::Display) -> ! {
    eprintln!("zirah-relay: {what}");
    std::process::exit(1)
}

/// "1 Zirah", "2 Zirahs"
fn zirahs(n: usize) -> String {
    format!("{n} Zirah{}", if n == 1 { "" } else { "s" })
}

fn now() -> u64 {
    SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_secs()).unwrap_or(0)
}

fn main() {
    let mut args: Vec<String> = std::env::args().skip(1).collect();
    let mut config = PathBuf::from(setup::CONFIG);
    if let Some(i) = args.iter().position(|a| a == "--config") {
        if i + 1 >= args.len() {
            fail("--config needs a file");
        }
        config = args.remove(i + 1).into();
        args.remove(i);
    }
    let c = Config::load(&config).unwrap_or_else(|e| fail(e));
    match args.iter().map(String::as_str).collect::<Vec<_>>()[..] {
        ["run"] => run(c),
        ["key"] => {
            let (i, made) = setup::load_or_make_key(&c.key_file).unwrap_or_else(|e| fail(e));
            if made {
                eprintln!("zirah-relay: made its key ({})", c.key_file.display());
            }
            println!("{}", hex(&i.ed25519));
        }
        ["allow", key] | ["allow", key, _] => {
            let k = unhex32(&key.trim().to_ascii_lowercase()).unwrap_or_else(|| fail("a Zirah's key is 64 hex digits (Control Panel > Remote access > Reach it through shows it)"));
            // (one anyone can sign for: never a Zirah's)
            if weak_ed25519(&k) {
                fail("that's no Zirah's key: one anyone could sign for (check it in Control Panel > Remote access > Reach it through)");
            }
            let name = setup::plain(args.get(2).map(String::as_str).unwrap_or(""));
            let mut list = setup::load_allowed(&c.allow_file).unwrap_or_else(|e| fail(e));
            let new = Allowed::of(&k, name.clone(), now());
            match list.iter_mut().find(|a| a.hash == new.hash) {
                Some(a) => a.name = name.clone(),
                None => list.push(new),
            }
            setup::save_allowed(&c.allow_file, &list).unwrap_or_else(|e| fail(e));
            println!("Takes {}{}: {} in all", hex(&zirah_id(&k)), if name.is_empty() { String::new() } else { format!(" ({name})") }, zirahs(list.len()));
        }
        ["forget", what] => {
            let mut list = setup::load_allowed(&c.allow_file).unwrap_or_else(|e| fail(e));
            let Some(i) = setup::find(&list, what) else { fail("no Zirah with that key or id on the list (zirah-relay list)") };
            let gone = list.remove(i);
            setup::save_allowed(&c.allow_file, &list).unwrap_or_else(|e| fail(e));
            println!("No longer takes {}{}: {} in all", gone.id(), if gone.name.is_empty() { String::new() } else { format!(" ({})", gone.name) }, zirahs(list.len()));
        }
        ["list"] => {
            let list = setup::load_allowed(&c.allow_file).unwrap_or_else(|e| fail(e));
            if list.is_empty() {
                println!("It takes no Zirahs yet: zirah-relay allow KEY [NAME]");
            }
            // (its id, and the name it was given: the list keeps no key, only each one's SHA-256)
            for a in &list {
                println!("{}  {}", a.id(), a.name);
            }
        }
        ["help"] | ["--help"] | ["-h"] => print!("{USAGE}"),
        _ => {
            eprint!("{USAGE}");
            std::process::exit(2);
        }
    }
}

/// UDP on `listen`, for IPv6 and IPv4 at once where it's "::"
fn udp_socket(c: &Config) -> std::io::Result<std::net::UdpSocket> {
    use socket2::{Domain, Protocol, SockAddr, Socket, Type};
    let at = SocketAddr::new(c.listen, c.port);
    let s = Socket::new(if at.is_ipv6() { Domain::IPV6 } else { Domain::IPV4 }, Type::DGRAM, Some(Protocol::UDP))?;
    if at.is_ipv6() && at.ip().is_unspecified() {
        s.set_only_v6(false)?;
    }
    s.bind(&SockAddr::from(at))?;
    Ok(s.into())
}

fn tcp_listener(c: &Config) -> std::io::Result<std::net::TcpListener> {
    use socket2::{Domain, Protocol, SockAddr, Socket, Type};
    let at = SocketAddr::new(c.listen, c.tcp_port);
    let s = Socket::new(if at.is_ipv6() { Domain::IPV6 } else { Domain::IPV4 }, Type::STREAM, Some(Protocol::TCP))?;
    if at.is_ipv6() && at.ip().is_unspecified() {
        s.set_only_v6(false)?;
    }
    s.set_reuse_address(true)?;
    s.bind(&SockAddr::from(at))?;
    s.listen(1024)?;
    Ok(s.into())
}

fn run(c: Config) {
    let (identity, made) = setup::load_or_make_key(&c.key_file).unwrap_or_else(|e| fail(e));
    let list = setup::load_allowed(&c.allow_file).unwrap_or_else(|e| fail(e));
    let rt = tokio::runtime::Builder::new_multi_thread().enable_all().build().unwrap_or_else(|e| fail(e));
    rt.block_on(async move {
        let udp = udp_socket(&c).unwrap_or_else(|e| fail(format!("can't take UDP port {}: {e}", c.port)));
        let tcp = if c.tcp_port == 0 { None } else { Some(tcp_listener(&c).unwrap_or_else(|e| fail(format!("can't take TCP port {}: {e}", c.tcp_port)))) };
        let key = hex(&identity.ed25519);
        let relay = Relay::serve(identity, udp, tcp, c.limits.clone(), true).unwrap_or_else(|e| fail(e));
        let pairs = |l: &[Allowed]| l.iter().map(|a| (a.hash, a.name.clone())).collect::<Vec<_>>();
        relay.allow(&pairs(&list));
        if made {
            eprintln!("zirah-relay: made its key ({})", c.key_file.display());
        }
        eprintln!(
            "zirah-relay: key {key}; UDP port {}{}; takes {}",
            relay.udp_address().port(),
            relay.tcp_address().map(|a| format!(", TCP port {}", a.port())).unwrap_or_default(),
            zirahs(list.len())
        );
        // The list again whenever its file changes (`allow`, `forget`): no
        // signal needed, and a Zirah forgotten is let go at once
        // A list that doesn't read is tried again each time (said once).
        let mut seen = setup::stamp(&c.allow_file);
        let mut said = None;
        let mut every = tokio::time::interval(Duration::from_secs(2));
        loop {
            every.tick().await;
            let now = setup::stamp(&c.allow_file);
            if now == seen {
                continue;
            }
            match setup::load_allowed(&c.allow_file) {
                Ok(list) => {
                    seen = now;
                    relay.allow(&pairs(&list));
                    eprintln!("zirah-relay: takes {} now", zirahs(list.len()));
                }
                // (half written by hand, say: the old list until it's right)
                Err(e) if said != Some(now) => {
                    said = Some(now);
                    eprintln!("zirah-relay: {e}; still the list it had");
                }
                Err(_) => {}
            }
        }
    });
}
