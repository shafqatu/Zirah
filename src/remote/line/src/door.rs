//! The Zirah's side of the line (zirah-remote-line): the door on its UDP
//! port, each connection from its handshake to its end. It decides nothing
//! about people: the shell does (who's paired, the password through PAM, the
//! question on screen, see or use, Stop), and starts the screen's program
//! whose socket comes here once someone's let in. See CONTRACT.md.
use crate::desk::{self, Desk};
use crate::fec;
use crate::keys::{hex, key_id, unhex, Identity, KnockSecret, Peer};
use crate::knock::{self, Which};
use crate::media::{from_screen, to_screen};
use crate::proof::{self, Pairing};
use crate::rate::Rate;
use crate::relay;
use crate::seal::{self, PairedApps};
use crate::wire::{self, kind};
use crate::PROTOCOL;
use serde_json::json;
use std::collections::HashMap;
use std::net::SocketAddr;
use std::sync::{Arc, Mutex as StdMutex, RwLock};
use std::time::{Duration, Instant};
use tokio::io::{AsyncRead, AsyncWrite};
use tokio::sync::{mpsc, watch};

/// Connections not live yet (their handshake, a password): at most this
/// many by UDP and TCP, and as many again through the relay, so nobody
/// holding a relay knock key (the relay itself) can keep others out
pub const MOST_WAITING: usize = 3;
pub const MOST_LIVE: usize = 4;
const PAIR_TRIES: u32 = 3;

/// The screen's program's socket, as the shell passes it
pub trait MediaStream: AsyncRead + AsyncWrite + Send + Unpin + 'static {}
impl<T: AsyncRead + AsyncWrite + Send + Unpin + 'static> MediaStream for T {}

pub struct PairedPeer {
    /// Its knock secret in peer.knock, when the security service has made one
    pub peer: Peer,
    pub may: String,
    /// It has shown it holds its knock secret (KNOCK_GOT, or a knock with it):
    /// from then on it knocks with that alone (CONTRACT.md "A knock of its own")
    pub own: bool,
}

/// Own knock keys a door takes at most (one more, the public one's, makes
/// the relay's KEYS full)
const MOST_OWN: usize = relay::MOST_KEYS - 1;

/// Once pairing closes, the pairing connection's own later packets still
/// carry the pairing key's tag, for this long at most (never a first packet,
/// nor from anywhere but its address: knock::Keys::find_after): time to give
/// it its knock secret and hear that it kept it (knock_at_pairing, 15 s at most)
const PAIRING_FINISHES: Duration = Duration::from_secs(20);

/// How long rebuild_knock keeps the public key for a live connection's later
/// packets, at most: each rebuild, and its end, set it again (PublicHeld)
const PUBLIC_LIVE_AT_MOST: Duration = Duration::from_secs(366 * 24 * 3600);

/// Connections the public key's knock let in (apps paired before 0.1.2),
/// live now, by way in, at their addresses as quinn sees them. One that comes
/// to hold its own knock on the way (KNOCK at sign-in, then KNOCK_GOT) goes
/// on knocking as it began, so when that leaves no pairing knocking the old
/// way, rebuild_knock keeps the key for their later packets alone, from
/// there alone (never a first packet, nor from anywhere else:
/// knock::Keys::find_after)
#[derive(Default, Clone)]
struct PublicLive {
    direct: Vec<SocketAddr>,
    relay: Vec<SocketAddr>,
}

/// One of those, while its connection lasts; each end takes its address
/// away, the last the key (when no pairing knocks the old way)
struct PublicHeld {
    st: Arc<State>,
    relay: bool,
    at: SocketAddr,
}

impl PublicHeld {
    fn new(st: &Arc<State>, relay: bool, at: SocketAddr) -> Self {
        let mut n = st.public_live.lock().unwrap();
        if relay { &mut n.relay } else { &mut n.direct }.push(at);
        drop(n);
        st.rebuild_knock();
        PublicHeld { st: st.clone(), relay, at }
    }
}

impl Drop for PublicHeld {
    fn drop(&mut self) {
        {
            let mut n = self.st.public_live.lock().unwrap();
            let list = if self.relay { &mut n.relay } else { &mut n.direct };
            if let Some(i) = list.iter().position(|a| *a == self.at) {
                list.swap_remove(i);
            }
        }
        self.st.rebuild_knock();
    }
}

/// To the shell
#[derive(Debug)]
pub enum ToShell {
    /// tcp: the port of the same line over TCP, 0 when it has none
    Ready { port: u16, id: String, print: String, tcp: u16 },
    /// path: as Hello's ("" while pairing, never through a relay); through the
    /// relay, the address is the one it said
    Refused { address: String, why: String, path: String },
    /// path: "udp", "tcp" (the same line over TCP, tcp.rs), "relay" or
    /// "relay-tcp" (through the relay, which the app reached over UDP or TCP)
    Hello { id: String, address: String, name: String, system: String, key: String, offers: Vec<String>, path: String },
    PairAsk { id: String, address: String, name: String, system: String, words: Vec<String> },
    Paired { id: String, peer: Peer, may: String },
    PairClosed { why: String },
    Password { id: String, password: Vec<u8> },
    /// The second step's six numbers, after a right password (CONTRACT.md "A second step")
    Code { id: String, code: Vec<u8> },
    /// The come-back key the app gave instead of a password (CONTRACT.md "Coming back")
    ComeBack { id: String, key: Vec<u8>, leave: bool },
    /// The app has the newest come-back key
    ComeBackGot { id: String },
    /// desk: the parts for work both ends said they do (desk.rs)
    Live { id: String, group: String, cipher: String, desk: Vec<String> },
    Stats { id: String, stats: serde_json::Value },
    Bye { id: String, why: String },
    /// The link to the relay (CONTRACT.md "Through a relay"), as it changes
    Relay(relay::Report),
    /// The app paired with this key (hex) holds its knock secret now: it
    /// said so (KNOCK_GOT), or knocked with it (CONTRACT.md "A knock of its own")
    KnockHeld { key: String },
}

/// From the shell
pub enum FromShell {
    Peers(Vec<PairedPeer>),
    PairOpen { code: String, may: String, seconds: u64 },
    PairClose,
    PairAnswer { id: String, ok: bool },
    /// next: "code" when the six numbers of a second step come next (with ok: the password was right)
    PasswordResult { id: String, ok: bool, left: u32, next: String },
    Asking { id: String, seconds: u32 },
    Media { id: String, can: String, stream: Box<dyn MediaStream> },
    ComeBackKey { id: String, key: crate::wipe::Secret, seconds: u32 },
    ComeBackResult { id: String, ok: bool, why: String },
    /// For work: the file keeper's socket (carry.rs), once the person is in
    Files { id: String, stream: Box<dyn MediaStream> },
    /// For work: pages printed and files sent to the app's computer, from the
    /// shell (carry::back), once the person is in
    PrintOut { id: String, stream: Box<dyn MediaStream> },
    No { id: String, why: String },
    Stop { id: String, why: String },
    /// The session ends in this many seconds, the Zirah's limit (0: it doesn't)
    Ends { id: String, seconds: u32 },
    StopAll { why: String },
    /// The relay: new addresses for it (the network changed), or another, or none
    Relay(Option<relay::Setting>),
    /// The Zirah's rules: the parts turned off now (desk.rs RULED), for
    /// connections from now on and, at once, those already in (CONTRACT.md "Rules")
    Rules { off: Vec<String> },
    Off,
}

enum ToConn {
    PairAnswer(bool),
    Password { ok: bool, left: u32, next: String },
    Asking(u32),
    Media { can: String, stream: Box<dyn MediaStream> },
    ComeBackKey { key: crate::wipe::Secret, seconds: u32 },
    ComeBack { ok: bool, why: String },
    /// The session ends in this many seconds (0: it doesn't): the Zirah's limit, told to the app
    Ends(u32),
    Files(Box<dyn MediaStream>),
    PrintOut(Box<dyn MediaStream>),
    No(String),
    Stop(String),
}

struct Window {
    code: String,
    may: String,
    until: Instant,
    tries: u32,
    busy: bool,
}

struct State {
    name: String,
    look: String,
    identity: Arc<Identity>,
    apps: Arc<PairedApps>,
    /// The keys apps through the relay may have: the paired ones, never pairing
    relay_apps: Arc<PairedApps>,
    relay: watch::Sender<Option<relay::Setting>>,
    /// The knock keys of the door's own ways in (UDP, TCP), and of the
    /// relay's flows, with the relay's copy of those (KEYS): rebuild_knock()
    knock_keys: Arc<RwLock<knock::Keys>>,
    relay_knock_keys: Arc<RwLock<knock::Keys>>,
    relay_keys: watch::Sender<Vec<[u8; 32]>>,
    /// Which key each source knocked with (UDP; TCP's are its server's)
    udp_knock: Arc<knock::Knock>,
    relay_knock: Arc<knock::Knock>,
    /// Apps sent away for how they knocked, said to the shell once each
    knock_said: StdMutex<std::collections::HashSet<[u8; 32]>>,
    peers: StdMutex<HashMap<[u8; 32], PairedPeer>>,
    /// A new app list came (a pairing's knock secret waits for it)
    peers_changed: tokio::sync::Notify,
    window: StdMutex<Option<Window>>,
    /// When pairing last closed (PAIRING_FINISHES)
    pairing_closed: StdMutex<Option<Instant>>,
    /// Connections the public key's knock let in, live now (PublicHeld)
    public_live: StdMutex<PublicLive>,
    /// The pairing connection's address (as quinn sees it), the latest: its
    /// later packets alone keep the pairing key a while once pairing closes
    pairing_at: StdMutex<Option<SocketAddr>>,
    /// id → (its line, live, the parts the rules turned off since it came:
    /// turned off here directly as they change, never through its line)
    conns: StdMutex<HashMap<String, (mpsc::Sender<ToConn>, bool, desk::Cut)>>,
    /// The parts the Zirah's rules turn off (desk.rs RULED; the shell's "off")
    off: StdMutex<Vec<String>>,
    /// The ids of those through the relay
    relayed: StdMutex<std::collections::HashSet<String>>,
    /// The ids of those whose app offered "service-away" (stop_all)
    says_away: StdMutex<std::collections::HashSet<String>>,
    /// Told "service-away" (stop_all): leaving for the next line
    leaving: std::sync::atomic::AtomicBool,
    to_shell: mpsc::Sender<ToShell>,
}

impl State {
    fn set_window(&self, w: Option<Window>) {
        let open = w.is_some();
        let was = std::mem::replace(&mut *self.window.lock().unwrap(), w).is_some();
        self.pairing_closing(was, open);
        *self.apps.pairing.write().unwrap() = open;
        self.rebuild_knock();
    }

    fn set_peers(&self, list: Vec<PairedPeer>) {
        let mut map = HashMap::new();
        for p in list {
            if let (Some(k), Some(_)) = (p.peer.ed25519_key(), p.peer.mldsa_key()) {
                map.insert(k, p);
            }
        }
        *self.apps.known.write().unwrap() = map.keys().copied().collect();
        *self.relay_apps.known.write().unwrap() = map.keys().copied().collect();
        *self.peers.lock().unwrap() = map;
        self.rebuild_knock();
        self.peers_changed.notify_waiters();
    }

    /// Pairing opened (no pairing connection finishing then) or closed (one may be)
    fn pairing_closing(&self, was: bool, open: bool) {
        let mut closed = self.pairing_closed.lock().unwrap();
        if open {
            *closed = None;
            if !was {
                *self.pairing_at.lock().unwrap() = None;
            }
        } else if was {
            *closed = Some(Instant::now());
        }
    }

    /// The knock keys, from the pairings and the pairing window (CONTRACT.md
    /// "A knock of its own"): each pairing's own (from its secret), the
    /// public one only while a pairing still knocks the old way (none left:
    /// the port is silent even to someone who knows this Zirah's public
    /// key), the pairing one only while pairing is open. The relay's the
    /// same, without the pairing one (no pairing through a relay).
    fn rebuild_knock(&self) {
        let open = self.window.lock().unwrap().is_some();
        let peers = self.peers.lock().unwrap();
        // (one that holds its own, its secret lost here: no key at all, never the old one)
        let old = peers.values().any(|p| !p.own);
        let (mut direct, mut through, mut kept) = (Vec::new(), Vec::new(), Vec::new());
        if old {
            direct.push((knock::paired_key(&self.identity.ed25519), Which::Public));
            let r = knock::relay_key_bytes(&self.identity.ed25519);
            through.push((knock::key_of(&r), Which::Public));
            kept.push(r);
        }
        if open {
            direct.push((knock::pairing_key(), Which::Pairing));
        }
        for (app, p) in peers.iter() {
            if through.len() > MOST_OWN {
                break;
            }
            let Some(mut secret) = p.peer.knock.bytes() else { continue };
            direct.push((knock::own_key(&secret), Which::Own(*app)));
            let r = knock::relay_key_bytes(&secret);
            crate::wipe::bytes(&mut secret);
            through.push((knock::key_of(&r), Which::Own(*app)));
            kept.push(r);
        }
        drop(peers);
        let live = self.public_live.lock().unwrap().clone();
        let mut direct = knock::Keys::new(direct);
        let mut through = knock::Keys::new(through);
        if !old {
            // (every pairing holds its own now, but the public key's knock let
            // in a connection still live: its later packets alone, till it ends)
            let until = Instant::now() + PUBLIC_LIVE_AT_MOST;
            if !live.direct.is_empty() {
                direct = direct.with_after(knock::paired_key(&self.identity.ed25519), Which::Public, until, live.direct);
            }
            if !live.relay.is_empty() {
                let r = knock::relay_key_bytes(&self.identity.ed25519);
                through = through.with_after(knock::key_of(&r), Which::Public, until, live.relay);
                // (in the relay's KEYS still, or it forgets that flow: a new one
                // it makes with it is dropped here, at its first packet)
                kept.push(r);
            }
        }
        // (pairing just closed: its connection's later packets, a little while)
        let closed = *self.pairing_closed.lock().unwrap();
        if let Some(until) = closed.map(|t| t + PAIRING_FINISHES).filter(|u| !open && Instant::now() < *u) {
            direct = direct.with_after(knock::pairing_key(), Which::Pairing, until, self.pairing_at.lock().unwrap().iter().copied().collect());
        }
        *self.knock_keys.write().unwrap() = direct;
        *self.relay_knock_keys.write().unwrap() = through;
        // (sent to the relay as KEYS when they change)
        self.relay_keys.send_if_modified(|now| {
            if *now == kept {
                return false;
            }
            *now = std::mem::take(&mut kept);
            true
        });
    }

    /// The app with this key holds its knock secret: from now on only that
    /// knocks for it, and the security service keeps that (by the shell)
    async fn knock_held(&self, app: &[u8; 32]) {
        let now = {
            let mut peers = self.peers.lock().unwrap();
            match peers.get_mut(app) {
                Some(p) if !p.own && p.peer.knock.bytes().is_some() => {
                    p.own = true;
                    true
                }
                _ => false,
            }
        };
        if now {
            self.rebuild_knock();
            self.tell(ToShell::KnockHeld { key: hex(app) }).await;
        }
    }

    async fn tell(&self, m: ToShell) {
        let _ = self.to_shell.send(m).await;
    }
}

pub struct Config {
    pub port: u16,
    pub name: String,
    pub look: String,
    /// Say on this network that it's here (mDNS), for apps pairing on it
    pub announce: bool,
    /// The same line over TCP too, on the same port number (tcp.rs): the
    /// firewall sends TCP 443 there while Remote desktop is on
    pub tcp: bool,
    pub identity: Identity,
    pub peers: Vec<PairedPeer>,
    /// A relay to keep a link to, for apps that can't reach this Zirah directly
    pub relay: Option<relay::Setting>,
    /// The parts the Zirah's rules turn off (desk.rs RULED: CONTRACT.md "Rules")
    pub off: Vec<String>,
}

/// How a connection came in
#[derive(Clone)]
enum Way {
    Udp,
    Tcp(Arc<crate::tcp::Server>),
    Relay(Arc<relay::Flows>),
}

fn classify(e: &str) -> &'static str {
    if e.contains("KxGroup") || e.contains("key exchange") || e.contains("NoKxGroupsInCommon") {
        "no-hybrid"
    } else if e.contains("ApplicationVerificationFailure") || e.contains("certificate") || e.contains("Certificate") {
        "unknown-key"
    } else if e.contains("ApplicationProtocol") || e.contains("ALPN") {
        "other-app"
    } else if e.contains("timed out") {
        "gave-up"
    } else {
        "handshake"
    }
}

/// The door's one socket, for IPv6 and IPv4 at once: [::] with IPV6_V6ONLY
/// turned off by hand. Systems differ in what a socket on [::] takes by
/// itself: Linux takes IPv4 too unless net.ipv6.bindv6only says not, Windows
/// takes only IPv6, so the self-check over 127.0.0.1 failed there (CI, 30 Dec
/// 2026). Where IPv6 can't be had, or not both on one socket, IPv4 alone.
fn bind_both(port: u16) -> std::io::Result<std::net::UdpSocket> {
    use socket2::{Domain, Protocol, SockAddr, Socket, Type};
    let both = || -> std::io::Result<Socket> {
        let s = Socket::new(Domain::IPV6, Type::DGRAM, Some(Protocol::UDP))?;
        s.set_only_v6(false)?;
        s.bind(&SockAddr::from(SocketAddr::from((std::net::Ipv6Addr::UNSPECIFIED, port))))?;
        Ok(s)
    };
    match both() {
        Ok(s) => Ok(s.into()),
        Err(_) => std::net::UdpSocket::bind(SocketAddr::from((std::net::Ipv4Addr::UNSPECIFIED, port))),
    }
}

/// QUIC version 1 alone (what an app of Zirah's speaks): the knock's replay
/// check knows its first packets (knock::is_initial), and quinn would also
/// take drafts' otherwise
fn endpoint_config() -> quinn::EndpointConfig {
    let mut c = quinn::EndpointConfig::default();
    c.supported_versions(vec![1]);
    c
}

/// Until the shell says off (or goes)
pub async fn run(cfg: Config, to_shell: mpsc::Sender<ToShell>, mut from_shell: mpsc::Receiver<FromShell>) -> Result<(), String> {
    let apps = Arc::new(PairedApps::default());
    // (none until the app list is in: State::rebuild_knock)
    let knock_keys = Arc::new(RwLock::new(knock::Keys::default()));
    let server = seal::server_config(&cfg.identity, apps.clone())?;
    let socket = bind_both(cfg.port).map_err(|e| format!("can't take UDP port {}: {e}", cfg.port))?;
    crate::roomy(&socket);
    let runtime: Arc<dyn quinn::Runtime> = Arc::new(quinn::TokioRuntime);
    let inner = runtime.wrap_udp_socket(socket).map_err(|e| e.to_string())?;
    // (first packets already taken, over UDP or TCP: never taken again)
    let replays = knock::Replays::new();
    let knocked = knock::Knock::guarded(inner, knock_keys.clone(), replays.clone());
    let endpoint = quinn::Endpoint::new_with_abstract_socket(endpoint_config(), Some(server.clone()), knocked.clone(), runtime.clone())
        .map_err(|e| e.to_string())?;
    let port = endpoint.local_addr().map(|a| a.port()).unwrap_or(cfg.port);
    // The same line over TCP (W1): a second endpoint on the tunnel, the same
    // seal, the same knock keys. Without it UDP still works: said, not fatal.
    // A line never moves to another TCP connection (one per QUIC connection:
    // a packet of it on another is someone else's), so no migration there.
    let (tunnel, tcp_endpoint) = if cfg.tcp {
        let mut over_tcp = server.clone();
        over_tcp.migration(false);
        let made = crate::tcp::bind_both(port)
            .and_then(tokio::net::TcpListener::from_std)
            .and_then(|l| crate::tcp::Server::serve(l, knock_keys.clone(), replays.clone()))
            .map_err(|e| e.to_string())
            .and_then(|t| {
                quinn::Endpoint::new_with_abstract_socket(endpoint_config(), Some(over_tcp), t.clone(), runtime.clone())
                    .map(|e| (t, e))
                    .map_err(|e| e.to_string())
            });
        match made {
            Ok((t, e)) => (Some(t), Some(e)),
            Err(e) => {
                log::warn!("zirah-remote-line: no TCP port {port}: {e}");
                (None, None)
            }
        }
    } else {
        (None, None)
    };
    let tcp_port = if tunnel.is_some() { port } else { 0 };
    // Through a relay (W2): a third way in, its packets the relay's flows,
    // each at an address of its own (relay::Flows). The same seal, but only
    // for apps already paired (no pairing through a relay), and the knock
    // again, here with the relay knock keys alone (the relay checked them
    // too, and never knows the direct ones), and the same replay record.
    let identity = Arc::new(cfg.identity);
    let relay_apps = Arc::new(PairedApps::default());
    let flows = relay::Flows::new();
    let relay_knock_keys = Arc::new(RwLock::new(knock::Keys::default()));
    let relay_knock = knock::Knock::guarded(flows.clone(), relay_knock_keys.clone(), replays.clone());
    let relay_endpoint = {
        let mut through = seal::server_config(&identity, relay_apps.clone())?;
        through.migration(false);
        quinn::Endpoint::new_with_abstract_socket(endpoint_config(), Some(through), relay_knock.clone(), runtime.clone()).map_err(|e| e.to_string())?
    };
    let (relay_setting, setting_rx) = watch::channel(cfg.relay);
    let (relay_keys, keys_rx) = watch::channel(Vec::new());
    let (reports_tx, mut reports) = mpsc::channel(16);
    let link = tokio::spawn(relay::keep_up(identity.clone(), setting_rx, keys_rx, flows.clone(), reports_tx));

    let id = identity.id();
    let print = identity.print();
    let state = Arc::new(State {
        name: cfg.name.clone(),
        look: cfg.look,
        identity,
        apps,
        relay_apps,
        relay: relay_setting,
        knock_keys,
        relay_knock_keys,
        relay_keys,
        udp_knock: knocked,
        relay_knock,
        knock_said: StdMutex::default(),
        peers: StdMutex::new(HashMap::new()),
        peers_changed: tokio::sync::Notify::new(),
        window: StdMutex::new(None),
        pairing_closed: StdMutex::new(None),
        public_live: StdMutex::default(),
        pairing_at: StdMutex::new(None),
        conns: StdMutex::new(HashMap::new()),
        off: StdMutex::new(cfg.off),
        relayed: StdMutex::default(),
        says_away: StdMutex::default(),
        leaving: Default::default(),
        to_shell,
    });
    state.set_peers(cfg.peers);
    let mdns = if cfg.announce { crate::discover::announce(&cfg.name, &id, port).ok() } else { None };
    state.tell(ToShell::Ready { port, id, print, tcp: tcp_port }).await;

    let mut next = 0u64;
    let mut tick = tokio::time::interval(Duration::from_secs(1));
    let mut tcp_open = tcp_endpoint.is_some();
    let mut reports_open = true;
    // One for each way in: the same limits, the same handling
    let take = |incoming: quinn::Incoming, via: Way, next: &mut u64| {
        let Some(incoming) = unless_leaving(&state, incoming) else { return };
        let through = matches!(via, Way::Relay(_));
        let (waiting, live) = {
            let c = state.conns.lock().unwrap();
            let r = state.relayed.lock().unwrap();
            (c.iter().filter(|(id, (_, l, _))| !l && r.contains(*id) == through).count(), c.values().filter(|(_, l, _)| *l).count())
        };
        if waiting >= MOST_WAITING || live >= MOST_LIVE {
            incoming.refuse();
            return;
        }
        *next += 1;
        let cid = format!("remote-{next}");
        let (tx, rx) = mpsc::channel(16);
        // (its Cut has what the rules turn off now, and more as they change)
        let cut = desk::Cut::default();
        cut.add(&rules_now(&state));
        state.conns.lock().unwrap().insert(cid.clone(), (tx, false, cut));
        if through {
            state.relayed.lock().unwrap().insert(cid.clone());
        }
        let st = state.clone();
        let from = incoming.remote_address();
        tokio::spawn(async move {
            let mut number = None;
            let why = connection(&st, &cid, incoming, rx, &via, &mut number).await;
            st.conns.lock().unwrap().remove(&cid);
            st.relayed.lock().unwrap().remove(&cid);
            st.says_away.lock().unwrap().remove(&cid);
            if let Some(why) = why {
                st.tell(ToShell::Bye { id: cid, why }).await;
            }
            // Its TCP connection goes too, once QUIC's last word has left (one
            // whose handshake never finished goes by itself: tcp.rs); a
            // relay's flow is let go (GONE)
            tokio::time::sleep(Duration::from_millis(500)).await;
            match (via, number) {
                (Way::Tcp(t), Some(n)) => t.close(&from, n),
                (Way::Relay(f), _) => f.close(&from),
                _ => {}
            }
        });
    };
    loop {
        tokio::select! {
            incoming = endpoint.accept() => {
                let Some(incoming) = incoming else { break };
                take(incoming, Way::Udp, &mut next);
            }
            incoming = async { tcp_endpoint.as_ref().unwrap().accept().await }, if tcp_open => {
                match (incoming, tunnel.clone()) {
                    (Some(incoming), Some(t)) => take(incoming, Way::Tcp(t), &mut next),
                    _ => tcp_open = false,
                }
            }
            incoming = relay_endpoint.accept() => {
                let Some(incoming) = incoming else { break };
                // (only a flow the relay said: its app's address and way are known)
                match flows.info(&incoming.remote_address()) {
                    // Through the relay over UDP, the app's address is proved
                    // first: a Retry (a few bytes) before any handshake, and the
                    // relay counts the flow once the app answers it (over TCP
                    // its connection proved it)
                    Some(k) if k.via == "relay" && !incoming.remote_address_validated() => {
                        if let Err(e) = incoming.retry() {
                            e.into_incoming().ignore();
                        }
                    }
                    Some(_) => take(incoming, Way::Relay(flows.clone()), &mut next),
                    None => incoming.ignore(),
                }
            }
            r = reports.recv(), if reports_open => match r {
                Some(r) => state.tell(ToShell::Relay(r)).await,
                None => reports_open = false,
            },
            m = from_shell.recv() => {
                let Some(m) = m else { break };
                let route = |id: &str, m: ToConn| {
                    if let Some((tx, _, _)) = state.conns.lock().unwrap().get(id) {
                        let _ = tx.try_send(m);
                    }
                };
                match m {
                    FromShell::Peers(list) => state.set_peers(list),
                    FromShell::PairOpen { code, may, seconds } => {
                        if proof::good_code(&code) {
                            state.set_window(Some(Window { code, may, until: Instant::now() + Duration::from_secs(seconds.min(600)), tries: 0, busy: false }));
                        }
                    }
                    FromShell::PairClose => state.set_window(None),
                    FromShell::PairAnswer { id, ok } => route(&id, ToConn::PairAnswer(ok)),
                    FromShell::PasswordResult { id, ok, left, next } => route(&id, ToConn::Password { ok, left, next }),
                    FromShell::Asking { id, seconds } => route(&id, ToConn::Asking(seconds)),
                    FromShell::Media { id, can, stream } => route(&id, ToConn::Media { can, stream }),
                    FromShell::ComeBackKey { id, key, seconds } => route(&id, ToConn::ComeBackKey { key, seconds }),
                    FromShell::ComeBackResult { id, ok, why } => route(&id, ToConn::ComeBack { ok, why }),
                    FromShell::Files { id, stream } => route(&id, ToConn::Files(stream)),
                    FromShell::PrintOut { id, stream } => route(&id, ToConn::PrintOut(stream)),
                    FromShell::No { id, why } => route(&id, ToConn::No(why)),
                    FromShell::Stop { id, why } => route(&id, ToConn::Stop(why)),
                    FromShell::Ends { id, seconds } => route(&id, ToConn::Ends(seconds)),
                    FromShell::StopAll { why } => stop_all(&state, &why),
                    FromShell::Relay(new) => {
                        // (the same again, its addresses in another order too: the
                        // link stays as it is)
                        state.relay.send_if_modified(|now| {
                            if relay::same_setting(now.as_ref(), new.as_ref()) {
                                return false;
                            }
                            *now = new;
                            true
                        });
                    }
                    FromShell::Rules { off } => {
                        // Turned off in every connection's Cut here and now, under the
                        // same lock as the list (one coming in meanwhile takes the new
                        // rules with its Cut): whatever its live loop is waiting on,
                        // the tasks carrying its copies, files and pages stop at once,
                        // and its live loop tells its app when it next looks
                        let c = state.conns.lock().unwrap();
                        *state.off.lock().unwrap() = off.clone();
                        for (_, _, cut) in c.values() {
                            cut.add(&off);
                        }
                    }
                    FromShell::Off => break,
                }
            }
            _ = tick.tick() => {
                let ended = state.window.lock().unwrap().as_ref().is_some_and(|w| Instant::now() >= w.until && !w.busy);
                if ended {
                    state.set_window(None);
                    state.tell(ToShell::PairClosed { why: "time".into() }).await;
                }
            }
        }
    }
    let all: Vec<_> = state.conns.lock().unwrap().values().map(|(t, _, _)| t.clone()).collect();
    let why = last_word(&state);
    for t in all {
        let _ = t.try_send(ToConn::Stop(why.into()));
    }
    tokio::time::sleep(Duration::from_millis(300)).await;
    endpoint.close(0u32.into(), b"off");
    relay_endpoint.close(0u32.into(), b"off");
    link.abort();
    if let Some(e) = &tcp_endpoint {
        e.close(0u32.into(), b"off");
        tokio::time::sleep(Duration::from_millis(200)).await;
    }
    if let Some(t) = &tunnel {
        t.stop();
    }
    if let Some(d) = mdns {
        let _ = d.shutdown();
    }
    Ok(())
}

/// KNOCK: the pairing's secret, by hand (not json!), so the one copy here is wiped
async fn give_knock(send: &mut quinn::SendStream, secret: &KnockSecret) -> bool {
    let mut m = Vec::with_capacity(80);
    m.extend_from_slice(b"{\"secret\":\"");
    m.extend_from_slice(secret.0.as_bytes());
    m.extend_from_slice(b"\"}");
    let sent = wire::write(send, kind::KNOCK, &m).await.is_ok();
    crate::wipe::bytes(&mut m);
    sent
}

/// On the pairing connection, once paired, to an app that takes one: the
/// pairing's knock secret, as soon as the security service has made it (the
/// shell's next app list brings it, in a moment; 5 seconds at most, else
/// its first sign-in brings it), then the app's word that it kept it
async fn knock_at_pairing(st: &Arc<State>, app: &[u8; 32], send: &mut quinn::SendStream, recv: &mut quinn::RecvStream) {
    let until = tokio::time::Instant::now() + Duration::from_secs(5);
    let secret = loop {
        let changed = st.peers_changed.notified();
        tokio::pin!(changed);
        changed.as_mut().enable();
        let have = st.peers.lock().unwrap().get(app).map(|p| p.peer.knock.clone()).filter(|s| s.bytes().is_some());
        if let Some(s) = have {
            break s;
        }
        if tokio::time::timeout_at(until, changed).await.is_err() {
            return;
        }
    };
    if !give_knock(send, &secret).await {
        return;
    }
    if let Ok(Ok(Some((kind::KNOCK_GOT, _)))) = tokio::time::timeout(Duration::from_secs(10), wire::read(recv, wire::MAX_CONTROL)).await {
        st.knock_held(app).await;
    }
}

/// What a paired app's knock says (CONTRACT.md "A knock of its own")
#[derive(Debug, PartialEq, Eq)]
enum Knocked {
    /// Nothing against it: TLS, the proofs and the password decide
    Fits,
    /// It knocked with its own: it holds it (its KNOCK_GOT lost on the way)
    HoldsIt,
    /// Not its own, though it holds one (no going back), or another's
    SentAway,
}

/// Once an app holds its own knock, it knocks with that alone, never the
/// public key's nor another pairing's. Only a knock that came straight here
/// says so: through a relay, the relay could have tagged it again (it has
/// every relay key), so there it says nothing of the app; and a knock not
/// known (the record's oldest go first) says nothing either
fn knocked(knocked_with: Option<Which>, app_key: &[u8; 32], own: bool, relay: bool) -> Knocked {
    match knocked_with {
        _ if relay => Knocked::Fits,
        None => Knocked::Fits,
        Some(Which::Own(k)) if k == *app_key => if own { Knocked::Fits } else { Knocked::HoldsIt },
        Some(Which::Own(_)) => Knocked::SentAway,
        Some(Which::Public) | Some(Which::Pairing) => if own { Knocked::SentAway } else { Knocked::Fits },
    }
}

/// How a paired app knocked (knocked()). None: sent away (END "knock", told
/// to the shell once for each app); else whether it holds its own now
#[allow(clippy::too_many_arguments)]
async fn knock_fits(st: &Arc<State>, conn: &quinn::Connection, send: &mut quinn::SendStream, knocked_with: Option<Which>, app_key: &[u8; 32], own: bool, relay: bool, address: &str, path: &str) -> Option<bool> {
    match knocked(knocked_with, app_key, own, relay) {
        Knocked::Fits => Some(own),
        Knocked::HoldsIt => {
            st.knock_held(app_key).await;
            Some(true)
        }
        Knocked::SentAway => {
            end(conn, send, "knock").await;
            if st.knock_said.lock().unwrap().insert(*app_key) {
                st.tell(ToShell::Refused { address: address.into(), why: "knock".into(), path: path.into() }).await;
            }
            None
        }
    }
}

/// A come-back key as the app sent it: 32 bytes in hex, else nothing
fn come_back_key(text: &str) -> Option<Vec<u8>> {
    let b = unhex(text)?;
    (b.len() == 32).then_some(b)
}

/// Why the app's control stream ended: "lost" when the line went (QUIC gave up
/// on it, so the app may come back), "app" when the app closed it itself
fn ended_why(conn: &quinn::Connection) -> String {
    match conn.close_reason() {
        Some(quinn::ConnectionError::TimedOut) | Some(quinn::ConnectionError::Reset) => "lost".into(),
        // The app's computer slept past a quiet line: it let the line go
        // itself, to come back at once with its key (app.rs drop_line)
        Some(quinn::ConnectionError::ApplicationClosed(c)) if &c.reason[..] == b"slept" => "lost".into(),
        _ => "app".into(),
    }
}

/// Every connection stops (the shell's stop-all). "service-away" (the line
/// told to go, SIGTERM: this computer's security service starts again) only
/// to the apps that offered it; any other just sees the line close, with no
/// word, which it reads as a dropped line too: either comes back with its key
fn stop_all(state: &State, why: &str) {
    if why == "service-away" {
        state.leaving.store(true, std::sync::atomic::Ordering::SeqCst);
    }
    let says_away = state.says_away.lock().unwrap().clone();
    let all: Vec<_> = state.conns.lock().unwrap().iter().map(|(id, (t, _, _))| (says_away.contains(id), t.clone())).collect();
    for (says, t) in all {
        let why = if why == "service-away" && !says { String::new() } else { why.to_string() };
        let _ = t.try_send(ToConn::Stop(why));
    }
}

/// Leaving for the next line (stop_all's "service-away"): a new connection
/// gets no answer at all, so its app keeps trying until that line is there
/// (come back here, it would be ended as this line goes, "off")
fn unless_leaving(state: &State, incoming: quinn::Incoming) -> Option<quinn::Incoming> {
    if !state.leaving.load(std::sync::atomic::Ordering::SeqCst) {
        return Some(incoming);
    }
    incoming.ignore();
    None
}

/// What those still here hear as the line goes: "off", or no word once it's
/// leaving for the next line (a dropped line: they come back with their keys)
fn last_word(state: &State) -> &'static str {
    if state.leaving.load(std::sync::atomic::Ordering::SeqCst) { "" } else { "off" }
}

async fn end(conn: &quinn::Connection, send: &mut quinn::SendStream, why: &str) {
    // (no word: closed at once, as a line that dropped; stop_all)
    if why.is_empty() {
        conn.close(0u32.into(), b"");
        return;
    }
    let _ = wire::write_json(send, kind::END, &json!({"why": why})).await;
    let _ = send.finish();
    // Until the app has read it and gone (1.5 s at most), and the close says it
    // too: on a closed connection the app's streams fail, read or not, and it
    // would only see the line lost, not why ("not-paired": pair again)
    let _ = tokio::time::timeout(Duration::from_millis(1500), conn.closed()).await;
    conn.close(0u32.into(), why.as_bytes());
}

/// One connection; Some(why) once it got as far as saying hello to the shell.
/// Over TCP (`via`): its handshake done is said there, and `number` is its
/// TCP connection's, for closing it. Through the relay: the app's address
/// and its way to the relay are the ones the relay said (FLOW).
async fn connection(st: &Arc<State>, id: &str, incoming: quinn::Incoming, mut rx: mpsc::Receiver<ToConn>, via: &Way, number: &mut Option<u64>) -> Option<String> {
    let address = incoming.remote_address();
    // The key it knocked with (CONTRACT.md "A knock of its own"): over UDP
    // and through the relay, by its source and first connection id, so one
    // that sends from its address without that writes nothing over it
    let dcid = incoming.orig_dst_cid();
    let knocked_with = match via {
        Way::Udp => st.udp_knock.matched(&address, &dcid),
        Way::Tcp(t) => t.matched(&address),
        Way::Relay(_) => st.relay_knock.matched(&address, &dcid),
    };
    let (seen, path) = match via {
        Way::Udp => (address, "udp"),
        Way::Tcp(_) => (address, "tcp"),
        Way::Relay(f) => match f.info(&address) {
            Some(k) => (k.from, k.via),
            None => return None,
        },
    };
    let address_text = relay::plain(seen).ip().to_string();
    let conn = match tokio::time::timeout(Duration::from_secs(10), incoming).await {
        Ok(Ok(c)) => c,
        Ok(Err(e)) => {
            st.tell(ToShell::Refused { address: address_text, why: classify(&format!("{e:?} {e}")).into(), path: path.into() }).await;
            return None;
        }
        Err(_) => return None,
    };
    if let Way::Tcp(t) = via {
        *number = t.settled(&address);
    }
    let (group, cipher) = match seal::settled(&conn) {
        Ok(s) => s,
        Err(_) => return None,
    };
    let Some(app_key) = seal::peer_key(&conn) else { return None };
    let Ok(exporter) = seal::exporter(&conn) else { return None };
    let transcript = proof::transcript(&exporter, &app_key, &st.identity.ed25519);
    let Ok(Ok((mut send, mut recv))) = tokio::time::timeout(Duration::from_secs(10), conn.accept_bi()).await else { return None };
    let _ = send.set_priority(10);

    // Hello: its version, its name, its ML-DSA key and this connection signed with it
    let hello: serde_json::Value = match tokio::time::timeout(Duration::from_secs(10), wire::read(&mut recv, wire::MAX_CONTROL)).await {
        Ok(Ok(Some((kind::HELLO, b)))) => serde_json::from_slice(&b).unwrap_or_default(),
        _ => return None,
    };
    if hello["v"].as_u64() != Some(PROTOCOL as u64) {
        end(&conn, &mut send, "other-version").await;
        st.tell(ToShell::Refused { address: address_text, why: "other-version".into(), path: path.into() }).await;
        return None;
    }
    let name = plain_name(hello["name"].as_str().unwrap_or(""));
    let system = plain_name(hello["system"].as_str().unwrap_or(""));
    let offers = wire::offered(&hello["offers"]);
    let come_back = offers.iter().any(|o| o == "come-back");
    // (the app shows the pointer as its own: CONTRACT.md "One pointer")
    let pointer = offers.iter().any(|o| o == "pointer");
    let mldsa = hello["mldsa"].as_str().and_then(unhex).unwrap_or_default();
    let sig = hello["sig"].as_str().and_then(unhex).unwrap_or_default();
    if !proof::check(&mldsa, &transcript, true, &sig) {
        end(&conn, &mut send, "bad-proof").await;
        st.tell(ToShell::Refused { address: address_text, why: "bad-proof".into(), path: path.into() }).await;
        return None;
    }
    // (only an app that proved itself is told why: stop_all's "service-away")
    if offers.iter().any(|o| o == "service-away") {
        st.says_away.lock().unwrap().insert(id.to_string());
    }
    let saved = st.peers.lock().unwrap().get(&app_key).map(|p| (p.peer.mldsa_key(), p.may.clone(), p.own, p.peer.knock.clone()));
    let mut may = String::from("use");
    let mut known = false;
    let (mut own, mut secret) = (false, KnockSecret::default());
    match saved {
        Some((Some(m), pmay, o, s)) if m == mldsa => {
            known = true;
            may = pmay;
            own = o;
            secret = s;
        }
        Some(_) => {
            end(&conn, &mut send, "key-changed").await;
            st.tell(ToShell::Refused { address: address_text, why: "key-changed".into(), path: path.into() }).await;
            return None;
        }
        None => {
            // (never through a relay: pairing is on the same network, or by its address)
            let open = !matches!(via, Way::Relay(_)) && st.window.lock().unwrap().as_ref().is_some_and(|w| !w.busy && Instant::now() < w.until);
            if !open || hello["want"].as_str() != Some("pair") {
                end(&conn, &mut send, "not-paired").await;
                st.tell(ToShell::Refused { address: address_text, why: "unknown-key".into(), path: path.into() }).await;
                return None;
            }
        }
    }
    if known {
        own = knock_fits(st, &conn, &mut send, knocked_with, &app_key, own, matches!(via, Way::Relay(_)), &address_text, path).await?;
    }
    // (let in by the public key's knock: its later packets pass while it
    // lasts, from its address; one knocking the old way whose knock isn't
    // known too, as it may have)
    let public = knocked_with == Some(Which::Public) || (knocked_with.is_none() && !own);
    let _public = (known && public).then(|| PublicHeld::new(st, matches!(via, Way::Relay(_)), address));
    let takes_knock = offers.iter().any(|o| o == "knock");
    let Ok(sig) = proof::sign(&st.identity, &transcript, false) else { return None };
    let mut back = json!({"v": PROTOCOL, "name": st.name, "system": "zirah", "mldsa": hex(&st.identity.mldsa_public), "sig": hex(&sig), "paired": known, "look": st.look,
                          "offers": wire::OFFERS, "desk": desk::OFFER});
    let offered = rules_in_hello(st, &mut back);
    // Its relay, "host:port" as given (never an address looked up), so the
    // app can come through it when it can't come directly: only to an app
    // paired already (one pairing hears it when it comes back to sign in)
    if let Some(r) = st.relay.borrow().as_ref().map(|s| s.reach()).filter(|r| known && !r.is_empty()) {
        back["relay"] = json!(r);
    }
    if wire::write_json(&mut send, kind::HELLO_BACK, &back).await.is_err() {
        return None;
    }
    // Still the old way, from an app that takes a secret of its own: its
    // pairing's, now (before the password: the handshake proved it holds the
    // pairing's key, and a knock lets nobody in)
    let mut knock_given = known && !own && takes_knock && secret.bytes().is_some() && give_knock(&mut send, &secret).await;
    drop(secret);

    if !known {
        // Pairing has a connection of its own: the knock takes the public
        // pairing key only while pairing is open, so the app comes back by
        // its saved keys to sign in
        let paired = pair(st, id, address, &address_text, &name, &system, &exporter, &transcript, &mldsa, &app_key, &mut send, &mut recv, &mut rx).await;
        if paired.is_some() && takes_knock {
            knock_at_pairing(st, &app_key, &mut send, &mut recv).await;
        }
        let _ = send.finish();
        tokio::time::sleep(Duration::from_millis(200)).await;
        conn.close(0u32.into(), b"paired");
        return None;
    }

    // Signed in with the account's password, checked by the shell (PAM)
    st.tell(ToShell::Hello { id: id.into(), address: address_text.clone(), name: name.clone(), system: system.clone(), key: key_id(&app_key), offers: offers.clone(), path: path.into() }).await;
    let (incoming_tx, mut control) = mpsc::channel::<(u8, Vec<u8>)>(256);
    tokio::spawn(async move {
        while let Ok(Some(m)) = wire::read(&mut recv, wire::MAX_CONTROL).await {
            if incoming_tx.send(m).await.is_err() {
                break;
            }
        }
    });
    let deadline = Instant::now() + Duration::from_secs(300);
    let mut asked = false;
    // (one come-back key a connection: a wrong or old one, and it's the password)
    let mut came_back = false;
    // The password was right and the shell asks for the six numbers of a
    // second step: they're passed on from then, and nothing else is
    let mut numbers = false;
    let (can, stream) = loop {
        let wait = tokio::time::sleep_until(deadline.into());
        tokio::select! {
            m = control.recv() => match m {
                None => return Some("app".into()),
                Some((kind::SIGN_IN, b)) if !asked && !numbers => {
                    let mut v: serde_json::Value = serde_json::from_slice(&b).unwrap_or_default();
                    let password = v["password"].as_str().unwrap_or("").as_bytes().to_vec();
                    if let Some(s) = v.get_mut("password") { *s = serde_json::Value::Null; }
                    st.tell(ToShell::Password { id: id.into(), password }).await;
                }
                Some((kind::CODE, mut b)) if !asked && numbers => {
                    let mut v: serde_json::Value = serde_json::from_slice(&b).unwrap_or_default();
                    crate::wipe::bytes(&mut b);
                    let mut text = match v.get_mut("code") {
                        Some(serde_json::Value::String(s)) => std::mem::take(s),
                        _ => String::new(),
                    };
                    // (six numbers, spaces allowed: nothing longer goes on)
                    let code: Vec<u8> = text.bytes().filter(|b| *b != b' ').take(7).collect();
                    crate::wipe::string(&mut text);
                    numbers = false;   // (one at a time: the answer says if another may come)
                    st.tell(ToShell::Code { id: id.into(), code }).await;
                }
                Some((kind::COME_BACK, mut b)) if !asked && !came_back && come_back && !numbers => {
                    came_back = true;
                    let mut v: serde_json::Value = serde_json::from_slice(&b).unwrap_or_default();
                    crate::wipe::bytes(&mut b);
                    let mut text = match v.get_mut("key") {
                        Some(serde_json::Value::String(s)) => std::mem::take(s),
                        _ => String::new(),
                    };
                    let key = come_back_key(&text);
                    crate::wipe::string(&mut text);
                    let leave = v["leave"] == true;
                    match key {
                        Some(key) => st.tell(ToShell::ComeBack { id: id.into(), key, leave }).await,
                        None => { let _ = wire::write_json(&mut send, kind::COME_BACK_RESULT, &json!({"ok": false, "why": "wrong"})).await; }
                    }
                }
                Some((kind::KNOCK_GOT, _)) if knock_given => {
                    knock_given = false;
                    st.knock_held(&app_key).await;
                }
                Some((kind::BYE, _)) => return Some("app".into()),
                _ => {}
            },
            m = rx.recv() => match m {
                None => return Some("off".into()),
                Some(ToConn::Password { ok, left, next }) => {
                    let mut answer = json!({"ok": ok, "left": left});
                    if next == "code" && (ok || left > 0) {
                        answer["next"] = json!("code");
                        numbers = true;
                    }
                    let _ = wire::write_json(&mut send, kind::SIGN_IN_RESULT, &answer).await;
                    if !ok && left == 0 {
                        let why = if next == "code" { "too-many-codes" } else { "too-many" };
                        end(&conn, &mut send, why).await;
                        return Some(why.into());
                    }
                }
                Some(ToConn::Asking(seconds)) => {
                    asked = true;
                    let _ = wire::write_json(&mut send, kind::WAITING, &json!({"seconds": seconds})).await;
                }
                Some(ToConn::ComeBack { ok, why }) => {
                    let _ = wire::write_json(&mut send, kind::COME_BACK_RESULT, &json!({"ok": ok, "why": why})).await;
                }
                Some(ToConn::Media { can, stream }) => break (if may == "see" { "see".to_string() } else { can }, stream),
                Some(ToConn::No(why)) | Some(ToConn::Stop(why)) => { end(&conn, &mut send, &why).await; return Some(why); }
                // (the shell sends the file keeper's and the print-out only once the person is in)
                Some(ToConn::PairAnswer(_)) | Some(ToConn::ComeBackKey { .. }) | Some(ToConn::Ends(_)) | Some(ToConn::Files(_)) | Some(ToConn::PrintOut(_)) => {}
            },
            _ = wait => { end(&conn, &mut send, "time").await; return Some("time".into()); }
        }
    };
    let cut = match st.conns.lock().unwrap().get_mut(id) {
        Some((_, live, cut)) => {
            *live = true;
            cut.clone()
        }
        None => desk::Cut::default(),
    };
    let agreed = desk::Agreed::of(&hello["desk"], &offered);
    st.tell(ToShell::Live { id: id.into(), group: group.clone(), cipher: cipher.clone(), desk: agreed.names().to_vec() }).await;
    let why = live(st, id, &conn, send, control, rx, stream, &can, &group, &cipher, come_back, pointer, agreed, knock_given.then_some(app_key), rules_now(st), cut).await;
    conn.close(0u32.into(), why.as_bytes());
    Some(why)
}

#[allow(clippy::too_many_arguments)]
async fn pair(
    st: &Arc<State>,
    id: &str,
    at: SocketAddr,
    address: &str,
    name: &str,
    system: &str,
    exporter: &[u8; 32],
    transcript: &[u8],
    app_mldsa: &[u8],
    app_key: &[u8; 32],
    send: &mut quinn::SendStream,
    recv: &mut quinn::RecvStream,
    rx: &mut mpsc::Receiver<ToConn>,
) -> Option<String> {
    // One pairing at a time
    let (code, may) = {
        let mut w = st.window.lock().unwrap();
        let w = w.as_mut()?;
        if w.busy {
            return None;
        }
        w.busy = true;
        // (where its later packets come from once pairing closes: rebuild_knock)
        *st.pairing_at.lock().unwrap() = Some(at);
        (w.code.clone(), w.may.clone())
    };
    let release = |st: &Arc<State>| {
        if let Some(w) = st.window.lock().unwrap().as_mut() {
            w.busy = false;
        }
    };
    let Some((kind::PAIR_START, b)) = read_minute(recv).await else {
        release(st);
        return None;
    };
    let theirs = serde_json::from_slice::<serde_json::Value>(&b).ok().and_then(|v| v["spake"].as_str().and_then(unhex)).unwrap_or_default();
    let mut z = Pairing::zirah(&code);
    let confirm = z.finish(&theirs);
    let _ = wire::write_json(send, kind::PAIR_ANSWER, &json!({"spake": hex(&z.message)})).await;
    let Some((kind::PAIR_CONFIRM, b)) = read_minute(recv).await else {
        release(st);
        return None;
    };
    let mac = serde_json::from_slice::<serde_json::Value>(&b).ok().and_then(|v| v["mac"].as_str().and_then(unhex)).unwrap_or_default();
    let pt = proof::pairing_transcript(transcript, app_mldsa, &st.identity.mldsa_public, name, &st.name);
    let Some(confirm) = confirm.filter(|c| c.check(exporter, &pt, true, &mac)) else {
        // Wrong numbers: three tries in all, then the numbers are spent
        let spent = {
            let mut w = st.window.lock().unwrap();
            w.as_mut().map(|w| {
                w.tries += 1;
                w.busy = false;
                w.tries >= PAIR_TRIES
            })
        };
        let _ = wire::write_json(send, kind::PAIR_DONE, &json!({"ok": false, "why": "numbers"})).await;
        st.tell(ToShell::Refused { address: address.into(), why: "wrong-numbers".into(), path: String::new() }).await;
        if spent == Some(true) {
            st.set_window(None);
            st.tell(ToShell::PairClosed { why: "tries".into() }).await;
        }
        return None;
    };
    let words = confirm.words(exporter, &pt);
    let _ = wire::write_json(send, kind::PAIR_CONFIRMED, &json!({"mac": hex(&confirm.mac(exporter, &pt, false)), "words": words})).await;
    st.tell(ToShell::PairAsk {
        id: id.into(),
        address: address.into(),
        name: name.into(),
        system: system.into(),
        words: words.iter().map(|w| w.to_string()).collect(),
    })
    .await;
    // The person at the Zirah presses Pair (the shell gives it 30 seconds)
    let ok = loop {
        match tokio::time::timeout(Duration::from_secs(45), rx.recv()).await {
            Ok(Some(ToConn::PairAnswer(ok))) => break ok,
            Ok(Some(ToConn::Stop(_))) | Ok(Some(ToConn::No(_))) | Ok(None) | Err(_) => break false,
            Ok(Some(_)) => continue,
        }
    };
    if !ok {
        release(st);
        let _ = wire::write_json(send, kind::PAIR_DONE, &json!({"ok": false, "why": "turned-away"})).await;
        return None;
    }
    let peer = Peer { ed25519: hex(app_key), mldsa: hex(app_mldsa), name: name.into(), system: system.into(), ..Default::default() };
    // The numbers are spent; this app is known from now on
    st.set_window(None);
    st.peers.lock().unwrap().insert(*app_key, PairedPeer { peer: peer.clone(), may: may.clone(), own: false });
    st.apps.known.write().unwrap().insert(*app_key);
    st.relay_apps.known.write().unwrap().insert(*app_key);
    // (it knocks the old way until its secret comes: the public key is taken again)
    st.rebuild_knock();
    st.tell(ToShell::Paired { id: id.into(), peer, may: may.clone() }).await;
    let _ = wire::write_json(send, kind::PAIR_DONE, &json!({"ok": true, "may": may})).await;
    Some(may)
}

async fn read_minute(recv: &mut quinn::RecvStream) -> Option<(u8, Vec<u8>)> {
    tokio::time::timeout(Duration::from_secs(60), wire::read(recv, wire::MAX_CONTROL)).await.ok()?.ok()?
}

fn plain_name(s: &str) -> String {
    // Shown on the Zirah: letters, digits, spaces and a few marks, 40 at most
    s.chars().filter(|c| c.is_alphanumeric() || " ._-'’()".contains(*c)).take(40).collect::<String>().trim().to_string()
}

/// The token bucket the screen's program waits on: frames only as fast as the line takes them
struct Budget {
    bytes: f64,
    at: Instant,
}

impl Budget {
    fn refill(&mut self, kbps: u32, now: Instant) {
        let per_sec = kbps as f64 * 1000.0 / 8.0;
        self.bytes = (self.bytes + per_sec * now.duration_since(self.at).as_secs_f64()).min(per_sec * 0.1);
        self.at = now;
    }
    fn wait(&self, kbps: u32) -> Duration {
        if self.bytes >= 0.0 {
            Duration::ZERO
        } else {
            Duration::from_secs_f64(-self.bytes / (kbps as f64 * 1000.0 / 8.0))
        }
    }
}

/// The screen's credit for frames: it spends one on each frame and sends none
/// without, and each one comes back when the line has room again (Budget). Counted,
/// not only timed: two frames before the credit's turn (a whole picture asked for
/// while another was being made) get two back. One lost would leave the screen
/// waiting for good, the picture standing still while keys still went in
#[derive(Default)]
struct Owed {
    frames: u16,
    at: Option<Instant>,
}

impl Owed {
    /// A frame came: its credit goes back at `at` (all owed then, the latest frame's turn)
    fn frame(&mut self, at: Instant) {
        self.frames = self.frames.saturating_add(1);
        self.at = Some(at);
    }
    fn due(&self) -> Option<Instant> {
        self.at
    }
    /// Not yet (QUIC's queue is backing up): again at `at`
    fn later(&mut self, at: Instant) {
        self.at = Some(at);
    }
    /// The credits to give back now
    fn take(&mut self) -> u16 {
        self.at = None;
        std::mem::take(&mut self.frames)
    }
}

/// The Zirah's rules in its HELLO_BACK (CONTRACT.md "Rules"): the parts they
/// turn off now aren't in "desk", and are named in "off" so the app can say
/// why. What it offers, for what both ends agree
fn rules_in_hello(st: &State, back: &mut serde_json::Value) -> Vec<&'static str> {
    let off = rules_now(st);
    let offered = desk::offer_without(&off);
    back["desk"] = json!(offered);
    back["off"] = json!(off);
    offered
}

/// The parts the Zirah's rules turn off now (desk.rs RULED)
fn rules_now(st: &State) -> Vec<String> {
    st.off.lock().unwrap().clone()
}

/// Parts turned off between HELLO_BACK and being let in: off from the start,
/// and the app told (after GO, before anything else of them)
async fn rules_at_start(desk: &mut Desk, off: &[String], send: &mut quinn::SendStream) {
    let newly = desk.turn_off(off);
    if !newly.is_empty() {
        let _ = wire::write_json(send, kind::TURNED_OFF, &json!({"off": newly})).await;
    }
}

#[allow(clippy::too_many_arguments)]
async fn live(
    st: &Arc<State>,
    id: &str,
    conn: &quinn::Connection,
    mut send: quinn::SendStream,
    mut control: mpsc::Receiver<(u8, Vec<u8>)>,
    mut rx: mpsc::Receiver<ToConn>,
    stream: Box<dyn MediaStream>,
    can: &str,
    group: &str,
    cipher: &str,
    come_back: bool,
    pointer: bool,
    agreed: desk::Agreed,
    // (the app given its knock secret, until it says it kept it)
    mut knock_given: Option<[u8; 32]>,
    // (the Zirah's rules: the parts off when it was let in, desk.rs RULED)
    off: Vec<String>,
    // (this connection's own, which the door turns parts off in as the rules change)
    cut: desk::Cut,
) -> String {
    let (mut mread, mut mwrite) = tokio::io::split(stream);
    // Its hello: the screen's size and the encoder
    let hello: serde_json::Value = match tokio::time::timeout(Duration::from_secs(15), wire::read(&mut mread, wire::MAX_MEDIA)).await {
        Ok(Ok(Some((from_screen::HELLO, b)))) => serde_json::from_slice(&b).unwrap_or_default(),
        _ => {
            end(conn, &mut send, "error").await;
            return "no-screen".into();
        }
    };
    let encoder = hello["encoder"].as_str().unwrap_or("").to_string();
    let _ = wire::write_json(
        &mut send,
        kind::GO,
        &json!({"can": can, "width": hello["width"], "height": hello["height"], "codec": hello["codec"], "encoder": encoder, "group": group, "cipher": cipher}),
    )
    .await;
    let _ = wire::write(&mut mwrite, to_screen::GO, &[(can == "use") as u8, pointer as u8]).await;
    let mut rate = Rate::default();
    let _ = wire::write(&mut mwrite, to_screen::RATE, &rate.kbps.to_be_bytes()).await;
    let _ = wire::write(&mut mwrite, to_screen::CREDIT, &1u16.to_be_bytes()).await;

    let (mtx, mut media) = mpsc::channel::<(u8, Vec<u8>)>(8);
    tokio::spawn(async move {
        while let Ok(Some(m)) = wire::read(&mut mread, wire::MAX_MEDIA).await {
            if mtx.send(m).await.is_err() {
                break;
            }
        }
    });

    let mut budget = Budget { bytes: 0.0, at: Instant::now() };
    let mut owed = Owed::default();
    let mut stats = tokio::time::interval(Duration::from_secs(1));
    let mut keys_rolled = Instant::now();
    let (mut frames, mut sent_bytes, mut fb_at) = (0u32, 0u64, Instant::now());
    // (what QUIC had acked and sent at the last report: trips.rs counts from the handshake)
    let (mut fb_acked, mut fb_sent) = crate::trips::since(&conn, fb_at).map_or((0, 0), |(_, s)| (s.acked, s.sent));
    let use_input = can == "use";
    let mut desk = Desk::with_cut(agreed, use_input, cut);
    // (each change from here on: heard below, and none is lost)
    let mut off_changes = desk.cut().watch();
    rules_at_start(&mut desk, &off, &mut send).await;
    // Sound (sound.rs): its datagrams go first; the picture's wait in the pacer
    // while there's sound, a little at a time (only then: as before without)
    let (mut sound, mut pacer, paced) = (crate::sound::Packets::default(), crate::sound::Pacer::default(), desk.sound());
    if paced {
        let _ = wire::write(&mut mwrite, to_screen::SOUND, &[1]).await;
    }
    // The app's datagrams (its microphone) are read even when they aren't used, so none pile up
    let mut datagrams = true;
    // Copies on the clipboard and dropped files, on streams of the app's own
    // (carry.rs; see and use, once agreed): read apart from this loop, so a
    // big one never holds up the keys
    let (own_tx, mut own) = mpsc::channel::<Own>(4);
    let outbox = Outbox::new(desk.cut());
    let keeper: Arc<tokio::sync::Mutex<Option<Keeper>>> = Arc::new(tokio::sync::Mutex::new(None));
    // (the app's own streams: its copies, unless copying to the Zirah is off, and its files)
    if desk.pictures_in() || desk.files() {
        tokio::spawn(carry_in(conn.clone(), own_tx.clone(), keeper.clone(), desk.pictures_in(), desk.files(), desk.cut()));
    }
    // Pages printed and files sent to the app (carry::back): the app's word on
    // each goes to the task that carries them, which tells the shell
    let mut back: Option<mpsc::Sender<(u8, u32, bool, &'static str)>> = None;
    let why = loop {
        let credit = async {
            match owed.due() {
                Some(t) => tokio::time::sleep_until(t.into()).await,
                None => std::future::pending::<()>().await,
            }
        };
        tokio::select! {
            m = media.recv() => {
                let Some((k, body)) = m else { break "screen".to_string() };
                match k {
                    // (the app's own window's, or with the feed first, one of its others':
                    // every window's frames share the line's budget)
                    from_screen::FRAME | from_screen::FEED_FRAME if body.len() >= 5 + (k == from_screen::FEED_FRAME) as usize => {
                        let (feed, body) = if k == from_screen::FEED_FRAME { (body[0], &body[1..]) } else { (0, &body[..]) };
                        let number = u32::from_be_bytes([body[0], body[1], body[2], body[3]]);
                        // (bit 0: a key frame; bit 1: the encoder made it as big as its speed lets it)
                        let key = body[4] & 1 != 0;
                        let full = !key && body[4] & 2 != 0;
                        let payload = &body[5..];
                        let max = conn.max_datagram_size().unwrap_or(1200);
                        let g = rate.group();
                        let packets = fec::packets_for(feed, number, key, payload, max, g);
                        let n: u64 = packets.iter().map(|p| p.len() as u64).sum();
                        if paced {
                            pacer.push(packets);
                            pacer.feed(|| conn.datagram_send_buffer_space(), |p| conn.send_datagram(p).is_ok(), crate::sound::Pacer::low(rate.kbps));
                        } else {
                            for p in packets {
                                if conn.send_datagram(p).is_err() { break; }
                            }
                        }
                        frames += 1;
                        sent_bytes += n;
                        let now = Instant::now();
                        budget.refill(rate.kbps, now);
                        budget.bytes -= n as f64;
                        let wait = budget.wait(rate.kbps);
                        // The screen wants more than the aim gives (rate.rs): its next frame
                        // waits for it, or the encoder made this one as big as its speed lets
                        // it (the screen says so: a frame gets about the encoder's speed's
                        // share of one of its frame times, so a screen with fewer frames than
                        // that sends less than the aim, blurry, and the aim never went up:
                        // 2.7 Mbit/s for a whole session on a home network, 1 Jan 2027. Its
                        // speed, not the aim: NVIDIA's and the chip's take a new one only now
                        // and then, and a window of two has half the aim)
                        if !wait.is_zero() || full {
                            rate.held_back();
                        }
                        owed.frame(now + wait);
                    }
                    from_screen::TILES | from_screen::FEED_TILES => {
                        let tiles_kind = if k == from_screen::FEED_TILES { kind::FEED_TILES } else { kind::TILES };
                        let now = Instant::now();
                        budget.refill(rate.kbps, now);
                        // Tiles go on a stream below the frames (QUIC sends datagrams,
                        // the frames, first): they count against the frames' budget, but
                        // never put it more than a tenth of a second behind, so sharpening
                        // a whole screen doesn't hold back the next moves for seconds
                        let floor = -(rate.kbps as f64 * 1000.0 / 8.0 * 0.1);
                        budget.bytes = (budget.bytes - body.len() as f64).max(floor.min(budget.bytes));
                        sent_bytes += body.len() as u64;
                        if let Ok(mut s) = conn.open_uni().await {
                            let _ = s.set_priority(-1);
                            tokio::spawn(async move {
                                let _ = wire::write(&mut s, tiles_kind, &body).await;
                                let _ = s.finish();
                            });
                        }
                    }
                    from_screen::SCREEN if body.len() >= 4 => {
                        let (w, h) = (wire::u16_at(&body, 0), wire::u16_at(&body, 2));
                        let _ = wire::write_json(&mut send, kind::SCREEN, &json!({"width": w, "height": h})).await;
                    }
                    from_screen::FEED_SCREEN if body.len() >= 5 => {
                        let (w, h) = (wire::u16_at(&body, 1), wire::u16_at(&body, 3));
                        let _ = wire::write_json(&mut send, kind::SCREEN, &json!({"width": w, "height": h, "feed": body[0]})).await;
                    }
                    // The pointer over a window's picture, to an app that shows it
                    from_screen::POINTER_LOOK if pointer && crate::media::pointer_look(&body) => {
                        let _ = wire::write(&mut send, kind::POINTER_LOOK, &body).await;
                    }
                    // (an older app reads past a kind it doesn't know)
                    from_screen::SCREENS => {
                        if let Some(v) = crate::media::screens(&body) {
                            let _ = wire::write_json(&mut send, kind::SCREENS, &v).await;
                        }
                    }
                    // A copy on the Zirah: text that fits on the control stream as
                    // before; longer text and pictures on a stream of their own, to
                    // an app that takes them (as the tiles: below the frames, in
                    // their budget, never more than a tenth of a second behind)
                    from_screen::CLIPBOARD if use_input && desk.copy_from_on() => {
                        if body.len() <= crate::carry::MOST_CONTROL_TEXT {
                            let _ = wire::write(&mut send, kind::CLIPBOARD, &body).await;
                        } else if desk.pictures() && body.len() <= crate::carry::MOST_TEXT {
                            let c = crate::carry::clip(0, crate::carry::TEXT, &body);
                            budget.bytes = (budget.bytes - c.len() as f64).max((-(rate.kbps as f64 * 1000.0 / 8.0 * 0.1)).min(budget.bytes));
                            sent_bytes += c.len() as u64;
                            outbox.put(&conn, c);
                        }
                    }
                    from_screen::CLIP if desk.pictures() && !body.is_empty() => {
                        let c = crate::carry::clip(0, body[0], &body[1..]);
                        if crate::carry::read_clip(&c).is_some() {
                            budget.bytes = (budget.bytes - c.len() as f64).max((-(rate.kbps as f64 * 1000.0 / 8.0 * 0.1)).min(budget.bytes));
                            sent_bytes += c.len() as u64;
                            outbox.put(&conn, c);
                        }
                    }
                    from_screen::SOUND if paced && desk.sound() => {
                        // Ahead of the picture, and out of its share
                        let twice = rate.loss >= 0.01;
                        if let Some(d) = sound.datagram(crate::sound::SOUND, &body, twice, conn.max_datagram_size().unwrap_or(1200)) {
                            let now = Instant::now();
                            budget.refill(rate.kbps, now);
                            budget.bytes -= d.len() as f64;
                            sent_bytes += d.len() as u64;
                            let _ = conn.send_datagram(d);
                        }
                    }
                    _ => if let Some((k, b)) = desk.from_screen(k, &body) { let _ = wire::write(&mut send, k, &b).await; },
                }
            }
            _ = credit => {
                // Room again in the bucket, and QUIC's own queue for datagrams isn't backing up
                // (at most 0.3 s of the aim handed to QUIC and not yet sent: QUIC's own
                // speed below the aim, as on a line that drops what's over its speed,
                // and frames would wait there, unseen by the trip, for seconds)
                let waiting = pacer.in_quic(conn.datagram_send_buffer_space()) + pacer.waiting();
                if waiting > (96 << 10).max(rate.kbps as usize * 125 * 3 / 10) {
                    owed.later(Instant::now() + Duration::from_millis(5));
                } else {
                    let n = owed.take();
                    if wire::write(&mut mwrite, to_screen::CREDIT, &n.to_be_bytes()).await.is_err() { break "screen".into(); }
                }
            }
            m = control.recv() => {
                let Some((k, body)) = m else { break ended_why(conn) };
                let r = match k {
                    kind::KEY if use_input => wire::write(&mut mwrite, to_screen::KEY, &body).await,
                    kind::POINTER if use_input => wire::write(&mut mwrite, to_screen::POINTER, &body).await,
                    kind::BUTTON if use_input => wire::write(&mut mwrite, to_screen::BUTTON, &body).await,
                    kind::WHEEL if use_input => wire::write(&mut mwrite, to_screen::WHEEL, &body).await,
                    kind::CLIPBOARD if use_input && desk.clipboard(Instant::now()) => wire::write(&mut mwrite, to_screen::CLIPBOARD, &body).await,
                    // (with the window it's for, if not the app's own)
                    kind::REFRESH => wire::write(&mut mwrite, to_screen::REFRESH, &body[..body.len().min(1)]).await,
                    kind::MODE => {
                        let v: serde_json::Value = serde_json::from_slice(&body).unwrap_or_default();
                        wire::write(&mut mwrite, to_screen::MODE, &[(v["mode"] == "motion") as u8]).await
                    }
                    // (the app window's size: the desktop there laid out again, so
                    // not for see only)
                    kind::VIEW if use_input => match crate::media::view(&body) {
                        Some(b) => wire::write(&mut mwrite, to_screen::VIEW, &b).await,
                        None => Ok(()),
                    },
                    // (another screen, or more in more windows: seeing moves nothing
                    // there, so for see only too)
                    // (one that doesn't check out: as none, which the screen's program
                    // answers with SCREENS, what is)
                    kind::SHOW => match crate::media::show(&body) {
                        Some(b) => wire::write(&mut mwrite, to_screen::SHOW, &b).await,
                        None => wire::write(&mut mwrite, to_screen::SHOW, &[0]).await,
                    },
                    kind::FEEDBACK => {
                        let v: serde_json::Value = serde_json::from_slice(&body).unwrap_or_default();
                        let now = Instant::now();
                        // (missing before mending: the ones the spares mended were lost too,
                        // or loss would seem to stop as soon as the spares work)
                        let mended = v["mended"].as_u64().unwrap_or(0) as u32;
                        // Since the report before, as the acks show it (trips.rs): the trip
                        // (not QUIC's smoothed one) and what was sent and got there, frames,
                        // tiles and all (the app's bytes are only its datagrams); on the
                        // Zirah's clock, over the time since that report
                        let (trip, interval, got, sent) = match crate::trips::since(&conn, fb_at) {
                            Some((trip, seen)) => {
                                let (got, sent) = (seen.acked.saturating_sub(fb_acked), seen.sent.saturating_sub(fb_sent));
                                (fb_acked, fb_sent) = (seen.acked, seen.sent);
                                (trip, now.saturating_duration_since(fb_at).clamp(Duration::from_millis(20), Duration::from_secs(3)), got, sent)
                            }
                            None => {
                                let b = v["bytes"].as_u64().unwrap_or(0);
                                (conn.rtt(), Duration::from_millis(v["ms"].as_u64().unwrap_or(100).clamp(20, 2000)), b, b)
                            }
                        };
                        rate.trip_ms = trip.as_millis() as u32;
                        rate.backlog = (pacer.in_quic(conn.datagram_send_buffer_space()) + pacer.waiting()) as u64;
                        let changed = rate.feedback(now, trip, interval, got, sent,
                                                    v["fragments"].as_u64().unwrap_or(0) as u32,
                                                    v["lostFragments"].as_u64().unwrap_or(0) as u32 + mended);
                        fb_at = now;
                        match changed {
                            Some(kbps) => {
                                // A credit waiting for the old aim comes back at the new one's
                                // time (going up quickly: a big picture's wait would otherwise
                                // hold the screen back at the aim it was sent at)
                                if let Some(at) = owed.due() {
                                    budget.refill(kbps, now);
                                    owed.later(at.min(now + budget.wait(kbps)));
                                }
                                wire::write(&mut mwrite, to_screen::RATE, &kbps.to_be_bytes()).await
                            }
                            None => Ok(()),
                        }
                    }
                    kind::BYE => break "app".into(),
                    kind::COME_BACK_GOT if come_back => {
                        st.tell(ToShell::ComeBackGot { id: id.into() }).await;
                        Ok(())
                    }
                    kind::KNOCK_GOT => {
                        if let Some(app) = knock_given.take() {
                            st.knock_held(&app).await;
                        }
                        Ok(())
                    }
                    kind::PRINT_GOT | kind::SEND_GOT if back.is_some() => {
                        let v: serde_json::Value = serde_json::from_slice(&body).unwrap_or_default();
                        if let (Some(n), Some(tx)) = (v["n"].as_u64().and_then(|n| u32::try_from(n).ok()), back.as_ref()) {
                            let ok = v["ok"] == true;
                            let why = if ok { "" } else { crate::carry::back::why(v["why"].as_str().unwrap_or("")) };
                            // (never waited for: a word too many is dropped)
                            let _ = tx.try_send((k, n, ok, why));
                        }
                        Ok(())
                    }
                    _ => match desk.from_app(k, &body, Instant::now()) {
                        Some((k, b)) => wire::write(&mut mwrite, k, &b).await,
                        None => Ok(()),
                    },
                };
                if r.is_err() { break "screen".into(); }
            }
            _ = tokio::time::sleep(Duration::from_millis(2)), if pacer.waiting() > 0 => {
                pacer.feed(|| conn.datagram_send_buffer_space(), |p| conn.send_datagram(p).is_ok(), crate::sound::Pacer::low(rate.kbps));
            }
            o = own.recv() => match o {
                Some(Own::Clip(b)) => if let Some((k, b)) = desk.clip(&b, Instant::now()) {
                    if wire::write(&mut mwrite, k, &b).await.is_err() { break "screen".into(); }
                },
                Some(Own::FileGot { n, ok, why }) => {
                    let v = if ok { json!({"n": n, "ok": true}) } else { json!({"n": n, "ok": false, "why": why}) };
                    let _ = wire::write_json(&mut send, kind::FILE_GOT, &v).await;
                }
                None => {}
            },
            d = conn.read_datagram(), if datagrams => match d {
                Ok(d) => if let Some((k, b)) = desk.mic_datagram(&d, Instant::now()) {
                    if wire::write(&mut mwrite, k, &b).await.is_err() { break "screen".into(); }
                },
                Err(_) => datagrams = false,   // (the connection's end: the control stream says why)
            },
            // The Zirah's rules turned parts off: the door turned them off in this
            // connection's Cut, so they stop at once wherever it's looked at (the
            // shell stops its own end of each); here the sound goes quiet and the app
            // is told (an older one skips it: what it sends of them is dropped here)
            _ = off_changes.changed() => {
                let newly = desk.newly_off();
                if !newly.is_empty() {
                    if newly.iter().any(|n| n == desk::SOUND) && paced {
                        let _ = wire::write(&mut mwrite, to_screen::SOUND, &[0]).await;
                    }
                    let _ = wire::write_json(&mut send, kind::TURNED_OFF, &json!({"off": newly})).await;
                }
            }
            m = rx.recv() => match m {
                None => break "off".into(),
                Some(ToConn::Stop(why)) | Some(ToConn::No(why)) => {
                    let _ = wire::write(&mut mwrite, to_screen::STOP, &[]).await;
                    end(conn, &mut send, &why).await;
                    tokio::time::sleep(Duration::from_millis(300)).await;
                    break why;
                }
                // The file keeper (see and use, "files"), from the shell
                Some(ToConn::Files(stream)) if desk.files() => {
                    let (r, w) = tokio::io::split(stream);
                    let (atx, answers) = mpsc::channel(8);
                    tokio::spawn(keeper_says(r, atx));
                    let keeper = keeper.clone();
                    tokio::spawn(async move { *keeper.lock().await = Some(Keeper { w, answers, last: 0 }); });
                }
                // What's printed to the app's computer and sent from Files ("print", "send"), from the shell
                Some(ToConn::PrintOut(stream)) if (desk.print() || desk.send()) && back.is_none() => {
                    let (tx, rx) = mpsc::channel(16);
                    back = Some(tx);
                    tokio::spawn(back_out(conn.clone(), stream, rx, desk.print(), desk.send(), desk.cut()));
                }
                // (only to an app that offered coming back: an older one never sees it)
                Some(ToConn::ComeBackKey { key, seconds }) if come_back => {
                    // (by hand, not json!, so the one copy here is wiped)
                    let mut m = Vec::with_capacity(96);
                    m.extend_from_slice(b"{\"key\":\"");
                    m.extend_from_slice(key.0.as_bytes());
                    m.extend_from_slice(format!("\",\"seconds\":{seconds}}}").as_bytes());
                    let _ = wire::write(&mut send, kind::COME_BACK_KEY, &m).await;
                    crate::wipe::bytes(&mut m);
                }
                // (an older app skips a kind it doesn't know)
                Some(ToConn::Ends(seconds)) => {
                    let _ = wire::write_json(&mut send, kind::ENDS, &json!({"in": seconds})).await;
                }
                Some(_) => {}
            },
            _ = stats.tick() => {
                let s = json!({"kbps": rate.kbps, "sentKbps": sent_bytes * 8 / 1000, "gotKbps": rate.got_kbps, "rttMs": conn.rtt().as_millis() as u64, "tripMs": rate.trip_ms,
                               "baseRttMs": rate.base_rtt().as_millis() as u64, "queueMs": rate.queue_ms, "loss": (rate.loss * 1000.0).round() / 10.0,
                               "spares": rate.group(), "fps": frames, "encoder": encoder, "group": group, "cipher": cipher});
                frames = 0;
                sent_bytes = 0;
                let _ = wire::write_json(&mut send, kind::STATS, &s).await;
                st.tell(ToShell::Stats { id: id.into(), stats: s }).await;
                // An app that stopped reporting while its connection lives on (hung).
                // Past QUIC's own 20 s without a word (seal.rs), so a dropped line is
                // QUIC's to judge: until 31 Dec 2026 this was 15 s and ended sessions
                // a line coming back after 12–15 s would have kept
                if fb_at.elapsed() > Duration::from_secs(30) { break "app-gone".into(); }
                // New keys for the seal every hour (QUIC's key update)
                if keys_rolled.elapsed() >= Duration::from_secs(3600) {
                    conn.force_key_update();
                    keys_rolled = Instant::now();
                }
            }
        }
    };
    let _ = wire::write(&mut mwrite, to_screen::STOP, &[]).await;
    why
}

// ---- For work: copies and files on streams of the app's own (carry.rs) ----------

/// What the streams of the app's own give the live loop
enum Own {
    /// A CLIP body, read whole (desk.rs checks it)
    Clip(Vec<u8>),
    /// A dropped file is in the Zirah's Downloads, or why not
    FileGot { n: u32, ok: bool, why: &'static str },
}

/// The file keeper (zirah-remote-files): what goes to it, and its answers
struct Keeper {
    w: tokio::io::WriteHalf<Box<dyn MediaStream>>,
    answers: mpsc::Receiver<(u32, Answer)>,
    /// The last file's number: each new one's is higher (so an answer about
    /// one is never taken for another's)
    last: u32,
}

#[derive(Debug)]
enum Answer {
    Ready,
    Got(bool, &'static str),
}

impl Keeper {
    /// Its answer about file n (others are old: passed over); None when it
    /// went quiet or is gone
    async fn answer(&mut self, n: u32, within: Duration) -> Option<Answer> {
        let until = tokio::time::Instant::now() + within;
        loop {
            match tokio::time::timeout_at(until, self.answers.recv()).await {
                Ok(Some((m, a))) if m == n => return Some(a),
                Ok(Some(_)) => continue,
                _ => return None,
            }
        }
    }
}

/// How many of the app's streams may be open at once (each waits its turn:
/// one file at a time, a copy at a time)
const MOST_CARRIED: usize = 8;
/// How many copies may be read at once (each up to 16 MiB, kept whole)
const MOST_CLIPS_READ: usize = 2;

/// What the app's streams share, one connection
struct Carrying {
    own: mpsc::Sender<Own>,
    keeper: Arc<tokio::sync::Mutex<Option<Keeper>>>,
    pictures: bool,
    files: bool,
    /// Parts turned off since (the rules): none of those is taken from then
    cut: crate::desk::Cut,
    /// Copies: a few at once, then one a second, counted before one is read
    clips: std::sync::Mutex<crate::desk::Bucket>,
    reading: tokio::sync::Semaphore,
}

async fn carry_in(conn: quinn::Connection, own: mpsc::Sender<Own>, keeper: Arc<tokio::sync::Mutex<Option<Keeper>>>, pictures: bool, files: bool, cut: crate::desk::Cut) {
    let open = Arc::new(std::sync::atomic::AtomicUsize::new(0));
    let c = Arc::new(Carrying {
        own,
        keeper,
        pictures,
        files,
        cut,
        clips: std::sync::Mutex::new(crate::desk::Bucket::new(4.0, 1.0)),
        reading: tokio::sync::Semaphore::new(MOST_CLIPS_READ),
    });
    while let Ok(mut s) = conn.accept_uni().await {
        use std::sync::atomic::Ordering;
        if open.load(Ordering::Relaxed) >= MOST_CARRIED {
            let _ = s.stop(1u32.into());
            continue;
        }
        open.fetch_add(1, Ordering::Relaxed);
        let (c, open) = (c.clone(), open.clone());
        tokio::spawn(async move {
            carried(&mut s, &c).await;
            open.fetch_sub(1, Ordering::Relaxed);
        });
    }
}

/// One stream of the app's own: a copy, read whole, or a file, handed on
async fn carried(s: &mut quinn::RecvStream, c: &Carrying) {
    use crate::carry;
    use tokio::io::AsyncReadExt;
    let Ok(Ok((k, len))) = tokio::time::timeout(Duration::from_secs(30), carry::read_head(s)).await else {
        let _ = s.stop(2u32.into());
        return;
    };
    let (own, keeper) = (&c.own, &*c.keeper);
    let (pictures, files) = (c.pictures && !c.cut.off(crate::desk::COPY_TO), c.files && !c.cut.off(crate::desk::FILES));
    match k {
        kind::CLIP if pictures && (6..=5 + carry::MOST_PICTURE).contains(&len) => {
            // (counted, and only two read at once, before any room is made for it)
            let Ok(_reading) = c.reading.try_acquire() else {
                let _ = s.stop(1u32.into());
                return;
            };
            if !c.clips.lock().unwrap().take(Instant::now()) {
                let _ = s.stop(1u32.into());
                return;
            }
            let mut body = vec![0u8; len];
            // (16 MB on a slow line: minutes)
            match tokio::time::timeout(Duration::from_secs(600), AsyncReadExt::read_exact(s, &mut body)).await {
                Ok(Ok(_)) => { let _ = own.send(Own::Clip(body)).await; }
                _ => { let _ = s.stop(2u32.into()); }
            }
        }
        kind::FILE if files && len <= carry::MOST_HEAD => {
            let mut head = vec![0u8; len];
            let read = tokio::time::timeout(Duration::from_secs(30), AsyncReadExt::read_exact(s, &mut head)).await;
            let Some(h) = read.ok().and_then(|r| r.ok()).and_then(|_| carry::FileHead::check(&head)) else {
                let _ = s.stop(2u32.into());
                return;
            };
            let (ok, why) = relay(s, &h, keeper, &c.cut).await;
            let _ = own.send(Own::FileGot { n: h.n, ok, why }).await;
        }
        _ => { let _ = s.stop(2u32.into()); }
    }
}

/// A file from the app to the keeper, one at a time: may it come, then its
/// pieces as they come, then its end; the keeper's word on it
async fn relay(s: &mut quinn::RecvStream, h: &crate::carry::FileHead, keeper: &tokio::sync::Mutex<Option<Keeper>>, cut: &crate::desk::Cut) -> (bool, &'static str) {
    use crate::carry::keeper;
    use tokio::io::AsyncReadExt;
    let mut g = keeper.lock().await;
    let Some(k) = g.as_mut() else {
        let _ = s.stop(3u32.into());
        return (false, "off");
    };
    if h.n <= k.last {
        let _ = s.stop(2u32.into());
        return (false, "error");
    }
    k.last = h.n;
    let ask = keeper::numbered(h.n, json!({"name": h.name, "size": h.size}).to_string().as_bytes());
    if wire::write(&mut k.w, keeper::FILE, &ask).await.is_err() {
        *g = None;
        let _ = s.stop(3u32.into());
        return (false, "error");
    }
    // (the shell decides: a moment)
    match k.answer(h.n, Duration::from_secs(20)).await {
        Some(Answer::Ready) => {}
        // (it says so before any of it comes: never "yes" before READY)
        Some(Answer::Got(_, why)) => {
            let _ = s.stop(3u32.into());
            return (false, why);
        }
        None => {
            // (it may still say yes: it's told this one's off)
            drop_file(&mut k.w, h.n).await;
            let _ = s.stop(3u32.into());
            return (false, "error");
        }
    }
    let mut got: u64 = 0;
    let mut piece = vec![0u8; keeper::PIECE];
    loop {
        // The app's next piece; meanwhile the keeper may say it can't go on (no
        // room), or the rules turn files off (it stops at once)
        let n = tokio::select! {
            _ = cut.until_off(crate::desk::FILES) => {
                drop_file(&mut k.w, h.n).await;
                let _ = s.stop(3u32.into());
                return (false, "off");
            }
            r = tokio::time::timeout(Duration::from_secs(60), AsyncReadExt::read(s, &mut piece)) => match r {
                Ok(Ok(n)) => n,
                _ => {
                    drop_file(&mut k.w, h.n).await;
                    let _ = s.stop(3u32.into());
                    return (false, "short");
                }
            },
            a = k.answers.recv() => match a {
                Some((m, Answer::Got(false, why))) if m == h.n => {
                    let _ = s.stop(3u32.into());
                    return (false, why);
                }
                Some(_) => continue,
                None => {
                    *g = None;
                    let _ = s.stop(3u32.into());
                    return (false, "error");
                }
            },
        };
        if n == 0 {
            break;
        }
        got += n as u64;
        if got > h.size {
            drop_file(&mut k.w, h.n).await;
            let _ = s.stop(3u32.into());
            return (false, "error");
        }
        if wire::write(&mut k.w, keeper::DATA, &keeper::numbered(h.n, &piece[..n])).await.is_err() {
            *g = None;
            let _ = s.stop(3u32.into());
            return (false, "error");
        }
    }
    if got != h.size {
        drop_file(&mut k.w, h.n).await;
        return (false, "short");
    }
    if wire::write(&mut k.w, keeper::END, &keeper::numbered(h.n, &[])).await.is_err() {
        *g = None;
        return (false, "error");
    }
    // (it writes the last of it to the disk first: on a slow one, a while)
    match k.answer(h.n, Duration::from_secs(300)).await {
        Some(Answer::Got(ok, why)) => (ok, if ok { "" } else { why }),
        _ => (false, "error"),
    }
}

async fn drop_file(w: &mut tokio::io::WriteHalf<Box<dyn MediaStream>>, n: u32) {
    let _ = wire::write(w, crate::carry::keeper::DROP, &crate::carry::keeper::numbered(n, &[])).await;
}

/// The keeper's answers, as they come (READY n, GOT n ok why)
async fn keeper_says(mut r: tokio::io::ReadHalf<Box<dyn MediaStream>>, answers: mpsc::Sender<(u32, Answer)>) {
    use crate::carry::keeper;
    while let Ok(Some((k, b))) = wire::read(&mut r, keeper::MOST_ANSWER).await {
        if b.len() < 4 {
            continue;
        }
        let n = wire::u32_at(&b, 0);
        let a = match k {
            keeper::READY => Answer::Ready,
            keeper::GOT if b.len() >= 5 => Answer::Got(b[4] == 1, keeper::why(std::str::from_utf8(&b[5..]).unwrap_or(""))),
            _ => continue,
        };
        if answers.send((n, a)).await.is_err() {
            break;
        }
    }
}

// ---- For work: what the Zirah sends the app (carry::back) ------------------------

/// One thing going to the app now
struct Going {
    n: u32,
    /// kind::PRINT or kind::SEND
    what: u8,
    s: quinn::SendStream,
    sent: u64,
    /// SEND: exactly this many bytes
    size: u64,
    /// PRINT: its first bytes and its last (whole_pdf)
    start: Vec<u8>,
    tail: Vec<u8>,
    pace: crate::app::Pace,
}

/// What the shell sends the app's computer, from its "print-out" socket:
/// pages printed to that computer's printer and files from Files › Send to,
/// one at a time, each on a stream of its own below everything else and no
/// faster than the line takes without the trip growing (crate::app::Pace, as
/// the app's own files), so the picture and the keys keep going meanwhile.
/// The line checks each one's shape and size and never opens anything: the
/// shell read them. The app's word on each (PRINT_GOT, SEND_GOT) comes from
/// the live loop on `words`, and goes on to the shell
async fn back_out(conn: quinn::Connection, stream: Box<dyn MediaStream>, mut words: mpsc::Receiver<(u8, u32, bool, &'static str)>, print: bool, send: bool, cut: crate::desk::Cut) {
    use crate::carry::{self, back};
    let (mut r, mut w) = tokio::io::split(stream);
    // The shell's messages, read whole by a task of their own: a read raced
    // against the app's words and dropped half-way would lose what it had read
    let (ftx, mut frames) = mpsc::channel::<(u8, Vec<u8>)>(2);
    let reader = tokio::spawn(async move {
        while let Ok(Some(f)) = wire::read(&mut r, back::PIECE + 8).await {
            if ftx.send(f).await.is_err() {
                break;
            }
        }
    });
    let mut going: Option<Going> = None;
    let mut last = 0u32;
    // Sent whole and not answered yet: (number, what), oldest first
    let mut waiting: Waiting<quinn::SendStream> = Waiting::default();
    // Sent whole, then stopped as their part was turned off ("off" said):
    // the app may have had all of it already (see word_after)
    let mut cancelled: Waiting<()> = Waiting::default();
    // (the rules' name of what's going: print or send)
    let part = |what: u8| if what == kind::PRINT { crate::desk::PRINT } else { crate::desk::SEND };
    loop {
        let going_part = going.as_ref().map(|g| part(g.what));
        tokio::select! {
            // The rules turned its part off while it waits for its next piece:
            // it stops at once, and the shell hears "off"
            _ = cut.until_off(going_part.unwrap_or("")), if going_part.is_some() => {
                if let Some(mut g) = going.take() {
                    let _ = g.s.reset(1u32.into());
                    told(&mut w, g.n, false, "off").await;
                }
            }
            // …or while one sent whole waits for the app's word: what the app
            // doesn't have yet of it is stopped, and the shell hears "off" (one
            // that's all there already waits on for its word; the review's L5)
            _ = cut.until_off(crate::desk::PRINT), if waiting.kept(kind::PRINT) => {
                for (n, mut s) in waiting.off(kind::PRINT) {
                    if s.reset(1u32.into()).is_ok() { told(&mut w, n, false, "off").await; cancelled.add(n, kind::PRINT, None); } else { waiting.add(n, kind::PRINT, None); }
                }
            }
            _ = cut.until_off(crate::desk::SEND), if waiting.kept(kind::SEND) => {
                for (n, mut s) in waiting.off(kind::SEND) {
                    if s.reset(1u32.into()).is_ok() { told(&mut w, n, false, "off").await; cancelled.add(n, kind::SEND, None); } else { waiting.add(n, kind::SEND, None); }
                }
            }
            m = frames.recv() => {
                let Some((k, b)) = m else { break };
                if b.len() < 4 {
                    continue;
                }
                let n = wire::u32_at(&b, 0);
                let body = &b[4..];
                match k {
                    back::START => {
                        if let Some(g) = going.take() {
                            // (a new one before the last one's end: that one's off)
                            let mut s = g.s;
                            let _ = s.reset(1u32.into());
                            told(&mut w, g.n, false, "error").await;
                        }
                        if n <= last || body.len() > back::MOST_START {
                            told(&mut w, n, false, "error").await;
                            continue;
                        }
                        last = n;
                        let v: serde_json::Value = serde_json::from_slice(body).unwrap_or_default();
                        let head = match v["what"].as_str() {
                            Some("print") if print && !cut.off(crate::desk::PRINT) => {
                                let copies = v["copies"].as_u64().unwrap_or(1).min(u32::MAX as u64) as u32;
                                let h = carry::PrintHead::new(n, v["title"].as_str().unwrap_or(""), copies);
                                Some((kind::PRINT, serde_json::to_vec(&h).unwrap_or_default(), 0))
                            }
                            Some("send") if send && !cut.off(crate::desk::SEND) => {
                                let h = carry::FileHead { n, name: carry::plain_name(v["name"].as_str().unwrap_or("")), size: v["size"].as_u64().unwrap_or(u64::MAX) };
                                let b = serde_json::to_vec(&h).unwrap_or_default();
                                carry::FileHead::check(&b).map(|h| (kind::SEND, b, h.size))
                            }
                            Some("print") | Some("send") => {
                                told(&mut w, n, false, "off").await;
                                continue;
                            }
                            _ => None,
                        };
                        let Some((what, head, size)) = head else {
                            told(&mut w, n, false, if v["size"].as_u64().is_some_and(|s| s > carry::MOST_FILE) { "big" } else { "error" }).await;
                            continue;
                        };
                        let opened = async {
                            let mut s = conn.open_uni().await.ok()?;
                            let _ = s.set_priority(-2);
                            wire::write(&mut s, what, &head).await.ok()?;
                            Some(s)
                        };
                        match tokio::time::timeout(Duration::from_secs(30), opened).await {
                            Ok(Some(s)) => going = Some(Going { n, what, s, sent: 0, size, start: Vec::new(), tail: Vec::new(), pace: crate::app::Pace::new(Instant::now()) }),
                            _ => told(&mut w, n, false, "error").await,
                        }
                    }
                    back::DATA if going.as_ref().is_some_and(|g| g.n == n) => {
                        let Some(g) = going.as_mut() else { continue };
                        // (each piece: its part may have been turned off since the last)
                        let this = part(g.what);
                        if cut.off(this) {
                            if let Some(mut g) = going.take() { let _ = g.s.reset(1u32.into()); }
                            told(&mut w, n, false, "off").await;
                            continue;
                        }
                        let over = match g.what {
                            kind::PRINT => g.sent + body.len() as u64 > carry::MOST_PRINT,
                            _ => g.sent + body.len() as u64 > g.size,
                        };
                        if over || body.is_empty() {
                            let mut s = going.take().map(|g| g.s);
                            if let Some(s) = s.as_mut() { let _ = s.reset(1u32.into()); }
                            told(&mut w, n, false, if over { "big" } else { "error" }).await;
                            continue;
                        }
                        if g.what == kind::PRINT {
                            if g.start.len() < 8 {
                                g.start.extend_from_slice(&body[..body.len().min(8 - g.start.len())]);
                            }
                            g.tail.extend_from_slice(body);
                            let cut = g.tail.len().saturating_sub(1024);
                            g.tail.drain(..cut);
                        }
                        // (the app may stop it: no room, or it's not one it takes; its word
                        // comes as *_GOT. The rules may turn it off meanwhile: at once.
                        // A file sent waits up to SEND_WAIT for room: the app reads none
                        // of it until the person accepts it; pages are read as they come)
                        let stall = if g.what == kind::SEND { carry::back::send_wait() } else { carry::back::print_stall() };
                        let wrote = tokio::select! {
                            r = async {
                                tokio::time::sleep(g.pace.wait(body.len(), conn.rtt(), Instant::now())).await;
                                tokio::time::timeout(stall, g.s.write_all(body)).await
                            } => Some(r),
                            _ = cut.until_off(this) => None,
                        };
                        let Some(wrote) = wrote else {
                            if let Some(mut g) = going.take() { let _ = g.s.reset(1u32.into()); }
                            told(&mut w, n, false, "off").await;
                            continue;
                        };
                        if !matches!(wrote, Ok(Ok(()))) {
                            let what = g.what;
                            let mut s = going.take().map(|g| g.s);
                            if let Some(s) = s.as_mut() { let _ = s.reset(1u32.into()); }
                            if wrote.is_err() {
                                // (so long without room for a piece: it isn't read)
                                told(&mut w, n, false, "error").await;
                            } else {
                                // (the app stopped it: its word may still come; if it doesn't, the shell gives up on it)
                                waiting.add(n, what, None);
                            }
                            continue;
                        }
                        g.sent += body.len() as u64;
                    }
                    back::END if going.as_ref().is_some_and(|g| g.n == n) => {
                        let Some(mut g) = going.take() else { continue };
                        // (its part turned off since its last piece: not finished, stopped)
                        if cut.off(part(g.what)) {
                            let _ = g.s.reset(1u32.into());
                            told(&mut w, n, false, "off").await;
                            continue;
                        }
                        let whole = match g.what {
                            kind::PRINT => carry::whole_pdf(&g.start, &g.tail),
                            _ => g.sent == g.size,
                        };
                        if !whole {
                            let _ = g.s.reset(1u32.into());
                            told(&mut w, n, false, "short").await;
                            continue;
                        }
                        if g.s.finish().is_err() {
                            told(&mut w, n, false, "error").await;
                            continue;
                        }
                        // (kept until the app's word on it: see Waiting)
                        waiting.add(n, g.what, Some(g.s));
                    }
                    back::DROP if going.as_ref().is_some_and(|g| g.n == n) => {
                        if let Some(mut g) = going.take() {
                            let _ = g.s.reset(1u32.into());
                        }
                    }
                    _ => {}
                }
            }
            a = words.recv() => {
                let Some((k, n, ok, why)) = a else { break };
                // (only a word on one that went, and only once)
                let what = if k == kind::PRINT_GOT { kind::PRINT } else { kind::SEND };
                if let Some(ok) = word_after(&mut waiting, &mut cancelled, n, what, ok) {
                    told(&mut w, n, ok, why).await;
                } else if going.as_ref().is_some_and(|g| g.n == n && g.what == what) && !ok {
                    // (refused while it's going: no room, too big)
                    if let Some(mut g) = going.take() {
                        let _ = g.s.reset(1u32.into());
                    }
                    told(&mut w, n, false, why).await;
                }
            }
        }
    }
    reader.abort();
    if let Some(mut g) = going.take() {
        let _ = g.s.reset(1u32.into());
    }
}

/// Sent whole (or stopped by the app): its word should come. A few at most
/// Those sent whole (or stopped by the app) whose word should come, oldest
/// first, 32 at most: (number, kind::PRINT or SEND, the stream of one sent
/// whole, kept until its word so the rules turning its part off meanwhile can
/// still stop what hasn't reached the app: the review's L5)
struct Waiting<S>(std::collections::VecDeque<(u32, u8, Option<S>)>);

impl<S> Default for Waiting<S> {
    fn default() -> Self {
        Waiting(Default::default())
    }
}

impl<S> Waiting<S> {
    fn add(&mut self, n: u32, what: u8, s: Option<S>) {
        if self.0.len() >= 32 {
            self.0.pop_front();
        }
        self.0.push_back((n, what, s));
    }

    /// Its word came: gone from here (its stream with it). False: not one waiting
    fn take(&mut self, n: u32, what: u8) -> bool {
        match self.0.iter().position(|x| x.0 == n && x.1 == what) {
            Some(i) => {
                self.0.remove(i);
                true
            }
            None => false,
        }
    }

    /// Any of that kind with its stream kept
    fn kept(&self, what: u8) -> bool {
        self.0.iter().any(|x| x.1 == what && x.2.is_some())
    }

    /// That kind's turned off: those with their stream, taken out (the others wait on)
    fn off(&mut self, what: u8) -> Vec<(u32, S)> {
        let mut out = Vec::new();
        let mut i = 0;
        while i < self.0.len() {
            if self.0[i].1 == what && self.0[i].2.is_some() {
                let (n, _, s) = self.0.remove(i).unwrap();
                out.push((n, s.unwrap()));
            } else {
                i += 1;
            }
        }
        out
    }
}

/// The app's word on n (what): what the shell hears of it, if anything. One
/// waited for, as it is; one stopped as its part was turned off ("off" said)
/// only if the app says it had it whole after all (the stop came within a
/// round trip of its last bytes: an app that takes them at once had already
/// kept it), which the shell logs as what happened (the review's low 3)
fn word_after<S>(waiting: &mut Waiting<S>, cancelled: &mut Waiting<()>, n: u32, what: u8, ok: bool) -> Option<bool> {
    if waiting.take(n, what) {
        Some(ok)
    } else if cancelled.take(n, what) {
        ok.then_some(true)
    } else {
        None
    }
}

async fn told<W: AsyncWrite + Unpin>(w: &mut W, n: u32, ok: bool, why: &str) {
    use crate::carry::back;
    let mut b = n.to_be_bytes().to_vec();
    b.push(ok as u8);
    if !ok {
        b.extend_from_slice(why.as_bytes());
    }
    let _ = wire::write(w, back::GOT, &b).await;
}

/// Copies made on the Zirah to the app, each on a stream of its own below the
/// frames: one at a time, and of those made meanwhile only the last (an app
/// that doesn't read them never has more than two here). With the clipboard
/// or pictures turned off by the rules, the one going stops at once and the
/// one waiting goes
#[derive(Clone)]
struct Outbox(Arc<std::sync::Mutex<(bool, Option<Vec<u8>>)>>, crate::desk::Cut);

impl Outbox {
    fn new(cut: crate::desk::Cut) -> Self {
        Outbox(Arc::default(), cut)
    }

    fn put(&self, conn: &quinn::Connection, body: Vec<u8>) {
        // (copies from the Zirah: none once copying from it is off)
        if self.1.off(crate::desk::COPY_FROM) {
            return;
        }
        {
            let mut g = self.0.lock().unwrap();
            if g.0 {
                g.1 = Some(body);
                return;
            }
            g.0 = true;
        }
        let (me, conn) = (self.clone(), conn.clone());
        tokio::spawn(async move {
            let mut body = body;
            loop {
                if let Ok(mut s) = conn.open_uni().await {
                    let _ = s.set_priority(-1);
                    // (16 MB on a slow line: minutes; one that isn't read: given up)
                    let sent = tokio::select! {
                        r = tokio::time::timeout(Duration::from_secs(300), wire::write(&mut s, kind::CLIP, &body)) => matches!(r, Ok(Ok(()))),
                        _ = me.1.until_off(crate::desk::COPY_FROM) => false,
                    };
                    if sent {
                        let _ = s.finish();
                    } else {
                        let _ = s.reset(0u32.into());
                    }
                }
                let mut g = me.0.lock().unwrap();
                match g.1.take() {
                    Some(next) if !me.1.off(crate::desk::COPY_FROM) => body = next,
                    _ => {
                        g.0 = false;
                        break;
                    }
                }
            }
        });
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn what_a_knock_says_of_an_app() {
        let (app, other) = ([1u8; 32], [2u8; 32]);
        // Straight here: once it holds its own, nothing else of its (no going back)
        assert_eq!(knocked(Some(Which::Own(app)), &app, true, false), Knocked::Fits);
        assert_eq!(knocked(Some(Which::Public), &app, true, false), Knocked::SentAway);
        assert_eq!(knocked(Some(Which::Pairing), &app, true, false), Knocked::SentAway);
        assert_eq!(knocked(Some(Which::Own(other)), &app, true, false), Knocked::SentAway);
        assert_eq!(knocked(Some(Which::Own(other)), &app, false, false), Knocked::SentAway, "another's, never");
        // Not yet: the old way fits, and its own says it holds it
        assert_eq!(knocked(Some(Which::Public), &app, false, false), Knocked::Fits);
        assert_eq!(knocked(Some(Which::Own(app)), &app, false, false), Knocked::HoldsIt);
        // Not known (the oldest gone, review M1): never sent away for that
        assert_eq!(knocked(None, &app, true, false), Knocked::Fits);
        assert_eq!(knocked(None, &app, false, false), Knocked::Fits);
        // Through a relay, which may tag again (review L3): it says nothing,
        // neither against the app nor that it holds its own
        assert_eq!(knocked(Some(Which::Public), &app, true, true), Knocked::Fits);
        assert_eq!(knocked(Some(Which::Own(other)), &app, true, true), Knocked::Fits);
        assert_eq!(knocked(Some(Which::Own(app)), &app, false, true), Knocked::Fits);
    }

    #[test]
    fn sent_whole_kept_until_its_word() {
        let mut w: Waiting<&str> = Waiting::default();
        w.add(1, kind::PRINT, Some("pages 1"));
        w.add(2, kind::SEND, Some("file 2"));
        w.add(3, kind::PRINT, None);
        assert!(w.kept(kind::PRINT) && w.kept(kind::SEND));
        // Printing off: its streams come out to be stopped; the file and the
        // one the app stopped itself (no stream) wait on for their words
        assert_eq!(w.off(kind::PRINT), [(1, "pages 1")]);
        assert!(!w.kept(kind::PRINT) && w.kept(kind::SEND));
        assert!(!w.take(1, kind::PRINT), "stopped: its word is no longer waited for");
        assert!(w.take(3, kind::PRINT) && w.take(2, kind::SEND));
        assert!(!w.take(2, kind::SEND), "once");
        // (32 at most: the oldest goes)
        for n in 10..50 {
            w.add(n, kind::SEND, None);
        }
        assert!(!w.take(10, kind::SEND) && w.take(49, kind::SEND));
    }

    #[test]
    fn a_word_after_off_passed_on_if_it_came_whole() {
        let (mut w, mut cancelled): (Waiting<&str>, Waiting<()>) = Default::default();
        w.add(1, kind::SEND, Some("file 1"));
        w.add(2, kind::SEND, Some("file 2"));
        w.add(3, kind::PRINT, Some("pages 3"));
        // Files off: 1 and 2 stopped, "off" said
        for (n, _) in w.off(kind::SEND) {
            cancelled.add(n, kind::SEND, None);
        }
        // The app had 1 whole already: its word goes on; 2 didn't come whole: nothing more
        assert_eq!(word_after(&mut w, &mut cancelled, 2, kind::PRINT, true), None, "its own kind only");
        assert_eq!(word_after(&mut w, &mut cancelled, 1, kind::SEND, true), Some(true));
        assert_eq!(word_after(&mut w, &mut cancelled, 2, kind::SEND, false), None);
        assert_eq!(word_after(&mut w, &mut cancelled, 2, kind::SEND, true), None, "once: its word came");
        assert_eq!(word_after(&mut w, &mut cancelled, 1, kind::SEND, true), None, "once");
        // (one waited for: as it is, either way; one never sent: nothing)
        assert_eq!(word_after(&mut w, &mut cancelled, 3, kind::PRINT, false), Some(false));
        assert_eq!(word_after(&mut w, &mut cancelled, 9, kind::PRINT, true), None);
    }

    #[test]
    fn every_frame_gets_its_credit_back() {
        let t0 = Instant::now();
        let mut owed = Owed::default();
        assert_eq!(owed.due(), None);
        // One frame, its credit at its turn
        owed.frame(t0 + Duration::from_millis(40));
        assert_eq!(owed.due(), Some(t0 + Duration::from_millis(40)));
        assert_eq!(owed.take(), 1);
        assert_eq!(owed.due(), None);
        // Two before the turn (a whole picture, then the one being made): two back, at the latest's turn
        owed.frame(t0 + Duration::from_millis(60));
        owed.frame(t0 + Duration::from_millis(90));
        assert_eq!(owed.due(), Some(t0 + Duration::from_millis(90)));
        assert_eq!(owed.take(), 2);
        assert_eq!(owed.take(), 0);
    }

    #[test]
    fn put_off_keeps_what_is_owed() {
        let t0 = Instant::now();
        let mut owed = Owed::default();
        owed.frame(t0);
        // QUIC's queue backing up: later, still owed, and a frame meanwhile adds to it
        owed.later(t0 + Duration::from_millis(5));
        owed.frame(t0 + Duration::from_millis(7));
        owed.later(t0 + Duration::from_millis(12));
        assert_eq!(owed.due(), Some(t0 + Duration::from_millis(12)));
        assert_eq!(owed.take(), 2);
    }

    #[test]
    fn many_frames_never_wrap() {
        let mut owed = Owed::default();
        let t0 = Instant::now();
        for _ in 0..70_000 {
            owed.frame(t0);
        }
        assert_eq!(owed.take(), u16::MAX);
    }
}
