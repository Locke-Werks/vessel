//! H.264 to NV12 with the Media Foundation H.264 decoder MFT, and the thread
//! that feeds the result to the TelePresence virtual camera through tp-sink.
//!
//! Software decode on purpose: a camera feed is small next to the desktop
//! encode the host is running, and keeping the decoder off the GPU avoids
//! contending with that encoder for its D3D11 device.

use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::mpsc::{Receiver, SyncSender, TrySendError, sync_channel};
use std::sync::Arc;
use std::thread::JoinHandle;
use std::time::{Duration, Instant};

use windows::Win32::Media::MediaFoundation::*;
use windows::Win32::System::Com::{CLSCTX_INPROC_SERVER, COINIT_MULTITHREADED, CoCreateInstance, CoInitializeEx, CoUninitialize};
use windows::core::Result as WinResult;

/// One decoded picture, cropped to its display size. `y` is `stride * height`
/// bytes and `uv` is `stride * height / 2`.
pub struct Nv12<'a> {
    pub width: u32,
    pub height: u32,
    pub stride: u32,
    pub y: &'a [u8],
    pub uv: &'a [u8],
    pub timestamp_us: u64,
}

/// Where decoded frames go. The production implementation is [`ShmOut`].
pub trait FrameOut {
    fn frame(&mut self, f: &Nv12<'_>);
}

#[derive(Clone, Copy)]
struct Geometry {
    /// Coded buffer layout as the decoder writes it (height includes padding).
    stride: u32,
    coded_height: u32,
    /// Display area inside it.
    width: u32,
    height: u32,
}

pub struct Decoder {
    mft: IMFTransform,
    geometry: Option<Geometry>,
    out_size: u32,
    provides_samples: bool,
}

fn video_type(subtype: &windows::core::GUID) -> WinResult<IMFMediaType> {
    unsafe {
        let t = MFCreateMediaType()?;
        t.SetGUID(&MF_MT_MAJOR_TYPE, &MFMediaType_Video)?;
        t.SetGUID(&MF_MT_SUBTYPE, subtype)?;
        Ok(t)
    }
}

impl Decoder {
    /// The calling thread must have COM and Media Foundation started; see
    /// [`MfThread`].
    pub fn new() -> WinResult<Self> {
        unsafe {
            let mft: IMFTransform = CoCreateInstance(&CLSID_MSH264DecoderMFT, None, CLSCTX_INPROC_SERVER)?;
            // Without low latency the MFT holds several frames for reordering,
            // which on a live camera reads as lag.
            if let Ok(attrs) = mft.GetAttributes() {
                let _ = attrs.SetUINT32(&MF_LOW_LATENCY, 1);
            }
            mft.SetInputType(0, &video_type(&MFVideoFormat_H264)?, 0)?;
            let mut d = Self { mft, geometry: None, out_size: 0, provides_samples: false };
            d.select_nv12()?;
            d.mft.ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0)?;
            d.mft.ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0)?;
            Ok(d)
        }
    }

    /// Pick NV12 among the output types offered and record the geometry. Runs
    /// at start and again on every stream change (new SPS, new resolution).
    fn select_nv12(&mut self) -> WinResult<()> {
        unsafe {
            let mut i = 0;
            loop {
                let t = self.mft.GetOutputAvailableType(0, i)?;
                if t.GetGUID(&MF_MT_SUBTYPE)? == MFVideoFormat_NV12 {
                    self.mft.SetOutputType(0, &t, 0)?;
                    break;
                }
                i += 1;
            }
            let info = self.mft.GetOutputStreamInfo(0)?;
            self.out_size = info.cbSize;
            self.provides_samples = info.dwFlags
                & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES.0 | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES.0) as u32
                != 0;
            let t = self.mft.GetOutputCurrentType(0)?;
            self.geometry = geometry(&t);
            Ok(())
        }
    }

    /// Before the first SPS the decoder offers NV12 with no frame size; that
    /// is not an error, there is just nothing to emit yet.
    pub fn has_format(&self) -> bool {
        self.geometry.is_some()
    }

    /// Drop all queued state, after a loss or an error, so the next keyframe
    /// starts clean.
    pub fn flush(&mut self) {
        unsafe {
            let _ = self.mft.ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0);
        }
    }

    /// Decode one Annex B access unit and hand every completed picture to
    /// `out`. Returns the number of pictures emitted.
    pub fn decode(&mut self, au: &[u8], timestamp_us: u64, out: &mut dyn FrameOut) -> WinResult<usize> {
        let sample = unsafe {
            let buf = MFCreateMemoryBuffer(au.len() as u32)?;
            let mut p = std::ptr::null_mut();
            buf.Lock(&mut p, None, None)?;
            std::ptr::copy_nonoverlapping(au.as_ptr(), p, au.len());
            buf.Unlock()?;
            buf.SetCurrentLength(au.len() as u32)?;
            let s = MFCreateSample()?;
            s.AddBuffer(&buf)?;
            s.SetSampleTime(timestamp_us as i64 * 10)?;
            s
        };
        let mut emitted = 0;
        loop {
            match unsafe { self.mft.ProcessInput(0, &sample, 0) } {
                Ok(()) => break,
                // Output is backed up; drain it and offer the input again.
                Err(e) if e.code() == MF_E_NOTACCEPTING => {
                    let n = self.drain(out)?;
                    emitted += n;
                    if n == 0 {
                        return Err(e);
                    }
                }
                Err(e) => return Err(e),
            }
        }
        emitted += self.drain(out)?;
        Ok(emitted)
    }

    fn drain(&mut self, out: &mut dyn FrameOut) -> WinResult<usize> {
        let mut emitted = 0;
        loop {
            let own = if self.provides_samples {
                None
            } else {
                unsafe {
                    let s = MFCreateSample()?;
                    s.AddBuffer(&MFCreateMemoryBuffer(self.out_size)?)?;
                    Some(s)
                }
            };
            let mut db = [MFT_OUTPUT_DATA_BUFFER {
                dwStreamID: 0,
                pSample: std::mem::ManuallyDrop::new(own),
                dwStatus: 0,
                pEvents: std::mem::ManuallyDrop::new(None),
            }];
            let mut status = 0u32;
            let r = unsafe { self.mft.ProcessOutput(0, &mut db, &mut status) };
            // SAFETY: the MFT hands ownership of both references back here.
            let (sample, events) =
                unsafe { (std::mem::ManuallyDrop::take(&mut db[0].pSample), std::mem::ManuallyDrop::take(&mut db[0].pEvents)) };
            drop(events);
            match r {
                Ok(()) => {
                    if let Some(s) = sample {
                        if self.emit(&s, out)? {
                            emitted += 1;
                        }
                    }
                }
                Err(e) if e.code() == MF_E_TRANSFORM_NEED_MORE_INPUT => return Ok(emitted),
                Err(e) if e.code() == MF_E_TRANSFORM_STREAM_CHANGE => self.select_nv12()?,
                Err(e) => return Err(e),
            }
        }
    }

    fn emit(&mut self, s: &IMFSample, out: &mut dyn FrameOut) -> WinResult<bool> {
        let Some(g) = self.geometry else { return Ok(false) };
        unsafe {
            let ts = s.GetSampleTime().map(|t| (t.max(0) / 10) as u64).unwrap_or(0);
            let buf = s.ConvertToContiguousBuffer()?;
            let mut p = std::ptr::null_mut();
            let mut len = 0u32;
            buf.Lock(&mut p, None, Some(&mut len))?;
            let data = std::slice::from_raw_parts(p, len as usize);
            let y_len = (g.stride * g.height) as usize;
            let uv_off = (g.stride * g.coded_height) as usize;
            let uv_len = (g.stride * g.height / 2) as usize;
            let ok = data.len() >= uv_off + uv_len;
            if ok {
                out.frame(&Nv12 {
                    width: g.width,
                    height: g.height,
                    stride: g.stride,
                    y: &data[..y_len],
                    uv: &data[uv_off..uv_off + uv_len],
                    timestamp_us: ts,
                });
            }
            buf.Unlock()?;
            Ok(ok)
        }
    }
}

fn geometry(t: &IMFMediaType) -> Option<Geometry> {
    unsafe {
        let fs = t.GetUINT64(&MF_MT_FRAME_SIZE).ok()?;
        let (cw, ch) = ((fs >> 32) as u32, fs as u32);
        if cw == 0 || ch == 0 {
            return None;
        }
        // Stride is signed in MF (negative means bottom-up); NV12 is top-down.
        let stride = t.GetUINT32(&MF_MT_DEFAULT_STRIDE).map(|s| (s as i32).unsigned_abs()).unwrap_or(cw).max(cw);
        // Coded size is padded to whole macroblocks (1080 becomes 1088); the
        // aperture is the picture the sender actually encoded.
        let mut area = MFVideoArea::default();
        let bytes = std::slice::from_raw_parts_mut(&mut area as *mut _ as *mut u8, size_of::<MFVideoArea>());
        let (w, h) = match t.GetBlob(&MF_MT_MINIMUM_DISPLAY_APERTURE, bytes, None) {
            Ok(()) if area.Area.cx > 0 && area.Area.cy > 0 && area.OffsetX.value == 0 && area.OffsetY.value == 0 => {
                (area.Area.cx as u32, area.Area.cy as u32)
            }
            _ => (cw, ch),
        };
        // tp-sink, like NV12 itself, wants even dimensions.
        Some(Geometry { stride, coded_height: ch, width: w.min(cw) & !1, height: h.min(ch) & !1 })
    }
}

/// COM (multithreaded apartment) and Media Foundation for the current thread.
pub struct MfThread(());

impl MfThread {
    pub fn enter() -> WinResult<Self> {
        unsafe {
            CoInitializeEx(None, COINIT_MULTITHREADED).ok()?;
            if let Err(e) = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET) {
                CoUninitialize();
                return Err(e);
            }
        }
        Ok(Self(()))
    }
}

impl Drop for MfThread {
    fn drop(&mut self) {
        unsafe {
            let _ = MFShutdown();
            CoUninitialize();
        }
    }
}

/// Section the "Vessel Camera" (drivers/vcam) reads. tp-sink video layout,
/// Vessel's own name, so an installed TelePresence camera is never fed by the
/// host. Must match `VESSEL_CAMERA_SINK_NAME` in drivers/vcam/src/guids.h.
pub const VESSEL_CAMERA_SINK: &str = "Global\\Vessel.Camera.Video.v1";

/// Called with the sender timestamp of every picture as it is handed to the
/// camera, from the decode thread. Feeds the host's A/V playout clock.
pub type PresentedHook = Box<dyn FnMut(u64) + Send>;

/// Feeds the Vessel Camera shared-memory section.
///
/// The camera's media source creates `Global\Vessel.Camera.Video.v1`
/// inside Frame Server, and only once an application opens the camera. The
/// host cannot create it on the camera's behalf in a way the camera would
/// read, so the writer attaches lazily and retries; frames before then have
/// no viewer and are dropped.
pub struct ShmOut {
    name: String,
    create: bool,
    writer: Option<tp_sink::VideoWriter>,
    last_attempt: Option<Instant>,
    scratch: Vec<u8>,
    presented: Option<PresentedHook>,
}

const MAX_W: u32 = tp_sink::VIDEO_MAX_WIDTH;
const MAX_H: u32 = tp_sink::VIDEO_MAX_HEIGHT;
const RETRY: Duration = Duration::from_secs(1);

impl ShmOut {
    /// Attach to the camera's section.
    pub fn camera() -> Self {
        Self::named(VESSEL_CAMERA_SINK, false)
    }

    /// Report each picture's sender timestamp once it is presented.
    pub fn with_presented(mut self, hook: PresentedHook) -> Self {
        self.presented = Some(hook);
        self
    }

    /// `create` makes the section when absent, which tests use with a
    /// `Local\` name. The camera path never creates: a section made by the
    /// host would not be the one Frame Server reads.
    pub fn named(name: &str, create: bool) -> Self {
        Self { name: name.to_owned(), create, writer: None, last_attempt: None, scratch: Vec::new(), presented: None }
    }

    fn attach(&mut self) -> bool {
        if self.writer.is_some() {
            return true;
        }
        if self.last_attempt.is_some_and(|t| t.elapsed() < RETRY) {
            return false;
        }
        self.last_attempt = Some(Instant::now());
        let r = if self.create {
            tp_sink::VideoWriter::open_or_create(&self.name, MAX_W, MAX_H)
        } else {
            tp_sink::VideoWriter::open_existing(&self.name, MAX_W, MAX_H)
        };
        match r {
            Ok(w) => {
                log::info!("telepresence: virtual camera attached");
                self.writer = Some(w);
                true
            }
            Err(e) => {
                log::debug!("telepresence: virtual camera not available yet: {e}");
                false
            }
        }
    }

    /// Keeps the camera showing the last frame while the stream is live but
    /// momentarily quiet (tp-sink goes stale after 500 ms).
    pub fn heartbeat(&self) {
        if let Some(w) = &self.writer {
            w.heartbeat();
        }
    }
}

impl FrameOut for ShmOut {
    fn frame(&mut self, f: &Nv12<'_>) {
        // Reported whether or not a camera is attached: the decode latency is
        // what the audio playout aligns to, and it exists with no viewer too.
        if let Some(h) = self.presented.as_mut() {
            h(f.timestamp_us);
        }
        if !self.attach() {
            return;
        }
        let Some(w) = self.writer.as_mut() else { return };
        if f.width > MAX_W || f.height > MAX_H {
            log::warn!("telepresence: {}x{} exceeds the virtual camera ceiling, dropped", f.width, f.height);
            return;
        }
        // The sink format is packed (UV right after Y), so publish at the
        // display width and repack rows rather than exposing decoder padding.
        if let Err(e) = w.set_format(f.width, f.height) {
            log::warn!("telepresence: virtual camera format rejected: {e}");
            return;
        }
        let (w_px, stride) = (f.width as usize, f.stride as usize);
        self.scratch.clear();
        for row in f.y.chunks(stride).take(f.height as usize) {
            self.scratch.extend_from_slice(&row[..w_px]);
        }
        for row in f.uv.chunks(stride).take(f.height as usize / 2) {
            self.scratch.extend_from_slice(&row[..w_px]);
        }
        if let Err(e) = w.write_frame(&self.scratch, f.timestamp_us) {
            log::warn!("telepresence: virtual camera write failed, reattaching: {e}");
            self.writer = None;
        }
    }
}

/// An access unit on its way to the decode thread.
pub struct Unit {
    pub data: Vec<u8>,
    pub timestamp_us: u64,
    pub keyframe: bool,
}

/// The decode thread. Dropping it ends the thread, which drops the writer,
/// which clears the section so the camera shows black at once instead of the
/// last frame frozen until the heartbeat goes stale.
pub struct DecodeWorker {
    tx: Option<SyncSender<Unit>>,
    flags: Arc<Flags>,
    thread: Option<JoinHandle<()>>,
}

/// About a quarter second at 30 fps. A deeper queue would only add latency;
/// past this the decoder is behind and the stream restarts at a keyframe.
const QUEUE: usize = 8;

impl DecodeWorker {
    pub fn spawn(out: impl FrameOut + HeartbeatOut + Send + 'static) -> Self {
        let (tx, rx) = sync_channel(QUEUE);
        let flags = Arc::new(Flags::default());
        let f = flags.clone();
        let thread = std::thread::Builder::new()
            .name("tp-decode".into())
            .spawn(move || decode_thread(rx, out, f))
            .ok();
        Self { tx: Some(tx), flags, thread }
    }

    /// Never blocks the network task. A full queue drops the unit, and with it
    /// the reference chain, so a keyframe is requested.
    pub fn push(&self, u: Unit) {
        if let Some(tx) = &self.tx {
            match tx.try_send(u) {
                Ok(()) => {}
                Err(TrySendError::Full(_)) | Err(TrySendError::Disconnected(_)) => self.request_keyframe(),
            }
        }
    }

    /// Mark the reference chain broken (frames lost upstream or dropped
    /// here). The decoder skips to the next keyframe.
    pub fn request_keyframe(&self) {
        self.flags.broken.store(true, Ordering::Relaxed);
        self.flags.ask.store(true, Ordering::Relaxed);
    }

    /// True when the decoder is waiting on a keyframe it has not yet asked
    /// for; the caller sends `RequestKeyframe` to the sender.
    pub fn take_keyframe_request(&self) -> bool {
        self.flags.ask.swap(false, Ordering::Relaxed)
    }
}

impl Drop for DecodeWorker {
    fn drop(&mut self) {
        self.tx.take();
        if let Some(t) = self.thread.take() {
            let _ = t.join();
        }
    }
}

#[derive(Default)]
struct Flags {
    /// Network side to decoder: the reference chain is broken.
    broken: AtomicBool,
    /// Decoder to network side: ask the sender for a keyframe.
    ask: AtomicBool,
}

/// Separate from [`FrameOut`] so test outputs need not care.
pub trait HeartbeatOut {
    fn heartbeat(&self) {}
}

impl HeartbeatOut for ShmOut {
    fn heartbeat(&self) {
        ShmOut::heartbeat(self);
    }
}

fn decode_thread(rx: Receiver<Unit>, mut out: impl FrameOut + HeartbeatOut, flags: Arc<Flags>) {
    let _mf = match MfThread::enter() {
        Ok(m) => m,
        Err(e) => {
            log::error!("telepresence: Media Foundation unavailable: {e}");
            return;
        }
    };
    let mut dec = match Decoder::new() {
        Ok(d) => d,
        Err(e) => {
            log::error!("telepresence: H.264 decoder unavailable: {e}");
            return;
        }
    };
    // Until a keyframe arrives there is nothing to decode against.
    let mut synced = false;
    loop {
        let u = match rx.recv_timeout(Duration::from_millis(100)) {
            Ok(u) => u,
            Err(std::sync::mpsc::RecvTimeoutError::Timeout) => {
                out.heartbeat();
                continue;
            }
            Err(std::sync::mpsc::RecvTimeoutError::Disconnected) => break,
        };
        if flags.broken.swap(false, Ordering::Relaxed) && synced && !u.keyframe {
            // A loss upstream broke the chain; decoding on would smear.
            dec.flush();
            synced = false;
        }
        if !synced {
            if !u.keyframe {
                flags.ask.store(true, Ordering::Relaxed);
                continue;
            }
            synced = true;
        }
        if let Err(e) = dec.decode(&u.data, u.timestamp_us, &mut out) {
            log::warn!("telepresence: decode error, requesting keyframe: {e}");
            dec.flush();
            synced = false;
            flags.ask.store(true, Ordering::Relaxed);
        }
        out.heartbeat();
    }
    // Explicit so the section is cleared before COM and MF shut down.
    drop(out);
    drop(dec);
}
