// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import CMoonlight
import CoreMedia
import XCTest
@testable import VesselCore

final class CaptureClockTests: XCTestCase {
    func testMicrosecondsRoundDown() {
        XCTAssertEqual(CaptureClock.micros(CMTime(value: 1_500_000_001, timescale: 1_000_000_000)), 1_500_000)
        XCTAssertEqual(CaptureClock.micros(CMTime(value: 3, timescale: 2)), 1_500_000)
        XCTAssertEqual(CaptureClock.micros(CMTime(value: 48_000 * 90 + 480, timescale: 48_000)), 90_010_000)
    }

    func testInvalidAndNegativeTimesAreZero() {
        XCTAssertEqual(CaptureClock.micros(.invalid), 0)
        XCTAssertEqual(CaptureClock.micros(CMTime(value: -5, timescale: 1)), 0)
    }

    func testHostClockPassesThrough() {
        let t = CMTime(value: 123_456, timescale: 1_000)
        XCTAssertEqual(CaptureClock.hostTime(t, from: CMClockGetHostTimeClock()), t)
        XCTAssertEqual(CaptureClock.hostTime(t, from: nil), t)
    }

    /// Audio and video stamped from one capture time must come out identical,
    /// whatever timescale each stream's buffers use.
    func testAudioAndVideoShareTheClock() {
        let video = CMTime(value: 90_000 * 42, timescale: 90_000)
        let audio = CMTime(value: 48_000 * 42, timescale: 48_000)
        XCTAssertEqual(CaptureClock.micros(video), CaptureClock.micros(audio))
    }
}

final class AudioPacketizerTests: XCTestCase {
    func testFramesCarryTheirFirstSampleTime() {
        var p = AudioPacketizer(sampleRate: 48_000, channels: 1, frameDurationMicros: 10_000)
        XCTAssertEqual(p.frameSamples, 480)
        // 1024-sample capture buffers, the usual Core Audio size.
        var frames: [AudioPacketizer.Frame] = []
        var t: UInt64 = 5_000_000
        for i in 0 ..< 3 {
            frames += p.push([Int16](repeating: Int16(i), count: 1024), timestampMicros: t)
            t += 1024 * 1_000_000 / 48_000
        }
        // 3072 samples make six full frames; 192 stay pending.
        XCTAssertEqual(frames.count, 6)
        XCTAssertEqual(frames.map(\.timestampMicros), (0 ..< 6).map { 5_000_000 + UInt64($0) * 10_000 })
        XCTAssertTrue(frames.allSatisfy { $0.pcm.count == 480 })
        // Frame 2 spans the first buffer's tail (index 960..1023) and the second's head.
        XCTAssertEqual(frames[2].pcm.first, 0)
        XCTAssertEqual(frames[2].pcm.last, 1)
    }

    func testNoDriftOverAnHour() {
        var p = AudioPacketizer()
        var last: UInt64 = 0
        let start: UInt64 = 1_000_000
        var sent: UInt64 = 0
        for _ in 0 ..< (3600 * 48_000 / 1024) {
            let ts = start + sent * 1_000_000 / 48_000
            if let f = p.push([Int16](repeating: 0, count: 1024), timestampMicros: ts).last { last = f.timestampMicros }
            sent += 1024
        }
        let emitted = (sent / 480) - 1
        XCTAssertEqual(last, start + emitted * 10_000)
    }

    func testGapReanchorsAndDropsThePartialFrame() {
        var p = AudioPacketizer()
        XCTAssertEqual(p.push([Int16](repeating: 1, count: 500), timestampMicros: 1_000_000).count, 1)
        // 20 samples pending; the next buffer arrives 50 ms late.
        let frames = p.push([Int16](repeating: 2, count: 480), timestampMicros: 1_060_000)
        XCTAssertEqual(frames.count, 1)
        XCTAssertEqual(frames[0].timestampMicros, 1_060_000)
        XCTAssertTrue(frames[0].pcm.allSatisfy { $0 == 2 })
    }

    func testSmallJitterDoesNotReanchor() {
        var p = AudioPacketizer()
        _ = p.push([Int16](repeating: 0, count: 240), timestampMicros: 1_000_000)
        // 5 ms after start is expected; 2 ms early is inside one frame.
        let frames = p.push([Int16](repeating: 0, count: 240), timestampMicros: 1_003_000)
        XCTAssertEqual(frames.map(\.timestampMicros), [1_000_000])
    }

    func testStereoCountsPerChannel() {
        var p = AudioPacketizer(sampleRate: 48_000, channels: 2, frameDurationMicros: 10_000)
        let frames = p.push([Int16](repeating: 0, count: 960 * 2), timestampMicros: 0 + 1)
        XCTAssertEqual(frames.map(\.timestampMicros), [1, 10_001])
        XCTAssertEqual(frames[0].pcm.count, 960)
    }
}

final class H264AnnexBTests: XCTestCase {
    func testRewritesLengthPrefixes() {
        let avcc = Data([0, 0, 0, 2, 0x41, 0xAA, 0, 0, 0, 1, 0x06])
        XCTAssertEqual(H264AnnexB.fromLengthPrefixed(avcc), Data([0, 0, 0, 1, 0x41, 0xAA, 0, 0, 0, 1, 0x06]))
    }

    func testRejectsTruncatedInput() {
        XCTAssertNil(H264AnnexB.fromLengthPrefixed(Data([0, 0, 0, 9, 0x41])))
        XCTAssertNil(H264AnnexB.fromLengthPrefixed(Data([0, 0, 1])))
    }

    func testKeyframesGetParameterSets() {
        let idr = Data([0, 0, 0, 1, 0x65])
        let sps = Data([0x67, 1]), pps = Data([0x68, 2])
        XCTAssertEqual(H264AnnexB.accessUnit(lengthPrefixed: idr, keyframe: true, parameterSets: [sps, pps]),
                       Data([0, 0, 0, 1, 0x67, 1, 0, 0, 0, 1, 0x68, 2, 0, 0, 0, 1, 0x65]))
        XCTAssertEqual(H264AnnexB.accessUnit(lengthPrefixed: idr, keyframe: false, parameterSets: [sps, pps]),
                       Data([0, 0, 0, 1, 0x65]))
    }

    func testTwoByteLengths() {
        XCTAssertEqual(H264AnnexB.fromLengthPrefixed(Data([0, 1, 0x41]), lengthSize: 2), Data([0, 0, 0, 1, 0x41]))
    }
}

final class VesselSdpTests: XCTestCase {
    let describe = "v=0\r\na=x-ss-general.featureFlags:3 \r\na=x-vessel-general.featureFlags:65\r\n"
        + "a=x-vessel-camera.port:48011\r\nt=0 0\r\n"

    func testFindsAttributesAtLineStart() {
        var v: UInt32 = 0
        XCTAssertEqual(vs_sdp_find_uint(describe, "x-vessel-general.featureFlags", &v), 1)
        XCTAssertEqual(v, 65)
        XCTAssertEqual(vs_sdp_find_uint(describe, "x-vessel-camera.port", &v), 1)
        XCTAssertEqual(v, 48011)
        XCTAssertEqual(vs_sdp_find_uint(describe, "general.featureFlags", &v), 0)
        XCTAssertEqual(vs_sdp_find_uint("a=x:99999999999\r\n", "x", &v), 0)
    }

    func testRecordsHostOffer() {
        vs_rtsp_record_describe(describe)
        XCTAssertEqual(HostCameraOffer.current(), HostCameraOffer(port: 48011))
        vs_rtsp_record_describe("v=0\r\na=x-vessel-general.featureFlags:1\r\na=x-vessel-camera.port:48011\r\n")
        XCTAssertNil(HostCameraOffer.current(), "port without the flag is not an offer")
        vs_rtsp_reset_host()
        XCTAssertNil(HostCameraOffer.current())
    }

    func testAnnounceGetsTheClientMaskBeforeTheTail() {
        let sdp = "v=0\r\na=x-nv-general.featureFlags:167 \r\nt=0 0\r\nm=video 47998  \r\n"
        var len: Int32 = 0
        let out = sdp.withCString { vs_sdp_insert_attribute($0, Int32(strlen($0)), "x-vessel-general.featureFlags", "64", &len) }
        XCTAssertNotNil(out)
        let s = String(cString: out!)
        vs_free(out)
        XCTAssertEqual(s, "v=0\r\na=x-nv-general.featureFlags:167 \r\na=x-vessel-general.featureFlags:64 \r\nt=0 0\r\nm=video 47998  \r\n")
        XCTAssertEqual(Int(len), s.utf8.count)
    }
}
