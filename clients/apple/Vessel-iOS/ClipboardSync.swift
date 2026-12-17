// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import UIKit
import VesselCore

/// Text clipboard shared with the host over its /actions/clipboard endpoint,
/// the iPad side of the macOS ClipboardSync.
///
/// Same focus rule as the Mac: the host cannot push, so whatever the host
/// copied is pulled as Vessel leaves the foreground, and the iPad's clipboard
/// is pushed when Vessel comes back. iPadOS shows a paste prompt whenever an
/// app reads another app's copy, so the pasteboard is read only when its
/// change count says there is something new; "Allow" under Settings, Vessel,
/// Paste from Other Apps silences the prompt.
@MainActor
final class ClipboardSync {
    private let client: HostClient
    private var observers: [NSObjectProtocol] = []
    /// Pasteboard generation last seen or written here, so a pull is never
    /// echoed back to the host as if the user had copied it. Static because a
    /// resume builds a new session, and the new one must still know what the
    /// last one wrote; -1 makes the first session of a launch push.
    private static var seenChangeCount = -1
    /// Text both sides are known to hold.
    private static var shared: String?
    private var inFlight = false
    var onUnavailable: ((String) -> Void)?
    private var reportedUnavailable = false
    private var running = false

    private static let maxBytes = 1 << 20

    init(client: HostClient) {
        self.client = client
    }

    func start() {
        guard !running else { return }
        running = true
        let nc = NotificationCenter.default
        observers.append(nc.addObserver(forName: UIApplication.didBecomeActiveNotification, object: nil, queue: .main) { [weak self] _ in
            MainActor.assumeIsolated { self?.push() }
        })
        observers.append(nc.addObserver(forName: UIApplication.willResignActiveNotification, object: nil, queue: .main) { [weak self] _ in
            MainActor.assumeIsolated { self?.pull() }
        })
        // Copies made inside Vessel itself, such as in a settings field.
        observers.append(nc.addObserver(forName: UIPasteboard.changedNotification, object: nil, queue: .main) { [weak self] _ in
            MainActor.assumeIsolated { self?.push() }
        })
        push()
    }

    func stop() {
        running = false
        observers.forEach { NotificationCenter.default.removeObserver($0) }
        observers.removeAll()
    }

    private func push() {
        guard running else { return }
        let pb = UIPasteboard.general
        guard pb.changeCount != Self.seenChangeCount else { return }
        Self.seenChangeCount = pb.changeCount
        // hasStrings does not prompt; reading the string does.
        guard pb.hasStrings, let text = pb.string, !text.isEmpty, Self.lf(text) != Self.shared,
              text.utf8.count <= Self.maxBytes else { return }
        let client = client
        Task {
            do {
                try await client.setClipboardText(text)
                Self.shared = Self.lf(text)
            } catch {
                report(error)
            }
        }
    }

    private static func lf(_ s: String) -> String { s.replacingOccurrences(of: "\r\n", with: "\n") }

    /// Runs as the app resigns active. A background task holds off suspension
    /// long enough for the request to finish.
    private func pull() {
        guard running, !inFlight else { return }
        inFlight = true
        let client = client
        let bg = UIApplication.shared.beginBackgroundTask(withName: "clipboard")
        Task {
            defer {
                inFlight = false
                UIApplication.shared.endBackgroundTask(bg)
            }
            do {
                let text = Self.lf(try await client.clipboardText())
                guard !text.isEmpty, text != Self.shared, text.utf8.count <= Self.maxBytes else { return }
                let pb = UIPasteboard.general
                pb.string = text
                Self.seenChangeCount = pb.changeCount
                Self.shared = text
            } catch {
                report(error)
            }
        }
    }

    private func report(_ error: Error) {
        guard !reportedUnavailable, case let HostError.status(code, _) = error, code == 401 || code == 403 else { return }
        reportedUnavailable = true
        onUnavailable?(code == 401 ? "Clipboard not permitted for this client" : "Clipboard unavailable")
    }
}
