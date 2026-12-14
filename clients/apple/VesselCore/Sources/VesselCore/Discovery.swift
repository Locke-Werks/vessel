// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import Foundation
import Network

/// Browses `_nvstream._tcp` on the local network and resolves each service
/// to an address. Resolution goes through a throwaway NWConnection because
/// NWBrowser only reports service names, and the HTTP layer needs a literal
/// address to put in URLs and in the RTSP session.
@MainActor
public final class HostDiscovery: ObservableObject {
    @Published public private(set) var hosts: [HostEndpoint] = []

    private var browser: NWBrowser?
    private var resolvers: [String: NWConnection] = [:]

    public init() {}

    public func start() {
        guard browser == nil else { return }
        let params = NWParameters()
        params.includePeerToPeer = false
        let b = NWBrowser(for: .bonjour(type: "_nvstream._tcp", domain: nil), using: params)
        b.browseResultsChangedHandler = { [weak self] results, _ in
            Task { @MainActor in self?.handle(results) }
        }
        b.start(queue: .main)
        browser = b
    }

    public func stop() {
        browser?.cancel()
        browser = nil
        resolvers.values.forEach { $0.cancel() }
        resolvers.removeAll()
    }

    private func handle(_ results: Set<NWBrowser.Result>) {
        for result in results {
            guard case let .service(name, _, _, _) = result.endpoint else { continue }
            if hosts.contains(where: { $0.name == name }) || resolvers[name] != nil { continue }
            resolve(name: name, endpoint: result.endpoint)
        }
    }

    private func resolve(name: String, endpoint: NWEndpoint) {
        let params = NWParameters.tcp
        if let ip = params.defaultProtocolStack.internetProtocol as? NWProtocolIP.Options {
            ip.version = .v4
        }
        let conn = NWConnection(to: endpoint, using: params)
        resolvers[name] = conn
        conn.stateUpdateHandler = { [weak self] state in
            guard case .ready = state else {
                if case .failed = state { Task { @MainActor in self?.resolvers[name]?.cancel(); self?.resolvers[name] = nil } }
                return
            }
            let remote = conn.currentPath?.remoteEndpoint
            Task { @MainActor in
                guard let self else { return }
                if case let .hostPort(host, port) = remote {
                    let address = Self.literal(host)
                    let httpPort = Int(port.rawValue)
                    if !self.hosts.contains(where: { $0.address == address }) {
                        self.hosts.append(HostEndpoint(name: name, address: address, httpPort: httpPort))
                    }
                }
                conn.cancel()
                self.resolvers[name] = nil
            }
        }
        conn.start(queue: .main)
    }

    nonisolated static func literal(_ host: NWEndpoint.Host) -> String {
        switch host {
        case let .ipv4(a): return "\(a)".components(separatedBy: "%").first ?? "\(a)"
        case let .ipv6(a): return "\(a)".components(separatedBy: "%").first ?? "\(a)"
        case let .name(n, _): return n
        @unknown default: return "\(host)"
        }
    }
}
