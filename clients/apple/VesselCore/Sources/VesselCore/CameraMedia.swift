// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import CoreMedia
import Foundation

/// The one clock both forwarded streams are stamped on.
///
/// Camera and microphone buffers from one AVCaptureSession carry
/// presentation timestamps on the session's synchronization clock; both are
/// converted to the host time clock (mach absolute time) and sent as
/// microseconds of it. Audio and video therefore share an origin and a rate,
/// and the host can line them up by timestamp alone. Stamping either stream
/// from its own counter, or from the moment a packet leaves the encoder,
/// is what previously made audio lead video.
public enum CaptureClock {
    /// Microseconds of `time`, rounded down. Invalid or negative times are 0.
    public static func micros(_ time: CMTime) -> UInt64 {
        guard time.isValid, !time.isIndefinite, time.seconds > 0 else { return 0 }
        let t = CMTimeConvertScale(time, timescale: 1_000_000, method: .roundTowardNegativeInfinity)
        return t.value > 0 ? UInt64(t.value) : 0
    }

    /// `time` from `clock` moved onto the host time clock.
    public static func hostTime(_ time: CMTime, from clock: CMClock?) -> CMTime {
        let host = CMClockGetHostTimeClock()
        guard let clock, clock !== host else { return time }
        return CMSyncConvertTime(time, from: clock, to: host)
    }
}

/// Cuts a stream of PCM buffers into fixed-size Opus frames and gives each
/// frame the capture time of its first sample.
///
/// The timestamp of every frame is derived from the first buffer's timestamp
/// plus the number of samples consumed since, so the audio clock never drifts
/// from the capture clock by rounding. A buffer whose timestamp disagrees with
/// that running position by more than one frame (a capture gap, a restart)
/// drops the partial frame and re-anchors on the new buffer.
public struct AudioPacketizer {
    public let sampleRate: Int
    public let channels: Int
    public let frameSamples: Int

    private var pending: [Int16] = []
    /// Capture time of sample index 0 of the current run.
    private var anchorMicros: UInt64 = 0
    /// Frames (per channel) emitted or pending since the anchor.
    private var consumed: UInt64 = 0
    private var anchored = false

    public struct Frame: Equatable {
        public var pcm: [Int16]
        public var timestampMicros: UInt64
    }

    public init(sampleRate: Int = 48_000, channels: Int = 1, frameDurationMicros: Int = 10_000) {
        self.sampleRate = sampleRate
        self.channels = channels
        self.frameSamples = sampleRate * frameDurationMicros / 1_000_000
    }

    private func micros(ofSample n: UInt64) -> UInt64 {
        anchorMicros + n * 1_000_000 / UInt64(sampleRate)
    }

    /// Feeds interleaved samples captured starting at `timestampMicros` and
    /// returns every frame that is now complete.
    public mutating func push(_ samples: [Int16], timestampMicros: UInt64) -> [Frame] {
        let perChannel = UInt64(pending.count / channels)
        if anchored {
            let expected = micros(ofSample: consumed + perChannel)
            let tolerance = UInt64(frameSamples) * 1_000_000 / UInt64(sampleRate)
            let gap = expected > timestampMicros ? expected - timestampMicros : timestampMicros - expected
            if gap > tolerance {
                pending.removeAll(keepingCapacity: true)
                anchored = false
            }
        }
        if !anchored {
            anchorMicros = timestampMicros
            consumed = 0
            anchored = true
        }
        pending.append(contentsOf: samples)

        var out: [Frame] = []
        let chunk = frameSamples * channels
        var offset = 0
        while pending.count - offset >= chunk {
            out.append(Frame(pcm: Array(pending[offset ..< offset + chunk]), timestampMicros: micros(ofSample: consumed)))
            consumed += UInt64(frameSamples)
            offset += chunk
        }
        if offset > 0 { pending.removeFirst(offset) }
        return out
    }

    public mutating func reset() {
        pending.removeAll()
        anchored = false
        consumed = 0
    }
}

/// H.264 in the form the host's decoder takes: Annex B, with SPS and PPS in
/// front of every IDR (docs/PROTOCOL.md section 3.4, TelePresence
/// `docs/protocol.md`).
public enum H264AnnexB {
    static let startCode: [UInt8] = [0, 0, 0, 1]

    /// Rewrites length-prefixed NAL units (VideoToolbox output) as start-code
    /// delimited ones. Returns nil when a length runs past the buffer.
    public static func fromLengthPrefixed(_ data: Data, lengthSize: Int = 4) -> Data? {
        guard (1 ... 4).contains(lengthSize) else { return nil }
        var out = Data(capacity: data.count + 16)
        var i = data.startIndex
        while i < data.endIndex {
            guard data.endIndex - i >= lengthSize else { return nil }
            var len = 0
            for k in 0 ..< lengthSize { len = (len << 8) | Int(data[i + k]) }
            i += lengthSize
            guard len > 0, data.endIndex - i >= len else { return nil }
            out.append(contentsOf: startCode)
            out.append(data[i ..< i + len])
            i += len
        }
        return out
    }

    /// An access unit with `parameterSets` (raw NAL units, no start codes)
    /// prepended when it is a keyframe.
    public static func accessUnit(lengthPrefixed: Data, lengthSize: Int = 4, keyframe: Bool,
                                  parameterSets: [Data]) -> Data? {
        guard let body = fromLengthPrefixed(lengthPrefixed, lengthSize: lengthSize) else { return nil }
        guard keyframe, !parameterSets.isEmpty else { return body }
        var out = Data(capacity: body.count + parameterSets.reduce(0) { $0 + $1.count + 4 })
        for ps in parameterSets {
            out.append(contentsOf: startCode)
            out.append(ps)
        }
        out.append(body)
        return out
    }
}
