// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import AppKit
import AVFoundation
import CoreMedia
import VesselCore

/// Feeds AVSampleBufferDisplayLayer directly. The layer owns a
/// VideoToolbox session internally, so there is no separate decode step and
/// HEVC Main10 frames keep their 10-bit depth through to the compositor.
final class SampleBufferVideoSink: VideoSink, @unchecked Sendable {
    let layer = AVSampleBufferDisplayLayer()
    private var codec: VideoCodec = .h264
    private var format: CMVideoFormatDescription?

    init() {
        layer.videoGravity = .resizeAspect
        layer.backgroundColor = NSColor.black.cgColor
    }

    func setup(format: VideoCodec, width: Int, height: Int, fps: Int) -> Bool {
        if case .unsupported = format { return false }
        codec = format
        return true
    }

    func submit(frame: VideoFrame) -> Bool {
        if frame.isIDR, !frame.parameterSets.isEmpty {
            format = SampleBufferBuilder.formatDescription(codec: codec, parameterSets: frame.parameterSets)
        }
        guard let format,
              let sample = SampleBufferBuilder.sampleBuffer(picture: frame.picture, format: format) else {
            return false
        }
        let renderer = layer.sampleBufferRenderer
        if renderer.status == .failed {
            renderer.flush()
            return false
        }
        renderer.enqueue(sample)
        return true
    }

    func stop() {
        layer.sampleBufferRenderer.flush(removingDisplayedImage: true, completionHandler: nil)
    }
}

@MainActor
final class StreamController: ObservableObject {
    let video = SampleBufferVideoSink()
    let audio = OpusAudioPlayer()
    private let session: StreamSession
    private let app: HostApp
    private let info: ServerInfo
    @Published var stage = "Connecting"
    @Published var poorConnection = false
    /// Camera and microphone forwarding to the host (docs/PROTOCOL.md section
    /// 3). The camera defaults on; either can be switched mid-session.
    @Published var cameraOn = UserDefaults.standard.object(forKey: "forwardCamera") as? Bool ?? true {
        didSet { UserDefaults.standard.set(cameraOn, forKey: "forwardCamera"); applyDevices() }
    }
    @Published var micOn = UserDefaults.standard.object(forKey: "forwardMicrophone") as? Bool ?? true {
        didSet { UserDefaults.standard.set(micOn, forKey: "forwardMicrophone"); applyDevices() }
    }
    /// Nil when the host did not offer camera forwarding.
    @Published var cameraState: CameraForwarder.State?
    private let camera = CameraForwarder()
    private let client: HostClient
    var onEnd: (() -> Void)?

    init(client: HostClient, app: HostApp, info: ServerInfo) {
        var cfg = StreamConfig()
        if let screen = NSScreen.main {
            // Full-screen windows stop below the camera housing, so request the
            // area under it; asking for the whole panel letterboxes the picture.
            var usable = screen.frame
            usable.size.height -= screen.safeAreaInsets.top
            let px = screen.convertRectToBacking(usable).size
            cfg.width = Int(px.width) & ~1
            cfg.height = Int(px.height) & ~1
            cfg.fps = min(120, max(60, screen.maximumFramesPerSecond))
            cfg.allowHDR = screen.maximumPotentialExtendedDynamicRangeColorComponentValue > 1.0
        }
        session = StreamSession(client: client, config: cfg)
        self.app = app
        self.info = info
        self.client = client
        camera.onStateChange = { [weak self] st in
            Task { @MainActor in
                guard let self, self.cameraState != nil else { return }
                self.cameraState = st
            }
        }
        session.video = video
        session.audio = audio
        session.onEvent = { [weak self] e in
            Task { @MainActor in self?.handle(e) }
        }
    }

    func start() {
        let s = session, app = app, info = info
        Task.detached { [weak self] in
            do {
                try await s.start(app: app, serverInfo: info)
            } catch {
                let message = "\(error)"
                await self?.setStage(message)
            }
        }
    }

    private func setStage(_ s: String) {
        stage = s
    }

    func stop() {
        let s = session, cam = camera
        cameraState = nil
        Task.detached {
            cam.stop()
            s.stop()
        }
        onEnd?()
    }

    /// Starts forwarding once the stream is up, and only if the host's
    /// DESCRIBE advertised the capability and a port.
    private func startCamera() {
        guard let offer = HostCameraOffer.current(), let der = client.pinnedCertificateDER else { return }
        cameraState = .connecting
        let cam = camera, client = client, wantCam = cameraOn, wantMic = micOn
        // Host.current() can block on a DNS lookup; the name is display only.
        let name = "Vessel for Mac"
        Task {
            // The system prompts appear here, the first time only.
            let granted = await CameraForwarder.requestAccess(camera: wantCam, microphone: wantMic)
            cam.start(host: client.host.address, offer: offer, identity: client.identity, hostCertificateDER: der,
                      name: name, camera: granted.camera, microphone: granted.microphone)
        }
    }

    private func applyDevices() {
        guard cameraState != nil else { return }
        let cam = camera, wantCam = cameraOn, wantMic = micOn
        Task {
            let granted = await CameraForwarder.requestAccess(camera: wantCam, microphone: wantMic)
            cam.setDevices(camera: granted.camera, microphone: granted.microphone)
        }
    }

    private func handle(_ e: StreamEvent) {
        switch e {
        case let .stageStarting(name): stage = name
        case let .stageFailed(name, code): stage = "\(name) failed (\(code))"
        case .started:
            stage = ""
            startCamera()
        case .terminated:
            let cam = camera
            cameraState = nil
            Task.detached { cam.stop() }
            onEnd?()
        case let .statusPoor(p): poorConnection = p
        case .hdr: break
        }
    }
}
