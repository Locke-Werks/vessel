// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import CMoonlight
import Foundation
import Security

/// Small wrapper over generic-password Keychain items. PEM text is stored
/// rather than SecKey/SecCertificate items because moonlight-common-c's
/// pairing state machine consumes PEM, and a generic-password item behaves
/// the same on macOS and iOS without keychain-access-group entitlements.
enum KeychainStore {
    static let service = "com.lockewerks.vessel"

    static func read(_ account: String) -> Data? {
        let q: [String: Any] = [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: service,
            kSecAttrAccount as String: account,
            kSecReturnData as String: true,
            kSecMatchLimit as String: kSecMatchLimitOne,
        ]
        var out: CFTypeRef?
        guard SecItemCopyMatching(q as CFDictionary, &out) == errSecSuccess else { return nil }
        return out as? Data
    }

    @discardableResult
    static func write(_ account: String, _ data: Data) -> Bool {
        let base: [String: Any] = [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: service,
            kSecAttrAccount as String: account,
        ]
        SecItemDelete(base as CFDictionary)
        var add = base
        add[kSecValueData as String] = data
        add[kSecAttrAccessible as String] = kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly
        return SecItemAdd(add as CFDictionary, nil) == errSecSuccess
    }

    static func delete(_ account: String) {
        let q: [String: Any] = [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: service,
            kSecAttrAccount as String: account,
        ]
        SecItemDelete(q as CFDictionary)
    }
}

/// The client's long-lived certificate and key, plus the unique id the host
/// records against it. Generated once and kept in the Keychain.
public final class ClientIdentity: @unchecked Sendable {
    public let certPEM: String
    public let keyPEM: String
    public let uniqueId: String
    public let secIdentity: SecIdentity

    init(certPEM: String, keyPEM: String, uniqueId: String) throws {
        self.certPEM = certPEM
        self.keyPEM = keyPEM
        self.uniqueId = uniqueId
        self.secIdentity = try Self.makeSecIdentity(certPEM: certPEM, keyPEM: keyPEM)
    }

    public static func loadOrCreate() throws -> ClientIdentity {
        if let c = KeychainStore.read("client.cert").flatMap({ String(data: $0, encoding: .utf8) }),
           let k = KeychainStore.read("client.key").flatMap({ String(data: $0, encoding: .utf8) }),
           let u = KeychainStore.read("client.uniqueid").flatMap({ String(data: $0, encoding: .utf8) }) {
            return try ClientIdentity(certPEM: c, keyPEM: k, uniqueId: u)
        }
        var raw = vs_identity()
        guard vs_identity_generate("Vessel", &raw) == 0 else {
            throw HostError.pairing("certificate generation failed")
        }
        defer { vs_identity_free(&raw) }
        let cert = String(cString: raw.cert_pem)
        let key = String(cString: raw.key_pem)
        let unique = Self.randomUniqueId()
        KeychainStore.write("client.cert", Data(cert.utf8))
        KeychainStore.write("client.key", Data(key.utf8))
        KeychainStore.write("client.uniqueid", Data(unique.utf8))
        return try ClientIdentity(certPEM: cert, keyPEM: key, uniqueId: unique)
    }

    static func randomUniqueId() -> String {
        var bytes = [UInt8](repeating: 0, count: 8)
        _ = SecRandomCopyBytes(kSecRandomDefault, bytes.count, &bytes)
        return bytes.map { String(format: "%02X", $0) }.joined()
    }

    static func makeSecIdentity(certPEM: String, keyPEM: String) throws -> SecIdentity {
        var p12: UnsafeMutablePointer<UInt8>?
        var len = 0
        guard vs_identity_p12_from_pem(certPEM, keyPEM, &p12, &len) == 0, let p12 else {
            throw HostError.pairing("could not package client identity")
        }
        defer { vs_free(p12) }
        let data = Data(bytes: p12, count: len)
        var items: CFArray?
        let opts: [String: Any] = [kSecImportExportPassphrase as String: "vessel"]
        let status = SecPKCS12Import(data as CFData, opts as CFDictionary, &items)
        guard status == errSecSuccess,
              let arr = items as? [[String: Any]],
              let first = arr.first,
              let ident = first[kSecImportItemIdentity as String] else {
            throw HostError.pairing("SecPKCS12Import failed (\(status))")
        }
        return ident as! SecIdentity
    }
}

/// Pinned server certificates, keyed by the host's uniqueid so a DHCP
/// address change does not orphan a pairing.
public enum PinnedHosts {
    public static func certPEM(for hostId: String) -> String? {
        KeychainStore.read("host.\(hostId).cert").flatMap { String(data: $0, encoding: .utf8) }
    }

    public static func pin(hostId: String, certPEM: String) {
        KeychainStore.write("host.\(hostId).cert", Data(certPEM.utf8))
    }

    public static func forget(hostId: String) {
        KeychainStore.delete("host.\(hostId).cert")
    }

    static func der(fromPEM pem: String) -> Data? {
        var der: UnsafeMutablePointer<UInt8>?
        var len = 0
        guard vs_pem_to_der(pem, &der, &len) == 0, let der else { return nil }
        defer { vs_free(der) }
        return Data(bytes: der, count: len)
    }
}
