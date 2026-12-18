//! The network side, a port of cmd/horeyeus-udp: QUIC to one server whose key
//! is pinned by the URL fingerprint, optional HorEYEuS relay, reconnect with backoff.

use crate::wire::{self, Target};
use quinn::crypto::rustls::QuicClientConfig;
use rustls::client::danger::{HandshakeSignatureValid, ServerCertVerified, ServerCertVerifier};
use rustls::crypto::CryptoProvider;
use rustls::pki_types::{CertificateDer, ServerName, UnixTime};
use rustls::{DigitallySignedStruct, SignatureScheme};
use std::net::{IpAddr, Ipv6Addr, SocketAddr};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};
use tokio::net::UdpSocket;
use tokio::sync::mpsc;

pub enum Event {
    Connected { via_relay: bool },
    Disconnected { reason: String, retry_in: Duration },
    Msg(Vec<u8>),
    /// A QUIC datagram (call media).
    Datagram(Vec<u8>),
    Fatal(String),
}

/// Handle the UI keeps: frames sent while disconnected are dropped; the chat
/// client resends what the server has not acknowledged after logging in again.
pub struct Net {
    tx: mpsc::UnboundedSender<Vec<u8>>,
    dgram: DatagramTx,
    _rt: tokio::runtime::Runtime,
}

/// Sends call media; cheap to clone into audio and camera threads.
#[derive(Clone)]
pub struct DatagramTx(Arc<Mutex<Option<quinn::Connection>>>);

impl DatagramTx {
    /// Best effort, like UDP: dropped when disconnected or congested.
    pub fn send(&self, b: Vec<u8>) {
        if let Some(c) = self.0.lock().unwrap().as_ref() {
            let _ = c.send_datagram(bytes::Bytes::from(b));
        }
    }
}

impl Drop for Net {
    /// Leaving tells the server at once, so others see us offline instead of after the idle timeout.
    fn drop(&mut self) {
        let conn = self.dgram.0.lock().map(|mut g| g.take()).unwrap_or(None);
        if let Some(c) = conn {
            let _in_runtime = self._rt.enter();
            c.close(0u32.into(), b"bye");
            self._rt.block_on(tokio::time::sleep(Duration::from_millis(150))); // let the close go out
        }
    }
}

impl Net {
    pub fn send(&self, msg: Vec<u8>) {
        let _ = self.tx.send(msg);
    }
    pub fn datagrams(&self) -> DatagramTx {
        self.dgram.clone()
    }
}

pub fn start(target: Target, relay: Option<String>, events: impl Fn(Event) + Send + Sync + 'static) -> Net {
    let rt = tokio::runtime::Builder::new_multi_thread().worker_threads(2).enable_all().build().expect("tokio runtime");
    let (tx, rx) = mpsc::unbounded_channel();
    let dgram = DatagramTx(Arc::new(Mutex::new(None)));
    rt.spawn(run(target, relay, rx, Arc::new(events), dgram.clone()));
    Net { tx, dgram, _rt: rt }
}

type Emit = Arc<dyn Fn(Event) + Send + Sync>;

async fn run(target: Target, relay: Option<String>, mut rx: mpsc::UnboundedReceiver<Vec<u8>>, emit: Emit, dgram: DatagramTx) {
    const MIN_WAIT: Duration = Duration::from_millis(500);
    const MAX_WAIT: Duration = Duration::from_secs(30);
    let mut wait = MIN_WAIT;
    loop {
        let began = Instant::now();
        let err = match session(&target, relay.as_deref(), &mut rx, &emit, &dgram).await {
            Ok(()) => "closed".to_string(),
            Err(SessionError::Fatal(e)) => return emit(Event::Fatal(e)),
            Err(SessionError::Retry(e)) => e,
        };
        if began.elapsed() > wire::IDLE_TIMEOUT {
            wait = MIN_WAIT;
        }
        emit(Event::Disconnected { reason: one_line(&err), retry_in: wait });
        tokio::time::sleep(wait).await;
        wait = (wait * 2).min(MAX_WAIT);
    }
}

fn one_line(s: &str) -> String {
    s.chars().map(|c| if c.is_control() { ' ' } else { c }).collect()
}

enum SessionError {
    Fatal(String),
    Retry(String),
}

impl<E: std::fmt::Display> From<E> for SessionError {
    fn from(e: E) -> Self {
        SessionError::Retry(e.to_string())
    }
}

async fn resolve(addr: &str) -> Result<SocketAddr, SessionError> {
    tokio::net::lookup_host(addr)
        .await?
        .next()
        .ok_or_else(|| SessionError::Retry(format!("no address for {addr}")))
}

async fn session(
    target: &Target,
    relay: Option<&str>,
    rx: &mut mpsc::UnboundedReceiver<Vec<u8>>,
    emit: &Emit,
    dgram: &DatagramTx,
) -> Result<(), SessionError> {
    let server = resolve(&target.addr()).await?;
    let mismatch = Arc::new(AtomicBool::new(false));
    let mut proxy = None;
    let (endpoint, dial) = match relay {
        None => {
            let bind: SocketAddr = if server.is_ipv4() { "0.0.0.0:0" } else { "[::]:0" }.parse().unwrap();
            (quinn::Endpoint::client(bind)?, server)
        }
        Some(r) => {
            let relay_addr = resolve(r).await?;
            let p = RelayProxy::start(relay_addr, server).await?;
            let local = p.local;
            proxy = Some(p);
            (quinn::Endpoint::client("127.0.0.1:0".parse().unwrap())?, local)
        }
    };
    let cfg = client_config(&target.fp, mismatch.clone(), relay.is_some());
    let connecting = endpoint.connect_with(cfg, dial, &target.host).map_err(|e| SessionError::Retry(e.to_string()))?;
    let conn = match tokio::time::timeout(Duration::from_secs(10), connecting).await {
        _ if mismatch.load(Ordering::SeqCst) => {
            return Err(SessionError::Fatal("server key does not match the fingerprint in the URL".into()))
        }
        Err(_) => {
            return Err(proxy.and_then(|p| p.denied()).map_or(SessionError::Retry("timed out".into()), SessionError::Retry))
        }
        Ok(r) => r?,
    };
    let (mut send, mut recv) = conn.open_bi().await?;
    wire::write_frame(&mut send, wire::TYPE_HELLO, &[]).await?;
    while rx.try_recv().is_ok() {} // what was queued for an older connection
    *dgram.0.lock().unwrap() = Some(conn.clone());
    let dg_task = {
        let (conn, emit) = (conn.clone(), emit.clone());
        tokio::spawn(async move {
            while let Ok(b) = conn.read_datagram().await {
                emit(Event::Datagram(b.to_vec()));
            }
        })
    };
    emit(Event::Connected { via_relay: relay.is_some() });

    let reader = {
        let emit = emit.clone();
        async move {
            loop {
                let (typ, b) = wire::read_frame(&mut recv, wire::MAX_MESSAGE).await?;
                if typ == wire::TYPE_MSG {
                    emit(Event::Msg(b));
                }
            }
            #[allow(unreachable_code)]
            Ok::<(), std::io::Error>(())
        }
    };
    tokio::pin!(reader);
    let result = loop {
        tokio::select! {
            r = &mut reader => break r.map_err(|e| SessionError::Retry(
                proxy.as_ref().and_then(|p| p.denied()).unwrap_or_else(|| e.to_string()))),
            m = rx.recv() => {
                let Some(m) = m else {
                    // The window closed: flush and give up the connection.
                    let _ = send.finish();
                    let _ = tokio::time::timeout(Duration::from_secs(1), conn.closed()).await;
                    break Ok(());
                };
                if m.len() > wire::MAX_MESSAGE { continue; }
                match tokio::time::timeout(Duration::from_secs(15), wire::write_frame(&mut send, wire::TYPE_MSG, &m)).await {
                    Ok(Ok(())) => {}
                    _ => break Err(SessionError::Retry("write failed".into())),
                }
            }
        }
    };
    *dgram.0.lock().unwrap() = None;
    dg_task.abort();
    conn.close(0u32.into(), b"");
    endpoint.wait_idle().await;
    result
}

#[allow(deprecated)] // ring: classical key exchange is what the Go server offers too
fn client_config(fp: &str, mismatch: Arc<AtomicBool>, via_relay: bool) -> quinn::ClientConfig {
    let provider = Arc::new(rustls::crypto::ring::default_provider());
    let verifier = Arc::new(PinVerifier { fp: fp.to_string(), provider: provider.clone(), mismatch });
    let mut tls = rustls::ClientConfig::builder_with_provider(provider)
        .with_protocol_versions(&[&rustls::version::TLS13])
        .expect("TLS 1.3 is supported")
        .dangerous()
        .with_custom_certificate_verifier(verifier)
        .with_no_client_auth();
    tls.alpn_protocols = vec![wire::ALPN.to_vec()];
    let mut c = quinn::ClientConfig::new(Arc::new(QuicClientConfig::try_from(tls).expect("TLS 1.3 config")));
    let mut t = quinn::TransportConfig::default();
    t.keep_alive_interval(Some(wire::KEEP_ALIVE));
    t.max_idle_timeout(Some(wire::IDLE_TIMEOUT.try_into().expect("small timeout")));
    if via_relay {
        t.initial_mtu(wire::RELAY_PACKET_SIZE);
        t.mtu_discovery_config(None);
    }
    c.transport_config(Arc::new(t));
    c
}

/// The server certificate is self-signed: the SPKI fingerprint from the URL is
/// the whole trust decision. The TLS 1.3 handshake signature is still checked,
/// so only the holder of the pinned key can complete it.
#[derive(Debug)]
struct PinVerifier {
    fp: String,
    provider: Arc<CryptoProvider>,
    mismatch: Arc<AtomicBool>,
}

impl ServerCertVerifier for PinVerifier {
    fn verify_server_cert(
        &self,
        end_entity: &CertificateDer<'_>,
        _: &[CertificateDer<'_>],
        _: &ServerName<'_>,
        _: &[u8],
        _: UnixTime,
    ) -> Result<ServerCertVerified, rustls::Error> {
        if let Ok((_, cert)) = x509_parser::parse_x509_certificate(end_entity) {
            if wire::fingerprint(cert.tbs_certificate.subject_pki.raw) == self.fp {
                return Ok(ServerCertVerified::assertion());
            }
        }
        self.mismatch.store(true, Ordering::SeqCst);
        Err(rustls::Error::General("server key does not match the fingerprint".into()))
    }

    fn verify_tls12_signature(
        &self,
        _: &[u8],
        _: &CertificateDer<'_>,
        _: &DigitallySignedStruct,
    ) -> Result<HandshakeSignatureValid, rustls::Error> {
        Err(rustls::Error::General("TLS 1.2 is not used".into()))
    }

    fn verify_tls13_signature(
        &self,
        message: &[u8],
        cert: &CertificateDer<'_>,
        dss: &DigitallySignedStruct,
    ) -> Result<HandshakeSignatureValid, rustls::Error> {
        rustls::crypto::verify_tls13_signature(message, cert, dss, &self.provider.signature_verification_algorithms)
    }

    fn supported_verify_schemes(&self) -> Vec<SignatureScheme> {
        self.provider.signature_verification_algorithms.supported_schemes()
    }
}

// Relay forward mode (internal/relay): every datagram goes to the relay as
// "DR" 1 tFwd + 16-byte IPv6 (v4-mapped) + u16 port + payload, so the chat
// server only ever sees the relay's address. QUIC talks to a loopback socket
// and this proxy wraps and unwraps.
const T_FWD: u8 = 1;
const T_DENY: u8 = 8;

fn put_addr(out: &mut Vec<u8>, a: SocketAddr) {
    let ip = match a.ip() {
        IpAddr::V4(v4) => v4.to_ipv6_mapped(),
        IpAddr::V6(v6) => v6,
    };
    out.extend_from_slice(&ip.octets());
    out.extend_from_slice(&a.port().to_be_bytes());
}

fn same(a: SocketAddr, b: SocketAddr) -> bool {
    let canon = |ip: IpAddr| match ip {
        IpAddr::V6(v6) => v6.to_ipv4_mapped().map(IpAddr::V4).unwrap_or(IpAddr::V6(v6)),
        v4 => v4,
    };
    canon(a.ip()) == canon(b.ip()) && a.port() == b.port()
}

struct RelayProxy {
    local: SocketAddr,
    deny: Arc<Mutex<Option<String>>>,
    task: tokio::task::JoinHandle<()>,
}

impl Drop for RelayProxy {
    fn drop(&mut self) {
        self.task.abort();
    }
}

impl RelayProxy {
    fn denied(&self) -> Option<String> {
        self.deny.lock().unwrap().clone().map(|r| format!("relay refused: {r}"))
    }

    async fn start(relay: SocketAddr, server: SocketAddr) -> std::io::Result<RelayProxy> {
        let inner = UdpSocket::bind("127.0.0.1:0").await?;
        let outer = UdpSocket::bind(if relay.is_ipv4() { "0.0.0.0:0" } else { "[::]:0" }).await?;
        let local = inner.local_addr()?;
        let deny = Arc::new(Mutex::new(None));
        let d = deny.clone();
        let task = tokio::spawn(async move {
            let mut quic_peer: Option<SocketAddr> = None;
            let (mut a, mut b) = (vec![0u8; 2048], vec![0u8; 2048]);
            loop {
                tokio::select! {
                    r = inner.recv_from(&mut a) => {
                        let Ok((n, from)) = r else { return };
                        if !from.ip().is_loopback() { continue; }
                        quic_peer = Some(from);
                        let mut out = vec![b'D', b'R', 1, T_FWD];
                        put_addr(&mut out, server);
                        out.extend_from_slice(&a[..n]);
                        let _ = outer.send_to(&out, relay).await;
                    }
                    r = outer.recv_from(&mut b) => {
                        let Ok((n, from)) = r else { return };
                        if !same(from, relay) || n < 4 || &b[..3] != b"DR\x01" { continue; }
                        match b[3] {
                            T_DENY => { *d.lock().unwrap() = Some(String::from_utf8_lossy(&b[4..n]).into_owned()); return; }
                            T_FWD if n >= 4 + 18 => {
                                let ip: [u8; 16] = b[4..20].try_into().unwrap();
                                let port = u16::from_be_bytes([b[20], b[21]]);
                                if !same(SocketAddr::new(IpAddr::V6(Ipv6Addr::from(ip)), port), server) { continue; }
                                if let Some(p) = quic_peer { let _ = inner.send_to(&b[22..n], p).await; }
                            }
                            _ => {}
                        }
                    }
                }
            }
        });
        Ok(RelayProxy { local, deny, task })
    }
}
