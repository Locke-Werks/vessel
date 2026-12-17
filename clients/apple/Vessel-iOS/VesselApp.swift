// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import AVFoundation
import SwiftUI
import UIKit
import VesselCore

/// UIKit entry rather than a SwiftUI App: pointer lock, the home indicator and
/// deferred edge gestures are all asked of the window's root controller, and a
/// SwiftUI scene offers no way to answer for the stream.
@main
final class AppDelegate: UIResponder, UIApplicationDelegate {
    func application(_ application: UIApplication,
                     configurationForConnecting session: UISceneSession,
                     options: UIScene.ConnectionOptions) -> UISceneConfiguration {
        let config = UISceneConfiguration(name: nil, sessionRole: session.role)
        config.delegateClass = SceneDelegate.self
        return config
    }
}

@MainActor
final class SceneDelegate: UIResponder, UIWindowSceneDelegate {
    var window: UIWindow?
    private let model = AppModel()
    /// The stream that was up when the app left the foreground, resumed when
    /// it comes back.
    private var resume: (app: HostApp, host: HostState)?

    func scene(_ scene: UIScene, willConnectTo session: UISceneSession, options: UIScene.ConnectionOptions) {
        guard let scene = scene as? UIWindowScene else { return }
        AudioSessionPolicy.configure(microphone: false)
        let root = RootHostingController(rootView: AnyView(
            RootView()
                .environmentObject(model)
                .preferredColorScheme(.dark)
        ))
        let window = UIWindow(windowScene: scene)
        window.rootViewController = root
        window.makeKeyAndVisible()
        self.window = window
        model.start()
    }

    /// iOS suspends a backgrounded app within seconds, and the stream's
    /// sockets die with it. Leaving cleanly keeps the host's app and virtual
    /// display up, so coming back is a fresh connection to the same session
    /// rather than a stalled one that has to time out first.
    func sceneDidEnterBackground(_ scene: UIScene) {
        guard let stream = model.streaming, let host = model.selected else { return }
        resume = (stream.app, host)
        stream.disconnect()
    }

    func sceneDidBecomeActive(_ scene: UIScene) {
        guard let r = resume else { return }
        resume = nil
        model.connect(r.app, on: r.host)
    }
}

/// Root of the window. Answers the system's stream-related questions from one
/// flag the stream view controller sets while it is on screen. A presented
/// sheet is asked instead, so opening settings frees the pointer on its own.
final class RootHostingController: UIHostingController<AnyView> {
    static var streaming = false {
        didSet {
            guard streaming != oldValue else { return }
            for scene in UIApplication.shared.connectedScenes {
                guard let root = (scene as? UIWindowScene)?.keyWindow?.rootViewController else { continue }
                root.setNeedsUpdateOfPrefersPointerLocked()
                root.setNeedsUpdateOfHomeIndicatorAutoHidden()
                root.setNeedsUpdateOfScreenEdgesDeferringSystemGestures()
            }
        }
    }

    override var prefersPointerLocked: Bool { Self.streaming }
    override var prefersHomeIndicatorAutoHidden: Bool { Self.streaming }
    override var prefersStatusBarHidden: Bool { Self.streaming }
    override var preferredScreenEdgesDeferringSystemGestures: UIRectEdge { Self.streaming ? .all : [] }
}

/// Playback alone keeps Bluetooth headphones on their high-quality profile.
/// The record category is taken only while the microphone is forwarded; the OS
/// then prefers hi-fi recording where the headset and build support it and
/// falls back to the hands-free profile.
enum AudioSessionPolicy {
    static func configure(microphone: Bool) {
        let s = AVAudioSession.sharedInstance()
        do {
            if microphone {
                var opts: AVAudioSession.CategoryOptions = [.defaultToSpeaker, .allowBluetoothA2DP]
                if #available(iOS 26.0, *) {
                    opts.formUnion([.allowBluetoothHFP, .bluetoothHighQualityRecording])
                } else {
                    opts.insert(.allowBluetooth)
                }
                try s.setCategory(.playAndRecord, mode: .default, options: opts)
            } else {
                try s.setCategory(.playback, mode: .default, options: [])
            }
            try s.setActive(true)
        } catch {
            NSLog("audio session: \(error)")
        }
    }
}
