// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3 — see LICENSE

import Foundation

/// Convenience top-level type for the Moonlight-iOS fork: instantiate one
/// `VesselKit` per session, hand it the channel adapter, get back the three
/// feature objects.
public final class VesselKit {

    public let vocalCord: VocalCord
    public let quill: Quill
    public let spectrum: Spectrum

    public init(channel: VesselControlChannel) {
        self.vocalCord = VocalCord(channel: channel)
        self.quill = Quill(channel: channel)
        self.spectrum = Spectrum(channel: channel)
    }

    /// Convenience for the fork's wire-protocol parser. Dispatches a
    /// decoded inbound control frame to the right VesselKit handler.
    public func dispatchInbound(opcode: UInt16, payload: Data) {
        switch opcode {
        case DemandBridgeOpcode.micDemandStart:
            let reason = payload.first ?? 0
            let proc = payload.dropFirst().first ?? 0
            vocalCord.handleMicDemandStart(reasonCode: reason, procCount: proc)
        case DemandBridgeOpcode.micDemandStop:
            vocalCord.handleMicDemandStop()
        case DemandBridgeOpcode.micDemandHeartbeat:
            let activeMs: UInt32 = payload.count >= 4
                ? payload.prefix(4).withUnsafeBytes { $0.load(as: UInt32.self).littleEndian }
                : 0
            vocalCord.handleMicDemandHeartbeat(activeForMs: activeMs)
        default:
            // Unknown opcode — silently ignore. Some host versions may emit
            // frames newer than this VesselKit build understands.
            break
        }
    }
}
