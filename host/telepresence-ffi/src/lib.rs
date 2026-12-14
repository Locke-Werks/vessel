//! C ABI over a TelePresence Receiver, for the Vessel host.
//!
//! The host already authenticated the client during Vessel pairing and holds
//! its certificate. That certificate's SHA-256 is handed in as the only peer
//! this receiver will accept, so the six-digit SPAKE2 pairing that standalone
//! TelePresence uses never runs here: the receiver never opens a pairing code,
//! which makes tp-proto refuse every `PairStart` with "not in pairing mode",
//! and the single-entry peer store answers `Pinned` only for the expected
//! fingerprint. The header is `host/src/telepresence/tp_ffi.h`; keep the two in
//! step by hand.

use std::ffi::{CStr, c_char};
use std::net::SocketAddr;
use std::sync::atomic::{AtomicBool, AtomicU32, AtomicU64, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

#[cfg(windows)]
pub mod decode;

use tp_proto::{ControlMessage, Endpoint, EndpointConfig, Fingerprint, Identity, MediaEvent, PeerStore, Session};

/// Accepts exactly one fingerprint and never learns another. `pin` is a no-op
/// because no pairing can complete on this endpoint, and persisting a pin
/// would outlive the Vessel session that authorized it.
pub struct SinglePin(pub Fingerprint);

impl PeerStore for SinglePin {
    fn is_pinned(&self, fingerprint: &Fingerprint) -> bool {
        // Fingerprints are public certificate hashes, so a variable-time
        // compare leaks nothing an observer of the TLS handshake lacks.
        *fingerprint == self.0
    }
    fn pin(&self, _fingerprint: Fingerprint, _name: &str) {}
}

#[repr(C)]
pub struct TpReceiverConfig {
    pub listen_port: u16,
    /// 64 hex characters, SHA-256 of the peer certificate DER.
    pub peer_cert_sha256_hex: *const c_char,
    pub local_cert_pem: *const c_char,
    pub local_key_pem: *const c_char,
    /// Display name sent in `Hello`. May be null.
    pub name: *const c_char,
}

pub const TP_ERROR_LEN: usize = 256;

#[repr(C)]
pub struct TpReceiverStatus {
    pub connected: u8,
    pub fps: f32,
    pub bitrate_bps: u64,
    pub last_error: [c_char; TP_ERROR_LEN],
}

#[derive(Default)]
struct Shared {
    connected: AtomicBool,
    /// f32 bits; there is no AtomicF32.
    fps_bits: AtomicU32,
    bitrate: AtomicU64,
    last_error: Mutex<String>,
}

impl Shared {
    fn set_error(&self, e: impl ToString) {
        let msg = e.to_string();
        log::warn!("telepresence receiver: {msg}");
        *self.last_error.lock().unwrap() = msg;
    }
}

pub struct TpReceiver {
    runtime: Option<tokio::runtime::Runtime>,
    endpoint: Arc<Endpoint>,
    shared: Arc<Shared>,
}

unsafe fn opt_str<'a>(p: *const c_char) -> Option<&'a str> {
    if p.is_null() {
        return None;
    }
    // SAFETY: caller passes a NUL-terminated string valid for this call.
    unsafe { CStr::from_ptr(p) }.to_str().ok()
}

fn write_err(buf: *mut c_char, len: usize, msg: &str) {
    if buf.is_null() || len == 0 {
        return;
    }
    let n = msg.len().min(len - 1);
    // SAFETY: caller guarantees `buf` holds `len` bytes.
    unsafe {
        std::ptr::copy_nonoverlapping(msg.as_ptr() as *const c_char, buf, n);
        *buf.add(n) = 0;
    }
}

pub struct StartParams {
    pub port: u16,
    pub pin: Fingerprint,
    pub identity: Identity,
    pub name: String,
}

pub fn parse_config(cfg: &TpReceiverConfig) -> Result<StartParams, String> {
    // SAFETY: pointers come from the C caller per the header contract.
    let (pin, cert, key, name) = unsafe {
        (
            opt_str(cfg.peer_cert_sha256_hex),
            opt_str(cfg.local_cert_pem),
            opt_str(cfg.local_key_pem),
            opt_str(cfg.name),
        )
    };
    let pin = pin.ok_or("peer pin missing")?;
    let pin = Fingerprint::from_hex(pin.trim()).ok_or("peer pin is not 64 hex characters")?;
    let cert = cert.ok_or("local certificate missing")?;
    let key = key.ok_or("local key missing")?;
    // tp-proto reads the certificate and key out of one PEM bundle.
    let bundle = format!("{}\n{}", cert.trim_end(), key);
    let identity = Identity::from_pem(bundle.as_bytes()).map_err(|e| e.to_string())?;
    Ok(StartParams { port: cfg.listen_port, pin, identity, name: name.unwrap_or("Vessel").to_string() })
}

/// Starts listening. Returns null on failure with the reason in `err`.
///
/// # Safety
/// `cfg` must point to a valid config whose strings live for the call. `err`
/// is null or `err_len` writable bytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn tp_receiver_start(cfg: *const TpReceiverConfig, err: *mut c_char, err_len: usize) -> *mut TpReceiver {
    if cfg.is_null() {
        write_err(err, err_len, "null config");
        return std::ptr::null_mut();
    }
    // SAFETY: checked non-null above.
    let params = match parse_config(unsafe { &*cfg }) {
        Ok(p) => p,
        Err(e) => {
            write_err(err, err_len, &e);
            return std::ptr::null_mut();
        }
    };
    match start(params) {
        Ok(r) => Box::into_raw(Box::new(r)),
        Err(e) => {
            write_err(err, err_len, &e);
            std::ptr::null_mut()
        }
    }
}

pub fn start(p: StartParams) -> Result<TpReceiver, String> {
    // Two workers: one for the QUIC driver, one for the session tasks. The
    // host's own threads carry the encode load and should not be crowded.
    let runtime = tokio::runtime::Builder::new_multi_thread()
        .worker_threads(2)
        .thread_name("tp-receiver")
        .enable_all()
        .build()
        .map_err(|e| e.to_string())?;
    let store = Arc::new(SinglePin(p.pin));
    let endpoint = runtime
        .block_on(async {
            Endpoint::receiver(EndpointConfig::new(p.identity, p.name, store), SocketAddr::from(([0, 0, 0, 0], p.port)))
        })
        .map_err(|e| format!("binding UDP {}: {e}", p.port))?;
    let endpoint = Arc::new(endpoint);
    let shared = Arc::new(Shared::default());
    runtime.spawn(accept_loop(endpoint.clone(), shared.clone()));
    Ok(TpReceiver { runtime: Some(runtime), endpoint, shared })
}

impl TpReceiver {
    pub fn local_port(&self) -> Option<u16> {
        self.endpoint.local_addr().ok().map(|a| a.port())
    }

    pub fn status(&self) -> (bool, f32, u64, String) {
        (
            self.shared.connected.load(Ordering::Relaxed),
            f32::from_bits(self.shared.fps_bits.load(Ordering::Relaxed)),
            self.shared.bitrate.load(Ordering::Relaxed),
            self.shared.last_error.lock().unwrap().clone(),
        )
    }

    pub fn stop(mut self) {
        self.endpoint.close();
        if let Some(rt) = self.runtime.take() {
            let ep = self.endpoint.clone();
            rt.block_on(async { let _ = tokio::time::timeout(Duration::from_secs(1), ep.wait_idle()).await; });
            rt.shutdown_timeout(Duration::from_secs(1));
        }
    }
}

async fn accept_loop(ep: Arc<Endpoint>, shared: Arc<Shared>) {
    loop {
        match ep.accept().await {
            Ok(session) => {
                shared.connected.store(true, Ordering::Relaxed);
                let reason = run_session(Arc::new(session), &shared).await;
                shared.connected.store(false, Ordering::Relaxed);
                shared.fps_bits.store(0, Ordering::Relaxed);
                shared.bitrate.store(0, Ordering::Relaxed);
                log::info!("telepresence session ended: {reason}");
            }
            Err(tp_proto::Error::Closed) => break,
            // A wrong certificate or a pairing attempt lands here; keep
            // listening so the right client can still connect.
            Err(e) => shared.set_error(e),
        }
    }
}

const KEYFRAME_REQUEST_INTERVAL: Duration = Duration::from_millis(500);

async fn run_session(session: Arc<Session>, shared: &Shared) -> String {
    // recv_control is not cancel safe, so it gets its own task rather than a
    // select! arm that could drop half a frame.
    let ctrl = session.clone();
    let (bye_tx, mut bye_rx) = tokio::sync::oneshot::channel::<()>();
    tokio::spawn(async move {
        while let Ok(Some(m)) = ctrl.recv_control().await {
            if matches!(m, ControlMessage::Bye) {
                break;
            }
        }
        let _ = bye_tx.send(());
    });

    // Decoded frames go to the TelePresence virtual camera. Dropping the
    // worker when this function returns clears the section, so the camera
    // goes black the moment the session ends.
    #[cfg(windows)]
    let decoder = decode::DecodeWorker::spawn(decode::ShmOut::camera());
    // At most one RequestKeyframe per interval: while the decoder waits for
    // a keyframe it asks on every frame, and the sender needs one, not thirty.
    let mut last_kf_request: Option<Instant> = None;

    let mut tick = tokio::time::interval(Duration::from_secs(1));
    let mut window = Instant::now();
    let (mut frames, mut bytes) = (0u32, 0u64);
    loop {
        tokio::select! {
            _ = &mut bye_rx => return "peer closed".into(),
            ev = session.recv_media() => match ev {
                Ok(MediaEvent::Video(f)) => {
                    frames += 1;
                    bytes += f.data.len() as u64;
                    #[cfg(windows)]
                    {
                        decoder.push(decode::Unit { data: f.data.to_vec(), timestamp_us: f.timestamp_us, keyframe: f.keyframe });
                        if decoder.take_keyframe_request()
                            && last_kf_request.is_none_or(|t| t.elapsed() >= KEYFRAME_REQUEST_INTERVAL)
                        {
                            last_kf_request = Some(Instant::now());
                            if let Err(e) = session.send_control(&ControlMessage::RequestKeyframe).await {
                                shared.set_error(&e);
                                return e.to_string();
                            }
                        }
                    }
                }
                // The client's microphone is not routed anywhere yet; see
                // docs/PROTOCOL.md. Counted so the bitrate is honest.
                Ok(MediaEvent::Audio(f)) => { bytes += f.data.len() as u64; }
                Ok(MediaEvent::Loss { kind: tp_proto::StreamKind::Video, .. }) => {
                    #[cfg(windows)]
                    decoder.request_keyframe();
                }
                Ok(MediaEvent::Loss { .. }) => {}
                Err(e) => { shared.set_error(&e); return e.to_string(); }
            },
            _ = tick.tick() => {
                let secs = window.elapsed().as_secs_f32().max(0.001);
                shared.fps_bits.store((frames as f32 / secs).to_bits(), Ordering::Relaxed);
                shared.bitrate.store((bytes as f32 * 8.0 / secs) as u64, Ordering::Relaxed);
                frames = 0; bytes = 0; window = Instant::now();
                let st = session.stats().await;
                let msg = ControlMessage::Stats { loss: st.loss(), rtt_ms: st.rtt.as_millis().min(u32::MAX as u128) as u32 };
                if let Err(e) = session.send_control(&msg).await {
                    shared.set_error(&e);
                    return e.to_string();
                }
            }
        }
    }
}

/// Stops the receiver and frees it. Null is ignored.
///
/// # Safety
/// `r` is null or a pointer returned by `tp_receiver_start` not yet stopped.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn tp_receiver_stop(r: *mut TpReceiver) {
    if r.is_null() {
        return;
    }
    // SAFETY: ownership returns from the C side exactly once.
    unsafe { Box::from_raw(r) }.stop();
}

/// Fills `out`. Returns 0, or -1 on a null argument.
///
/// # Safety
/// `r` is a live receiver and `out` writable.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn tp_receiver_status(r: *const TpReceiver, out: *mut TpReceiverStatus) -> i32 {
    if r.is_null() || out.is_null() {
        return -1;
    }
    // SAFETY: checked non-null; caller keeps both alive for the call.
    let (r, out) = unsafe { (&*r, &mut *out) };
    let (connected, fps, bitrate, err) = r.status();
    out.connected = connected as u8;
    out.fps = fps;
    out.bitrate_bps = bitrate;
    write_err(out.last_error.as_mut_ptr(), TP_ERROR_LEN, &err);
    0
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::ffi::CString;

    #[test]
    fn single_pin_accepts_only_its_fingerprint() {
        let s = SinglePin(Fingerprint([7; 32]));
        assert!(s.is_pinned(&Fingerprint([7; 32])));
        assert!(!s.is_pinned(&Fingerprint([8; 32])));
        s.pin(Fingerprint([8; 32]), "intruder");
        assert!(!s.is_pinned(&Fingerprint([8; 32])));
    }

    fn cfg_strings(pin: &str) -> (CString, CString, CString) {
        let id = Identity::generate().unwrap();
        let pem = id.to_pem();
        let split = pem.find("-----BEGIN PRIVATE KEY").unwrap();
        (CString::new(pin).unwrap(), CString::new(&pem[..split]).unwrap(), CString::new(&pem[split..]).unwrap())
    }

    #[test]
    fn rejects_bad_pin() {
        let (pin, cert, key) = cfg_strings("abc");
        let cfg = TpReceiverConfig {
            listen_port: 0,
            peer_cert_sha256_hex: pin.as_ptr(),
            local_cert_pem: cert.as_ptr(),
            local_key_pem: key.as_ptr(),
            name: std::ptr::null(),
        };
        assert!(parse_config(&cfg).is_err());
    }

    /// End to end over loopback: the pinned sender gets in without a code, a
    /// different certificate is refused, and a pairing attempt is refused.
    #[test]
    fn pinned_sender_connects_and_others_do_not() {
        let sender_id = Identity::generate().unwrap();
        let other_id = Identity::generate().unwrap();
        let (pin, cert, key) = cfg_strings(&sender_id.fingerprint().to_hex());
        let cfg = TpReceiverConfig {
            listen_port: 0,
            peer_cert_sha256_hex: pin.as_ptr(),
            local_cert_pem: cert.as_ptr(),
            local_key_pem: key.as_ptr(),
            name: std::ptr::null(),
        };
        let rx = start(parse_config(&cfg).unwrap()).unwrap();
        let port = rx.local_port().unwrap();
        let rx_fp = Fingerprint::from_hex(&{
            let c = cert.to_str().unwrap();
            let k = key.to_str().unwrap();
            Identity::from_pem(format!("{c}{k}").as_bytes()).unwrap().fingerprint().to_hex()
        })
        .unwrap();

        let rt = tokio::runtime::Runtime::new().unwrap();
        let addr: SocketAddr = ([127, 0, 0, 1], port).into();
        rt.block_on(async {
            // The client side pins the host the same way.
            let mk = |id: Identity| {
                Endpoint::sender(EndpointConfig::new(id, "mac", Arc::new(SinglePin(rx_fp))), "0.0.0.0:0".parse().unwrap())
                    .unwrap()
            };
            let intruder = mk(other_id.clone());
            assert!(intruder.connect(addr, None).await.is_err());
            let pairer = mk(other_id);
            assert!(pairer.connect(addr, Some("123456")).await.is_err());

            let good = mk(sender_id);
            let s = good.connect(addr, None).await.expect("pinned sender connects");
            for _ in 0..50 {
                if rx.status().0 {
                    break;
                }
                tokio::time::sleep(Duration::from_millis(20)).await;
            }
            assert!(rx.status().0, "receiver reports connected");
            s.close().await;
        });
        rx.stop();
    }
}
