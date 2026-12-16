// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import AppKit
import VesselCore

/// Text clipboard shared with the host over its /actions/clipboard endpoint.
///
/// The host has no way to push a change, so the exchange follows focus:
/// copying on the Mac reaches the host as soon as it happens while Vessel is
/// in front (and when Vessel comes back to the front), and whatever was
/// copied on the host is pulled the moment Vessel loses the front, which is
/// the only time the Mac could want to paste it.
@MainActor
final class ClipboardSync {
    private let client: HostClient
    private var poll: Timer?
    private var observers: [NSObjectProtocol] = []
    /// Pasteboard generation last seen or written here, so a pull is never
    /// echoed back to the host as if the user had copied it.
    private var seenChangeCount = NSPasteboard.general.changeCount
    /// Text both sides are known to hold.
    private var shared: String?
    private var inFlight = false
    /// Called once when the host refuses, with a reason fit for a toast.
    var onUnavailable: ((String) -> Void)?
    private var reportedUnavailable = false
    private var running = false

    /// Larger payloads stall the control connection and are never what a
    /// remote paste is for.
    private static let maxBytes = 1 << 20

    init(client: HostClient) {
        self.client = client
    }

    func start() {
        guard !running else { return }
        running = true
        let nc = NotificationCenter.default
        observers.append(nc.addObserver(forName: NSApplication.didBecomeActiveNotification, object: nil, queue: .main) { [weak self] _ in
            MainActor.assumeIsolated { self?.push(force: true) }
        })
        observers.append(nc.addObserver(forName: NSApplication.didResignActiveNotification, object: nil, queue: .main) { [weak self] _ in
            MainActor.assumeIsolated { self?.pull() }
        })
        poll = Timer.scheduledTimer(withTimeInterval: 0.5, repeats: true) { [weak self] _ in
            MainActor.assumeIsolated { self?.push(force: false) }
        }
        // Whatever is on the Mac when the stream comes up is the freshest copy.
        push(force: true)
    }

    func stop() {
        running = false
        poll?.invalidate()
        poll = nil
        observers.forEach { NotificationCenter.default.removeObserver($0) }
        observers.removeAll()
    }

    private func push(force: Bool) {
        guard running, NSApp.isActive else { return }
        let pb = NSPasteboard.general
        guard force || pb.changeCount != seenChangeCount else { return }
        seenChangeCount = pb.changeCount
        guard let text = pb.string(forType: .string), !text.isEmpty, Self.lf(text) != shared,
              text.utf8.count <= Self.maxBytes else { return }
        let client = client
        Task {
            do {
                try await client.setClipboardText(text)
                shared = Self.lf(text)
            } catch {
                report(error)
            }
        }
    }

    /// The host stores CRLF, so comparisons and Mac pastes use LF throughout.
    private static func lf(_ s: String) -> String { s.replacingOccurrences(of: "\r\n", with: "\n") }

    private func pull() {
        guard running, !inFlight else { return }
        inFlight = true
        let client = client
        Task {
            defer { inFlight = false }
            do {
                let text = Self.lf(try await client.clipboardText())
                // Unchanged since the last exchange: leave the Mac pasteboard
                // alone, it may hold richer content than the text sent over.
                guard running, !text.isEmpty, text != shared, text.utf8.count <= Self.maxBytes else { return }
                let pb = NSPasteboard.general
                pb.clearContents()
                pb.setString(text, forType: .string)
                seenChangeCount = pb.changeCount
                shared = text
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
