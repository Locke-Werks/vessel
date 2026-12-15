//! C ABI over a TelePresence Sender, for the Vessel Apple clients.
//!
//! The client forwards its camera and microphone to the host over
//! TelePresence (docs/PROTOCOL.md section 3). Trust comes from Vessel pairing,
//! not TelePresence pairing: the client presents its Vessel certificate and
//! accepts only the host certificate it pinned when it paired, so the sender
//! always opens with `AuthMessage::Pinned` and never runs SPAKE2. The header is
//! `include/vessel_camera.h`; keep the two in step by hand.

use std::ffi::{CStr, c_char};
use std::net::{SocketAddr, ToSocketAddrs};
use std::sync::atomic::{AtomicBool, AtomicU8, AtomicU32, Ordering};
use std::sync::{Arc, Mutex};
use std::time::Duration;

use tp_proto::{
    AudioCodec, AudioConfig, ControlMessage, Endpoint, EndpointConfig, Fingerprint, Identity, PeerStore, Session,
    VideoCodec, VideoConfig,
};

pub const STATE_CONNECTING: u8 = 0;
pub const STATE_CONNECTED: u8 = 1;
pub const STATE_FAILED: u8 = 2;
pub const STATE_CLOSED: u8 = 3;

/// Accepts exactly the host certificate pinned at Vessel pairing. `pin` and
/// `unpin` are no-ops: the pin belongs to Vessel's Keychain, and a host that
/// answers "not paired" must not make this sender forget it.
struct SinglePin(Fingerprint);

impl PeerStore for SinglePin {
    fn is_pinned(&self, fingerprint: &Fingerprint) -> bool {
        *fingerprint == self.0
    }
    fn pin(&self, _fingerprint: Fingerprint, _name: &str) {}
}

#[derive(Default)]
struct Shared {
    state: AtomicU8,
    keyframe_requested: AtomicBool,
    /// f32 bits; there is no AtomicF32.
    loss_bits: AtomicU32,
    rtt_ms: AtomicU32,
    session: Mutex<Option<Arc<Session>>>,
    config: Mutex<Option<ControlMessage>>,
    last_error: Mutex<String>,
}

impl Shared {
    fn fail(&self, e: impl ToString) {
        *self.last_error.lock().unwrap() = e.to_string();
        self.state.store(STATE_FAILED, Ordering::Release);
    }

    fn session(&self) -> Option<Arc<Session>> {
        self.session.lock().unwrap().clone()
    }
}

pub struct Sender {
    runtime: Option<tokio::runtime::Runtime>,
    shared: Arc<Shared>,
    endpoint: Arc<Mutex<Option<Arc<Endpoint>>>>,
}

/// Builds the `StreamConfig` message. Zero dimensions or a zero sample rate
/// leave that half out.
pub fn stream_config(width: u32, height: u32, fps: u32, sample_rate: u32, channels: u16) -> ControlMessage {
    let video =
        (width > 0 && height > 0).then(|| VideoConfig { width, height, fps: fps.max(1), codec: VideoCodec::H264 });
    let audio = (sample_rate > 0).then(|| AudioConfig { sample_rate, channels: channels.max(1), codec: AudioCodec::Opus });
    ControlMessage::StreamConfig { video, audio }
}

impl Sender {
    /// Starts connecting in the background.
    pub fn start(addr: SocketAddr, identity: Identity, host_fp: Fingerprint, name: String) -> std::io::Result<Self> {
        let runtime = tokio::runtime::Builder::new_multi_thread()
            .worker_threads(1)
            .thread_name("vessel-camera")
            .enable_all()
            .build()?;
        let shared = Arc::new(Shared::default());
        let endpoint_slot: Arc<Mutex<Option<Arc<Endpoint>>>> = Arc::default();
        let sh = shared.clone();
        let slot = endpoint_slot.clone();
        runtime.spawn(async move {
            let bind: SocketAddr = if addr.is_ipv6() { "[::]:0" } else { "0.0.0.0:0" }.parse().expect("literal");
            let cfg = EndpointConfig::new(identity, name, Arc::new(SinglePin(host_fp)));
            let ep = match Endpoint::sender(cfg, bind) {
                Ok(ep) => Arc::new(ep),
                Err(e) => return sh.fail(e),
            };
            *slot.lock().unwrap() = Some(ep.clone());
            let session = match ep.connect(addr, None).await {
                Ok(s) => Arc::new(s),
                Err(e) => return sh.fail(e),
            };
            *sh.session.lock().unwrap() = Some(session.clone());
            let pending = sh.config.lock().unwrap().clone();
            if let Some(msg) = pending
                && let Err(e) = session.send_control(&msg).await
            {
                return sh.fail(e);
            }
            sh.state.store(STATE_CONNECTED, Ordering::Release);
            control_loop(&sh, &session).await;
        });
        Ok(Sender { runtime: Some(runtime), shared, endpoint: endpoint_slot })
    }

    pub fn state(&self) -> u8 {
        self.shared.state.load(Ordering::Acquire)
    }

    pub fn last_error(&self) -> String {
        self.shared.last_error.lock().unwrap().clone()
    }

    pub fn set_config(&self, msg: ControlMessage) {
        *self.shared.config.lock().unwrap() = Some(msg.clone());
        if let (Some(session), Some(rt)) = (self.shared.session(), self.runtime.as_ref()) {
            let sh = self.shared.clone();
            rt.spawn(async move {
                if let Err(e) = session.send_control(&msg).await {
                    sh.fail(e);
                }
            });
        }
    }

    fn live_session(&self) -> Option<Arc<Session>> {
        if self.state() != STATE_CONNECTED {
            return None;
        }
        self.shared.session()
    }

    pub fn send_video(&self, au: &[u8], timestamp_us: u64, keyframe: bool) -> bool {
        self.live_session().is_some_and(|s| s.send_video(au, timestamp_us, keyframe).is_ok())
    }

    pub fn send_audio(&self, packet: &[u8], timestamp_us: u64) -> bool {
        self.live_session().is_some_and(|s| s.send_audio(packet, timestamp_us).is_ok())
    }

    pub fn take_keyframe_request(&self) -> bool {
        self.shared.keyframe_requested.swap(false, Ordering::AcqRel)
    }

    pub fn stats(&self) -> (f32, u32) {
        (
            f32::from_bits(self.shared.loss_bits.load(Ordering::Relaxed)),
            self.shared.rtt_ms.load(Ordering::Relaxed),
        )
    }

    /// Sends Bye and tears everything down.
    pub fn stop(mut self) {
        self.shutdown();
    }

    fn shutdown(&mut self) {
        let Some(rt) = self.runtime.take() else { return };
        let session = self.shared.session();
        let endpoint = self.endpoint.lock().unwrap().clone();
        rt.block_on(async {
            if let Some(s) = session {
                let _ = tokio::time::timeout(Duration::from_millis(700), s.close()).await;
            }
            if let Some(ep) = endpoint {
                ep.close();
                let _ = tokio::time::timeout(Duration::from_millis(300), ep.wait_idle()).await;
            }
        });
        self.shared.state.store(STATE_CLOSED, Ordering::Release);
        rt.shutdown_timeout(Duration::from_millis(200));
    }
}

impl Drop for Sender {
    fn drop(&mut self) {
        self.shutdown();
    }
}

async fn control_loop(sh: &Shared, session: &Session) {
    loop {
        match session.recv_control().await {
            Ok(Some(ControlMessage::RequestKeyframe)) => sh.keyframe_requested.store(true, Ordering::Release),
            Ok(Some(ControlMessage::Stats { loss, rtt_ms })) => {
                sh.loss_bits.store(loss.to_bits(), Ordering::Relaxed);
                sh.rtt_ms.store(rtt_ms, Ordering::Relaxed);
            }
            Ok(Some(ControlMessage::Bye)) | Ok(None) => {
                sh.state.store(STATE_CLOSED, Ordering::Release);
                return;
            }
            Ok(Some(_)) => {}
            Err(e) => return sh.fail(e),
        }
    }
}

// MARK: C ABI

/// Opaque handle behind `vcam_sender*`.
#[allow(non_camel_case_types)]
pub struct vcam_sender(Sender);

unsafe fn str_arg<'a>(p: *const c_char) -> Option<&'a str> {
    if p.is_null() {
        return None;
    }
    unsafe { CStr::from_ptr(p) }.to_str().ok()
}

fn resolve(host: &str, port: u16) -> Option<SocketAddr> {
    // Bare IPv6 literals arrive without brackets from the host list.
    let host = host.trim_start_matches('[').trim_end_matches(']');
    (host, port).to_socket_addrs().ok()?.next()
}

/// # Safety
/// Pointers must be valid NUL-terminated strings (name may be null) and
/// `host_cert_sha256` must point at 32 bytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vcam_sender_start(
    host: *const c_char,
    port: u16,
    identity_pem: *const c_char,
    host_cert_sha256: *const u8,
    name: *const c_char,
) -> *mut vcam_sender {
    let (Some(host), Some(pem)) = (unsafe { str_arg(host) }, unsafe { str_arg(identity_pem) }) else {
        return std::ptr::null_mut();
    };
    if host_cert_sha256.is_null() || port == 0 {
        return std::ptr::null_mut();
    }
    let mut fp = [0u8; 32];
    fp.copy_from_slice(unsafe { std::slice::from_raw_parts(host_cert_sha256, 32) });
    let name = unsafe { str_arg(name) }.unwrap_or("Vessel").to_string();
    let Some(addr) = resolve(host, port) else { return std::ptr::null_mut() };
    let Ok(identity) = Identity::from_pem(pem.as_bytes()) else { return std::ptr::null_mut() };
    match Sender::start(addr, identity, Fingerprint(fp), name) {
        Ok(s) => Box::into_raw(Box::new(vcam_sender(s))),
        Err(_) => std::ptr::null_mut(),
    }
}

/// # Safety
/// `s` must come from `vcam_sender_start` and not yet be stopped.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vcam_sender_state(s: *const vcam_sender) -> i32 {
    match unsafe { s.as_ref() } {
        Some(s) => s.0.state() as i32,
        None => STATE_CLOSED as i32,
    }
}

/// # Safety
/// As `vcam_sender_state`; `buf` must hold `len` bytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vcam_sender_last_error(s: *const vcam_sender, buf: *mut c_char, len: usize) {
    if buf.is_null() || len == 0 {
        return;
    }
    let msg = unsafe { s.as_ref() }.map(|s| s.0.last_error()).unwrap_or_default();
    let bytes = msg.as_bytes();
    let n = bytes.len().min(len - 1);
    unsafe {
        std::ptr::copy_nonoverlapping(bytes.as_ptr(), buf as *mut u8, n);
        *buf.add(n) = 0;
    }
}

/// # Safety
/// As `vcam_sender_state`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vcam_sender_set_config(
    s: *mut vcam_sender,
    width: u32,
    height: u32,
    fps: u32,
    sample_rate: u32,
    channels: u16,
) {
    if let Some(s) = unsafe { s.as_ref() } {
        s.0.set_config(stream_config(width, height, fps, sample_rate, channels));
    }
}

/// # Safety
/// As `vcam_sender_state`; `data` must hold `len` bytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vcam_sender_send_video(
    s: *mut vcam_sender,
    data: *const u8,
    len: usize,
    timestamp_us: u64,
    keyframe: i32,
) -> i32 {
    let (Some(s), false) = (unsafe { s.as_ref() }, data.is_null()) else { return -1 };
    let au = unsafe { std::slice::from_raw_parts(data, len) };
    if s.0.send_video(au, timestamp_us, keyframe != 0) { 0 } else { -1 }
}

/// # Safety
/// As `vcam_sender_send_video`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vcam_sender_send_audio(
    s: *mut vcam_sender,
    data: *const u8,
    len: usize,
    timestamp_us: u64,
) -> i32 {
    let (Some(s), false) = (unsafe { s.as_ref() }, data.is_null()) else { return -1 };
    let pkt = unsafe { std::slice::from_raw_parts(data, len) };
    if s.0.send_audio(pkt, timestamp_us) { 0 } else { -1 }
}

/// # Safety
/// As `vcam_sender_state`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vcam_sender_take_keyframe_request(s: *mut vcam_sender) -> i32 {
    unsafe { s.as_ref() }.is_some_and(|s| s.0.take_keyframe_request()) as i32
}

/// # Safety
/// As `vcam_sender_state`; output pointers may be null.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vcam_sender_stats(s: *const vcam_sender, loss: *mut f32, rtt_ms: *mut u32) {
    let (l, r) = unsafe { s.as_ref() }.map(|s| s.0.stats()).unwrap_or_default();
    unsafe {
        if let Some(p) = loss.as_mut() {
            *p = l;
        }
        if let Some(p) = rtt_ms.as_mut() {
            *p = r;
        }
    }
}

/// # Safety
/// `s` must come from `vcam_sender_start`; it is freed and must not be used again.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vcam_sender_stop(s: *mut vcam_sender) {
    if !s.is_null() {
        unsafe { Box::from_raw(s) }.0.stop();
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn config_omits_empty_halves() {
        assert_eq!(stream_config(0, 0, 30, 0, 1), ControlMessage::StreamConfig { video: None, audio: None });
        let ControlMessage::StreamConfig { video, audio } = stream_config(1280, 720, 30, 48_000, 1) else {
            panic!("wrong message");
        };
        assert_eq!(video, Some(VideoConfig { width: 1280, height: 720, fps: 30, codec: VideoCodec::H264 }));
        assert_eq!(audio, Some(AudioConfig { sample_rate: 48_000, channels: 1, codec: AudioCodec::Opus }));
    }

    #[test]
    fn resolves_bare_ipv6() {
        assert_eq!(resolve("::1", 48011), Some("[::1]:48011".parse().unwrap()));
        assert_eq!(resolve("192.168.1.5", 48011), Some("192.168.1.5:48011".parse().unwrap()));
    }
}
