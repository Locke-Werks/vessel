// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import XCTest
@testable import VesselCore

final class KeyMapHIDTests: XCTestCase {
    func testLettersDigitsAndFunctionKeys() {
        XCTAssertEqual(KeyMap.windowsVK(hidUsage: 0x04), 0x41) // A
        XCTAssertEqual(KeyMap.windowsVK(hidUsage: 0x1D), 0x5A) // Z
        XCTAssertEqual(KeyMap.windowsVK(hidUsage: 0x1E), 0x31) // 1
        XCTAssertEqual(KeyMap.windowsVK(hidUsage: 0x26), 0x39) // 9
        XCTAssertEqual(KeyMap.windowsVK(hidUsage: 0x27), 0x30) // 0
        XCTAssertEqual(KeyMap.windowsVK(hidUsage: 0x3A), 0x70) // F1
        XCTAssertEqual(KeyMap.windowsVK(hidUsage: 0x45), 0x7B) // F12
    }

    func testModifiersAreSided() {
        XCTAssertEqual(KeyMap.windowsVK(hidUsage: 0xE0), 0xA2) // left Ctrl
        XCTAssertEqual(KeyMap.windowsVK(hidUsage: 0xE5), 0xA1) // right Shift
        XCTAssertEqual(KeyMap.windowsVK(hidUsage: 0xE3), 0x5B) // left Command -> Win
    }

    func testAgreesWithMacTableOnSharedKeys() {
        // (HID usage, Mac key code) pairs for the same physical key.
        let pairs: [(UInt16, UInt16)] = [
            (0x28, 0x24), (0x2C, 0x31), (0x2A, 0x33), (0x4C, 0x75), (0x50, 0x7B),
            (0x2D, 0x1B), (0x35, 0x32), (0x38, 0x2C), (0x58, 0x4C), (0x62, 0x52),
        ]
        for (hid, mac) in pairs {
            XCTAssertEqual(KeyMap.windowsVK(hidUsage: hid), KeyMap.windowsVK(macKeyCode: mac), "HID \(hid)")
        }
    }

    func testUnknownUsageIsNil() {
        XCTAssertNil(KeyMap.windowsVK(hidUsage: 0x00))
        XCTAssertNil(KeyMap.windowsVK(hidUsage: 0xFF))
    }
}
