// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import XCTest
@testable import VesselCore

final class SessionShortcutTests: XCTestCase {
    private func match(_ key: UInt16, ctrl: Bool = true, opt: Bool = true, shift: Bool = true,
                       cmd: Bool = false) -> SessionShortcut? {
        SessionShortcut.match(keyCode: key, control: ctrl, option: opt, shift: shift, command: cmd)
    }

    func testEachChordMatchesItsLetter() {
        XCTAssertEqual(match(0x02), .disconnect)
        XCTAssertEqual(match(0x0C), .quitSession)
        XCTAssertEqual(match(0x01), .settings)
        XCTAssertEqual(match(0x03), .fullScreen)
        XCTAssertEqual(match(0x2E), .toggleMicrophone)
        XCTAssertEqual(match(0x08), .toggleCamera)
    }

    func testKeyCodesAreDistinctAndMapToTheirLetters() {
        let codes = SessionShortcut.allCases.map(\.keyCode)
        XCTAssertEqual(Set(codes).count, codes.count)
        for s in SessionShortcut.allCases {
            // KeyMap maps the same kVK code to the Windows VK of the letter.
            let vk = KeyMap.windowsVK(macKeyCode: s.keyCode, swapCommandControl: false)
            XCTAssertEqual(vk, UInt16(String(s.letter).uppercased().unicodeScalars.first!.value))
        }
    }

    func testMissingModifierPassesThrough() {
        XCTAssertNil(match(0x0C, ctrl: false))
        XCTAssertNil(match(0x0C, opt: false))
        XCTAssertNil(match(0x0C, shift: false))
    }

    func testCommandHeldPassesThrough() {
        XCTAssertNil(match(0x0C, cmd: true))
    }

    func testUnboundLetterPassesThrough() {
        XCTAssertNil(match(0x00)) // A
    }

    func testReleasePointerIsCtrlOptionOnly() {
        XCTAssertTrue(SessionShortcut.releasesPointer(control: true, option: true, shift: false, command: false))
        XCTAssertFalse(SessionShortcut.releasesPointer(control: true, option: true, shift: true, command: false))
        XCTAssertFalse(SessionShortcut.releasesPointer(control: true, option: true, shift: false, command: true))
        XCTAssertFalse(SessionShortcut.releasesPointer(control: true, option: false, shift: false, command: false))
    }

    func testChordLabel() {
        XCTAssertEqual(SessionShortcut.quitSession.chordLabel, "Ctrl+Option+Shift+Q")
    }
}
