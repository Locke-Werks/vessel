// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

#if os(macOS)
import AppKit
#else
import UIKit
#endif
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
        layer.backgroundColor = CGColor(gray: 0, alpha: 1)
    }

    func setup(format: VideoCodec, width: Int, height: Int, fps: Int) -> Bool {
        if case .unsupported = format { return false }
        codec = format
        return true
    }

    func submit(frame: VideoFrame) -> Bool {
        if frame.isIDR, !frame.parameterSets.isEmpty || isAV1 {
            if let f = SampleBufferBuilder.formatDescription(codec: codec, parameterSets: frame.parameterSets,
                                                             picture: frame.picture) {
                format = f
            }
        }
        guard let format,
              let sample = SampleBufferBuilder.sampleBuffer(picture: frame.picture, format: format, codec: codec) else {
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

    private var isAV1: Bool { if case .av1 = codec { true } else { false } }

    func stop() {
        layer.sampleBufferRenderer.flush(removingDisplayedImage: true, completionHandler: nil)
    }
}

#if os(macOS)
/// What "Auto" means on this Mac: the stream the client asked for before
/// per-host settings existed.
enum DisplayProfile {
    @MainActor
    static func automaticConfig() -> StreamConfig {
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
        return cfg
    }
}
#else
/// What "Auto" means on this iPad: the full panel in its current orientation,
/// at native pixels. Stage Manager windows still get the full panel; the
/// picture letterboxes inside a smaller window rather than renegotiating.
enum DisplayProfile {
    @MainActor
    static func automaticConfig() -> StreamConfig {
        var cfg = StreamConfig()
        let screen = UIScreen.main
        let px = screen.nativeBounds.size
        // nativeBounds is portrait-fixed; the stream follows the interface.
        let landscape = (UIApplication.shared.connectedScenes.first as? UIWindowScene)?
            .effectiveGeometry.interfaceOrientation.isLandscape ?? true
        let w = landscape ? max(px.width, px.height) : min(px.width, px.height)
        let h = landscape ? min(px.width, px.height) : max(px.width, px.height)
        cfg.width = Int(w) & ~1
        cfg.height = Int(h) & ~1
        cfg.fps = min(120, max(60, screen.maximumFramesPerSecond))
        cfg.allowHDR = screen.potentialEDRHeadroom > 1.0
        return cfg
    }
}
#endif

@MainActor
final class StreamController: ObservableObject {
    let video = SampleBufferVideoSink()
    let audio = OpusAudioPlayer()
    private let session: StreamSession
    let app: HostApp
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
    /// Devices the settings pickers list, refreshed when the sheet opens.
    @Published var microphones: [CaptureDeviceInfo] = []
    @Published var cameras: [CaptureDeviceInfo] = []
    /// Nil when the host did not offer camera forwarding.
    @Published var cameraState: CameraForwarder.State?
    private let camera = CameraForwarder()
    private let client: HostClient
    private var clipboard: ClipboardSync?
    var onEnd: (() -> Void)?

    init(client: HostClient, app: HostApp, info: ServerInfo, settings: StreamSettings) {
        let cfg = settings.resolve(over: DisplayProfile.automaticConfig(), av1Decodable: AV1.hardwareDecodeSupported,
                                   hostEncoderOptions: info.vesselEncoderOptions)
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
        clipboard?.stop()
        clipboard = nil
        Task.detached {
            cam.stop()
            s.stop()
        }
        onEnd?()
    }

    // MARK: Session shortcuts

    @Published var showSettings = false {
        didSet { if showSettings { releasePointer?() } }
    }
    @Published var toast: String?
    /// Set by the stream view so the controller can drop the pointer lock.
    var releasePointer: (() -> Void)?
    private var toastTask: Task<Void, Never>?

    func perform(_ s: SessionShortcut) {
        switch s {
        case .disconnect: disconnect()
        case .quitSession: quitSession()
        case .settings: showSettings.toggle()
        case .fullScreen: toggleFullScreen()
        case .toggleMicrophone:
            micOn.toggle()
            flash(micOn ? "Microphone on" : "Microphone off")
        case .toggleCamera:
            cameraOn.toggle()
            flash(cameraOn ? "Camera on" : "Camera off")
        }
    }

    /// Ends the stream on this Mac only. The app and its virtual display stay
    /// up on the host, so a later connection resumes where this one left off.
    func disconnect() {
        releasePointer?()
        stop()
    }

    /// Ends the stream and asks the host to close the app, which also tears
    /// down the virtual display it created for this client.
    func quitSession() {
        releasePointer?()
        stop()
        let client = client
        Task { try? await client.cancel() }
    }

    func toggleFullScreen() {
        #if os(macOS)
        (NSApp.mainWindow ?? NSApp.keyWindow)?.toggleFullScreen(nil)
        #endif
    }

    /// Set by the iOS stream view; brings up the software keyboard.
    var showKeyboard: (() -> Void)?

    func flash(_ message: String) {
        toast = message
        toastTask?.cancel()
        toastTask = Task { [weak self] in
            try? await Task.sleep(for: .milliseconds(1400))
            guard !Task.isCancelled else { return }
            self?.toast = nil
        }
    }

    /// Starts forwarding once the stream is up, and only if the host's
    /// DESCRIBE advertised the capability and a port.
    private func startCamera() {
        guard let offer = HostCameraOffer.current(), let der = client.pinnedCertificateDER else { return }
        cameraState = .connecting
        refreshDevices()
        let mic = resolve(Self.microphoneKey, microphones), cameraDevice = resolve(Self.cameraKey, cameras)
        if micOn, mic.fellBack { flash("Microphone missing, using \(deviceName(mic.deviceID, microphones))") }
        else if cameraOn, cameraDevice.fellBack { flash("Camera missing, using \(deviceName(cameraDevice.deviceID, cameras))") }
        let micID = mic.deviceID, camID = cameraDevice.deviceID
        let cam = camera, client = client, wantCam = cameraOn, wantMic = micOn
        // Host.current() can block on a DNS lookup; the name is display only.
        #if os(macOS)
        let name = "Vessel for Mac"
        #else
        let name = "Vessel for iPad"
        #endif
        Task {
            // The system prompts appear here, the first time only.
            let granted = await CameraForwarder.requestAccess(camera: wantCam, microphone: wantMic)
            #if os(iOS)
            AudioSessionPolicy.configure(microphone: granted.microphone)
            #endif
            cam.start(host: client.host.address, offer: offer, identity: client.identity, hostCertificateDER: der,
                      name: name, camera: granted.camera, microphone: granted.microphone, cameraID: camID,
                      microphoneID: micID)
        }
    }

    // MARK: Device choice

    private static let microphoneKey = "microphoneDevice"
    private static let cameraKey = "cameraDevice"

    func refreshDevices() {
        microphones = CameraForwarder.microphones()
        cameras = CameraForwarder.cameras()
    }

    private func resolve(_ key: String, _ list: [CaptureDeviceInfo]) -> CaptureDeviceChoice.Resolution {
        CaptureDeviceChoice.resolve(saved: UserDefaults.standard.string(forKey: key), available: list)
    }

    private func deviceName(_ id: String?, _ list: [CaptureDeviceInfo]) -> String {
        id.flatMap { id in list.first { $0.id == id }?.name } ?? "system default"
    }

    /// Picker selection: a device uniqueID, or `CaptureDeviceChoice.systemDefault`.
    var microphoneSelection: String {
        resolve(Self.microphoneKey, microphones).deviceID ?? CaptureDeviceChoice.systemDefault
    }

    var cameraSelection: String {
        resolve(Self.cameraKey, cameras).deviceID ?? CaptureDeviceChoice.systemDefault
    }

    func chooseMicrophone(_ id: String) {
        objectWillChange.send()
        UserDefaults.standard.set(id, forKey: Self.microphoneKey)
        camera.selectMicrophone(id == CaptureDeviceChoice.systemDefault ? nil : id)
    }

    func chooseCamera(_ id: String) {
        objectWillChange.send()
        UserDefaults.standard.set(id, forKey: Self.cameraKey)
        camera.selectCamera(id == CaptureDeviceChoice.systemDefault ? nil : id)
    }

    private func applyDevices() {
        guard cameraState != nil else { return }
        let cam = camera, wantCam = cameraOn, wantMic = micOn
        Task {
            let granted = await CameraForwarder.requestAccess(camera: wantCam, microphone: wantMic)
            #if os(iOS)
            AudioSessionPolicy.configure(microphone: granted.microphone)
            #endif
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
            let sync = ClipboardSync(client: client)
            sync.onUnavailable = { [weak self] in self?.flash($0) }
            clipboard = sync
            sync.start()
        case .terminated:
            let cam = camera
            cameraState = nil
            clipboard?.stop()
            clipboard = nil
            Task.detached { cam.stop() }
            onEnd?()
        case let .statusPoor(p): poorConnection = p
        case .hdr: break
        }
    }
}
