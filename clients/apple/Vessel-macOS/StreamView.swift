// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import AppKit
import CoreGraphics
import SwiftUI
import VesselCore

struct StreamView: NSViewRepresentable {
    let controller: StreamController

    func makeNSView(context: Context) -> StreamNSView {
        let v = StreamNSView()
        v.wantsLayer = true
        v.layer = CALayer()
        v.layer?.backgroundColor = NSColor.black.cgColor
        controller.video.layer.frame = v.bounds
        controller.video.layer.autoresizingMask = [.layerWidthSizable, .layerHeightSizable]
        v.layer?.addSublayer(controller.video.layer)
        v.controller = controller
        controller.releasePointer = { [weak v] in v?.releasePointer() }
        return v
    }

    func updateNSView(_ nsView: StreamNSView, context: Context) {}

    static func dismantleNSView(_ nsView: StreamNSView, coordinator: ()) {
        nsView.releasePointer()
    }
}

/// Captures keyboard and pointer. A click locks the pointer (hidden and
/// disassociated from cursor position, so only relative deltas flow);
/// Ctrl+Option releases the lock, and Ctrl+Option+Shift plus a letter runs a
/// client action (SessionShortcut) instead of reaching the host.
final class StreamNSView: NSView {
    weak var controller: StreamController?
    private var locked = false
    private var heldModifiers: Set<UInt16> = []
    /// Non-modifier keys sent down to the host and not yet up, by Mac key code.
    /// AppKit delivers no keyUp for a key released while Command is held, so
    /// these are let go when Command comes up; otherwise Cmd+Shift+S leaves S
    /// held on the host.
    private var heldKeys: [UInt16: UInt16] = [:]

    override var acceptsFirstResponder: Bool { true }

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        window?.makeFirstResponder(self)
        window?.acceptsMouseMovedEvents = true
        NotificationCenter.default.removeObserver(self)
        NSWorkspace.shared.notificationCenter.removeObserver(self)
        guard let window else { return }
        // Leaving the stream by any route (Space swipe, Cmd+Tab, Mission
        // Control, another window) must give the cursor back; otherwise it
        // stays detached and parked wherever it was, and the host is left
        // holding whatever modifiers were down.
        let nc = NotificationCenter.default
        nc.addObserver(self, selector: #selector(focusLost), name: NSWindow.didResignKeyNotification, object: window)
        nc.addObserver(self, selector: #selector(focusLost), name: NSApplication.didResignActiveNotification, object: nil)
        NSWorkspace.shared.notificationCenter.addObserver(self, selector: #selector(focusLost),
                                                          name: NSWorkspace.activeSpaceDidChangeNotification, object: nil)
    }

    @objc private func focusLost() {
        for code in heldModifiers {
            if let vk = KeyMap.windowsVK(macKeyCode: code) {
                StreamInput.key(vk: vk, down: false, modifiers: 0)
            }
        }
        heldModifiers.removeAll()
        releaseHeldKeys()
        if locked {
            for b in [StreamInput.buttonLeft, StreamInput.buttonRight, StreamInput.buttonMiddle] {
                StreamInput.mouseButton(b, down: false)
            }
        }
        releasePointer()
    }

    func lockPointer() {
        guard !locked else { return }
        locked = true
        NSCursor.hide()
        CGAssociateMouseAndMouseCursorPosition(0)
    }

    func releasePointer() {
        guard locked else { return }
        locked = false
        CGAssociateMouseAndMouseCursorPosition(1)
        NSCursor.unhide()
    }

    // MARK: Pointer

    override func mouseDown(with e: NSEvent) {
        if !locked { lockPointer(); return }
        StreamInput.mouseButton(StreamInput.buttonLeft, down: true)
    }
    override func mouseUp(with e: NSEvent) { if locked { StreamInput.mouseButton(StreamInput.buttonLeft, down: false) } }
    override func rightMouseDown(with e: NSEvent) { if locked { StreamInput.mouseButton(StreamInput.buttonRight, down: true) } }
    override func rightMouseUp(with e: NSEvent) { if locked { StreamInput.mouseButton(StreamInput.buttonRight, down: false) } }
    override func otherMouseDown(with e: NSEvent) { if locked { StreamInput.mouseButton(StreamInput.buttonMiddle, down: true) } }
    override func otherMouseUp(with e: NSEvent) { if locked { StreamInput.mouseButton(StreamInput.buttonMiddle, down: false) } }

    override func mouseMoved(with e: NSEvent) { relative(e) }
    override func mouseDragged(with e: NSEvent) { relative(e) }
    override func rightMouseDragged(with e: NSEvent) { relative(e) }
    override func otherMouseDragged(with e: NSEvent) { relative(e) }

    // Sub-pixel remainders carried between events, so slow precise movement
    // and gentle trackpad scrolls are not rounded away.
    private var moveRemainder = CGPoint.zero
    private var scrollRemainder = CGPoint.zero

    private func relative(_ e: NSEvent) {
        guard locked else { return }
        moveRemainder.x += e.deltaX
        moveRemainder.y += e.deltaY
        let dx = moveRemainder.x.rounded(.towardZero)
        let dy = moveRemainder.y.rounded(.towardZero)
        moveRemainder.x -= dx
        moveRemainder.y -= dy
        if dx != 0 || dy != 0 { StreamInput.mouseMove(dx: Int(dx), dy: Int(dy)) }
    }

    override func scrollWheel(with e: NSEvent) {
        guard locked else { return }
        // Windows expects 120 units per detent. Trackpads report precise
        // point deltas, which map to fractional detents for smooth scrolling.
        let scale: CGFloat = e.hasPreciseScrollingDeltas ? 4 : 120
        scrollRemainder.x += e.scrollingDeltaX * scale
        scrollRemainder.y += e.scrollingDeltaY * scale
        let dx = scrollRemainder.x.rounded(.towardZero)
        let dy = scrollRemainder.y.rounded(.towardZero)
        scrollRemainder.x -= dx
        scrollRemainder.y -= dy
        if dy != 0 { StreamInput.scroll(highRes: Int(dy)) }
        if dx != 0 { StreamInput.hscroll(highRes: -Int(dx)) }
    }

    // MARK: Keyboard

    private func modifiers(_ f: NSEvent.ModifierFlags) -> UInt8 {
        KeyMap.modifiers(shift: f.contains(.shift), control: f.contains(.control), option: f.contains(.option),
                         command: f.contains(.command)).rawValue
    }

    override func keyDown(with e: NSEvent) {
        let f = e.modifierFlags
        if let action = shortcut(e) {
            if !e.isARepeat { controller?.perform(action) }
            return
        }
        guard let vk = KeyMap.windowsVK(macKeyCode: e.keyCode) else { return }
        heldKeys[e.keyCode] = vk
        StreamInput.key(vk: vk, down: true, modifiers: modifiers(f))
    }

    private func shortcut(_ e: NSEvent) -> SessionShortcut? {
        let f = e.modifierFlags
        return SessionShortcut.match(keyCode: e.keyCode, control: f.contains(.control), option: f.contains(.option),
                                     shift: f.contains(.shift), command: f.contains(.command))
    }

    override func keyUp(with e: NSEvent) {
        // The matching key-down never reached the host, so neither does this.
        if shortcut(e) != nil { return }
        guard let vk = KeyMap.windowsVK(macKeyCode: e.keyCode) else { return }
        heldKeys[e.keyCode] = nil
        StreamInput.key(vk: vk, down: false, modifiers: modifiers(e.modifierFlags))
    }

    // Without this, Cmd-key combinations are consumed by the menu bar before
    // keyDown sees them, and Cmd+C would copy on the Mac instead of the host.
    override func performKeyEquivalent(with e: NSEvent) -> Bool {
        guard window?.firstResponder === self else { return false }
        keyDown(with: e)
        return true
    }

    private func releaseHeldKeys() {
        for vk in heldKeys.values { StreamInput.key(vk: vk, down: false, modifiers: 0) }
        heldKeys.removeAll()
    }

    override func flagsChanged(with e: NSEvent) {
        let f = e.modifierFlags
        // The order matters: these keys go up while the host still sees
        // Command (the Windows key) down, as they did physically.
        if !f.contains(.command), !heldKeys.isEmpty { releaseHeldKeys() }
        if SessionShortcut.releasesPointer(control: f.contains(.control), option: f.contains(.option),
                                           shift: f.contains(.shift), command: f.contains(.command)) {
            releasePointer()
        }
        guard let vk = KeyMap.windowsVK(macKeyCode: e.keyCode) else { return }
        let down = !heldModifiers.contains(e.keyCode)
        if down { heldModifiers.insert(e.keyCode) } else { heldModifiers.remove(e.keyCode) }
        StreamInput.key(vk: vk, down: down, modifiers: modifiers(f))
    }
}
