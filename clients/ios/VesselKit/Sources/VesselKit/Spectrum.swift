// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3 — see LICENSE

#if canImport(UIKit)
import UIKit
import CoreGraphics
import Foundation

/// Spectrum — ICC profile transmission.
///
/// On session start (or display change mid-session), Spectrum reads the
/// client display's color profile from CoreGraphics and ships it to the
/// host. The host's video encoder applies an output color-space conversion
/// matching the client display so wide-gamut content survives the round
/// trip without going through the implicit sRGB clip.
///
/// Frame is sent rarely (once per session + on display change), so the
/// payload is small even with a full ICC profile (~3 KB typical).

public enum SpectrumOpcode {
    /// ICC profile blob. Payload layout:
    ///   u32 width_px       (display resolution at native scale)
    ///   u32 height_px
    ///   u32 scale_x_1000   (native UIScreen.scale * 1000)
    ///   u32 hz_x_1000      (refresh rate * 1000)
    ///   u32 icc_len
    ///   u8  icc_bytes[icc_len]
    /// Opcode per docs/PROTOCOL.md registry (client block); 0x6040 is camera.
    public static let displayProfile: UInt16 = 0x6068
}

public final class Spectrum {

    private weak var channel: VesselControlChannel?

    public init(channel: VesselControlChannel) {
        self.channel = channel
        NotificationCenter.default.addObserver(
            self,
            selector: #selector(displayDidChange(_:)),
            name: UIScreen.modeDidChangeNotification,
            object: nil
        )
    }

    deinit {
        NotificationCenter.default.removeObserver(self)
    }

    /// Send the current main-screen ICC profile to the host. Call once on
    /// session start.
    public func sendCurrentProfile() {
        guard let payload = makePayload(for: UIScreen.main) else { return }
        channel?.sendVesselFrame(opcode: SpectrumOpcode.displayProfile, payload: payload)
    }

    @objc private func displayDidChange(_: Notification) {
        sendCurrentProfile()
    }

    private func makePayload(for screen: UIScreen) -> Data? {
        // CoreGraphics ICC bytes for the screen's color space.
        let cs: CGColorSpace
        if #available(iOS 16.0, *), let traitCS = screen.traitCollection.displayGamut == .P3
            ? CGColorSpace(name: CGColorSpace.displayP3)
            : CGColorSpace(name: CGColorSpace.sRGB) {
            cs = traitCS
        } else if let displayP3 = CGColorSpace(name: CGColorSpace.displayP3) {
            cs = displayP3
        } else {
            return nil
        }
        guard let iccData = cs.copyICCData() as Data? else { return nil }

        let native = screen.nativeBounds.size
        let width = UInt32(native.width)
        let height = UInt32(native.height)
        let scaleX1000 = UInt32(screen.scale * 1000)
        let hz: Double
        if #available(iOS 15.0, *) {
            hz = Double(screen.maximumFramesPerSecond)
        } else {
            hz = 60.0
        }
        let hzX1000 = UInt32(hz * 1000)

        var payload = Data()
        payload.appendLE(width)
        payload.appendLE(height)
        payload.appendLE(scaleX1000)
        payload.appendLE(hzX1000)
        payload.appendLE(UInt32(iccData.count))
        payload.append(iccData)
        return payload
    }
}

private extension Data {
    mutating func appendLE(_ value: UInt32) {
        var v = value.littleEndian
        Swift.withUnsafeBytes(of: &v) { append(contentsOf: $0) }
    }
}

#else
import Foundation
public final class Spectrum {
    public init(channel _: VesselControlChannel) {}
    public func sendCurrentProfile() {}
}
#endif
