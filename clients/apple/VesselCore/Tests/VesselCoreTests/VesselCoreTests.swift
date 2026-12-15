// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import XCTest
@testable import VesselCore

final class ServerInfoTests: XCTestCase {
    func testParsesServerInfo() throws {
        let xml = """
        <?xml version="1.0" encoding="utf-8"?>
        <root status_code="200"><hostname>host</hostname><appversion>7.1.431.-1</appversion>
        <GfeVersion>3.23.0.74</GfeVersion><uniqueid>ABCDEF</uniqueid><HttpsPort>47984</HttpsPort>
        <ExternalPort>47989</ExternalPort><PairStatus>1</PairStatus><currentgame>0</currentgame>
        <state>SUNSHINE_SERVER_FREE</state><ServerCodecModeSupport>259</ServerCodecModeSupport></root>
        """
        let info = try ServerInfo.parse(Data(xml.utf8))
        XCTAssertEqual(info.hostname, "host")
        XCTAssertEqual(info.uniqueId, "ABCDEF")
        XCTAssertTrue(info.paired)
        XCTAssertTrue(info.supportsHEVC)
        XCTAssertFalse(info.supportsHEVCMain10)
        XCTAssertFalse(info.isBusy)
    }

    func testErrorStatusThrows() {
        let xml = #"<root status_code="401" status_message="The client is not authorized"></root>"#
        XCTAssertThrowsError(try ServerInfo.parse(Data(xml.utf8))) { err in
            XCTAssertEqual(err as? HostError, .status(code: 401, message: "The client is not authorized"))
        }
    }

    func testParsesAppList() throws {
        let xml = """
        <root status_code="200"><App><IsHdrSupported>1</IsHdrSupported><AppTitle>Desktop</AppTitle><ID>881448767</ID></App>
        <App><AppTitle>Steam</AppTitle><ID>12</ID></App></root>
        """
        let apps = try HostApp.parseList(Data(xml.utf8))
        XCTAssertEqual(apps, [HostApp(id: 881448767, title: "Desktop", hdrSupported: true),
                              HostApp(id: 12, title: "Steam", hdrSupported: false)])
    }
}

final class AnnexBTests: XCTestCase {
    func testSplitsMixedStartCodes() {
        let data = Data([0, 0, 0, 1, 0x67, 0xAA, 0, 0, 1, 0x68, 0xBB, 0xCC])
        XCTAssertEqual(AnnexB.nalUnits(data), [Data([0x67, 0xAA]), Data([0x68, 0xBB, 0xCC])])
    }

    func testLengthPrefixes() {
        let data = Data([0, 0, 0, 1, 0x65, 1, 2])
        XCTAssertEqual(AnnexB.toLengthPrefixed(data), Data([0, 0, 0, 3, 0x65, 1, 2]))
    }
}

final class KeyMapTests: XCTestCase {
    func testLettersAndDigits() {
        XCTAssertEqual(KeyMap.windowsVK(macKeyCode: 0x00, swapCommandControl: true), 0x41) // A
        XCTAssertEqual(KeyMap.windowsVK(macKeyCode: 0x1D, swapCommandControl: true), 0x30) // 0
    }

    func testCommandControlSwap() {
        XCTAssertEqual(KeyMap.windowsVK(macKeyCode: 0x37, swapCommandControl: true), 0xA2)
        XCTAssertEqual(KeyMap.windowsVK(macKeyCode: 0x3B, swapCommandControl: true), 0x5B)
        XCTAssertEqual(KeyMap.windowsVK(macKeyCode: 0x37, swapCommandControl: false), 0x5B)
        let m = KeyMap.modifiers(shift: false, control: false, option: false, command: true, swapCommandControl: true)
        XCTAssertEqual(m, .ctrl)
    }

    func testPositionalMappingWithoutSwap() {
        XCTAssertEqual(KeyMap.windowsVK(macKeyCode: 0x37, swapCommandControl: false), 0x5B) // Cmd -> Win
        XCTAssertEqual(KeyMap.windowsVK(macKeyCode: 0x3B, swapCommandControl: false), 0xA2) // Ctrl -> Ctrl
        XCTAssertEqual(KeyMap.modifiers(shift: false, control: false, option: false, command: true,
                                        swapCommandControl: false), .meta)
        XCTAssertEqual(KeyMap.modifiers(shift: false, control: true, option: false, command: false,
                                        swapCommandControl: false), .ctrl)
    }
}
