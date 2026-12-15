// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import Foundation

/// Codec the client asks for first. The host still decides from what both
/// sides support, so every preference keeps H.264 as the last resort.
public enum CodecPreference: String, Codable, CaseIterable, Sendable {
    case auto, h264, hevc, av1
}

public enum ColorSpaceChoice: String, Codable, CaseIterable, Sendable {
    case auto, rec601, rec709, rec2020
}

/// Vessel encoder overrides, carried as `vs_*` query parameters on /launch
/// and /resume (docs/PROTOCOL.md). A nil field is "host default" and puts
/// nothing on the wire, so a host that predates a key never sees it.
public struct EncoderOverrides: Codable, Equatable, Sendable {
    public enum RateControl: String, Codable, CaseIterable, Sendable { case cbr, vbr }
    public enum TwoPass: String, Codable, CaseIterable, Sendable { case off, quarter, full }

    public static let presetRange = 1...7
    public static let gopRange = 0...100_000
    public static let vbvRange = 50...400
    public static let slicesRange = 1...4
    public static let minQPRange = 0...51

    public var rateControl: RateControl?
    /// 1 fastest, 7 best quality.
    public var preset: Int?
    /// Frames between keyframes, 0 for infinite.
    public var gop: Int?
    public var twoPass: TwoPass?
    public var adaptiveQuantization: Bool?
    /// VBV buffer as a percentage of the average frame size.
    public var vbvPercent: Int?
    public var slices: Int?
    /// 0 asks the host to leave the floor unset.
    public var minQP: Int?

    public init(rateControl: RateControl? = nil, preset: Int? = nil, gop: Int? = nil, twoPass: TwoPass? = nil,
                adaptiveQuantization: Bool? = nil, vbvPercent: Int? = nil, slices: Int? = nil, minQP: Int? = nil) {
        self.rateControl = rateControl; self.preset = preset; self.gop = gop; self.twoPass = twoPass
        self.adaptiveQuantization = adaptiveQuantization; self.vbvPercent = vbvPercent
        self.slices = slices; self.minQP = minQP
    }

    public var isEmpty: Bool { queryItems.isEmpty }

    /// Key and value pairs in a fixed order, clamped to the contract ranges.
    public var queryItems: [(key: String, value: String)] {
        var out: [(String, String)] = []
        if let rateControl { out.append(("vs_rc", rateControl.rawValue)) }
        if let preset { out.append(("vs_preset", String(preset.clamped(to: Self.presetRange)))) }
        if let gop { out.append(("vs_gop", String(gop.clamped(to: Self.gopRange)))) }
        if let twoPass { out.append(("vs_twopass", twoPass.rawValue)) }
        if let adaptiveQuantization { out.append(("vs_aq", adaptiveQuantization ? "1" : "0")) }
        if let vbvPercent { out.append(("vs_vbv", String(vbvPercent.clamped(to: Self.vbvRange)))) }
        if let slices { out.append(("vs_slices", String(slices.clamped(to: Self.slicesRange)))) }
        if let minQP { out.append(("vs_minqp", String(minQP.clamped(to: Self.minQPRange)))) }
        return out
    }

    /// Ready to append to an existing query: each pair is prefixed with `&`,
    /// and the result is empty when every field is at the host default.
    public var queryString: String {
        queryItems.map { "&\(QueryEncoding.encode($0.key))=\(QueryEncoding.encode($0.value))" }.joined()
    }
}

public enum QueryEncoding {
    private static let unreserved: CharacterSet = {
        var s = CharacterSet()
        s.insert(charactersIn: "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~")
        return s
    }()

    /// RFC 3986 unreserved characters pass; everything else is percent-encoded.
    public static func encode(_ s: String) -> String {
        s.addingPercentEncoding(withAllowedCharacters: unreserved) ?? ""
    }
}

/// Per-host stream settings chosen before connecting. Every field defaults
/// to the behaviour the client had before these settings existed: nil means
/// "work it out from the display and host as before".
public struct StreamSettings: Codable, Equatable, Sendable {
    public static let bitrateRangeKbps = 2_000...150_000
    public static let fpsChoices = [30, 60, 90, 120]

    /// Nil fits the stream to the panel.
    public var width: Int?
    public var height: Int?
    /// Nil follows the display refresh rate.
    public var fps: Int?
    /// Nil uses the automatic bitrate.
    public var bitrateKbps: Int?
    public var codec: CodecPreference = .auto
    /// 4:4:4 keeps thin text and colour edges sharp; 4:2:0 is cheaper to
    /// encode and decode. Applies to HEVC; H.264 and AV1 stay 4:2:0.
    public var fullChroma = true
    public var hdr = true
    public var fullRange = false
    public var colorSpace: ColorSpaceChoice = .auto
    public var encoder = EncoderOverrides()

    public init() {}

    public var hasFixedResolution: Bool { width != nil && height != nil }

    /// Applies these settings over the automatic configuration the client
    /// computed from the display. `av1Decodable` gates AV1 on the decoder;
    /// `hostEncoderOptions` drops the `vs_*` keys for hosts that did not
    /// advertise them.
    public func resolve(over auto: StreamConfig, av1Decodable: Bool, hostEncoderOptions: Bool) -> StreamConfig {
        var cfg = auto
        if let width, let height {
            cfg.width = width.clamped(to: 320...7680) & ~1
            cfg.height = height.clamped(to: 240...4320) & ~1
        }
        if let fps { cfg.fps = fps.clamped(to: 10...240) }
        if let bitrateKbps { cfg.bitrateKbps = bitrateKbps.clamped(to: Self.bitrateRangeKbps) }
        cfg.codec = codec == .av1 && !av1Decodable ? .auto : codec
        cfg.av1Decodable = av1Decodable
        cfg.fullChroma = fullChroma
        cfg.allowHDR = auto.allowHDR && hdr
        cfg.fullRange = fullRange
        cfg.colorSpace = colorSpace
        cfg.encoderQuery = hostEncoderOptions ? encoder.queryString : ""
        return cfg
    }
}

public enum StreamPreset: String, CaseIterable, Sendable {
    case hostDefaults, lowBandwidth, weakGPU

    public var title: String {
        switch self {
        case .hostDefaults: "Host defaults"
        case .lowBandwidth: "Low bandwidth"
        case .weakGPU: "Weak GPU"
        }
    }

    public var summary: String {
        switch self {
        case .hostDefaults: "Fit to this display, automatic bitrate, host encoder settings."
        case .lowBandwidth: "1080p60 at 15 Mbps, HEVC 4:2:0, variable bitrate."
        case .weakGPU: "1080p60, H.264 4:2:0, fastest encoder preset, no two-pass or AQ."
        }
    }

    public var settings: StreamSettings {
        var s = StreamSettings()
        switch self {
        case .hostDefaults:
            break
        case .lowBandwidth:
            s.width = 1920; s.height = 1080; s.fps = 60
            s.bitrateKbps = 15_000
            s.codec = .hevc
            s.fullChroma = false
            s.encoder = EncoderOverrides(rateControl: .vbr, preset: 4, vbvPercent: 100)
        case .weakGPU:
            s.width = 1920; s.height = 1080; s.fps = 60
            s.codec = .h264
            s.fullChroma = false
            s.encoder = EncoderOverrides(preset: 1, twoPass: .off, adaptiveQuantization: false)
        }
        return s
    }

    /// The preset these settings equal, or nil once any field was edited.
    public static func matching(_ s: StreamSettings) -> StreamPreset? {
        allCases.first { $0.settings == s }
    }
}

/// Settings persisted per host, keyed by the host's unique id so a host
/// keeps them across address changes.
public struct StreamSettingsStore: @unchecked Sendable {
    private let defaults: UserDefaults
    private static let prefix = "streamSettings."
    private static let askPrefix = "streamSettingsAsk."

    public init(defaults: UserDefaults = .standard) { self.defaults = defaults }

    public func settings(for hostKey: String) -> StreamSettings {
        guard let data = defaults.data(forKey: Self.prefix + hostKey),
              let s = try? JSONDecoder().decode(StreamSettings.self, from: data) else { return StreamSettings() }
        return s
    }

    public func save(_ s: StreamSettings, for hostKey: String) {
        if s == StreamSettings() {
            defaults.removeObject(forKey: Self.prefix + hostKey)
        } else if let data = try? JSONEncoder().encode(s) {
            defaults.set(data, forKey: Self.prefix + hostKey)
        }
    }

    /// Whether the settings sheet opens before each connection to this host.
    public func askBeforeConnect(_ hostKey: String) -> Bool {
        defaults.object(forKey: Self.askPrefix + hostKey) as? Bool ?? true
    }

    public func setAskBeforeConnect(_ ask: Bool, for hostKey: String) {
        defaults.set(ask, forKey: Self.askPrefix + hostKey)
    }
}

extension Comparable {
    func clamped(to r: ClosedRange<Self>) -> Self { Swift.min(Swift.max(self, r.lowerBound), r.upperBound) }
}
