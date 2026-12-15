// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import Foundation
import VideoToolbox

/// The little of AV1 the client has to understand: find the sequence header
/// in a keyframe and turn it into the `av1C` box CoreMedia needs for a
/// format description. Frames themselves go to the decoder untouched, as the
/// low-overhead OBU stream the host sends.
public enum AV1 {
    public struct SequenceHeader: Equatable, Sendable {
        public var profile: Int
        public var level: Int
        public var tier: Int
        public var highBitDepth: Bool
        public var twelveBit: Bool
        public var monochrome: Bool
        public var subsamplingX: Bool
        public var subsamplingY: Bool
        public var chromaSamplePosition: Int
        public var maxWidth: Int
        public var maxHeight: Int
    }

    static let obuSequenceHeader = 1

    /// Hardware decode only: a software AV1 path cannot keep up with a desktop stream.
    public static var hardwareDecodeSupported: Bool {
        VTIsHardwareDecodeSupported(kCMVideoCodecType_AV1)
    }

    /// Returns the first sequence header OBU (header included) and its payload.
    static func findSequenceHeader(_ data: Data) -> (obu: Data, payload: Data)? {
        let b = [UInt8](data)
        var i = 0
        while i < b.count {
            let start = i
            let header = b[i]
            let type = Int(header >> 3) & 0xF
            let hasExtension = header & 0x04 != 0
            let hasSize = header & 0x02 != 0
            i += hasExtension ? 2 : 1
            var size = b.count - i
            if hasSize {
                guard let (v, n) = leb128(b, at: i) else { return nil }
                size = v; i += n
            }
            guard size >= 0, i + size <= b.count else { return nil }
            if type == obuSequenceHeader {
                return (Data(b[start..<(i + size)]), Data(b[i..<(i + size)]))
            }
            i += size
        }
        return nil
    }

    static func leb128(_ b: [UInt8], at start: Int) -> (Int, Int)? {
        var value = 0
        for n in 0..<8 {
            guard start + n < b.count else { return nil }
            let byte = b[start + n]
            value |= Int(byte & 0x7F) << (7 * n)
            if byte & 0x80 == 0 { return (value, n + 1) }
        }
        return nil
    }

    /// Parses sequence_header_obu() as far as color_config (AV1 spec 5.5).
    public static func parseSequenceHeader(_ payload: Data) -> SequenceHeader? {
        var r = BitReader(payload)
        guard let profile = r.bits(3) else { return nil }
        _ = r.bit() // still_picture
        guard let reduced = r.bit() else { return nil }
        var level = 0, tier = 0
        var decoderModelInfo = false, bufferDelayLength = 0
        if reduced {
            level = r.bits(5) ?? 0
        } else {
            if r.bit() == true { // timing_info_present_flag
                r.skip(64)
                if r.bit() == true { _ = r.uvlc() } // equal_picture_interval
                decoderModelInfo = r.bit() ?? false
                if decoderModelInfo {
                    bufferDelayLength = (r.bits(5) ?? 0) + 1
                    r.skip(32 + 5 + 5)
                }
            }
            let initialDisplayDelay = r.bit() ?? false
            let count = (r.bits(5) ?? 0) + 1
            for op in 0..<count {
                r.skip(12)
                let l = r.bits(5) ?? 0
                let t = l > 7 ? (r.bits(1) ?? 0) : 0
                if op == 0 { level = l; tier = t }
                if decoderModelInfo, r.bit() == true { r.skip(2 * bufferDelayLength + 1) }
                if initialDisplayDelay, r.bit() == true { r.skip(4) }
            }
        }
        guard let wBits = r.bits(4), let hBits = r.bits(4),
              let w = r.bits(wBits + 1), let h = r.bits(hBits + 1) else { return nil }
        if !reduced, r.bit() == true { r.skip(4 + 3) } // frame_id_numbers_present_flag
        r.skip(3) // use_128x128_superblock, enable_filter_intra, enable_intra_edge_filter
        if !reduced {
            r.skip(4) // interintra, masked compound, warped motion, dual filter
            let orderHint = r.bit() ?? false
            if orderHint { r.skip(2) } // jnt_comp, ref_frame_mvs
            var forceScreenContent = 2
            if r.bit() == false { forceScreenContent = r.bits(1) ?? 0 }
            if forceScreenContent > 0, r.bit() == false { r.skip(1) }
            if orderHint { r.skip(3) }
        }
        r.skip(3) // superres, cdef, restoration

        // color_config()
        let high = r.bit() ?? false
        var twelve = false
        if profile == 2 && high { twelve = r.bit() ?? false }
        let mono = profile == 1 ? false : (r.bit() ?? false)
        var cp = 2, tc = 2, mc = 2
        if r.bit() == true {
            cp = r.bits(8) ?? 2; tc = r.bits(8) ?? 2; mc = r.bits(8) ?? 2
        }
        var sx = true, sy = true, csp = 0
        if mono {
            r.skip(1)
        } else if cp == 1 && tc == 13 && mc == 0 {
            sx = false; sy = false
        } else {
            r.skip(1) // color_range
            switch profile {
            case 0: sx = true; sy = true
            case 1: sx = false; sy = false
            default:
                if twelve {
                    sx = r.bit() ?? false
                    sy = sx ? (r.bit() ?? false) : false
                } else {
                    sx = true; sy = false
                }
            }
            if sx && sy { csp = r.bits(2) ?? 0 }
        }
        guard !r.overrun else { return nil }
        return SequenceHeader(profile: profile, level: level, tier: tier, highBitDepth: high, twelveBit: twelve,
                              monochrome: mono, subsamplingX: sx, subsamplingY: sy, chromaSamplePosition: csp,
                              maxWidth: w + 1, maxHeight: h + 1)
    }

    /// AV1CodecConfigurationRecord: four fixed bytes, then the sequence header OBU.
    public static func av1C(_ s: SequenceHeader, sequenceHeaderOBU: Data) -> Data {
        var d = Data([0x81, UInt8((s.profile << 5) | (s.level & 0x1F))])
        var b: UInt8 = UInt8(s.tier << 7)
        if s.highBitDepth { b |= 0x40 }
        if s.twelveBit { b |= 0x20 }
        if s.monochrome { b |= 0x10 }
        if s.subsamplingX { b |= 0x08 }
        if s.subsamplingY { b |= 0x04 }
        b |= UInt8(s.chromaSamplePosition & 0x3)
        d.append(b)
        d.append(0)
        d.append(sequenceHeaderOBU)
        return d
    }

    public static func formatDescription(frame: Data) -> CMVideoFormatDescription? {
        guard let (obu, payload) = findSequenceHeader(frame), let seq = parseSequenceHeader(payload) else { return nil }
        let atoms: [CFString: Any] = ["av1C" as CFString: av1C(seq, sequenceHeaderOBU: obu)]
        let ext: [CFString: Any] = [kCMFormatDescriptionExtension_SampleDescriptionExtensionAtoms: atoms]
        var desc: CMVideoFormatDescription?
        let status = CMVideoFormatDescriptionCreate(
            allocator: kCFAllocatorDefault, codecType: kCMVideoCodecType_AV1,
            width: Int32(seq.maxWidth), height: Int32(seq.maxHeight),
            extensions: ext as CFDictionary, formatDescriptionOut: &desc)
        return status == noErr ? desc : nil
    }
}

struct BitReader {
    private let bytes: [UInt8]
    private var pos = 0
    private(set) var overrun = false

    init(_ data: Data) { bytes = [UInt8](data) }

    mutating func bit() -> Bool? {
        guard pos < bytes.count * 8 else { overrun = true; return nil }
        let v = bytes[pos >> 3] >> (7 - UInt8(pos & 7)) & 1
        pos += 1
        return v == 1
    }

    mutating func bits(_ n: Int) -> Int? {
        var v = 0
        for _ in 0..<n {
            guard let b = bit() else { return nil }
            v = (v << 1) | (b ? 1 : 0)
        }
        return v
    }

    mutating func skip(_ n: Int) { pos += n; if pos > bytes.count * 8 { overrun = true } }

    mutating func uvlc() -> Int? {
        var zeros = 0
        while let b = bit(), !b { zeros += 1; if zeros >= 32 { return nil } }
        return zeros == 0 ? 0 : (bits(zeros) ?? 0) + (1 << zeros) - 1
    }
}
