// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import AVFoundation
import CMoonlight
import CoreMedia
import CryptoKit
import CVesselCamera
import Foundation
import VideoToolbox

/// Vessel capability bit for camera forwarding (docs/PROTOCOL.md section 2).
public let vesselFeatureCameraForwarding: UInt32 = 0x0040

/// What the host offered in the last RTSP DESCRIBE.
public struct HostCameraOffer: Sendable, Equatable {
    public var port: UInt16

    /// The offer from the session that just started, or nil when the host did
    /// not advertise camera forwarding or sent no port.
    public static func current() -> HostCameraOffer? {
        guard vs_rtsp_host_vessel_flags() & vesselFeatureCameraForwarding != 0 else { return nil }
        let port = vs_rtsp_camera_port()
        return port == 0 ? nil : HostCameraOffer(port: port)
    }
}

/// Sends the Mac's camera and microphone to the host over TelePresence
/// (docs/PROTOCOL.md section 3), where they appear as the host's webcam and
/// microphone.
///
/// Both devices run in one AVCaptureSession so their sample buffers share a
/// clock, and every packet is stamped from its capture presentation time on
/// that clock (see `CaptureClock`). Video is H.264 from VideoToolbox in
/// real-time low-latency mode; audio is 10 ms Opus frames at 48 kHz mono.
public final class CameraForwarder: NSObject, @unchecked Sendable {
    public enum State: Equatable, Sendable {
        case idle
        case connecting
        case live
        case failed(String)
    }

    public var onStateChange: (@Sendable (State) -> Void)?

    private let queue = DispatchQueue(label: "vessel.camera.capture")
    private let audioQueue = DispatchQueue(label: "vessel.camera.audio")
    private let session = AVCaptureSession()
    private let videoOutput = AVCaptureVideoDataOutput()
    private let audioOutput = AVCaptureAudioDataOutput()
    private var videoInput: AVCaptureDeviceInput?
    private var audioInput: AVCaptureDeviceInput?

    private let lock = NSLock()
    private var sender: OpaquePointer?
    private var encoder: VTCompressionSession?
    private var encodedSize: (Int32, Int32) = (0, 0)
    private var opus: OpaquePointer?
    private var packetizer = AudioPacketizer(sampleRate: 48_000, channels: 1, frameDurationMicros: 10_000)
    private var forceKeyframe = true
    private var monitor: DispatchSourceTimer?
    private var lastState: State = .idle

    static let fps: Int32 = 30
    static let videoBitrate = 2_500_000
    static let audioBitrate: Int32 = 64_000

    public override init() {
        super.init()
        videoOutput.alwaysDiscardsLateVideoFrames = true
        videoOutput.videoSettings = [
            kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange,
        ]
        #if os(macOS)
        // Ask Core Audio for exactly what the Opus encoder takes, so there is
        // no resampler between capture and encode whose latency would skew
        // audio against video.
        audioOutput.audioSettings = [
            AVFormatIDKey: kAudioFormatLinearPCM,
            AVSampleRateKey: 48_000,
            AVNumberOfChannelsKey: 1,
            AVLinearPCMBitDepthKey: 16,
            AVLinearPCMIsFloatKey: false,
            AVLinearPCMIsBigEndianKey: false,
            AVLinearPCMIsNonInterleaved: false,
        ]
        #endif
        videoOutput.setSampleBufferDelegate(self, queue: queue)
        audioOutput.setSampleBufferDelegate(self, queue: audioQueue)
    }

    deinit { stop() }

    // MARK: Lifecycle

    /// Connects to the host and starts whichever devices are enabled.
    public func start(host: String, offer: HostCameraOffer, identity: ClientIdentity, hostCertificateDER: Data,
                      name: String, camera: Bool, microphone: Bool) {
        stop()
        let fp = Array(SHA256.hash(data: hostCertificateDER))
        let pem = identity.certPEM + (identity.certPEM.hasSuffix("\n") ? "" : "\n") + identity.keyPEM
        guard let s = vcam_sender_start(host, offer.port, pem, fp, name) else {
            publish(.failed("camera sender could not start"))
            return
        }
        lock.lock()
        sender = s
        opus = vs_opus_enc_create(48_000, 1, Self.audioBitrate)
        packetizer.reset()
        forceKeyframe = true
        lock.unlock()
        vcam_sender_set_config(s, 0, 0, 0, 48_000, 1)
        publish(.connecting)
        startMonitor()
        queue.async { [weak self] in
            self?.configure(camera: camera, microphone: microphone)
        }
    }

    public func stop() {
        monitor?.cancel()
        monitor = nil
        queue.sync {
            if session.isRunning { session.stopRunning() }
        }
        lock.lock()
        let s = sender, enc = encoder, o = opus
        sender = nil
        encoder = nil
        opus = nil
        encodedSize = (0, 0)
        lock.unlock()
        if let enc {
            VTCompressionSessionCompleteFrames(enc, untilPresentationTimeStamp: .invalid)
            VTCompressionSessionInvalidate(enc)
        }
        if let s { vcam_sender_stop(s) }
        if let o { vs_opus_enc_destroy(o) }
        publish(.idle)
    }

    /// Turns either device on or off mid-session.
    public func setDevices(camera: Bool, microphone: Bool) {
        queue.async { [weak self] in
            self?.configure(camera: camera, microphone: microphone)
        }
    }

    private func publish(_ s: State) {
        lock.lock()
        let changed = s != lastState
        lastState = s
        lock.unlock()
        if changed { onStateChange?(s) }
    }

    private func startMonitor() {
        let t = DispatchSource.makeTimerSource(queue: audioQueue)
        t.schedule(deadline: .now() + .milliseconds(100), repeating: .milliseconds(250))
        t.setEventHandler { [weak self] in
            guard let self else { return }
            self.lock.lock()
            let s = self.sender
            self.lock.unlock()
            guard let s else { return }
            switch vcam_sender_state(s) {
            case Int32(VCAM_STATE_CONNECTED): self.publish(.live)
            case Int32(VCAM_STATE_FAILED):
                var buf = [CChar](repeating: 0, count: 256)
                vcam_sender_last_error(s, &buf, buf.count)
                self.publish(.failed(String(cString: buf)))
            case Int32(VCAM_STATE_CLOSED): self.publish(.failed("host closed the camera channel"))
            default: break
            }
        }
        monitor = t
        t.resume()
    }

    // MARK: Capture graph (runs on `queue`)

    private func configure(camera: Bool, microphone: Bool) {
        session.beginConfiguration()
        if camera, videoInput == nil, Self.authorized(.video),
           let dev = AVCaptureDevice.default(for: .video), let input = try? AVCaptureDeviceInput(device: dev),
           session.canAddInput(input) {
            session.addInput(input)
            videoInput = input
            if session.canSetSessionPreset(.hd1280x720) { session.sessionPreset = .hd1280x720 }
            if !session.outputs.contains(videoOutput), session.canAddOutput(videoOutput) { session.addOutput(videoOutput) }
            lock.lock(); forceKeyframe = true; lock.unlock()
        } else if !camera, let input = videoInput {
            session.removeInput(input)
            videoInput = nil
        }
        if microphone, audioInput == nil, Self.authorized(.audio),
           let dev = AVCaptureDevice.default(for: .audio), let input = try? AVCaptureDeviceInput(device: dev),
           session.canAddInput(input) {
            session.addInput(input)
            audioInput = input
            if !session.outputs.contains(audioOutput), session.canAddOutput(audioOutput) { session.addOutput(audioOutput) }
        } else if !microphone, let input = audioInput {
            session.removeInput(input)
            audioInput = nil
            audioQueue.async { [weak self] in self?.packetizer.reset() }
        }
        session.commitConfiguration()
        let anything = videoInput != nil || audioInput != nil
        if anything, !session.isRunning { session.startRunning() }
        if !anything, session.isRunning { session.stopRunning() }
    }

    /// True once the user has granted access. Asking happens up front in
    /// `requestAccess`; a device that is denied is simply left out.
    private static func authorized(_ type: AVMediaType) -> Bool {
        AVCaptureDevice.authorizationStatus(for: type) == .authorized
    }

    /// Shows the system camera and microphone prompts for whichever is
    /// wanted and not yet decided. Returns what is granted.
    public static func requestAccess(camera: Bool, microphone: Bool) async -> (camera: Bool, microphone: Bool) {
        async let c = camera ? AVCaptureDevice.requestAccess(for: .video) : false
        async let m = microphone ? AVCaptureDevice.requestAccess(for: .audio) : false
        return await (c, m)
    }

    fileprivate var synchronizationClock: CMClock? {
        if #available(macOS 12.3, iOS 15.4, *) { return session.synchronizationClock }
        return nil
    }

    // MARK: Video

    fileprivate func encode(_ sample: CMSampleBuffer) {
        guard let image = CMSampleBufferGetImageBuffer(sample) else { return }
        let pts = CaptureClock.hostTime(CMSampleBufferGetPresentationTimeStamp(sample), from: synchronizationClock)
        let w = Int32(CVPixelBufferGetWidth(image)), h = Int32(CVPixelBufferGetHeight(image))

        lock.lock()
        guard let s = sender else { lock.unlock(); return }
        if encoder == nil || encodedSize != (w, h) {
            if let old = encoder { VTCompressionSessionInvalidate(old) }
            encoder = Self.makeEncoder(width: w, height: h)
            encodedSize = (w, h)
            forceKeyframe = true
            vcam_sender_set_config(s, UInt32(w), UInt32(h), UInt32(Self.fps), 48_000, 1)
        }
        let enc = encoder
        let key = forceKeyframe || vcam_sender_take_keyframe_request(s) != 0
        forceKeyframe = false
        lock.unlock()
        guard let enc else { return }

        let props = key ? [kVTEncodeFrameOptionKey_ForceKeyFrame: kCFBooleanTrue] as CFDictionary : nil
        VTCompressionSessionEncodeFrame(enc, imageBuffer: image, presentationTimeStamp: pts, duration: .invalid,
                                        frameProperties: props, infoFlagsOut: nil) { [weak self] status, _, out in
            guard status == noErr, let out, let self else { return }
            self.deliverEncoded(out)
        }
    }

    private func deliverEncoded(_ sample: CMSampleBuffer) {
        guard let block = CMSampleBufferGetDataBuffer(sample),
              let format = CMSampleBufferGetFormatDescription(sample) else { return }
        let attachments = CMSampleBufferGetSampleAttachmentsArray(sample, createIfNecessary: false) as? [[CFString: Any]]
        let keyframe = !(attachments?.first?[kCMSampleAttachmentKey_NotSync] as? Bool ?? false)

        var length = 0
        var ptr: UnsafeMutablePointer<CChar>?
        guard CMBlockBufferGetDataPointer(block, atOffset: 0, lengthAtOffsetOut: nil, totalLengthOut: &length,
                                          dataPointerOut: &ptr) == kCMBlockBufferNoErr, let ptr else { return }
        let body = Data(bytes: ptr, count: length)
        var nalLength: Int32 = 4
        let sets = keyframe ? Self.parameterSets(format, nalLength: &nalLength) : []
        guard let au = H264AnnexB.accessUnit(lengthPrefixed: body, lengthSize: Int(nalLength), keyframe: keyframe,
                                         parameterSets: sets) else { return }
        // The encoder carries the capture PTS through untouched, so this is
        // still the camera's capture time on the host clock.
        let ts = CaptureClock.micros(CMSampleBufferGetPresentationTimeStamp(sample))

        lock.lock()
        defer { lock.unlock() }
        guard let s = sender else { return }
        let rc = au.withUnsafeBytes { vcam_sender_send_video(s, $0.bindMemory(to: UInt8.self).baseAddress, au.count, ts, keyframe ? 1 : 0) }
        // A frame that could not go out leaves the host's reference chain
        // broken, so the next one must be a keyframe.
        if rc != 0 { forceKeyframe = true }
    }

    private static func parameterSets(_ format: CMFormatDescription, nalLength: inout Int32) -> [Data] {
        var count = 0
        guard CMVideoFormatDescriptionGetH264ParameterSetAtIndex(format, parameterSetIndex: 0, parameterSetPointerOut: nil,
                                                                 parameterSetSizeOut: nil, parameterSetCountOut: &count,
                                                                 nalUnitHeaderLengthOut: &nalLength) == noErr else { return [] }
        var sets: [Data] = []
        for i in 0 ..< count {
            var p: UnsafePointer<UInt8>?
            var n = 0
            if CMVideoFormatDescriptionGetH264ParameterSetAtIndex(format, parameterSetIndex: i, parameterSetPointerOut: &p,
                                                                  parameterSetSizeOut: &n, parameterSetCountOut: nil,
                                                                  nalUnitHeaderLengthOut: nil) == noErr, let p {
                sets.append(Data(bytes: p, count: n))
            }
        }
        return sets
    }

    private static func makeEncoder(width: Int32, height: Int32) -> VTCompressionSession? {
        let spec: [CFString: Any] = [kVTVideoEncoderSpecification_EnableLowLatencyRateControl: true]
        var session: VTCompressionSession?
        guard VTCompressionSessionCreate(allocator: nil, width: width, height: height, codecType: kCMVideoCodecType_H264,
                                         encoderSpecification: spec as CFDictionary, imageBufferAttributes: nil,
                                         compressedDataAllocator: nil, outputCallback: nil, refcon: nil,
                                         compressionSessionOut: &session) == noErr, let session else { return nil }
        let set = { (k: CFString, v: Any) in _ = VTSessionSetProperty(session, key: k, value: v as CFTypeRef) }
        set(kVTCompressionPropertyKey_RealTime, kCFBooleanTrue!)
        // B-frames would reorder output behind capture order and add a frame
        // of latency; the host decodes in arrival order.
        set(kVTCompressionPropertyKey_AllowFrameReordering, kCFBooleanFalse!)
        set(kVTCompressionPropertyKey_ProfileLevel, kVTProfileLevel_H264_ConstrainedHigh_AutoLevel)
        set(kVTCompressionPropertyKey_AverageBitRate, videoBitrate as CFNumber)
        set(kVTCompressionPropertyKey_ExpectedFrameRate, fps as CFNumber)
        set(kVTCompressionPropertyKey_MaxKeyFrameInterval, (fps * 2) as CFNumber)
        set(kVTCompressionPropertyKey_MaxKeyFrameIntervalDuration, 2 as CFNumber)
        VTCompressionSessionPrepareToEncodeFrames(session)
        return session
    }

    // MARK: Audio (runs on `audioQueue`)

    fileprivate func encodeAudio(_ sample: CMSampleBuffer) {
        guard let desc = CMSampleBufferGetFormatDescription(sample),
              let asbd = CMAudioFormatDescriptionGetStreamBasicDescription(desc)?.pointee,
              asbd.mFormatID == kAudioFormatLinearPCM, asbd.mSampleRate == 48_000, asbd.mChannelsPerFrame == 1,
              asbd.mBitsPerChannel == 16, asbd.mFormatFlags & kAudioFormatFlagIsFloat == 0 else { return }
        guard let block = CMSampleBufferGetDataBuffer(sample) else { return }
        let frames = CMSampleBufferGetNumSamples(sample)
        var samples = [Int16](repeating: 0, count: frames)
        let copied = samples.withUnsafeMutableBytes {
            CMBlockBufferCopyDataBytes(block, atOffset: 0, dataLength: min($0.count, CMBlockBufferGetDataLength(block)),
                                       destination: $0.baseAddress!)
        }
        guard copied == kCMBlockBufferNoErr else { return }
        let pts = CaptureClock.hostTime(CMSampleBufferGetPresentationTimeStamp(sample), from: synchronizationClock)

        let packets = packetizer.push(samples, timestampMicros: CaptureClock.micros(pts))
        lock.lock()
        defer { lock.unlock() }
        guard let s = sender, let opus else { return }
        var out = [UInt8](repeating: 0, count: 1500)
        for p in packets {
            let n = p.pcm.withUnsafeBufferPointer {
                vs_opus_enc_encode(opus, $0.baseAddress, Int32(packetizer.frameSamples), &out, Int32(out.count))
            }
            if n > 0 { _ = vcam_sender_send_audio(s, out, Int(n), p.timestampMicros) }
        }
    }
}

extension CameraForwarder: AVCaptureVideoDataOutputSampleBufferDelegate, AVCaptureAudioDataOutputSampleBufferDelegate {
    public func captureOutput(_ output: AVCaptureOutput, didOutput sampleBuffer: CMSampleBuffer,
                              from connection: AVCaptureConnection) {
        if output === videoOutput {
            encode(sampleBuffer)
        } else if output === audioOutput {
            encodeAudio(sampleBuffer)
        }
    }
}
