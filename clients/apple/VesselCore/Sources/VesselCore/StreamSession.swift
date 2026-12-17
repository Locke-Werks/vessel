// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import CMoonlight
import Foundation
import Security

/// Receives depacketized video. Called on moonlight-common-c's decoder
/// thread; implementations must not block for longer than a frame.
public protocol VideoSink: AnyObject {
    func setup(format: VideoCodec, width: Int, height: Int, fps: Int) -> Bool
    /// One access unit, Annex B, with parameter sets as separate NAL lists.
    func submit(frame: VideoFrame) -> Bool
    func stop()
}

/// Receives Opus packets. Called on the audio thread.
public protocol AudioSink: AnyObject {
    func setup(sampleRate: Int, channels: Int, streams: Int, coupledStreams: Int,
               samplesPerFrame: Int, mapping: [UInt8]) -> Bool
    func decodeAndPlay(_ packet: UnsafeRawBufferPointer?)
    func stop()
}

public enum VideoCodec: Sendable, Equatable {
    case h264
    case hevc(tenBit: Bool)
    case av1(tenBit: Bool)
    case unsupported(Int32)

    init(_ raw: Int32) {
        if raw & VIDEO_FORMAT_MASK_H264 != 0 { self = .h264 }
        else if raw & VIDEO_FORMAT_MASK_H265 != 0 { self = .hevc(tenBit: raw & VIDEO_FORMAT_MASK_10BIT != 0) }
        else if raw & VIDEO_FORMAT_MASK_AV1 != 0 { self = .av1(tenBit: raw & VIDEO_FORMAT_MASK_10BIT != 0) }
        else { self = .unsupported(raw) }
    }
}

public struct VideoFrame {
    public var frameNumber: Int
    public var isIDR: Bool
    public var hdrActive: Bool
    public var colorspace: UInt8
    /// VPS/SPS/PPS NAL units including start codes, IDR frames only.
    public var parameterSets: [Data]
    /// Picture data, Annex B.
    public var picture: Data
}

public enum StreamEvent: Sendable {
    case stageStarting(String)
    case stageFailed(String, Int)
    case started
    case terminated(Int)
    case statusPoor(Bool)
    case hdr(Bool)
}

public struct StreamConfig: Sendable {
    public var width = 2560
    public var height = 1440
    public var fps = 60
    public var bitrateKbps = 40_000
    public var allowHEVC = true
    public var allowHDR = false
    public var codec: CodecPreference = .auto
    /// Whether this Mac can decode AV1 in hardware; AV1 is never offered otherwise.
    public var av1Decodable = false
    public var fullChroma = true
    public var fullRange = false
    public var colorSpace: ColorSpaceChoice = .auto
    /// Vessel encoder overrides, already encoded, appended to /launch and /resume.
    public var encoderQuery = ""
    public var stereoOnly = true
    /// Vessel capability bits sent in the RTSP ANNOUNCE (docs/PROTOCOL.md section 2).
    public var vesselFeatureFlags: UInt32 = vesselFeatureCameraForwarding
    public init() {}
}

/// One streaming session. moonlight-common-c keeps its connection state in
/// globals, so only one session can exist per process; `StreamSession.active`
/// is the bridge the C callbacks use to find their Swift owner.
public final class StreamSession: @unchecked Sendable {
    nonisolated(unsafe) static weak var active: StreamSession?

    /// Serializes LiStartConnection and LiStopConnection. A connection that
    /// ended on its own (the Mac slept, the network dropped) still owns its
    /// receive threads and the library's globals until LiStopConnection runs;
    /// starting another over it left two sets of threads sharing one RTP
    /// queue, which freed buffers out from under each other.
    private static let lifecycle = NSLock()
    /// The session whose connection has been started and not yet stopped.
    nonisolated(unsafe) private static var connected: StreamSession?

    public weak var video: VideoSink?
    public weak var audio: AudioSink?
    public var onEvent: (@Sendable (StreamEvent) -> Void)?

    public let client: HostClient
    public let config: StreamConfig
    private var cStrings: [UnsafeMutablePointer<CChar>] = []

    public init(client: HostClient, config: StreamConfig) {
        self.client = client
        self.config = config
    }

    deinit { cStrings.forEach { free($0) } }

    private func keep(_ s: String) -> UnsafePointer<CChar> {
        let p = strdup(s)!
        cStrings.append(p)
        return UnsafePointer(p)
    }

    /// Launches `app` (or resumes the running one) and blocks the calling
    /// task until the connection is established or fails. Run off the main
    /// actor: LiStartConnection is synchronous and takes seconds.
    public func start(app: HostApp, serverInfo: ServerInfo) async throws {
        var riKey = Data(count: 16)
        _ = riKey.withUnsafeMutableBytes { SecRandomCopyBytes(kSecRandomDefault, 16, $0.baseAddress!) }
        var riKeyId: Int32 = 0
        _ = withUnsafeMutableBytes(of: &riKeyId) { SecRandomCopyBytes(kSecRandomDefault, 4, $0.baseAddress!) }

        let plan = Self.videoFormats(config: config, serverInfo: serverInfo, appHDR: app.hdrSupported)
        let hdr = plan.hdr
        let audioConfig = Self.audioConfiguration(channels: 2, mask: 0x3)
        let surroundInfo = (0x3 << 16) | 2

        let resume = serverInfo.currentGame != 0 && serverInfo.currentGame == app.id
        let sessionURL = try await client.launch(
            .init(appId: app.id, width: config.width, height: config.height, fps: config.fps,
                  hdr: hdr, surroundAudioInfo: surroundInfo, riKey: riKey, riKeyId: riKeyId,
                  extraQuery: config.encoderQuery),
            resume: resume)

        var server = SERVER_INFORMATION()
        LiInitializeServerInformation(&server)
        server.address = keep(client.host.address)
        server.serverInfoAppVersion = keep(serverInfo.appVersion)
        server.serverInfoGfeVersion = keep(serverInfo.gfeVersion)
        if let sessionURL { server.rtspSessionUrl = keep(sessionURL) }
        server.serverCodecModeSupport = Int32(serverInfo.serverCodecModeSupport)

        var stream = STREAM_CONFIGURATION()
        LiInitializeStreamConfiguration(&stream)
        stream.width = Int32(config.width)
        stream.height = Int32(config.height)
        stream.fps = Int32(config.fps)
        stream.bitrate = Int32(config.bitrateKbps)
        stream.packetSize = 1392
        stream.streamingRemotely = 2 // STREAM_CFG_AUTO
        stream.audioConfiguration = audioConfig
        stream.supportedVideoFormats = plan.formats
        stream.clientRefreshRateX100 = Int32(config.fps * 100)
        stream.colorSpace = Self.colorSpace(config.colorSpace, hdr: hdr)
        stream.colorRange = Int32(config.fullRange ? COLOR_RANGE_FULL : COLOR_RANGE_LIMITED)
        stream.encryptionFlags = Int32(bitPattern: UInt32(ENCFLG_AUDIO))
        riKey.withUnsafeBytes { src in
            withUnsafeMutableBytes(of: &stream.remoteInputAesKey) { $0.copyMemory(from: src) }
        }
        withUnsafeMutableBytes(of: &stream.remoteInputAesIv) { iv in
            iv.initializeMemory(as: UInt8.self, repeating: 0)
            let be = riKeyId.bigEndian
            withUnsafeBytes(of: be) { iv.copyMemory(from: $0) }
        }

        var cl = CONNECTION_LISTENER_CALLBACKS()
        LiInitializeConnectionCallbacks(&cl)
        cl.stageStarting = { stage in StreamSession.active?.emit(.stageStarting(String(cString: LiGetStageName(stage)))) }
        cl.stageFailed = { stage, err in StreamSession.active?.emit(.stageFailed(String(cString: LiGetStageName(stage)), Int(err))) }
        cl.connectionStarted = { StreamSession.active?.emit(.started) }
        cl.connectionTerminated = { err in
            guard let s = StreamSession.active else { return }
            // LiStopConnection joins the thread this callback runs on, so the
            // teardown has to happen elsewhere.
            DispatchQueue.global(qos: .userInitiated).async { s.stop() }
            s.emit(.terminated(Int(err)))
        }
        cl.connectionStatusUpdate = { s in StreamSession.active?.emit(.statusPoor(s == CONN_STATUS_POOR)) }
        cl.setHdrMode = { on in StreamSession.active?.emit(.hdr(on)) }

        var dr = DECODER_RENDERER_CALLBACKS()
        LiInitializeVideoCallbacks(&dr)
        dr.setup = { format, w, h, fps, _, _ in
            guard let v = StreamSession.active?.video else { return -1 }
            return v.setup(format: VideoCodec(format), width: Int(w), height: Int(h), fps: Int(fps)) ? 0 : -1
        }
        dr.stop = { StreamSession.active?.video?.stop() }
        dr.submitDecodeUnit = { du in
            guard let du, let v = StreamSession.active?.video else { return DR_OK }
            return v.submit(frame: StreamSession.frame(from: du.pointee)) ? DR_OK : DR_NEED_IDR
        }
        dr.capabilities = Int32(CAPABILITY_DIRECT_SUBMIT)

        var ar = AUDIO_RENDERER_CALLBACKS()
        LiInitializeAudioCallbacks(&ar)
        ar.`init` = { _, cfg, _, _ in
            guard let cfg, let a = StreamSession.active?.audio else { return -1 }
            let c = cfg.pointee
            let mapping = withUnsafeBytes(of: c.mapping) { Array($0.prefix(Int(c.channelCount))) }
            return a.setup(sampleRate: Int(c.sampleRate), channels: Int(c.channelCount), streams: Int(c.streams),
                           coupledStreams: Int(c.coupledStreams), samplesPerFrame: Int(c.samplesPerFrame),
                           mapping: mapping) ? 0 : -1
        }
        ar.stop = { StreamSession.active?.audio?.stop() }
        ar.decodeAndPlaySample = { data, len in
            guard let a = StreamSession.active?.audio else { return }
            if let data, len > 0 {
                a.decodeAndPlay(UnsafeRawBufferPointer(start: data, count: Int(len)))
            } else {
                a.decodeAndPlay(nil)
            }
        }
        ar.capabilities = Int32(CAPABILITY_DIRECT_SUBMIT)

        Self.lifecycle.lock()
        defer { Self.lifecycle.unlock() }
        if stopRequested { throw HostError.transport("cancelled") }
        // A previous connection whose termination has not been processed yet.
        if Self.connected != nil {
            LiStopConnection()
            Self.connected = nil
        }
        vs_rtsp_set_client_vessel_flags(config.vesselFeatureFlags)
        vs_rtsp_reset_host()
        StreamSession.active = self
        let rc = LiStartConnection(&server, &stream, &cl, &dr, &ar, nil, 0, nil, 0)
        if rc != 0 {
            StreamSession.active = nil
            throw HostError.transport("LiStartConnection returned \(rc)")
        }
        Self.connected = self
    }

    private var stopRequested = false

    /// The video formats offered to the host. moonlight-common-c picks AV1
    /// over HEVC over H.264 from whatever both sides support, so a
    /// preference is expressed by leaving the better codecs out.
    static func videoFormats(config: StreamConfig, serverInfo: ServerInfo, appHDR: Bool) -> (formats: Int32, hdr: Bool) {
        let hevc = config.allowHEVC && config.codec != .h264 && serverInfo.supportsHEVC
        let av1 = config.codec == .av1 && config.av1Decodable && serverInfo.supportsAV1
        let hdr = config.allowHDR && appHDR
            && ((hevc && serverInfo.supportsHEVCMain10) || (av1 && serverInfo.supportsAV1Main10))
        var formats = VIDEO_FORMAT_H264
        if hevc {
            formats |= VIDEO_FORMAT_H265
            if hdr { formats |= VIDEO_FORMAT_H265_MAIN10 }
            // Full-chroma HEVC: 4:2:0 visibly tints thin text and colour edges on a desktop.
            if config.fullChroma {
                formats |= VIDEO_FORMAT_H265_REXT8_444
                if hdr { formats |= VIDEO_FORMAT_H265_REXT10_444 }
            }
        }
        // AV1 stays 4:2:0: VideoToolbox decodes the Main profile only.
        if av1 {
            formats |= VIDEO_FORMAT_AV1_MAIN8
            if hdr { formats |= VIDEO_FORMAT_AV1_MAIN10 }
        }
        return (Int32(formats), hdr)
    }

    static func colorSpace(_ choice: ColorSpaceChoice, hdr: Bool) -> Int32 {
        switch choice {
        case .auto: Int32(hdr ? COLORSPACE_REC_2020 : COLORSPACE_REC_709)
        case .rec601: Int32(COLORSPACE_REC_601)
        case .rec709: Int32(COLORSPACE_REC_709)
        case .rec2020: Int32(COLORSPACE_REC_2020)
        }
    }

    /// Safe to call more than once and from any thread except a
    /// moonlight-common-c callback. A start still in progress is interrupted
    /// rather than waited out in full.
    public func stop() {
        if StreamSession.active === self { LiInterruptConnection() }
        Self.lifecycle.lock()
        defer { Self.lifecycle.unlock() }
        stopRequested = true
        guard Self.connected === self else { return }
        LiStopConnection()
        Self.connected = nil
        if StreamSession.active === self { StreamSession.active = nil }
    }

    private func emit(_ e: StreamEvent) { onEvent?(e) }

    static func audioConfiguration(channels: Int32, mask: Int32) -> Int32 {
        (mask << 16) | (channels << 8) | 0xCA
    }

    static func frame(from du: DECODE_UNIT) -> VideoFrame {
        var params: [Data] = []
        var picture = Data(capacity: Int(du.fullLength))
        var entry = du.bufferList
        while let e = entry {
            let chunk = Data(bytes: e.pointee.data, count: Int(e.pointee.length))
            switch e.pointee.bufferType {
            case BUFFER_TYPE_SPS, BUFFER_TYPE_PPS, BUFFER_TYPE_VPS: params.append(chunk)
            case BUFFER_TYPE_PICDATA: picture.append(chunk)
            default: break
            }
            entry = e.pointee.next
        }
        return VideoFrame(frameNumber: Int(du.frameNumber), isIDR: du.frameType == FRAME_TYPE_IDR,
                          hdrActive: du.hdrActive, colorspace: du.colorspace,
                          parameterSets: params, picture: picture)
    }
}

/// Input forwarding. Thin on purpose: everything here is a direct call into
/// moonlight-common-c, which queues and encrypts on its own input thread.
public enum StreamInput {
    public static func mouseMove(dx: Int, dy: Int) {
        _ = LiSendMouseMoveEvent(Int16(clamping: dx), Int16(clamping: dy))
    }

    public static func mouseButton(_ button: Int32, down: Bool) {
        _ = LiSendMouseButtonEvent(CChar(down ? BUTTON_ACTION_PRESS : BUTTON_ACTION_RELEASE), button)
    }

    public static func scroll(highRes amount: Int) {
        _ = LiSendHighResScrollEvent(Int16(clamping: amount))
    }

    public static func hscroll(highRes amount: Int) {
        _ = LiSendHighResHScrollEvent(Int16(clamping: amount))
    }

    public static func key(vk: UInt16, down: Bool, modifiers: UInt8) {
        _ = LiSendKeyboardEvent(Int16(bitPattern: 0x8000 | vk), CChar(down ? KEY_ACTION_DOWN : KEY_ACTION_UP),
                                CChar(bitPattern: modifiers))
    }

    /// Typed text, for input methods that produce characters rather than key
    /// positions (the iPad software keyboard, dictation).
    public static func text(_ s: String) {
        var bytes = Array(s.utf8)
        guard !bytes.isEmpty else { return }
        bytes.withUnsafeMutableBufferPointer { b in
            b.baseAddress!.withMemoryRebound(to: CChar.self, capacity: b.count) {
                _ = LiSendUtf8TextEvent($0, UInt32(b.count))
            }
        }
    }

    public static let buttonLeft = Int32(BUTTON_LEFT)
    public static let buttonMiddle = Int32(BUTTON_MIDDLE)
    public static let buttonRight = Int32(BUTTON_RIGHT)
    public static let modShift = UInt8(MODIFIER_SHIFT)
    public static let modCtrl = UInt8(MODIFIER_CTRL)
    public static let modAlt = UInt8(MODIFIER_ALT)
    public static let modMeta = UInt8(MODIFIER_META)
}
