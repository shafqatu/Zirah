//! The seal: TLS 1.3 inside QUIC, with only what's in CONTRACT.md's
//! "The seal": X25519MLKEM768 and nothing else for the key exchange (no
//! X25519 alone, no other group, no fallback), Ed25519 raw public keys at
//! both ends checked against the keys saved at pairing (no certificate
//! authorities), no 0-RTT, no resumption, AES-256-GCM or ChaCha20-Poly1305
//! for everything sealed (AES-128-GCM only for QUIC's own first packets,
//! whose keys come from the connection's public id anyway: RFC 9001 §5.2).
use crate::keys::{ed25519_of_spki, spki_of, Identity};
use crate::ossl::{hybrid_answer, HybridOffer};
use rustls::client::danger::{HandshakeSignatureValid, ServerCertVerified, ServerCertVerifier};
use rustls::crypto::{ActiveKeyExchange, CompletedKeyExchange, CryptoProvider, SharedSecret, SupportedKxGroup};
use rustls::pki_types::{CertificateDer, PrivateKeyDer, PrivatePkcs8KeyDer, ServerName, UnixTime};
use rustls::server::danger::{ClientCertVerified, ClientCertVerifier};
use rustls::sign::CertifiedKey;
use rustls::{CertificateError, DigitallySignedStruct, DistinguishedName, Error, NamedGroup, PeerMisbehaved, SignatureScheme};
use std::collections::HashSet;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, RwLock};
use std::time::Duration;

pub const ALPN: &[u8] = b"zirah-remote/1";
/// A Zirah's link to a relay (relay.rs): the same seal, another protocol, so
/// neither is ever taken for the other
pub const ALPN_LINK: &[u8] = b"zirah-relay/1";
pub const LINK_EXPORTER_LABEL: &[u8] = b"EXPORTER-zirah-relay-link-1";
/// The name a Zirah asks its relay for (TLS's form only, as SERVER_NAME)
pub const LINK_SERVER_NAME: &str = "zirah-relay";
/// The name the app asks for (there are no names in raw keys; it's only TLS's form)
pub const SERVER_NAME: &str = "zirah-remote";
pub const EXPORTER_LABEL: &[u8] = b"EXPORTER-zirah-remote-1";

// ---- The key exchange: OpenSSL's X25519MLKEM768 ------------------------------------

#[derive(Debug)]
pub struct HybridGroup;
pub static X25519MLKEM768: HybridGroup = HybridGroup;

struct Offer(HybridOffer);

impl SupportedKxGroup for HybridGroup {
    fn start(&self) -> Result<Box<dyn ActiveKeyExchange>, Error> {
        let offer = HybridOffer::new().map_err(|e| Error::General(e.to_string()))?;
        Ok(Box::new(Offer(offer)))
    }

    fn start_and_complete(&self, peer_pub_key: &[u8]) -> Result<CompletedKeyExchange, Error> {
        let (answer, secret) = hybrid_answer(peer_pub_key).map_err(|_| Error::PeerMisbehaved(PeerMisbehaved::InvalidKeyShare))?;
        Ok(CompletedKeyExchange { group: self.name(), pub_key: answer, secret: SharedSecret::from(secret) })
    }

    fn name(&self) -> NamedGroup {
        NamedGroup::X25519MLKEM768
    }
}

impl ActiveKeyExchange for Offer {
    fn complete(self: Box<Self>, peer_pub_key: &[u8]) -> Result<SharedSecret, Error> {
        let secret = self.0.finish(peer_pub_key).map_err(|_| Error::PeerMisbehaved(PeerMisbehaved::InvalidKeyShare))?;
        Ok(SharedSecret::from(secret))
    }

    fn pub_key(&self) -> &[u8] {
        self.0.share()
    }

    fn group(&self) -> NamedGroup {
        NamedGroup::X25519MLKEM768
    }
}

/// QUIC's first packets' suite (not one the seal can settle on)
fn initial() -> rustls::quic::Suite {
    rustls::crypto::ring::cipher_suite::TLS13_AES_128_GCM_SHA256.tls13().and_then(|s| s.quic_suite()).expect("ring has AES-128-GCM for QUIC")
}

// ---- AES-128: in the list, never usable --------------------------------------------
//
// QUIC's first packets are AES-128-GCM by its rules (RFC 9001 §5.2: keys
// anyone can work out from the packet, so they protect nothing secret), and
// newer rustls won't make a QUIC connection unless TLS13_AES_128_GCM_SHA256
// is in the suite list. The seal must never settle on it. So the list ends
// with an AES-128 whose keys can't carry anything: if a peer offers only
// AES-128 and gets it, what's sent is zeros and nothing it sends opens, and
// the connection dies in its handshake. (quinn makes the first packets'
// keys from initial(), the real one.) Both ends put AES-256-GCM first and
// the Zirah picks by its own order, so it's AES-256-GCM between Zirah's own.

struct NoKeys;

impl rustls::quic::PacketKey for NoKeys {
    fn encrypt_in_place(&self, _: u64, _: &[u8], payload: &mut [u8]) -> Result<rustls::quic::Tag, Error> {
        payload.fill(0);
        Ok(rustls::quic::Tag::from(&[0u8; 16][..]))
    }
    fn decrypt_in_place<'a>(&self, _: u64, _: &[u8], _: &'a mut [u8]) -> Result<&'a [u8], Error> {
        Err(Error::DecryptError)
    }
    fn tag_len(&self) -> usize {
        16
    }
    fn confidentiality_limit(&self) -> u64 {
        0
    }
    fn integrity_limit(&self) -> u64 {
        0
    }
}

struct Unusable128;

impl rustls::quic::Algorithm for Unusable128 {
    fn packet_key(&self, _: rustls::crypto::cipher::AeadKey, _: rustls::crypto::cipher::Iv) -> Box<dyn rustls::quic::PacketKey> {
        Box::new(NoKeys)
    }
    fn header_protection_key(&self, key: rustls::crypto::cipher::AeadKey) -> Box<dyn rustls::quic::HeaderProtectionKey> {
        real128().quic.expect("ring has AES-128-GCM for QUIC").header_protection_key(key)
    }
    fn aead_key_len(&self) -> usize {
        16
    }
}

fn real128() -> &'static rustls::Tls13CipherSuite {
    rustls::crypto::ring::cipher_suite::TLS13_AES_128_GCM_SHA256.tls13().expect("ring has AES-128-GCM")
}

static UNUSABLE_128: std::sync::LazyLock<rustls::Tls13CipherSuite> = std::sync::LazyLock::new(|| rustls::Tls13CipherSuite {
    common: rustls::CipherSuiteCommon {
        suite: real128().common.suite,
        hash_provider: real128().common.hash_provider,
        confidentiality_limit: real128().common.confidentiality_limit,
    },
    hkdf_provider: real128().hkdf_provider,
    aead_alg: real128().aead_alg,
    quic: Some(&Unusable128),
});

// (newer rustls marks ring's provider old for having no hybrid group: this one adds its own)
#[allow(deprecated)]
pub fn provider() -> Arc<CryptoProvider> {
    use rustls::crypto::ring::cipher_suite as cs;
    Arc::new(CryptoProvider {
        cipher_suites: vec![cs::TLS13_AES_256_GCM_SHA384, cs::TLS13_CHACHA20_POLY1305_SHA256, rustls::SupportedCipherSuite::Tls13(&UNUSABLE_128)],
        kx_groups: vec![&X25519MLKEM768],
        ..rustls::crypto::ring::default_provider()
    })
}

// ---- Ed25519, raw keys -----------------------------------------------------------

fn check_ed25519(message: &[u8], cert: &CertificateDer<'_>, dss: &DigitallySignedStruct) -> Result<HandshakeSignatureValid, Error> {
    if dss.scheme != SignatureScheme::ED25519 {
        return Err(Error::InvalidCertificate(CertificateError::BadSignature));
    }
    let key = ed25519_of_spki(cert.as_ref()).ok_or(Error::InvalidCertificate(CertificateError::BadEncoding))?;
    ring::signature::UnparsedPublicKey::new(&ring::signature::ED25519, &key)
        .verify(message, dss.signature())
        .map_err(|_| Error::InvalidCertificate(CertificateError::BadSignature))?;
    Ok(HandshakeSignatureValid::assertion())
}

fn certified(identity: &Identity, provider: &CryptoProvider) -> Result<Arc<CertifiedKey>, Error> {
    let der = PrivateKeyDer::Pkcs8(PrivatePkcs8KeyDer::from(identity.pkcs8().to_vec()));
    let signing = provider.key_provider.load_private_key(der)?;
    Ok(Arc::new(CertifiedKey::new(vec![CertificateDer::from(spki_of(&identity.ed25519))], signing)))
}

/// The app's check of the Zirah: its Ed25519 key is the one saved at pairing
/// (None only while pairing: then any key, which SPAKE2 binds afterwards)
#[derive(Debug)]
pub struct PinnedZirah {
    expect: Option<[u8; 32]>,
    /// The key the other end showed (before anything proved it has it)
    pub seen: Mutex<Option<[u8; 32]>>,
    /// The other end signed the handshake with the key expected (TLS 1.3's
    /// CertificateVerify): what it says from then on is its own, never
    /// someone's in between
    proved: AtomicBool,
}

impl PinnedZirah {
    pub fn new(expect: Option<[u8; 32]>) -> Arc<Self> {
        Arc::new(Self { expect, seen: Mutex::new(None), proved: AtomicBool::new(false) })
    }

    pub fn proved(&self) -> bool {
        self.proved.load(Ordering::SeqCst)
    }
}

impl ServerCertVerifier for PinnedZirah {
    fn verify_server_cert(
        &self,
        end_entity: &CertificateDer<'_>,
        intermediates: &[CertificateDer<'_>],
        _server_name: &ServerName<'_>,
        _ocsp: &[u8],
        _now: UnixTime,
    ) -> Result<ServerCertVerified, Error> {
        if !intermediates.is_empty() {
            return Err(Error::InvalidCertificate(CertificateError::BadEncoding));
        }
        let key = ed25519_of_spki(end_entity.as_ref()).ok_or(Error::InvalidCertificate(CertificateError::BadEncoding))?;
        *self.seen.lock().unwrap() = Some(key);
        if let Some(want) = self.expect {
            if !crate::keys::same(&want, &key) {
                return Err(Error::InvalidCertificate(CertificateError::ApplicationVerificationFailure));
            }
        }
        Ok(ServerCertVerified::assertion())
    }

    fn verify_tls12_signature(&self, _m: &[u8], _c: &CertificateDer<'_>, _d: &DigitallySignedStruct) -> Result<HandshakeSignatureValid, Error> {
        Err(Error::InvalidCertificate(CertificateError::BadSignature))
    }

    fn verify_tls13_signature(&self, message: &[u8], cert: &CertificateDer<'_>, dss: &DigitallySignedStruct) -> Result<HandshakeSignatureValid, Error> {
        let valid = check_ed25519(message, cert, dss)?;
        // (the key verify_server_cert took: the one expected, or any while pairing)
        let key = ed25519_of_spki(cert.as_ref());
        if key.is_some() && *self.seen.lock().unwrap() == key && self.expect.is_none_or(|want| Some(want) == key) {
            self.proved.store(true, Ordering::SeqCst);
        }
        Ok(valid)
    }

    fn supported_verify_schemes(&self) -> Vec<SignatureScheme> {
        vec![SignatureScheme::ED25519]
    }

    fn requires_raw_public_keys(&self) -> bool {
        true
    }
}

/// The Zirah's check of the app: a key paired here, or any key while the
/// pairing window is open (the pairing itself then decides). `hashed`: the
/// keys are known by their SHA-256 (a relay's list of Zirahs: its file
/// never holds a key)
#[derive(Debug, Default)]
pub struct PairedApps {
    pub known: RwLock<HashSet<[u8; 32]>>,
    pub pairing: RwLock<bool>,
    pub hashed: bool,
}

impl ClientCertVerifier for PairedApps {
    fn root_hint_subjects(&self) -> &[DistinguishedName] {
        &[]
    }

    fn verify_client_cert(&self, end_entity: &CertificateDer<'_>, intermediates: &[CertificateDer<'_>], _now: UnixTime) -> Result<ClientCertVerified, Error> {
        if !intermediates.is_empty() {
            return Err(Error::InvalidCertificate(CertificateError::BadEncoding));
        }
        let mut key = ed25519_of_spki(end_entity.as_ref()).ok_or(Error::InvalidCertificate(CertificateError::BadEncoding))?;
        if self.hashed {
            let d = ring::digest::digest(&ring::digest::SHA256, &key);
            key.copy_from_slice(d.as_ref());
        }
        if self.known.read().unwrap().contains(&key) || *self.pairing.read().unwrap() {
            Ok(ClientCertVerified::assertion())
        } else {
            Err(Error::InvalidCertificate(CertificateError::ApplicationVerificationFailure))
        }
    }

    fn verify_tls12_signature(&self, _m: &[u8], _c: &CertificateDer<'_>, _d: &DigitallySignedStruct) -> Result<HandshakeSignatureValid, Error> {
        Err(Error::InvalidCertificate(CertificateError::BadSignature))
    }

    fn verify_tls13_signature(&self, message: &[u8], cert: &CertificateDer<'_>, dss: &DigitallySignedStruct) -> Result<HandshakeSignatureValid, Error> {
        check_ed25519(message, cert, dss)
    }

    fn supported_verify_schemes(&self) -> Vec<SignatureScheme> {
        vec![SignatureScheme::ED25519]
    }

    fn requires_raw_public_keys(&self) -> bool {
        true
    }
}

// ---- QUIC ------------------------------------------------------------------------

fn transport() -> quinn::TransportConfig {
    let mut t = quinn::TransportConfig::default();
    t.max_idle_timeout(Some(quinn::IdleTimeout::try_from(Duration::from_secs(20)).unwrap()));
    t.keep_alive_interval(Some(Duration::from_secs(4)));
    t.datagram_receive_buffer_size(Some(8 << 20));
    t.datagram_send_buffer_size(4 << 20);
    t.initial_mtu(1200);
    t.max_concurrent_bidi_streams(4u32.into());
    t.max_concurrent_uni_streams(256u32.into());
    // What either end keeps of the other's streams before it reads them, all
    // streams together: the tiles, and for work the copies and files the app
    // sends (quinn's default has no such bound, and 256 streams of 1.25 MB each)
    t.receive_window((32u32 << 20).into());
    t
}

pub fn server_config(identity: &Identity, apps: Arc<PairedApps>) -> Result<quinn::ServerConfig, String> {
    let mut sc = server_with(identity, apps, ALPN)?;
    let mut t = transport();
    // (quinn's own congestion control, which also notes the trips: trips.rs)
    t.congestion_controller_factory(crate::trips::factory());
    sc.transport_config(Arc::new(t));
    // (every client address is checked by the knock first; no retry round trip on top)
    Ok(sc)
}

/// The link's QUIC: kept up every 15 s (a NAT forgets a quiet line in 30 s
/// or so), nothing but its control stream in it, so its packets stay small
/// (no MTU probes: 1200 bytes and the knock's tag fit IPv6's least MTU)
fn link_transport() -> quinn::TransportConfig {
    let mut t = quinn::TransportConfig::default();
    t.max_idle_timeout(Some(quinn::IdleTimeout::try_from(Duration::from_secs(45)).unwrap()));
    t.keep_alive_interval(Some(Duration::from_secs(15)));
    t.initial_mtu(1200);
    t.mtu_discovery_config(None);
    t.max_concurrent_bidi_streams(1u32.into());
    t.max_concurrent_uni_streams(0u32.into());
    t.datagram_receive_buffer_size(None);
    t
}

/// Both ends of a link: QUIC version 1 only, and the fixed bit never
/// greased (RFC 9287: neither side offers it), so every link packet's first
/// byte is 0x40 or more and never a relay's own 0x01 or 0x02
pub fn link_endpoint_config() -> quinn::EndpointConfig {
    let mut c = quinn::EndpointConfig::default();
    c.supported_versions(vec![1]);
    c.grease_quic_bit(false);
    c
}

/// The relay's side of a link: Zirahs whose keys are on its list (`zirahs`;
/// `pairing` stays false)
pub fn link_server_config(identity: &Identity, zirahs: Arc<PairedApps>) -> Result<quinn::ServerConfig, String> {
    let mut sc = server_with(identity, zirahs, ALPN_LINK)?;
    sc.transport_config(Arc::new(link_transport()));
    Ok(sc)
}

/// A Zirah's side of its link: the relay's key, given in full
pub fn link_client_config(identity: &Identity, relay: Arc<PinnedZirah>) -> Result<quinn::ClientConfig, String> {
    let mut cc = client_with(identity, relay, ALPN_LINK)?;
    cc.transport_config(Arc::new(link_transport()));
    Ok(cc)
}

/// A link's handshake was the link's protocol
pub fn link_settled(conn: &quinn::Connection) -> bool {
    conn.handshake_data()
        .and_then(|d| d.downcast::<quinn::crypto::rustls::HandshakeData>().ok())
        .is_some_and(|d| d.protocol.as_deref() == Some(ALPN_LINK))
}

/// The key a link's packets are signed with (relay.rs), from its handshake
pub fn link_exporter(conn: &quinn::Connection) -> Result<[u8; 32], String> {
    let mut out = [0u8; 32];
    conn.export_keying_material(&mut out, LINK_EXPORTER_LABEL, b"").map_err(|_| "no exporter".to_string())?;
    Ok(out)
}

fn server_with(identity: &Identity, verifier: Arc<PairedApps>, alpn: &[u8]) -> Result<quinn::ServerConfig, String> {
    let provider = provider();
    let ck = certified(identity, &provider).map_err(|e| e.to_string())?;
    let mut tls = rustls::ServerConfig::builder_with_provider(provider)
        .with_protocol_versions(&[&rustls::version::TLS13])
        .map_err(|e| e.to_string())?
        .with_client_cert_verifier(verifier)
        .with_cert_resolver(Arc::new(rustls::server::AlwaysResolvesServerRawPublicKeys::new(ck)));
    tls.alpn_protocols = vec![alpn.to_vec()];
    tls.session_storage = Arc::new(rustls::server::NoServerSessionStorage {});
    tls.send_tls13_tickets = 0;
    tls.max_early_data_size = 0;
    tls.ignore_client_order = true;
    let quic = quinn::crypto::rustls::QuicServerConfig::with_initial(Arc::new(tls), initial()).map_err(|e| e.to_string())?;
    Ok(quinn::ServerConfig::with_crypto(Arc::new(quic)))
}

pub fn client_config(identity: &Identity, zirah: Arc<PinnedZirah>) -> Result<quinn::ClientConfig, String> {
    let mut cc = client_with(identity, zirah, ALPN)?;
    cc.transport_config(Arc::new(transport()));
    Ok(cc)
}

fn client_with(identity: &Identity, zirah: Arc<PinnedZirah>, alpn: &[u8]) -> Result<quinn::ClientConfig, String> {
    let provider = provider();
    let ck = certified(identity, &provider).map_err(|e| e.to_string())?;
    let mut tls = rustls::ClientConfig::builder_with_provider(provider)
        .with_protocol_versions(&[&rustls::version::TLS13])
        .map_err(|e| e.to_string())?
        .dangerous()
        .with_custom_certificate_verifier(zirah)
        .with_client_cert_resolver(Arc::new(rustls::client::AlwaysResolvesClientRawPublicKeys::new(ck)));
    tls.alpn_protocols = vec![alpn.to_vec()];
    tls.resumption = rustls::client::Resumption::disabled();
    tls.enable_early_data = false;
    let quic = quinn::crypto::rustls::QuicClientConfig::with_initial(Arc::new(tls), initial()).map_err(|e| e.to_string())?;
    Ok(quinn::ClientConfig::new(Arc::new(quic)))
}

/// What the handshake settled on, for the log and "This connection": the group
/// and the cipher; Err when it isn't what the seal allows
pub fn settled(conn: &quinn::Connection) -> Result<(String, String), String> {
    let data = conn.handshake_data().ok_or("no handshake")?;
    let data = data.downcast::<quinn::crypto::rustls::HandshakeData>().map_err(|_| "not TLS")?;
    if data.protocol.as_deref() != Some(ALPN) {
        return Err("another protocol".into());
    }
    // quinn doesn't say which group or cipher rustls took: the group can only
    // be X25519MLKEM768 (the only one either end has), and the Zirah takes
    // AES-256-GCM, first in its order, from every app of Zirah's (all offer it;
    // ChaCha20-Poly1305 only for one that doesn't; AES-128 can't carry anything)
    Ok(("X25519MLKEM768".into(), "AES-256-GCM".into()))
}

/// The exporter both sides sign and bind pairing to (32 bytes)
pub fn exporter(conn: &quinn::Connection) -> Result<[u8; 32], String> {
    let mut out = [0u8; 32];
    conn.export_keying_material(&mut out, EXPORTER_LABEL, b"").map_err(|_| "no exporter".to_string())?;
    Ok(out)
}

/// The Ed25519 key the other side showed in the handshake
pub fn peer_key(conn: &quinn::Connection) -> Option<[u8; 32]> {
    let id = conn.peer_identity()?;
    let certs = id.downcast::<Vec<CertificateDer<'static>>>().ok()?;
    if certs.len() != 1 {
        return None;
    }
    ed25519_of_spki(certs[0].as_ref())
}
