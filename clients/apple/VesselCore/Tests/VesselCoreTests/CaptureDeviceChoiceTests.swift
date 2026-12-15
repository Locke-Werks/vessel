// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import XCTest
@testable import VesselCore

final class CaptureDeviceChoiceTests: XCTestCase {
    private let builtIn = CaptureDeviceInfo(id: "builtin", name: "MacBook Air Microphone", isBuiltIn: true)
    private let airpods = CaptureDeviceInfo(id: "airpods", name: "AirPods Pro", isBuiltIn: false)
    private let usb = CaptureDeviceInfo(id: "usb", name: "USB Mic", isBuiltIn: false)

    private func resolve(_ saved: String?, _ list: [CaptureDeviceInfo]) -> CaptureDeviceChoice.Resolution {
        CaptureDeviceChoice.resolve(saved: saved, available: list)
    }

    func testNoSavedChoiceDefaultsToBuiltIn() {
        XCTAssertEqual(resolve(nil, [airpods, builtIn]), .init(deviceID: "builtin", fellBack: false))
    }

    func testNoSavedChoiceWithoutBuiltInIsSystemDefault() {
        XCTAssertEqual(resolve(nil, [airpods, usb]), .init(deviceID: nil, fellBack: false))
    }

    func testExplicitSystemDefaultIsKept() {
        XCTAssertEqual(resolve(CaptureDeviceChoice.systemDefault, [builtIn, usb]), .init(deviceID: nil, fellBack: false))
    }

    func testPresentSavedDeviceIsUsed() {
        XCTAssertEqual(resolve("usb", [builtIn, usb]), .init(deviceID: "usb", fellBack: false))
    }

    func testMissingSavedDeviceFallsBackToBuiltIn() {
        XCTAssertEqual(resolve("usb", [airpods, builtIn]), .init(deviceID: "builtin", fellBack: true))
    }

    func testMissingSavedDeviceWithoutBuiltInFallsBackToSystemDefault() {
        XCTAssertEqual(resolve("usb", [airpods]), .init(deviceID: nil, fellBack: true))
        XCTAssertEqual(resolve("usb", []), .init(deviceID: nil, fellBack: true))
    }

    func testFormatPrefersSmallestAtLeast720p30() {
        let f = [
            CaptureFormatInfo(width: 1920, height: 1080, maxFrameRate: 30),
            CaptureFormatInfo(width: 640, height: 480, maxFrameRate: 30),
            CaptureFormatInfo(width: 1280, height: 720, maxFrameRate: 30),
            CaptureFormatInfo(width: 1280, height: 720, maxFrameRate: 30),
        ]
        XCTAssertEqual(CaptureFormatChoice.pick(f), 2)
    }

    func testFormatSkips720pThatCannotReach30() {
        let f = [
            CaptureFormatInfo(width: 1280, height: 720, maxFrameRate: 15),
            CaptureFormatInfo(width: 1920, height: 1080, maxFrameRate: 30),
            CaptureFormatInfo(width: 3840, height: 2160, maxFrameRate: 30),
        ]
        XCTAssertEqual(CaptureFormatChoice.pick(f), 1)
    }

    func testFormatAcceptsFractional30() {
        let f = [CaptureFormatInfo(width: 1280, height: 720, maxFrameRate: 29.999)]
        XCTAssertEqual(CaptureFormatChoice.pick(f), 0)
    }

    func testFormatFallsBackToLargestAt30ThenFastest() {
        let small = [
            CaptureFormatInfo(width: 640, height: 360, maxFrameRate: 30),
            CaptureFormatInfo(width: 960, height: 540, maxFrameRate: 30),
        ]
        XCTAssertEqual(CaptureFormatChoice.pick(small), 1)
        let slow = [
            CaptureFormatInfo(width: 1920, height: 1080, maxFrameRate: 15),
            CaptureFormatInfo(width: 1280, height: 720, maxFrameRate: 24),
        ]
        XCTAssertEqual(CaptureFormatChoice.pick(slow), 1)
        XCTAssertNil(CaptureFormatChoice.pick([]))
    }
}
