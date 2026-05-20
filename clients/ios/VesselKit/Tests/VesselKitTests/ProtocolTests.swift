// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3 — see LICENSE

import XCTest
@testable import VesselKit

/// Tiny channel double for unit tests — records what VesselKit asks us to
/// send so assertions can compare against expected wire payloads.
final class RecordingChannel: VesselControlChannel {
    var availStates: [MicAvailState] = []
    var frames: [(UInt16, Data)] = []

    func sendMicAvail(_ state: MicAvailState) {
        availStates.append(state)
    }
    func sendVesselFrame(opcode: UInt16, payload: Data) {
        frames.append((opcode, payload))
    }
}

final class ProtocolTests: XCTestCase {

    func testOpcodeConstantsMatchSpec() {
        XCTAssertEqual(DemandBridgeOpcode.micDemandStart, 0x6010)
        XCTAssertEqual(DemandBridgeOpcode.micDemandStop, 0x6011)
        XCTAssertEqual(DemandBridgeOpcode.micDemandHeartbeat, 0x6012)
        XCTAssertEqual(DemandBridgeOpcode.micAvailReady, 0x6020)
        XCTAssertEqual(DemandBridgeOpcode.micAvailDegraded, 0x6021)
        XCTAssertEqual(DemandBridgeOpcode.micAvailNone, 0x6022)
    }

    func testMicAvailStateOpcode() {
        XCTAssertEqual(MicAvailState.ready.opcode, 0x6020)
        XCTAssertEqual(MicAvailState.degraded(.permissionDenied).opcode, 0x6021)
        XCTAssertEqual(MicAvailState.none(.routeMidSession).opcode, 0x6022)
    }

    func testMicAvailReasonByte() {
        XCTAssertEqual(MicAvailState.ready.reasonByte, 0)
        XCTAssertEqual(MicAvailState.degraded(.permissionDenied).reasonByte, 0x01)
        XCTAssertEqual(MicAvailState.degraded(.noCommsProfile).reasonByte, 0x02)
        XCTAssertEqual(MicAvailState.none(.routeMidSession).reasonByte, 0x03)
    }

    func testDispatchInboundHeartbeatParsesActiveMs() {
        let channel = RecordingChannel()
        let kit = VesselKit(channel: channel)

        var payload = Data()
        let activeMs: UInt32 = 5500
        var le = activeMs.littleEndian
        Swift.withUnsafeBytes(of: &le) { payload.append(contentsOf: $0) }

        kit.dispatchInbound(opcode: DemandBridgeOpcode.micDemandHeartbeat,
                             payload: payload)
        // No assertion failures — handleMicDemandHeartbeat is a no-op in
        // the no-UI path. This test just proves the dispatcher doesn't
        // crash on a well-formed heartbeat payload.
    }
}
