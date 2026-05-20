// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3 — see LICENSE

#if canImport(AVFoundation)
import AVFoundation
import Foundation

/// Vocal Cord — the iOS-side audio session orchestrator.
///
/// When the host emits `MIC_DEMAND_START`, Vocal Cord:
///   1. Inspects the current `AVAudioSession` route.
///   2. If a comms-capable route is available (built-in mic, AirPods, wired
///      headset, etc.), switches the session to `.playAndRecord` / `.voiceChat`.
///      iOS responds by renegotiating Bluetooth headsets to HFP automatically.
///   3. Begins capturing samples via `AVAudioEngine` and (eventually) ships
///      them through the bidirectional Opus pipeline (Phase 2.2).
///   4. Sends `MIC_AVAIL_READY` back to the host so it stops retrying.
///
/// On error or unsupported route, sends `MIC_AVAIL_DEGRADED` or
/// `MIC_AVAIL_NONE` with the appropriate reason code.
///
/// On `MIC_DEMAND_STOP`, restores the audio session to `.playback` / `.default`
/// for high-fidelity playback of incoming desktop audio.
public final class VocalCord {

    public enum State {
        case playback           // .playback / .default — desktop audio fidelity
        case capturing          // .playAndRecord / .voiceChat — mic active, HFP
        case suppressed         // Permission denied or no mic; host told to stop trying
    }

    public private(set) var state: State = .playback

    private weak var channel: VesselControlChannel?
    private let session = AVAudioSession.sharedInstance()
    private var engine: AVAudioEngine?

    public init(channel: VesselControlChannel) {
        self.channel = channel
        NotificationCenter.default.addObserver(
            self,
            selector: #selector(routeDidChange(_:)),
            name: AVAudioSession.routeChangeNotification,
            object: nil
        )
    }

    deinit {
        NotificationCenter.default.removeObserver(self)
    }

    // MARK: - Inbound from host

    /// Called by the Moonlight-iOS fork when a `MIC_DEMAND_START` frame
    /// arrives on the control channel.
    public func handleMicDemandStart(reasonCode: UInt8, procCount: UInt8) {
        // Additive starts (reason 0x02) while we're already capturing are
        // no-ops from the audio session standpoint — the renegotiation has
        // already happened. Spec §3.1.
        if state == .capturing, reasonCode == MicDemandReason.additive.rawValue {
            return
        }
        if state == .suppressed {
            // Host got a STOP-then-START while we know the device has no mic.
            // Stay suppressed; the host will see no MIC_AVAIL_* and time out.
            return
        }

        // Permission check.
        let permission: AVAudioSession.RecordPermission
        if #available(iOS 17.0, *) {
            switch AVAudioApplication.shared.recordPermission {
            case .granted:    permission = .granted
            case .denied:     permission = .denied
            case .undetermined: permission = .undetermined
            @unknown default: permission = .undetermined
            }
        } else {
            permission = session.recordPermission
        }
        if permission == .denied {
            channel?.sendMicAvail(.degraded(.permissionDenied))
            return
        }
        if permission == .undetermined {
            // Don't prompt during a demand — the latency budget can't absorb
            // user interaction. Fail-degraded; user will see a UI nag in the
            // app shell separately.
            channel?.sendMicAvail(.degraded(.permissionDenied))
            return
        }

        do {
            try session.setCategory(
                .playAndRecord,
                mode: .voiceChat,
                options: [.allowBluetooth, .allowBluetoothA2DP, .defaultToSpeaker, .duckOthers]
            )
            try session.setActive(true, options: .notifyOthersOnDeactivation)
        } catch {
            channel?.sendMicAvail(.degraded(.noCommsProfile))
            return
        }

        // Confirm a comms-capable input route landed.
        let inputs = session.currentRoute.inputs
        if inputs.isEmpty {
            channel?.sendMicAvail(.none(.routeMidSession))
            state = .suppressed
            return
        }

        startCaptureEngine()
        state = .capturing
        channel?.sendMicAvail(.ready)
    }

    /// Called when a `MIC_DEMAND_STOP` frame arrives.
    public func handleMicDemandStop() {
        guard state == .capturing else { return }
        stopCaptureEngine()
        do {
            try session.setCategory(.playback, mode: .default, options: [])
            try session.setActive(true, options: [])
        } catch {
            // Log; host doesn't care about our recovery details.
        }
        state = .playback
    }

    /// Called every ~5s during active demand. We don't need to react —
    /// the spec uses heartbeats to detect host crashes, which is the
    /// client's job, not Vocal Cord's directly.
    public func handleMicDemandHeartbeat(activeForMs _: UInt32) {}

    // MARK: - Capture engine

    private func startCaptureEngine() {
        let engine = AVAudioEngine()
        // Sample tap — the actual Opus encode + send lands in Phase 2.2.
        // For now the tap is wired but discards samples, proving the
        // session is in the right mode and the mic is delivering data.
        engine.inputNode.installTap(
            onBus: 0,
            bufferSize: 1024,
            format: nil
        ) { _, _ in
            // TODO Phase 2.2: encode with Opus + ship through
            //   channel.sendVesselFrame(opcode: bidirectionalAudio, payload: ...)
        }
        do {
            try engine.start()
            self.engine = engine
        } catch {
            // Engine wouldn't start — give up cleanly.
        }
    }

    private func stopCaptureEngine() {
        engine?.inputNode.removeTap(onBus: 0)
        engine?.stop()
        engine = nil
    }

    // MARK: - Route changes mid-session

    @objc private func routeDidChange(_ note: Notification) {
        guard state == .capturing else { return }
        guard let info = note.userInfo,
              let reasonRaw = info[AVAudioSessionRouteChangeReasonKey] as? UInt,
              let reason = AVAudioSession.RouteChangeReason(rawValue: reasonRaw) else {
            return
        }
        switch reason {
        case .oldDeviceUnavailable, .newDeviceAvailable:
            // Re-evaluate. If we lost the comms-capable input mid-session,
            // tell the host we're degraded.
            if session.currentRoute.inputs.isEmpty {
                channel?.sendMicAvail(.degraded(.routeMidSession))
                handleMicDemandStop()
            }
        default:
            break
        }
    }
}

#else
// VesselKit is built standalone on platforms without AVFoundation only for
// CI lint passes. The real ship target is iOS where AVFoundation is present.
import Foundation
public final class VocalCord {
    public enum State { case playback, capturing, suppressed }
    public private(set) var state: State = .playback
    public init(channel _: VesselControlChannel) {}
    public func handleMicDemandStart(reasonCode _: UInt8, procCount _: UInt8) {}
    public func handleMicDemandStop() {}
    public func handleMicDemandHeartbeat(activeForMs _: UInt32) {}
}
#endif
