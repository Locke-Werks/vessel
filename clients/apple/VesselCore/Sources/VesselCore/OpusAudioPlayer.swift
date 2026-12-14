// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import AVFoundation
import CMoonlight
import Foundation

/// Decodes Opus with libopus and schedules PCM on an AVAudioPlayerNode.
/// AVAudioEngine handles the device format conversion, so the same path
/// works on macOS output devices and the iOS audio session.
public final class OpusAudioPlayer: AudioSink, @unchecked Sendable {
    private let engine = AVAudioEngine()
    private let player = AVAudioPlayerNode()
    private var decoder: OpaquePointer?
    private var format: AVAudioFormat?
    private var channels = 2
    private var samplesPerFrame = 240
    private var pcm: [Int16] = []
    private var queued = 0
    private let lock = NSLock()

    /// Frames older than this are dropped instead of scheduled, so audio
    /// latency stays bounded when the output device stalls.
    public var maxQueuedBuffers = 10

    public init() {}

    public func setup(sampleRate: Int, channels: Int, streams: Int, coupledStreams: Int,
                      samplesPerFrame: Int, mapping: [UInt8]) -> Bool {
        self.channels = channels
        self.samplesPerFrame = samplesPerFrame
        decoder = mapping.withUnsafeBufferPointer {
            vs_opus_create(Int32(sampleRate), Int32(channels), Int32(streams), Int32(coupledStreams), $0.baseAddress)
        }
        guard decoder != nil,
              let fmt = AVAudioFormat(commonFormat: .pcmFormatFloat32, sampleRate: Double(sampleRate),
                                      channels: AVAudioChannelCount(channels), interleaved: false) else { return false }
        format = fmt
        pcm = [Int16](repeating: 0, count: samplesPerFrame * channels)
        engine.attach(player)
        engine.connect(player, to: engine.mainMixerNode, format: fmt)
        do { try engine.start() } catch { return false }
        player.play()
        return true
    }

    public func decodeAndPlay(_ packet: UnsafeRawBufferPointer?) {
        guard let decoder, let format else { return }
        lock.lock()
        let backlog = queued
        lock.unlock()
        if backlog > maxQueuedBuffers { return }

        let n: Int32 = pcm.withUnsafeMutableBufferPointer { out in
            vs_opus_decode(decoder,
                           packet?.bindMemory(to: UInt8.self).baseAddress,
                           Int32(packet?.count ?? 0), out.baseAddress, Int32(samplesPerFrame))
        }
        guard n > 0, let buf = AVAudioPCMBuffer(pcmFormat: format, frameCapacity: AVAudioFrameCount(n)) else { return }
        buf.frameLength = AVAudioFrameCount(n)
        let scale: Float = 1.0 / 32768.0
        for ch in 0..<channels {
            let dst = buf.floatChannelData![ch]
            for i in 0..<Int(n) { dst[i] = Float(pcm[i * channels + ch]) * scale }
        }
        lock.lock(); queued += 1; lock.unlock()
        player.scheduleBuffer(buf) { [weak self] in
            guard let self else { return }
            self.lock.lock(); self.queued -= 1; self.lock.unlock()
        }
    }

    public func stop() {
        player.stop()
        engine.stop()
        if let decoder { vs_opus_destroy(decoder) }
        decoder = nil
    }
}
