// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import CoreMedia
import Foundation

/// Annex B helpers. Hosts send start-code delimited NAL units; CoreMedia
/// wants length-prefixed units plus a format description built from the
/// parameter sets.
public enum AnnexB {
    /// Splits on 3- or 4-byte start codes and returns the NAL payloads.
    public static func nalUnits(_ data: Data) -> [Data] {
        let bytes = [UInt8](data)
        var starts: [(Int, Int)] = [] // (startCodeIndex, payloadIndex)
        var i = 0
        while i + 2 < bytes.count {
            if bytes[i] == 0, bytes[i + 1] == 0 {
                if bytes[i + 2] == 1 { starts.append((i, i + 3)); i += 3; continue }
                if i + 3 < bytes.count, bytes[i + 2] == 0, bytes[i + 3] == 1 { starts.append((i, i + 4)); i += 4; continue }
            }
            i += 1
        }
        var out: [Data] = []
        for (n, s) in starts.enumerated() {
            let end = n + 1 < starts.count ? starts[n + 1].0 : bytes.count
            if end > s.1 { out.append(Data(bytes[s.1..<end])) }
        }
        return out
    }

    /// Converts Annex B to 4-byte big-endian length prefixes (AVCC/HVCC).
    public static func toLengthPrefixed(_ data: Data) -> Data {
        var out = Data(capacity: data.count + 16)
        for nal in nalUnits(data) {
            var len = UInt32(nal.count).bigEndian
            withUnsafeBytes(of: &len) { out.append(contentsOf: $0) }
            out.append(nal)
        }
        return out
    }
}

public enum SampleBufferBuilder {
    /// For AV1 the sequence header travels inside the keyframe, so `picture`
    /// is read instead of `parameterSets`.
    public static func formatDescription(codec: VideoCodec, parameterSets: [Data], picture: Data = Data()) -> CMVideoFormatDescription? {
        if case .av1 = codec { return AV1.formatDescription(frame: picture) }
        let nals = parameterSets.flatMap { AnnexB.nalUnits($0) }
        guard !nals.isEmpty else { return nil }
        var desc: CMFormatDescription?
        let status: OSStatus = withPointers(nals) { ptrs, sizes in
            switch codec {
            case .h264:
                return CMVideoFormatDescriptionCreateFromH264ParameterSets(
                    allocator: kCFAllocatorDefault, parameterSetCount: nals.count,
                    parameterSetPointers: ptrs, parameterSetSizes: sizes,
                    nalUnitHeaderLength: 4, formatDescriptionOut: &desc)
            case .hevc:
                return CMVideoFormatDescriptionCreateFromHEVCParameterSets(
                    allocator: kCFAllocatorDefault, parameterSetCount: nals.count,
                    parameterSetPointers: ptrs, parameterSetSizes: sizes,
                    nalUnitHeaderLength: 4, extensions: nil, formatDescriptionOut: &desc)
            case .av1, .unsupported:
                return -1
            }
        }
        return status == noErr ? desc : nil
    }

    /// Wraps one access unit. Marked display-immediately because the stream
    /// is live: presentation timing belongs to the host, not the layer.
    public static func sampleBuffer(picture: Data, format: CMVideoFormatDescription, codec: VideoCodec = .h264) -> CMSampleBuffer? {
        let avcc: Data
        if case .av1 = codec { avcc = picture } else { avcc = AnnexB.toLengthPrefixed(picture) }
        var block: CMBlockBuffer?
        guard CMBlockBufferCreateWithMemoryBlock(
            allocator: kCFAllocatorDefault, memoryBlock: nil, blockLength: avcc.count,
            blockAllocator: kCFAllocatorDefault, customBlockSource: nil, offsetToData: 0,
            dataLength: avcc.count, flags: 0, blockBufferOut: &block) == noErr, let block else { return nil }
        let copied = avcc.withUnsafeBytes {
            CMBlockBufferReplaceDataBytes(with: $0.baseAddress!, blockBuffer: block, offsetIntoDestination: 0, dataLength: avcc.count)
        }
        guard copied == noErr else { return nil }
        var sample: CMSampleBuffer?
        var size = avcc.count
        guard CMSampleBufferCreateReady(
            allocator: kCFAllocatorDefault, dataBuffer: block, formatDescription: format,
            sampleCount: 1, sampleTimingEntryCount: 0, sampleTimingArray: nil,
            sampleSizeEntryCount: 1, sampleSizeArray: &size, sampleBufferOut: &sample) == noErr,
            let sample else { return nil }
        if let attachments = CMSampleBufferGetSampleAttachmentsArray(sample, createIfNecessary: true),
           CFArrayGetCount(attachments) > 0 {
            let dict = unsafeBitCast(CFArrayGetValueAtIndex(attachments, 0), to: CFMutableDictionary.self)
            CFDictionarySetValue(dict, Unmanaged.passUnretained(kCMSampleAttachmentKey_DisplayImmediately).toOpaque(),
                                 Unmanaged.passUnretained(kCFBooleanTrue).toOpaque())
        }
        return sample
    }

    private static func withPointers<R>(_ datas: [Data], _ body: (UnsafePointer<UnsafePointer<UInt8>>, UnsafePointer<Int>) -> R) -> R {
        let buffers = datas.map { d -> UnsafeMutablePointer<UInt8> in
            let p = UnsafeMutablePointer<UInt8>.allocate(capacity: d.count)
            d.copyBytes(to: p, count: d.count)
            return p
        }
        defer { buffers.forEach { $0.deallocate() } }
        let ptrs = buffers.map { UnsafePointer($0) }
        let sizes = datas.map(\.count)
        return ptrs.withUnsafeBufferPointer { p in sizes.withUnsafeBufferPointer { s in body(p.baseAddress!, s.baseAddress!) } }
    }
}
