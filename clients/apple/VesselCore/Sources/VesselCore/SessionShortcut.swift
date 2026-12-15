// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import Foundation

/// Client-side chords handled during a stream instead of being forwarded.
/// Every chord is Ctrl+Option+Shift plus a letter: a Windows host has no use
/// for Win+Alt+Shift (or Ctrl+Alt+Shift with the swap off) on these letters,
/// and Cmd and Ctrl combinations stay free for the host.
public enum SessionShortcut: CaseIterable, Sendable {
    case disconnect
    case quitSession
    case settings
    case fullScreen
    case toggleMicrophone
    case toggleCamera

    /// macOS virtual key code (kVK_ANSI_*) of the letter.
    public var keyCode: UInt16 {
        switch self {
        case .disconnect: 0x02 // D
        case .quitSession: 0x0C // Q
        case .settings: 0x01 // S
        case .fullScreen: 0x03 // F
        case .toggleMicrophone: 0x2E // M
        case .toggleCamera: 0x08 // C
        }
    }

    public var letter: Character {
        switch self {
        case .disconnect: "d"
        case .quitSession: "q"
        case .settings: "s"
        case .fullScreen: "f"
        case .toggleMicrophone: "m"
        case .toggleCamera: "c"
        }
    }

    public var title: String {
        switch self {
        case .disconnect: "Disconnect"
        case .quitSession: "Quit Session"
        case .settings: "Settings"
        case .fullScreen: "Toggle Full Screen"
        case .toggleMicrophone: "Toggle Microphone"
        case .toggleCamera: "Toggle Camera"
        }
    }

    public var chordLabel: String { "Ctrl+Option+Shift+\(String(letter).uppercased())" }

    /// The chord for a key-down. Command must be up, so Cmd-based host
    /// shortcuts that happen to include these modifiers still pass through.
    public static func match(keyCode: UInt16, control: Bool, option: Bool, shift: Bool,
                             command: Bool) -> SessionShortcut? {
        guard control, option, shift, !command else { return nil }
        return allCases.first { $0.keyCode == keyCode }
    }

    /// Ctrl+Option alone releases the pointer lock.
    public static func releasesPointer(control: Bool, option: Bool, shift: Bool, command: Bool) -> Bool {
        control && option && !shift && !command
    }

    public static let releasePointerLabel = "Ctrl+Option"
}
