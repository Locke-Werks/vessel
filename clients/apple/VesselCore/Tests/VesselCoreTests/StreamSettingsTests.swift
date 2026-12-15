// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import XCTest
@testable import VesselCore

final class EncoderOverridesQueryTests: XCTestCase {
    func testHostDefaultsSendNothing() {
        let o = EncoderOverrides()
        XCTAssertTrue(o.isEmpty)
        XCTAssertEqual(o.queryString, "")
    }

    func testOnlySetKeysAreSent() {
        let o = EncoderOverrides(rateControl: .vbr, vbvPercent: 100)
        XCTAssertEqual(o.queryString, "&vs_rc=vbr&vs_vbv=100")
    }

    func testAllKeysInContractOrder() {
        let o = EncoderOverrides(rateControl: .cbr, preset: 4, gop: 0, twoPass: .quarter,
                                 adaptiveQuantization: true, vbvPercent: 200, slices: 2, minQP: 0)
        XCTAssertEqual(o.queryString,
                       "&vs_rc=cbr&vs_preset=4&vs_gop=0&vs_twopass=quarter&vs_aq=1&vs_vbv=200&vs_slices=2&vs_minqp=0")
    }

    func testAQOffIsSentAsZero() {
        XCTAssertEqual(EncoderOverrides(adaptiveQuantization: false).queryString, "&vs_aq=0")
    }

    func testValuesAreClampedToContractRanges() {
        let low = EncoderOverrides(preset: 0, gop: -5, vbvPercent: 10, slices: 0, minQP: -1)
        XCTAssertEqual(low.queryString, "&vs_preset=1&vs_gop=0&vs_vbv=50&vs_slices=1&vs_minqp=0")
        let high = EncoderOverrides(preset: 99, vbvPercent: 1000, slices: 16, minQP: 80)
        XCTAssertEqual(high.queryString, "&vs_preset=7&vs_vbv=400&vs_slices=4&vs_minqp=51")
    }

    func testPercentEncoding() {
        XCTAssertEqual(QueryEncoding.encode("vbr"), "vbr")
        XCTAssertEqual(QueryEncoding.encode("a b&c=d/e?"), "a%20b%26c%3Dd%2Fe%3F")
        XCTAssertEqual(QueryEncoding.encode("-._~"), "-._~")
        XCTAssertEqual(QueryEncoding.encode("é"), "%C3%A9")
    }

    func testLaunchQueryCarriesOverridesLast() {
        let r = HostClient.LaunchRequest(appId: 7, width: 1920, height: 1080, fps: 60, hdr: false,
                                         surroundAudioInfo: 0, riKey: Data(count: 16), riKeyId: 1,
                                         extraQuery: EncoderOverrides(preset: 1).queryString)
        XCTAssertTrue(HostClient.launchQuery(r, resume: false).hasPrefix("&appid=7&mode=1920x1080x60"))
        XCTAssertFalse(HostClient.launchQuery(r, resume: true).contains("appid"))
        XCTAssertEqual(r.extraQuery, "&vs_preset=1")
    }
}

final class StreamSettingsTests: XCTestCase {
    private var auto: StreamConfig {
        var c = StreamConfig()
        c.width = 3024; c.height = 1890; c.fps = 120; c.allowHDR = true
        return c
    }

    func testDefaultsKeepAutomaticConfig() {
        let cfg = StreamSettings().resolve(over: auto, av1Decodable: true, hostEncoderOptions: true)
        XCTAssertEqual(cfg.width, 3024)
        XCTAssertEqual(cfg.height, 1890)
        XCTAssertEqual(cfg.fps, 120)
        XCTAssertEqual(cfg.bitrateKbps, StreamConfig().bitrateKbps)
        XCTAssertTrue(cfg.allowHDR)
        XCTAssertTrue(cfg.fullChroma)
        XCTAssertFalse(cfg.fullRange)
        XCTAssertEqual(cfg.codec, .auto)
        XCTAssertEqual(cfg.encoderQuery, "")
    }

    func testPresetApplies() {
        let cfg = StreamPreset.lowBandwidth.settings.resolve(over: auto, av1Decodable: false, hostEncoderOptions: true)
        XCTAssertEqual(cfg.width, 1920)
        XCTAssertEqual(cfg.height, 1080)
        XCTAssertEqual(cfg.fps, 60)
        XCTAssertEqual(cfg.bitrateKbps, 15_000)
        XCTAssertEqual(cfg.codec, .hevc)
        XCTAssertFalse(cfg.fullChroma)
        XCTAssertEqual(cfg.encoderQuery, "&vs_rc=vbr&vs_preset=4&vs_vbv=100")
    }

    func testEncoderKeysDroppedWhenHostLacksOptions() {
        let cfg = StreamPreset.weakGPU.settings.resolve(over: auto, av1Decodable: true, hostEncoderOptions: false)
        XCTAssertEqual(cfg.encoderQuery, "")
    }

    func testAV1FallsBackWithoutDecoder() {
        var s = StreamSettings(); s.codec = .av1
        XCTAssertEqual(s.resolve(over: auto, av1Decodable: false, hostEncoderOptions: false).codec, .auto)
        XCTAssertEqual(s.resolve(over: auto, av1Decodable: true, hostEncoderOptions: false).codec, .av1)
    }

    func testHDRNeedsDisplay() {
        var noHDR = auto; noHDR.allowHDR = false
        XCTAssertFalse(StreamSettings().resolve(over: noHDR, av1Decodable: false, hostEncoderOptions: false).allowHDR)
        var off = StreamSettings(); off.hdr = false
        XCTAssertFalse(off.resolve(over: auto, av1Decodable: false, hostEncoderOptions: false).allowHDR)
    }

    func testClampsAndEvensResolution() {
        var s = StreamSettings(); s.width = 1921; s.height = 99_999; s.bitrateKbps = 1
        let cfg = s.resolve(over: auto, av1Decodable: false, hostEncoderOptions: false)
        XCTAssertEqual(cfg.width, 1920)
        XCTAssertEqual(cfg.height, 4320)
        XCTAssertEqual(cfg.bitrateKbps, StreamSettings.bitrateRangeKbps.lowerBound)
    }

    func testPresetMatchingMarksEditsCustom() {
        XCTAssertEqual(StreamPreset.matching(StreamSettings()), .hostDefaults)
        var s = StreamPreset.weakGPU.settings
        XCTAssertEqual(StreamPreset.matching(s), .weakGPU)
        s.encoder.slices = 2
        XCTAssertNil(StreamPreset.matching(s))
    }

    func testStorePersistsPerHostAndResets() throws {
        let suite = "vessel.tests.\(UUID().uuidString)"
        let defaults = try XCTUnwrap(UserDefaults(suiteName: suite))
        defer { defaults.removePersistentDomain(forName: suite) }
        let store = StreamSettingsStore(defaults: defaults)
        store.save(StreamPreset.lowBandwidth.settings, for: "HOST-A")
        XCTAssertEqual(store.settings(for: "HOST-A"), StreamPreset.lowBandwidth.settings)
        XCTAssertEqual(store.settings(for: "HOST-B"), StreamSettings())
        store.save(StreamSettings(), for: "HOST-A")
        XCTAssertEqual(store.settings(for: "HOST-A"), StreamSettings())
        XCTAssertTrue(store.askBeforeConnect("HOST-A"))
        store.setAskBeforeConnect(false, for: "HOST-A")
        XCTAssertFalse(store.askBeforeConnect("HOST-A"))
    }
}

final class VideoFormatPlanTests: XCTestCase {
    private func info(_ scm: Int) -> ServerInfo { var i = ServerInfo(); i.serverCodecModeSupport = scm; return i }
    private let all = 0x0003_0301 // H.264, HEVC, Main10, AV1 Main8 and Main10

    func testAutoMatchesPreviousBehaviour() {
        var c = StreamConfig(); c.allowHDR = true
        let p = StreamSession.videoFormats(config: c, serverInfo: info(all), appHDR: true)
        XCTAssertTrue(p.hdr)
        XCTAssertEqual(p.formats, 0x0F01) // H.264, HEVC, Main10, RExt 8 and 10 4:4:4
    }

    func testH264OnlyOffersH264() {
        var c = StreamConfig(); c.codec = .h264; c.allowHDR = true
        let p = StreamSession.videoFormats(config: c, serverInfo: info(all), appHDR: true)
        XCTAssertEqual(p.formats, 0x1)
        XCTAssertFalse(p.hdr)
    }

    func testChroma420DropsRExt() {
        var c = StreamConfig(); c.fullChroma = false
        XCTAssertEqual(StreamSession.videoFormats(config: c, serverInfo: info(all), appHDR: false).formats, 0x101)
    }

    func testAV1NeedsDecoderAndHost() {
        var c = StreamConfig(); c.codec = .av1; c.fullChroma = false
        XCTAssertEqual(StreamSession.videoFormats(config: c, serverInfo: info(all), appHDR: false).formats, 0x101)
        c.av1Decodable = true
        XCTAssertEqual(StreamSession.videoFormats(config: c, serverInfo: info(all), appHDR: false).formats, 0x1101)
        XCTAssertEqual(StreamSession.videoFormats(config: c, serverInfo: info(0x301), appHDR: false).formats, 0x101)
    }

    func testColorSpace() {
        XCTAssertEqual(StreamSession.colorSpace(.auto, hdr: false), 1)
        XCTAssertEqual(StreamSession.colorSpace(.auto, hdr: true), 2)
        XCTAssertEqual(StreamSession.colorSpace(.rec601, hdr: true), 0)
    }
}

final class ServerInfoEncoderOptionsTests: XCTestCase {
    func testParsesVesselEncoderOptions() throws {
        let xml = #"<root status_code="200"><hostname>h</hostname><VesselEncoderOptions>1</VesselEncoderOptions><ServerCodecModeSupport>196865</ServerCodecModeSupport></root>"#
        let info = try ServerInfo.parse(Data(xml.utf8))
        XCTAssertTrue(info.vesselEncoderOptions)
        XCTAssertTrue(info.supportsAV1)
        XCTAssertTrue(info.supportsAV1Main10)
    }

    func testAbsentOrZeroMeansUnsupported() throws {
        let absent = try ServerInfo.parse(Data(#"<root status_code="200"><hostname>h</hostname></root>"#.utf8))
        XCTAssertFalse(absent.vesselEncoderOptions)
        XCTAssertFalse(absent.supportsAV1)
        let zero = try ServerInfo.parse(Data(#"<root status_code="200"><VesselEncoderOptions>0</VesselEncoderOptions></root>"#.utf8))
        XCTAssertFalse(zero.vesselEncoderOptions)
    }
}

final class AV1Tests: XCTestCase {
    /// Writes bits MSB first, for building sequence headers by hand.
    private struct Bits {
        var bytes: [UInt8] = []
        var n = 0
        mutating func put(_ v: Int, _ count: Int) {
            for i in stride(from: count - 1, through: 0, by: -1) {
                if n % 8 == 0 { bytes.append(0) }
                if (v >> i) & 1 == 1 { bytes[bytes.count - 1] |= UInt8(0x80 >> (n % 8)) }
                n += 1
            }
        }
    }

    /// Main profile, level 8 (4.0), 1920x1080, 8-bit 4:2:0, no timing info.
    private func sequenceHeaderPayload() -> Data {
        var b = Bits()
        b.put(0, 3); b.put(0, 1); b.put(0, 1)       // profile, still_picture, reduced
        b.put(0, 1); b.put(0, 1)                    // timing_info, initial_display_delay
        b.put(0, 5)                                 // operating_points_cnt_minus_1
        b.put(0, 12); b.put(8, 5)                   // idc, seq_level_idx (no tier: <= 7 is false, 8 > 7)
        b.put(0, 1)                                 // seq_tier
        b.put(10, 4); b.put(10, 4)                  // width and height bits minus 1
        b.put(1919, 11); b.put(1079, 11)
        b.put(0, 1)                                 // frame_id_numbers_present
        b.put(0, 3)                                 // 128x128, filter_intra, intra_edge
        b.put(0, 4)                                 // compound and motion tools
        b.put(1, 1); b.put(0, 2)                    // enable_order_hint, jnt_comp, ref_frame_mvs
        b.put(1, 1)                                 // seq_choose_screen_content_tools
        b.put(1, 1)                                 // seq_choose_integer_mv
        b.put(6, 3)                                 // order_hint_bits_minus_1
        b.put(0, 3)                                 // superres, cdef, restoration
        b.put(0, 1); b.put(0, 1); b.put(0, 1)       // high_bitdepth, mono, color_description
        b.put(0, 1); b.put(0, 2)                    // color_range, chroma_sample_position
        b.put(1, 1)                                 // film_grain_params_present
        return Data(b.bytes)
    }

    func testParsesSequenceHeader() throws {
        let seq = try XCTUnwrap(AV1.parseSequenceHeader(sequenceHeaderPayload()))
        XCTAssertEqual(seq.profile, 0)
        XCTAssertEqual(seq.level, 8)
        XCTAssertEqual(seq.maxWidth, 1920)
        XCTAssertEqual(seq.maxHeight, 1080)
        XCTAssertFalse(seq.highBitDepth)
        XCTAssertTrue(seq.subsamplingX)
        XCTAssertTrue(seq.subsamplingY)
    }

    func testFindsSequenceHeaderAfterTemporalDelimiter() throws {
        let payload = sequenceHeaderPayload()
        var frame = Data([0x12, 0x00])                       // temporal delimiter, size 0
        let obu = Data([0x0A, UInt8(payload.count)]) + payload  // type 1, has_size
        frame.append(obu)
        frame.append(contentsOf: [0x32, 0x01, 0xFF])           // a frame OBU after it
        let found = try XCTUnwrap(AV1.findSequenceHeader(frame))
        XCTAssertEqual(found.obu, obu)
        XCTAssertEqual(found.payload, payload)

        let seq = try XCTUnwrap(AV1.parseSequenceHeader(found.payload))
        let box = AV1.av1C(seq, sequenceHeaderOBU: found.obu)
        XCTAssertEqual(Array(box.prefix(4)), [0x81, 0x08, 0x0C, 0x00])
        XCTAssertEqual(box.dropFirst(4), obu)
    }

    func testTruncatedInputIsRejected() {
        XCTAssertNil(AV1.findSequenceHeader(Data([0x0A, 0x40, 0x00])))
        XCTAssertNil(AV1.parseSequenceHeader(Data([0x00])))
    }
}
