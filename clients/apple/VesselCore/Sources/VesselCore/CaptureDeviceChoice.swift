// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import Foundation

/// A camera or microphone as the settings picker lists it.
public struct CaptureDeviceInfo: Equatable, Hashable, Sendable, Identifiable {
    public var id: String
    public var name: String
    public var isBuiltIn: Bool

    public init(id: String, name: String, isBuiltIn: Bool) {
        self.id = id
        self.name = name
        self.isBuiltIn = isBuiltIn
    }
}

/// Which capture device a session uses, given what the user saved and what is
/// plugged in right now.
public enum CaptureDeviceChoice {
    /// Stored when the user explicitly picks the system default device.
    public static let systemDefault = ""

    public struct Resolution: Equatable, Sendable {
        /// The device to open, or nil for the system default.
        public var deviceID: String?
        /// True when a saved device was missing and a substitute was chosen.
        public var fellBack: Bool

        public init(deviceID: String?, fellBack: Bool) {
            self.deviceID = deviceID
            self.fellBack = fellBack
        }
    }

    /// `saved` is nil when the user never chose. A first run and a missing
    /// device both land on the built-in device when there is one, because the
    /// system default input follows whatever headset connected last, and
    /// capturing from Bluetooth headphones drops their output to the HFP
    /// profile.
    public static func resolve(saved: String?, available: [CaptureDeviceInfo]) -> Resolution {
        let builtIn = available.first(where: \.isBuiltIn)?.id
        guard let saved else { return Resolution(deviceID: builtIn, fellBack: false) }
        if saved == systemDefault { return Resolution(deviceID: nil, fellBack: false) }
        if available.contains(where: { $0.id == saved }) { return Resolution(deviceID: saved, fellBack: false) }
        return Resolution(deviceID: builtIn, fellBack: true)
    }
}

/// One capture format reduced to what the camera picker compares.
public struct CaptureFormatInfo: Equatable, Sendable {
    public var width: Int32
    public var height: Int32
    public var maxFrameRate: Double

    public init(width: Int32, height: Int32, maxFrameRate: Double) {
        self.width = width
        self.height = height
        self.maxFrameRate = maxFrameRate
    }
}

public enum CaptureFormatChoice {
    /// Index of the format to capture in for a `width` x `height` stream at
    /// `fps`: the smallest format at least that large that reaches `fps`,
    /// else the largest one that reaches `fps`, else the fastest. Nil only for
    /// an empty list.
    public static func pick(_ formats: [CaptureFormatInfo], width: Int32 = 1280, height: Int32 = 720,
                            fps: Double = 30) -> Int? {
        let fast = formats.indices.filter { formats[$0].maxFrameRate + 0.01 >= fps }
        let area = { (i: Int) in Int64(formats[i].width) * Int64(formats[i].height) }
        let bigEnough = fast.filter { formats[$0].width >= width && formats[$0].height >= height }
        if let best = bigEnough.min(by: { area($0) < area($1) }) { return best }
        if let best = fast.max(by: { area($0) < area($1) }) { return best }
        return formats.indices.max(by: { formats[$0].maxFrameRate < formats[$1].maxFrameRate })
    }
}
