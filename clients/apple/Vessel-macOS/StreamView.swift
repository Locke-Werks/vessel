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
        v.onExit = { controller.stop() }
        return v
    }

    func updateNSView(_ nsView: StreamNSView, context: Context) {}

    static func dismantleNSView(_ nsView: StreamNSView, coordinator: ()) {
        nsView.releasePointer()
    }
}

/// Captures keyboard and pointer. A click locks the pointer (hidden and
/// disassociated from cursor position, so only relative deltas flow);
/// Ctrl+Option+Shift+Q exits the stream and Ctrl+Option releases the lock,
/// both chosen because a Windows host has no use for that chord.
final class StreamNSView: NSView {
    var swapCommandControl = true
    var onExit: (() -> Void)?
    private var locked = false
    private var heldModifiers: Set<UInt16> = []

    override var acceptsFirstResponder: Bool { true }

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        window?.makeFirstResponder(self)
        window?.acceptsMouseMovedEvents = true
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

    private func relative(_ e: NSEvent) {
        guard locked else { return }
        StreamInput.mouseMove(dx: Int(e.deltaX), dy: Int(e.deltaY))
    }

    override func scrollWheel(with e: NSEvent) {
        guard locked else { return }
        // Windows expects 120 units per detent. Trackpads report precise
        // point deltas, which map to fractional detents for smooth scrolling.
        let scale: CGFloat = e.hasPreciseScrollingDeltas ? 4 : 120
        let dy = Int(e.scrollingDeltaY * scale)
        let dx = Int(e.scrollingDeltaX * scale)
        if dy != 0 { StreamInput.scroll(highRes: dy) }
        if dx != 0 { StreamInput.hscroll(highRes: -dx) }
    }

    // MARK: Keyboard

    private func modifiers(_ f: NSEvent.ModifierFlags) -> UInt8 {
        KeyMap.modifiers(shift: f.contains(.shift), control: f.contains(.control), option: f.contains(.option),
                         command: f.contains(.command), swapCommandControl: swapCommandControl).rawValue
    }

    override func keyDown(with e: NSEvent) {
        let f = e.modifierFlags
        if f.contains([.control, .option, .shift]), e.keyCode == 0x0C { releasePointer(); onExit?(); return }
        guard let vk = KeyMap.windowsVK(macKeyCode: e.keyCode, swapCommandControl: swapCommandControl) else { return }
        StreamInput.key(vk: vk, down: true, modifiers: modifiers(f))
    }

    override func keyUp(with e: NSEvent) {
        guard let vk = KeyMap.windowsVK(macKeyCode: e.keyCode, swapCommandControl: swapCommandControl) else { return }
        StreamInput.key(vk: vk, down: false, modifiers: modifiers(e.modifierFlags))
    }

    // Without this, Cmd-key combinations are consumed by the menu bar before
    // keyDown sees them, and Cmd+C would copy on the Mac instead of the host.
    override func performKeyEquivalent(with e: NSEvent) -> Bool {
        guard window?.firstResponder === self else { return false }
        keyDown(with: e)
        return true
    }

    override func flagsChanged(with e: NSEvent) {
        let f = e.modifierFlags
        if f.contains([.control, .option]), !f.contains(.shift), !f.contains(.command) { releasePointer() }
        guard let vk = KeyMap.windowsVK(macKeyCode: e.keyCode, swapCommandControl: swapCommandControl) else { return }
        let down = !heldModifiers.contains(e.keyCode)
        if down { heldModifiers.insert(e.keyCode) } else { heldModifiers.remove(e.keyCode) }
        StreamInput.key(vk: vk, down: down, modifiers: modifiers(f))
    }
}
