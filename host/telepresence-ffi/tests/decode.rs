//! H.264 through the Media Foundation decoder into a tp-sink section, read
//! back with tp-sink's reference reader.
//!
//! Fixtures are libx264 baseline Annex B streams of ffmpeg's testsrc pattern,
//! five frames each: `a.h264` at 128x96 and `b.h264` at 160x120. 120 is not a
//! multiple of 16, so the second stream also covers cropping the decoder's
//! macroblock padding. Regenerate with:
//!   ffmpeg -f lavfi -i testsrc=size=128x96:rate=30 -frames:v 5 -c:v libx264 \
//!     -profile:v baseline -pix_fmt yuv420p -f h264 a.h264
//! and the same at 160x120 for b.h264.
#![cfg(windows)]

use std::time::{Duration, Instant};

use tp_sink::{VideoRead, VideoReader};
use vessel_telepresence_ffi::decode::{Decoder, DecodeWorker, FrameOut, MfThread, Nv12, ShmOut, Unit};

const A: &[u8] = include_bytes!("fixtures/a.h264");
const B: &[u8] = include_bytes!("fixtures/b.h264");

/// Split an Annex B stream into access units: a new unit starts at an SPS, or
/// at a slice that follows a slice (each frame here is one slice).
fn access_units(s: &[u8]) -> Vec<(Vec<u8>, bool)> {
    let mut starts = Vec::new();
    let mut i = 0;
    while i + 3 <= s.len() {
        if s[i..i + 3] == [0, 0, 1] {
            let begin = if i > 0 && s[i - 1] == 0 { i - 1 } else { i };
            starts.push((begin, s[i + 3] & 0x1f));
            i += 3;
        } else {
            i += 1;
        }
    }
    let mut units: Vec<(Vec<u8>, bool)> = Vec::new();
    let mut cur: Option<(usize, bool)> = None;
    let mut seen_slice = false;
    for (k, &(pos, ty)) in starts.iter().enumerate() {
        let slice = ty == 1 || ty == 5;
        let boundary = ty == 7 || (slice && seen_slice);
        if boundary {
            if let Some((b, key)) = cur.take() {
                units.push((s[b..pos].to_vec(), key));
            }
            seen_slice = false;
        }
        if cur.is_none() {
            cur = Some((pos, false));
        }
        if ty == 5 {
            cur.as_mut().unwrap().1 = true;
        }
        if slice {
            seen_slice = true;
        }
        if k == starts.len() - 1 {
            let (b, key) = cur.take().unwrap();
            units.push((s[b..].to_vec(), key));
        }
    }
    units
}

#[derive(Default)]
struct Collect(Vec<(u32, u32, usize, usize)>);

impl FrameOut for Collect {
    fn frame(&mut self, f: &Nv12<'_>) {
        self.0.push((f.width, f.height, f.y.len(), f.uv.len()));
    }
}

fn sink_name(tag: &str) -> String {
    format!(r"Local\vessel-tp-decode-{tag}-{}", std::process::id())
}

#[test]
fn fixtures_split_into_five_units_with_leading_keyframe() {
    for s in [A, B] {
        let u = access_units(s);
        assert_eq!(u.len(), 5);
        assert!(u[0].1);
    }
}

#[test]
fn decodes_and_follows_a_resolution_change() {
    let _mf = MfThread::enter().unwrap();
    let mut dec = Decoder::new().unwrap();
    let mut out = Collect::default();
    let mut ts = 0;
    for (au, _) in access_units(A).into_iter().chain(access_units(B)) {
        dec.decode(&au, ts, &mut out).unwrap();
        ts += 33_333;
    }
    drop(dec);
    let a = out.0.iter().filter(|f| (f.0, f.1) == (128, 96)).count();
    let b = out.0.iter().filter(|f| (f.0, f.1) == (160, 120)).count();
    // Low-latency mode emits each picture as its unit goes in; the last few
    // may still sit in the MFT without a drain, so require most, not all.
    assert!(a >= 4, "128x96 frames: {a} of {:?}", out.0);
    assert!(b >= 3, "160x120 frames: {b} of {:?}", out.0);
    for &(w, h, y, uv) in &out.0 {
        assert!(y >= (w * h) as usize && uv >= (w * h / 2) as usize);
    }
}

#[test]
fn garbage_input_is_an_error_or_no_output_not_a_crash() {
    let _mf = MfThread::enter().unwrap();
    let mut dec = Decoder::new().unwrap();
    let mut out = Collect::default();
    let _ = dec.decode(&[0, 0, 0, 1, 0x65, 0xff, 0xff, 0xff, 0x00, 0x12], 0, &mut out);
    assert!(out.0.is_empty());
    dec.flush();
    let units = access_units(A);
    for (au, _) in &units {
        let _ = dec.decode(au, 0, &mut out);
    }
    assert!(!out.0.is_empty(), "decoder recovers on the next keyframe after a flush");
}

fn wait_frame(r: &mut VideoReader, want: (u32, u32)) -> Vec<u8> {
    let deadline = Instant::now() + Duration::from_secs(5);
    let mut buf = Vec::new();
    loop {
        if let VideoRead::Frame(info) = r.read_latest(&mut buf)
            && (info.width, info.height) == want
        {
            assert_eq!(info.stride, want.0);
            assert_eq!(buf.len(), (want.0 * want.1 * 3 / 2) as usize);
            return buf;
        }
        assert!(Instant::now() < deadline, "no {want:?} frame reached the sink");
        std::thread::sleep(Duration::from_millis(10));
    }
}

#[test]
fn worker_publishes_nv12_to_tp_sink_and_clears_on_drop() {
    let name = sink_name("worker");
    let worker = DecodeWorker::spawn(ShmOut::named(&name, true));

    // A unit before any keyframe is skipped and turns into a keyframe request.
    let units = access_units(A);
    worker.push(Unit { data: units[1].0.clone(), timestamp_us: 0, keyframe: false });
    let deadline = Instant::now() + Duration::from_secs(5);
    while !worker.take_keyframe_request() {
        assert!(Instant::now() < deadline, "no keyframe request for an unsynced stream");
        std::thread::sleep(Duration::from_millis(5));
    }

    let mut ts = 0;
    for (au, key) in units {
        worker.push(Unit { data: au, timestamp_us: ts, keyframe: key });
        ts += 33_333;
        std::thread::sleep(Duration::from_millis(5));
    }
    let deadline = Instant::now() + Duration::from_secs(5);
    let mut r = loop {
        if let Ok(r) = VideoReader::open(&name) {
            break r;
        }
        assert!(Instant::now() < deadline, "section never created");
        std::thread::sleep(Duration::from_millis(10));
    };
    let frame = wait_frame(&mut r, (128, 96));
    // testsrc is not flat: a decoded picture has more than one luma value.
    let y = &frame[..128 * 96];
    assert!(y.iter().any(|&v| v != y[0]));

    for (au, key) in access_units(B) {
        worker.push(Unit { data: au, timestamp_us: ts, keyframe: key });
        ts += 33_333;
        std::thread::sleep(Duration::from_millis(5));
    }
    wait_frame(&mut r, (160, 120));
    assert!(r.signal_present());

    // Session end: the camera must go to no-signal at once, not after the
    // heartbeat times out.
    drop(worker);
    let mut buf = Vec::new();
    assert_eq!(r.read_latest(&mut buf), VideoRead::NoSignal);
}
