// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import Foundation
import SwiftUI
#if os(iOS)
import UIKit
#endif
import VesselCore

struct SettingsRequest: Identifiable {
    var host: HostState
    /// Set when the sheet stands between the user and a connection.
    var app: HostApp?
    var id: String { host.id + "/" + String(app?.id ?? -1) }
}

struct HostState: Identifiable {
    var endpoint: HostEndpoint
    var info: ServerInfo?
    var error: String?
    var id: String { endpoint.id }
}

@MainActor
final class AppModel: ObservableObject {
    @Published var hosts: [HostState] = []
    @Published var apps: [HostApp] = []
    @Published var selected: HostState?
    @Published var pairingPIN: String?
    @Published var status: String = ""
    @Published var streaming: StreamController?
    /// The settings sheet, opened from a host row or before a connection.
    @Published var settingsRequest: SettingsRequest?
    let settingsStore = StreamSettingsStore()

    let discovery = HostDiscovery()
    private var identity: ClientIdentity?

    func start() {
        discovery.start()
        Task {
            for await list in discovery.$hosts.values {
                for h in list where !hosts.contains(where: { $0.endpoint.address == h.address }) {
                    hosts.append(HostState(endpoint: h))
                    await refresh(h)
                }
            }
        }
    }

    func addManual(address: String) {
        let ep = HostEndpoint(name: address, address: address)
        guard !hosts.contains(where: { $0.endpoint.address == address }) else { return }
        hosts.append(HostState(endpoint: ep))
        Task { await refresh(ep) }
    }

    private func clientIdentity() throws -> ClientIdentity {
        if let identity { return identity }
        let id = try ClientIdentity.loadOrCreate()
        identity = id
        return id
    }

    func client(for ep: HostEndpoint, info: ServerInfo?) throws -> HostClient {
        let pin = info.flatMap { PinnedHosts.certPEM(for: $0.uniqueId) }
        return HostClient(host: ep, identity: try clientIdentity(), pinnedCertPEM: pin)
    }

    /// Plain-HTTP serverinfo only. It is a read-only GET and needs no pairing.
    func refresh(_ ep: HostEndpoint) async {
        do {
            let info = try await client(for: ep, info: nil).serverInfo(https: false)
            update(ep) { $0.info = info; $0.error = nil; if !info.hostname.isEmpty { $0.endpoint.name = info.hostname } }
        } catch {
            update(ep) { $0.error = "\(error)" }
        }
    }

    private func update(_ ep: HostEndpoint, _ f: (inout HostState) -> Void) {
        guard let i = hosts.firstIndex(where: { $0.endpoint.address == ep.address }) else { return }
        f(&hosts[i])
    }

    func isPaired(_ h: HostState) -> Bool {
        guard let info = h.info else { return false }
        return PinnedHosts.certPEM(for: info.uniqueId) != nil
    }

    func pair(_ h: HostState) {
        guard let info = h.info else { return }
        #if os(macOS)
        let name = Host.current().localizedName ?? "Vessel-Mac"
        #else
        let name = UIDevice.current.name
        #endif
        Task {
            // A host that trusts this subnet answers the autopair request directly;
            // anything else refuses it and the PIN flow below takes over.
            status = "Pairing with \(h.endpoint.name)"
            if (try? await client(for: h.endpoint, info: nil).pair(pin: "0000", deviceName: name, serverInfo: info, autopair: true)) != nil {
                status = "Paired with \(h.endpoint.name)"
                return
            }
            let pin = String(format: "%04d", Int32.random(in: 0...9999))
            pairingPIN = pin
            status = "Enter \(pin) on the host"
            do {
                _ = try await client(for: h.endpoint, info: nil).pair(pin: pin, deviceName: name, serverInfo: info)
                status = "Paired with \(h.endpoint.name)"
            } catch {
                status = "\(error)"
            }
            pairingPIN = nil
        }
    }

    func open(_ h: HostState) {
        selected = h
        apps = []
        Task {
            do {
                apps = try await client(for: h.endpoint, info: h.info).appList()
            } catch {
                status = "\(error)"
            }
        }
    }

    /// Per-host settings key: the host's unique id, which survives address
    /// changes, or the address for a host that has not answered yet.
    func settingsKey(_ h: HostState) -> String {
        if let id = h.info?.uniqueId, !id.isEmpty { return id }
        return h.endpoint.address
    }

    func editSettings(_ h: HostState) {
        settingsRequest = SettingsRequest(host: h, app: nil)
    }

    func launch(_ app: HostApp) {
        guard let h = selected, h.info != nil else { return }
        if settingsStore.askBeforeConnect(settingsKey(h)) {
            settingsRequest = SettingsRequest(host: h, app: app)
        } else {
            connect(app, on: h)
        }
    }

    func connect(_ app: HostApp, on h: HostState) {
        guard let info = h.info else { return }
        let settings = settingsStore.settings(for: settingsKey(h))
        do {
            let c = try client(for: h.endpoint, info: info)
            let controller = StreamController(client: c, app: app, info: info, settings: settings)
            controller.onEnd = { [weak self] in self?.streaming = nil }
            streaming = controller
            controller.start()
        } catch {
            status = "\(error)"
        }
    }
}
