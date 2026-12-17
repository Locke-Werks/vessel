// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import GameController
import SwiftUI
import UIKit
import VesselCore

struct StreamView: UIViewControllerRepresentable {
    let controller: StreamController

    func makeUIViewController(context: Context) -> StreamViewController {
        StreamViewController(controller: controller)
    }

    func updateUIViewController(_ vc: StreamViewController, context: Context) {}

    static func dismantleUIViewController(_ vc: StreamViewController, coordinator: ()) {
        vc.teardown()
    }
}

/// Hosts the stream. While it is up the root controller asks iPadOS for
/// pointer lock, so a trackpad or mouse stops driving the iPad cursor and its
/// raw motion arrives through GCMouse instead.
final class StreamViewController: UIViewController {
    private let controller: StreamController
    private let streamView = StreamUIView()
    private var mouseObservers: [NSObjectProtocol] = []

    init(controller: StreamController) {
        self.controller = controller
        super.init(nibName: nil, bundle: nil)
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) is not used") }

    override func loadView() {
        streamView.attach(controller.video.layer)
        view = streamView
    }

    override func viewDidLoad() {
        super.viewDidLoad()
        controller.showKeyboard = { [weak self] in self?.streamView.toggleSoftwareKeyboard() }
        GCMouse.mice().forEach(bind)
        let nc = NotificationCenter.default
        mouseObservers.append(nc.addObserver(forName: .GCMouseDidConnect, object: nil, queue: .main) { [weak self] n in
            MainActor.assumeIsolated { (n.object as? GCMouse).map { self?.bind($0) } }
        })
    }

    override func viewDidAppear(_ animated: Bool) {
        super.viewDidAppear(animated)
        streamView.becomeFirstResponder()
        RootHostingController.streaming = true
    }

    func teardown() {
        RootHostingController.streaming = false
        streamView.releaseAll()
        mouseObservers.forEach { NotificationCenter.default.removeObserver($0) }
        mouseObservers.removeAll()
        for m in GCMouse.mice() { unbind(m) }
    }

    // MARK: Trackpad and mouse (locked)

    private var scrollRemainder = CGPoint.zero

    private func bind(_ mouse: GCMouse) {
        guard let input = mouse.mouseInput else { return }
        input.mouseMovedHandler = { _, dx, dy in
            // GameController reports y up; the host wants y down.
            StreamInput.mouseMove(dx: Int(dx.rounded()), dy: Int((-dy).rounded()))
        }
        input.leftButton.pressedChangedHandler = { _, _, down in
            StreamInput.mouseButton(StreamInput.buttonLeft, down: down)
        }
        input.rightButton?.pressedChangedHandler = { _, _, down in
            StreamInput.mouseButton(StreamInput.buttonRight, down: down)
        }
        input.middleButton?.pressedChangedHandler = { _, _, down in
            StreamInput.mouseButton(StreamInput.buttonMiddle, down: down)
        }
        input.scroll.valueChangedHandler = { [weak self] _, x, y in
            guard let self else { return }
            // Windows expects 120 units per detent; trackpad scroll arrives as
            // small continuous values, which map to fractional detents.
            self.scrollRemainder.x += CGFloat(x) * 4
            self.scrollRemainder.y += CGFloat(y) * 4
            let sx = self.scrollRemainder.x.rounded(.towardZero)
            let sy = self.scrollRemainder.y.rounded(.towardZero)
            self.scrollRemainder.x -= sx
            self.scrollRemainder.y -= sy
            if sy != 0 { StreamInput.scroll(highRes: Int(sy)) }
            if sx != 0 { StreamInput.hscroll(highRes: Int(sx)) }
        }
    }

    private func unbind(_ mouse: GCMouse) {
        guard let input = mouse.mouseInput else { return }
        input.mouseMovedHandler = nil
        input.leftButton.pressedChangedHandler = nil
        input.rightButton?.pressedChangedHandler = nil
        input.middleButton?.pressedChangedHandler = nil
        input.scroll.valueChangedHandler = nil
    }
}

/// The video surface, keyboard input and touch gestures.
///
/// Touch works as a trackpad on the host's cursor: one finger moves it, a tap
/// clicks, a two-finger tap right-clicks, two fingers scroll, and a press then
/// drag holds the left button. Only direct touches are handled here; a
/// trackpad or mouse is read through GCMouse while the pointer is locked.
final class StreamUIView: UIView, UIKeyInput {
    private var videoLayer: CALayer?
    private var heldKeys: Set<UInt16> = []
    private var keyboardShown = false

    override init(frame: CGRect) {
        super.init(frame: frame)
        backgroundColor = .black
        isMultipleTouchEnabled = true
        installGestures()
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) is not used") }

    func attach(_ layer: CALayer) {
        videoLayer = layer
        self.layer.addSublayer(layer)
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        videoLayer?.frame = bounds
        CATransaction.commit()
    }

    override var canBecomeFirstResponder: Bool { true }

    /// The software keyboard only appears on request; with it hidden the view
    /// still takes hardware keys as first responder.
    override var inputView: UIView? { keyboardShown ? nil : UIView(frame: .zero) }

    func toggleSoftwareKeyboard() {
        keyboardShown.toggle()
        reloadInputViews()
        becomeFirstResponder()
    }

    /// Lets go of everything the host might think is still held.
    func releaseAll() {
        for vk in heldKeys { StreamInput.key(vk: vk, down: false, modifiers: 0) }
        heldKeys.removeAll()
        if dragging { StreamInput.mouseButton(StreamInput.buttonLeft, down: false); dragging = false }
    }

    // MARK: Hardware keyboard

    private func modifiers(_ f: UIKeyModifierFlags) -> UInt8 {
        KeyMap.modifiers(shift: f.contains(.shift), control: f.contains(.control), option: f.contains(.alternate),
                         command: f.contains(.command)).rawValue
    }

    override func pressesBegan(_ presses: Set<UIPress>, with event: UIPressesEvent?) {
        var unhandled = Set<UIPress>()
        for p in presses {
            guard let key = p.key, let vk = KeyMap.windowsVK(hidUsage: UInt16(key.keyCode.rawValue)) else {
                unhandled.insert(p); continue
            }
            heldKeys.insert(vk)
            StreamInput.key(vk: vk, down: true, modifiers: modifiers(key.modifierFlags))
        }
        // Consumed keys must not also arrive through insertText.
        if !unhandled.isEmpty { super.pressesBegan(unhandled, with: event) }
    }

    override func pressesEnded(_ presses: Set<UIPress>, with event: UIPressesEvent?) {
        keysUp(presses, event: event, cancelled: false)
    }

    override func pressesCancelled(_ presses: Set<UIPress>, with event: UIPressesEvent?) {
        keysUp(presses, event: event, cancelled: true)
    }

    private func keysUp(_ presses: Set<UIPress>, event: UIPressesEvent?, cancelled: Bool) {
        var unhandled = Set<UIPress>()
        for p in presses {
            guard let key = p.key, let vk = KeyMap.windowsVK(hidUsage: UInt16(key.keyCode.rawValue)) else {
                unhandled.insert(p); continue
            }
            heldKeys.remove(vk)
            StreamInput.key(vk: vk, down: false, modifiers: modifiers(key.modifierFlags))
        }
        guard !unhandled.isEmpty else { return }
        if cancelled { super.pressesCancelled(unhandled, with: event) } else { super.pressesEnded(unhandled, with: event) }
    }

    // MARK: Software keyboard

    var hasText: Bool { true }

    func insertText(_ text: String) {
        if text == "\n" {
            tap(vk: 0x0D)
        } else {
            StreamInput.text(text)
        }
    }

    func deleteBackward() { tap(vk: 0x08) }

    var autocorrectionType: UITextAutocorrectionType { get { .no } set {} }
    var autocapitalizationType: UITextAutocapitalizationType { get { .none } set {} }
    var smartQuotesType: UITextSmartQuotesType { get { .no } set {} }
    var smartDashesType: UITextSmartDashesType { get { .no } set {} }
    var spellCheckingType: UITextSpellCheckingType { get { .no } set {} }

    private func tap(vk: UInt16) {
        StreamInput.key(vk: vk, down: true, modifiers: 0)
        StreamInput.key(vk: vk, down: false, modifiers: 0)
    }

    // MARK: Touch as trackpad

    private var dragging = false
    private var moveRemainder = CGPoint.zero
    private var scrollRemainder = CGPoint.zero
    /// Host pixels per point of finger travel. The stream is at native
    /// resolution, so 1 point is screen-scale pixels; a little gain on top
    /// makes crossing a large desktop practical.
    private var gain: CGFloat { (window?.screen.scale ?? 2) * 1.5 }

    private func installGestures() {
        let direct = [NSNumber(value: UITouch.TouchType.direct.rawValue)]

        let move = UIPanGestureRecognizer(target: self, action: #selector(onMove))
        move.minimumNumberOfTouches = 1
        move.maximumNumberOfTouches = 1
        move.allowedTouchTypes = direct

        let scroll = UIPanGestureRecognizer(target: self, action: #selector(onScroll))
        scroll.minimumNumberOfTouches = 2
        scroll.maximumNumberOfTouches = 2
        scroll.allowedTouchTypes = direct

        let tap = UITapGestureRecognizer(target: self, action: #selector(onTap))
        tap.allowedTouchTypes = direct

        let rightTap = UITapGestureRecognizer(target: self, action: #selector(onRightTap))
        rightTap.numberOfTouchesRequired = 2
        rightTap.allowedTouchTypes = direct

        let press = UILongPressGestureRecognizer(target: self, action: #selector(onPressDrag))
        press.minimumPressDuration = 0.35
        press.allowedTouchTypes = direct

        for g in [move, scroll, tap, rightTap, press] as [UIGestureRecognizer] { addGestureRecognizer(g) }
        move.require(toFail: press)
        tap.require(toFail: rightTap)
    }

    private func relative(_ t: CGPoint) {
        moveRemainder.x += t.x * gain
        moveRemainder.y += t.y * gain
        let dx = moveRemainder.x.rounded(.towardZero)
        let dy = moveRemainder.y.rounded(.towardZero)
        moveRemainder.x -= dx
        moveRemainder.y -= dy
        if dx != 0 || dy != 0 { StreamInput.mouseMove(dx: Int(dx), dy: Int(dy)) }
    }

    @objc private func onMove(_ g: UIPanGestureRecognizer) {
        relative(g.translation(in: self))
        g.setTranslation(.zero, in: self)
    }

    @objc private func onScroll(_ g: UIPanGestureRecognizer) {
        let t = g.translation(in: self)
        g.setTranslation(.zero, in: self)
        scrollRemainder.x += t.x * 6
        scrollRemainder.y += t.y * 6
        let sx = scrollRemainder.x.rounded(.towardZero)
        let sy = scrollRemainder.y.rounded(.towardZero)
        scrollRemainder.x -= sx
        scrollRemainder.y -= sy
        if sy != 0 { StreamInput.scroll(highRes: Int(sy)) }
        if sx != 0 { StreamInput.hscroll(highRes: -Int(sx)) }
    }

    @objc private func onTap(_ g: UITapGestureRecognizer) {
        StreamInput.mouseButton(StreamInput.buttonLeft, down: true)
        StreamInput.mouseButton(StreamInput.buttonLeft, down: false)
    }

    @objc private func onRightTap(_ g: UITapGestureRecognizer) {
        StreamInput.mouseButton(StreamInput.buttonRight, down: true)
        StreamInput.mouseButton(StreamInput.buttonRight, down: false)
    }

    private var lastPress = CGPoint.zero

    @objc private func onPressDrag(_ g: UILongPressGestureRecognizer) {
        let p = g.location(in: self)
        switch g.state {
        case .began:
            lastPress = p
            dragging = true
            StreamInput.mouseButton(StreamInput.buttonLeft, down: true)
        case .changed:
            relative(CGPoint(x: p.x - lastPress.x, y: p.y - lastPress.y))
            lastPress = p
        default:
            if dragging { StreamInput.mouseButton(StreamInput.buttonLeft, down: false) }
            dragging = false
        }
    }
}
