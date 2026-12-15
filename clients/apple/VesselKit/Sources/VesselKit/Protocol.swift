// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3 — see LICENSE

import Foundation

// MARK: - Demand bridge event types
//
// Mirror of the wire-protocol opcodes defined in docs/AUDIO_DEMAND_SPEC.md.
// The Moonlight-iOS fork is responsible for decrypting incoming control
// frames and calling into VocalCord with these decoded events; symmetric on
// the outbound side via `VesselControlChannel`.

/// Opcode constants — kept as raw UInt16 so the fork's wire-protocol parser
/// can compare directly against decoded bytes.
public enum DemandBridgeOpcode {
    public static let micDemandStart:     UInt16 = 0x6010
    public static let micDemandStop:      UInt16 = 0x6011
    public static let micDemandHeartbeat: UInt16 = 0x6012
    public static let micAvailReady:      UInt16 = 0x6020
    public static let micAvailDegraded:   UInt16 = 0x6021
    public static let micAvailNone:       UInt16 = 0x6022
}

/// Reason codes the host sends on `MIC_DEMAND_START` (spec §3.1).
public enum MicDemandReason: UInt8 {
    case coldStart = 0x01     ///< First capture session opened
    case additive  = 0x02     ///< Another process joined an already-active demand
    case recovery  = 0x03     ///< Recovered after an erroneous STOP
}

/// Reason codes the client sends on `MIC_AVAIL_DEGRADED` / `MIC_AVAIL_NONE`.
public enum MicAvailReason: UInt8 {
    case permissionDenied  = 0x01  ///< User has not granted mic permission
    case noCommsProfile    = 0x02  ///< No Bluetooth headset / comms-capable route
    case routeMidSession   = 0x03  ///< Hardware change mid-session
}

/// What the client tells the host about its mic availability.
public enum MicAvailState {
    case ready
    case degraded(MicAvailReason)
    case none(MicAvailReason)

    public var opcode: UInt16 {
        switch self {
        case .ready:    return DemandBridgeOpcode.micAvailReady
        case .degraded: return DemandBridgeOpcode.micAvailDegraded
        case .none:     return DemandBridgeOpcode.micAvailNone
        }
    }

    public var reasonByte: UInt8 {
        switch self {
        case .ready: return 0
        case .degraded(let r), .none(let r): return r.rawValue
        }
    }
}

// MARK: - Outbound channel
//
// The Moonlight-iOS fork implements this protocol with whatever wire-level
// machinery it already has: encrypt with the negotiated cipher, push onto
// the ENet control channel, log on failure. VesselKit calls into it.

public protocol VesselControlChannel: AnyObject {
    /// Send a MIC_AVAIL_* frame to the host.
    func sendMicAvail(_ state: MicAvailState)

    /// Send an arbitrary Vessel-custom control-channel payload. The first
    /// two bytes are the opcode (little-endian); the rest is opaque.
    /// Used by Quill (pencil events) and Spectrum (ICC profiles).
    func sendVesselFrame(opcode: UInt16, payload: Data)
}
