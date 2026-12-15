// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import Foundation

/// A host the client knows about, from discovery or manual entry.
public struct HostEndpoint: Hashable, Identifiable, Codable, Sendable {
    public var id: String { "\(address):\(httpPort)" }
    public var name: String
    public var address: String
    public var httpPort: Int
    public var httpsPort: Int

    public init(name: String, address: String, httpPort: Int = 47989, httpsPort: Int = 47984) {
        self.name = name
        self.address = address
        self.httpPort = httpPort
        self.httpsPort = httpsPort
    }
}

/// Parsed `/serverinfo` response.
public struct ServerInfo: Equatable, Sendable {
    public var hostname: String = ""
    public var uniqueId: String = ""
    public var appVersion: String = ""
    public var gfeVersion: String = ""
    public var paired: Bool = false
    public var httpsPort: Int = 47984
    public var externalPort: Int = 47989
    public var serverCodecModeSupport: Int = 0
    public var currentGame: Int = 0
    public var state: String = ""
    public var mac: String = ""
    public var maxLumaPixelsHEVC: Int = 0
    /// The host accepts the `vs_*` encoder overrides on /launch and /resume.
    public var vesselEncoderOptions = false

    public init() {}

    public var supportsHEVC: Bool { serverCodecModeSupport & 0x0000_0100 != 0 }
    public var supportsHEVCMain10: Bool { serverCodecModeSupport & 0x0000_0200 != 0 }
    public var supportsAV1: Bool { serverCodecModeSupport & 0x0001_0000 != 0 }
    public var supportsAV1Main10: Bool { serverCodecModeSupport & 0x0002_0000 != 0 }
    public var isBusy: Bool { state.hasSuffix("_SERVER_BUSY") }

    public static func parse(_ data: Data) throws -> ServerInfo {
        let fields = try FlatXML.parse(data)
        var info = ServerInfo()
        info.hostname = fields["hostname"] ?? ""
        info.uniqueId = fields["uniqueid"] ?? ""
        info.appVersion = fields["appversion"] ?? ""
        info.gfeVersion = fields["GfeVersion"] ?? ""
        info.paired = fields["PairStatus"] == "1"
        info.httpsPort = Int(fields["HttpsPort"] ?? "") ?? 47984
        info.externalPort = Int(fields["ExternalPort"] ?? "") ?? 47989
        info.serverCodecModeSupport = Int(fields["ServerCodecModeSupport"] ?? "") ?? 0
        info.currentGame = Int(fields["currentgame"] ?? "") ?? 0
        info.state = fields["state"] ?? ""
        info.mac = fields["mac"] ?? ""
        info.maxLumaPixelsHEVC = Int(fields["MaxLumaPixelsHEVC"] ?? "") ?? 0
        info.vesselEncoderOptions = fields["VesselEncoderOptions"] == "1"
        return info
    }
}

/// One entry from `/applist`.
public struct HostApp: Identifiable, Hashable, Sendable {
    public var id: Int
    public var title: String
    public var hdrSupported: Bool

    public init(id: Int, title: String, hdrSupported: Bool) {
        self.id = id
        self.title = title
        self.hdrSupported = hdrSupported
    }

    public static func parseList(_ data: Data) throws -> [HostApp] {
        let parser = AppListParser(data: data)
        return try parser.run()
    }
}

public enum HostError: Error, Equatable, CustomStringConvertible {
    case status(code: Int, message: String)
    case malformed(String)
    case notPaired
    case pairing(String)
    case transport(String)

    public var description: String {
        switch self {
        case let .status(code, message): return "Host returned \(code): \(message)"
        case let .malformed(what): return "Malformed response: \(what)"
        case .notPaired: return "Not paired with this host"
        case let .pairing(why): return "Pairing failed: \(why)"
        case let .transport(why): return "Transport error: \(why)"
        }
    }
}

/// GameStream responses are a flat `<root status_code=..>` element of
/// leaf children, so a last-wins dictionary is enough and keeps the parser
/// independent of element order.
enum FlatXML {
    static func parse(_ data: Data) throws -> [String: String] {
        let delegate = Delegate()
        let parser = XMLParser(data: data)
        parser.delegate = delegate
        guard parser.parse() else {
            throw HostError.malformed(parser.parserError?.localizedDescription ?? "xml")
        }
        if let code = delegate.statusCode, code != 200 {
            throw HostError.status(code: code, message: delegate.statusMessage ?? "")
        }
        return delegate.fields
    }

    final class Delegate: NSObject, XMLParserDelegate {
        var fields: [String: String] = [:]
        var statusCode: Int?
        var statusMessage: String?
        private var text = ""

        func parser(_ parser: XMLParser, didStartElement name: String, namespaceURI: String?,
                    qualifiedName: String?, attributes: [String: String] = [:]) {
            if name == "root" {
                statusCode = attributes["status_code"].flatMap(Int.init)
                statusMessage = attributes["status_message"]
            }
            text = ""
        }

        func parser(_ parser: XMLParser, foundCharacters string: String) { text += string }

        func parser(_ parser: XMLParser, didEndElement name: String, namespaceURI: String?, qualifiedName: String?) {
            if name != "root" { fields[name] = text.trimmingCharacters(in: .whitespacesAndNewlines) }
            text = ""
        }
    }
}

final class AppListParser: NSObject, XMLParserDelegate {
    private let data: Data
    private var apps: [HostApp] = []
    private var current: [String: String]?
    private var text = ""
    private var statusCode: Int?
    private var statusMessage: String?

    init(data: Data) { self.data = data }

    func run() throws -> [HostApp] {
        let parser = XMLParser(data: data)
        parser.delegate = self
        guard parser.parse() else { throw HostError.malformed("applist") }
        if let code = statusCode, code != 200 {
            throw HostError.status(code: code, message: statusMessage ?? "")
        }
        return apps
    }

    func parser(_ parser: XMLParser, didStartElement name: String, namespaceURI: String?,
                qualifiedName: String?, attributes: [String: String] = [:]) {
        if name == "root" {
            statusCode = attributes["status_code"].flatMap(Int.init)
            statusMessage = attributes["status_message"]
        } else if name == "App" {
            current = [:]
        }
        text = ""
    }

    func parser(_ parser: XMLParser, foundCharacters string: String) { text += string }

    func parser(_ parser: XMLParser, didEndElement name: String, namespaceURI: String?, qualifiedName: String?) {
        if name == "App", let c = current {
            if let id = c["ID"].flatMap(Int.init) {
                apps.append(HostApp(id: id, title: c["AppTitle"] ?? "", hdrSupported: c["IsHdrSupported"] == "1"))
            }
            current = nil
        } else if current != nil {
            current?[name] = text.trimmingCharacters(in: .whitespacesAndNewlines)
        }
        text = ""
    }
}
