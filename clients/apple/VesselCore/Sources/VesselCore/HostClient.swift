// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import CMoonlight
import Foundation
import Security

/// HTTP(S) control plane for a single host: serverinfo, pairing, app list,
/// launch, cancel. HTTPS uses mutual TLS with the client identity and pins the
/// host certificate captured during pairing; the system trust store is never
/// consulted because hosts present self-signed certificates.
public final class HostClient: NSObject, URLSessionDelegate, @unchecked Sendable {
    public let host: HostEndpoint
    public let identity: ClientIdentity
    private var session: URLSession!
    private let lock = NSLock()
    private var pinnedDER: Data?

    /// DER of the host certificate pinned at pairing, if any.
    public var pinnedCertificateDER: Data? {
        lock.lock()
        defer { lock.unlock() }
        return pinnedDER
    }

    public init(host: HostEndpoint, identity: ClientIdentity, pinnedCertPEM: String? = nil) {
        self.host = host
        self.identity = identity
        super.init()
        if let pem = pinnedCertPEM { pinnedDER = PinnedHosts.der(fromPEM: pem) }
        let cfg = URLSessionConfiguration.ephemeral
        cfg.timeoutIntervalForRequest = 10
        cfg.httpShouldUsePipelining = false
        session = URLSession(configuration: cfg, delegate: self, delegateQueue: nil)
    }

    // MARK: - Requests

    func url(https: Bool, path: String, query: String?) -> URL {
        let scheme = https ? "https" : "http"
        let port = https ? host.httpsPort : host.httpPort
        let addr = host.address.contains(":") ? "[\(host.address)]" : host.address
        var s = "\(scheme)://\(addr):\(port)\(path)"
        if let query, !query.isEmpty { s += "?\(query)" }
        return URL(string: s)!
    }

    func baseQuery() -> String {
        "uniqueid=\(identity.uniqueId)&uuid=\(UUID().uuidString.replacingOccurrences(of: "-", with: ""))"
    }

    func send(https: Bool, path: String, query: String?, timeout: TimeInterval = 10,
              body: Data? = nil, contentType: String? = nil) async throws -> Data {
        var req = URLRequest(url: url(https: https, path: path, query: query))
        req.timeoutInterval = timeout == 0 ? 600 : timeout
        if let body {
            req.httpMethod = "POST"
            req.httpBody = body
            if let contentType { req.setValue(contentType, forHTTPHeaderField: "Content-Type") }
        }
        do {
            let (data, _) = try await session.data(for: req)
            return data
        } catch {
            throw HostError.transport(error.localizedDescription)
        }
    }

    /// Read-only. Over plain HTTP the host answers without a client
    /// certificate and reports PairStatus 0; over HTTPS it reports the real
    /// pairing state for this client.
    public func serverInfo(https: Bool = false) async throws -> ServerInfo {
        let data = try await send(https: https, path: "/serverinfo", query: baseQuery())
        return try ServerInfo.parse(data)
    }

    public func appList() async throws -> [HostApp] {
        try requirePinned()
        let data = try await send(https: true, path: "/applist", query: baseQuery())
        return try HostApp.parseList(data)
    }

    public struct LaunchRequest: Sendable {
        public var appId: Int
        public var width: Int
        public var height: Int
        public var fps: Int
        public var hdr: Bool
        public var surroundAudioInfo: Int
        public var riKey: Data
        public var riKeyId: Int32
        /// Already encoded, each pair prefixed with `&` (EncoderOverrides.queryString).
        public var extraQuery: String

        public init(appId: Int, width: Int, height: Int, fps: Int, hdr: Bool,
                    surroundAudioInfo: Int, riKey: Data, riKeyId: Int32, extraQuery: String = "") {
            self.appId = appId; self.width = width; self.height = height; self.fps = fps
            self.hdr = hdr; self.surroundAudioInfo = surroundAudioInfo
            self.riKey = riKey; self.riKeyId = riKeyId; self.extraQuery = extraQuery
        }
    }

    /// Launches (or resumes, if the app is already running) and returns the
    /// RTSP session URL the host hands back for LiStartConnection.
    public func launch(_ r: LaunchRequest, resume: Bool) async throws -> String? {
        try requirePinned()
        let q = baseQuery() + Self.launchQuery(r, resume: resume)
            + String(cString: LiGetLaunchUrlQueryParameters()) + r.extraQuery
        let data = try await send(https: true, path: resume ? "/resume" : "/launch", query: q, timeout: 0)
        let fields = try FlatXML.parse(data)
        if (fields["gamesession"] ?? fields["resume"]) == "0" {
            throw HostError.status(code: 0, message: "host refused launch")
        }
        return fields["sessionUrl0"]
    }

    /// Everything after the base query on /launch and /resume, except the
    /// moonlight-common-c parameters and the Vessel extras.
    static func launchQuery(_ r: LaunchRequest, resume: Bool) -> String {
        let keyHex = r.riKey.map { String(format: "%02x", $0) }.joined()
        var q = ""
        if !resume { q += "&appid=\(r.appId)" }
        q += "&mode=\(r.width)x\(r.height)x\(r.fps)&additionalStates=1&sops=0"
        q += "&rikey=\(keyHex)&rikeyid=\(r.riKeyId)"
        q += "&localAudioPlayMode=0&surroundAudioInfo=\(r.surroundAudioInfo)&remoteControllersBitmap=0&gcmap=0"
        if r.hdr { q += "&hdrMode=1&clientHdrCapVersion=0&clientHdrCapSupportedFlagsInUint32=0&clientHdrCapMetaDataId=NV_STATIC_METADATA_TYPE_1&clientHdrCapDisplayData=0x0x0x0x0x0x0x0x0x0x0" }
        return q
    }

    public func cancel() async throws {
        try requirePinned()
        _ = try await send(https: true, path: "/cancel", query: baseQuery())
    }

    // MARK: - Clipboard

    /// The host's clipboard as text. Empty when it holds no text. The host
    /// answers only while this client has a stream running and the pairing
    /// carries the clipboard-read permission.
    public func clipboardText() async throws -> String {
        try requirePinned()
        let data = try await sendChecked(path: "/actions/clipboard", query: baseQuery() + "&type=text")
        return String(decoding: data, as: UTF8.self)
    }

    /// Replaces the host's clipboard with `text`. Same conditions as reading,
    /// with the clipboard-set permission.
    public func setClipboardText(_ text: String) async throws {
        try requirePinned()
        _ = try await sendChecked(path: "/actions/clipboard", query: baseQuery() + "&type=text",
                                  body: Data(text.utf8), contentType: "text/plain; charset=utf-8")
    }

    /// HTTPS request whose status matters: the clipboard endpoints answer
    /// refusals with an empty body, indistinguishable from an empty clipboard.
    private func sendChecked(path: String, query: String, body: Data? = nil, contentType: String? = nil) async throws -> Data {
        var req = URLRequest(url: url(https: true, path: path, query: query))
        req.timeoutInterval = 5
        if let body {
            req.httpMethod = "POST"
            req.httpBody = body
            if let contentType { req.setValue(contentType, forHTTPHeaderField: "Content-Type") }
        }
        let data: Data, response: URLResponse
        do {
            (data, response) = try await session.data(for: req)
        } catch {
            throw HostError.transport(error.localizedDescription)
        }
        let code = (response as? HTTPURLResponse)?.statusCode ?? 0
        guard code == 200 else { throw HostError.status(code: code, message: "\(path) refused") }
        return data
    }

    private func requirePinned() throws {
        lock.lock(); defer { lock.unlock() }
        if pinnedDER == nil { throw HostError.notPaired }
    }

    // MARK: - Pairing

    /// Runs moonlight-common-c's pairing state machine, feeding it HTTP
    /// responses. The PIN must already be on screen: the `/pair` request that
    /// waits for the user to type it on the host has no timeout.
    /// Returns the host certificate PEM, already pinned in the Keychain.
    public func pair(pin: String, deviceName: String, serverInfo: ServerInfo, autopair: Bool = false) async throws -> String {
        var config = PAIRING_CONFIG()
        let pinC = strdup(pin), certC = strdup(identity.certPEM), keyC = strdup(identity.keyPEM)
        let uidC = strdup(identity.uniqueId), nameC = strdup(Self.queryEncodedName(deviceName))
        defer { free(pinC); free(certC); free(keyC); free(uidC); free(nameC) }
        config.pin = UnsafePointer(pinC)
        config.clientCertPem = UnsafePointer(certC)
        config.clientKeyPem = UnsafePointer(keyC)
        config.uniqueId = UnsafePointer(uidC)
        config.clientDeviceName = UnsafePointer(nameC)

        guard let ctx = LiAllocatePairingContext(&config) else { throw HostError.pairing("context") }
        defer { LiFreePairingContext(ctx) }

        var lastBody: Data?
        var serverCert: String?
        while true {
            var next: PHTTP_REQUEST_DATA?
            let status: Int32 = lastBody.map { body in
                body.withUnsafeBytes { raw in
                    LiNextPairingStep(ctx, &next, raw.bindMemory(to: UInt8.self).baseAddress, body.count)
                }
            } ?? LiNextPairingStep(ctx, &next, nil, 0)

            if status == LI_PS_OK {
                guard let serverCert else { throw HostError.pairing("no server certificate") }
                PinnedHosts.pin(hostId: serverInfo.uniqueId, certPEM: serverCert)
                setPinned(pem: serverCert)
                return serverCert
            }
            if status < 0 { throw HostError.pairing(Self.describe(status)) }
            guard let req = next?.pointee else { throw HostError.pairing("no request") }
            defer { LiFreeHttpRequestData(next) }

            let path = String(cString: req.path)
            var query = req.query.map { String(cString: $0) }
            if autopair, let q = query, q.contains("phrase=getservercert") { query = q + "&autopair=1" }
            if let pem = req.unverifiedCertPem.map({ String(cString: $0) }) {
                serverCert = pem
                // Trust it for this exchange only; it is promoted to a real pin
                // after the state machine reports LI_PS_OK.
                setPinned(pem: pem)
            }
            var body: Data?
            if let p = req.postBody, req.postBodyLength > 0 { body = Data(bytes: p, count: req.postBodyLength) }
            let ct = req.contentType.map { String(cString: $0) }
            do {
                lastBody = try await send(https: req.useHttps, path: path, query: query,
                                          timeout: TimeInterval(req.timeoutMs) / 1000.0,
                                          body: body, contentType: ct)
            } catch {
                lastBody = nil
            }
        }
    }

    private func setPinned(pem: String) {
        lock.lock(); defer { lock.unlock() }
        pinnedDER = PinnedHosts.der(fromPEM: pem)
    }

    /// moonlight-common-c puts the device name into the pairing query string
    /// unencoded and rejects any name with spaces or non-ASCII, falling back
    /// to a placeholder. Percent-encoding passes its check, and the host
    /// decodes the query, so it stores the name as written.
    public static func queryEncodedName(_ name: String) -> String {
        var allowed = CharacterSet.alphanumerics.intersection(.init(charactersIn: Unicode.Scalar(0)..<Unicode.Scalar(0x80)))
        allowed.insert(charactersIn: "-._~")
        let trimmed = name.trimmingCharacters(in: .whitespacesAndNewlines)
        return (trimmed.isEmpty ? "Vessel Mac" : trimmed).addingPercentEncoding(withAllowedCharacters: allowed) ?? "Vessel-Mac"
    }

    static func describe(_ status: Int32) -> String {
        switch status {
        case LI_PS_INCORRECT_PIN: return "incorrect PIN"
        case LI_PS_CRYPTO_ERROR: return "crypto error"
        case LI_PS_INVALID_RESP: return "invalid response"
        case LI_PS_MISSING_RESP: return "no response"
        case LI_PS_ALREADY_IN_PROGRESS: return "another pairing is in progress on the host"
        case LI_PS_SERVER_ERROR: return "host error"
        default: return "failed (\(status))"
        }
    }

    // MARK: - URLSessionDelegate

    public func urlSession(_ session: URLSession, didReceive challenge: URLAuthenticationChallenge,
                           completionHandler: @escaping (URLSession.AuthChallengeDisposition, URLCredential?) -> Void) {
        switch challenge.protectionSpace.authenticationMethod {
        case NSURLAuthenticationMethodClientCertificate:
            completionHandler(.useCredential, URLCredential(identity: identity.secIdentity, certificates: nil, persistence: .forSession))
        case NSURLAuthenticationMethodServerTrust:
            guard let trust = challenge.protectionSpace.serverTrust,
                  let chain = SecTrustCopyCertificateChain(trust) as? [SecCertificate],
                  let leaf = chain.first else {
                completionHandler(.cancelAuthenticationChallenge, nil); return
            }
            lock.lock(); let pinned = pinnedDER; lock.unlock()
            if let pinned, SecCertificateCopyData(leaf) as Data == pinned {
                completionHandler(.useCredential, URLCredential(trust: trust))
            } else {
                completionHandler(.cancelAuthenticationChallenge, nil)
            }
        default:
            completionHandler(.performDefaultHandling, nil)
        }
    }
}
