// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3 — see LICENSE

#if canImport(UIKit)
import UIKit
import Foundation

/// Quill — Apple Pencil → Wintab/Windows Ink event translator.
///
/// iOS exposes pen events via `UITouch` (when `.type == .pencil`) and
/// `UIPencilInteraction` for double-tap / squeeze gestures on Pencil Pro.
/// Quill converts each pen event into a Vessel control-channel frame that
/// the host's input.cpp deserializes and dispatches via SS_PEN_PACKET (the
/// existing GameStream pen path) plus a Vessel extension for Pencil-specific
/// data (azimuth, altitude, tap gestures) that Wintab on Windows exposes.

public enum QuillOpcode {
    /// Standard pen position / pressure / tilt. Wire payload mirrors
    /// SS_PEN_PACKET that Apollo already parses.
    public static let penEvent: UInt16 = 0x6030
    /// Pencil-specific Apple events (double-tap, squeeze, hover state).
    /// Translated to AppCommand on the Windows side.
    public static let pencilGesture: UInt16 = 0x6031
}

public final class Quill {

    public enum ToolType: UInt8 {
        case unknown = 0
        case pen     = 1
        case eraser  = 2
    }

    public enum EventType: UInt8 {
        case down = 0
        case move = 1
        case up   = 2
        case hover = 3
    }

    private weak var channel: VesselControlChannel?

    public init(channel: VesselControlChannel) {
        self.channel = channel
    }

    /// Called from the streaming view's `touchesBegan/Moved/Ended/Cancelled`.
    /// The Moonlight-iOS fork already does this dispatch; the only change is
    /// to call this method for `touch.type == .pencil` events instead of
    /// (or alongside) the existing touch handling.
    public func handle(_ touch: UITouch, in view: UIView) {
        guard touch.type == .pencil else { return }

        let loc = touch.preciseLocation(in: view)
        let normX = Float(loc.x / view.bounds.width)
        let normY = Float(loc.y / view.bounds.height)

        let evType: EventType
        switch touch.phase {
        case .began:      evType = .down
        case .moved:      evType = .move
        case .ended, .cancelled: evType = .up
        default:          evType = .hover
        }

        let toolType: ToolType
        if #available(iOS 14.0, *) {
            // UITouch.estimatedPropertiesExpectingUpdates includes .force +
            // .altitude / .azimuth — we use the actual values since they
            // arrive on the touch directly.
            toolType = .pen
        } else {
            toolType = .pen
        }

        // Payload layout (matches what host's input.cpp expects, mirroring
        // SS_PEN_PACKET with Vessel-extended fields appended):
        //   u8  event_type
        //   u8  tool_type
        //   u8  pen_buttons   (Pencil has no buttons; 0)
        //   u8  tilt          (degrees 0..90; LI_TILT_UNKNOWN = 0xFF)
        //   u16 rotation      (degrees 0..360; LI_ROT_UNKNOWN = 0xFFFF)
        //   f32 x_normalized  (0..1, little-endian)
        //   f32 y_normalized
        //   f32 pressure      (0..1)
        //   f32 contact_major (mm)
        //   f32 contact_minor (mm)
        var payload = Data()
        payload.append(evType.rawValue)
        payload.append(toolType.rawValue)
        payload.append(0)  // no buttons
        payload.append(tiltByte(touch))
        payload.appendLE(rotationDegrees(touch))
        payload.appendLE(normX)
        payload.appendLE(normY)
        payload.appendLE(Float(touch.force / max(touch.maximumPossibleForce, 0.0001)))
        payload.appendLE(Float(touch.majorRadius))
        payload.appendLE(Float(touch.majorRadiusTolerance))

        channel?.sendVesselFrame(opcode: QuillOpcode.penEvent, payload: payload)
    }

    /// Apple Pencil Pro squeeze / double-tap. The Moonlight-iOS fork wires
    /// `UIPencilInteractionDelegate` and calls this on each gesture.
    public func handlePencilGesture(_ gesture: PencilGesture) {
        var payload = Data()
        payload.append(gesture.rawValue)
        channel?.sendVesselFrame(opcode: QuillOpcode.pencilGesture, payload: payload)
    }

    public enum PencilGesture: UInt8 {
        case doubleTap = 0
        case squeeze   = 1
        case barrelRoll = 2
    }

    // MARK: - Helpers

    private func tiltByte(_ touch: UITouch) -> UInt8 {
        // altitudeAngle: 0 = perpendicular to screen, π/2 = parallel
        // Tilt as Wintab expects: 0 = perpendicular, 90 = parallel
        let degrees = (Double.pi / 2 - touch.altitudeAngle) * (180.0 / .pi)
        let clamped = max(0, min(90, degrees))
        return UInt8(clamped)
    }

    private func rotationDegrees(_ touch: UITouch) -> UInt16 {
        // azimuthAngle in radians, 0 = pointing right. Wintab uses degrees.
        let degrees = touch.azimuthAngle(in: nil) * (180.0 / .pi)
        let normalized = degrees.truncatingRemainder(dividingBy: 360)
        let positive = normalized < 0 ? normalized + 360 : normalized
        return UInt16(positive)
    }
}

// Small Data helpers for little-endian appends.
private extension Data {
    mutating func appendLE(_ value: UInt16) {
        var v = value.littleEndian
        Swift.withUnsafeBytes(of: &v) { append(contentsOf: $0) }
    }
    mutating func appendLE(_ value: Float) {
        var v = value.bitPattern.littleEndian
        Swift.withUnsafeBytes(of: &v) { append(contentsOf: $0) }
    }
}

#else
import Foundation
public final class Quill {
    public init(channel _: VesselControlChannel) {}
}
#endif
