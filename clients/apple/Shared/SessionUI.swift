// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import SwiftUI
import VesselCore

struct StreamScreen: View {
    @ObservedObject var controller: StreamController
    @State private var enteredFullScreen = false

    #if os(macOS)
    /// The app's one content window. keyWindow alone can be a sheet or nil
    /// mid-transition.
    private static var window: NSWindow? {
        NSApp.mainWindow ?? NSApp.keyWindow ?? NSApp.windows.first { $0.isVisible && $0.canBecomeMain }
    }
    #endif

    var body: some View {
        ZStack(alignment: .topLeading) {
            StreamView(controller: controller).ignoresSafeArea()
            if !controller.stage.isEmpty {
                Text(controller.stage.uppercased())
                    .font(.system(size: 11, weight: .semibold, design: .monospaced))
                    .foregroundStyle(SP.gray200)
                    .padding(10)
                    .background(SP.surface.opacity(0.9))
                    .padding(16)
            }
            if controller.poorConnection {
                Rectangle().fill(SP.warning).frame(height: 2)
            }
            if let toast = controller.toast {
                ToastView(text: toast)
                    .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .bottom)
                    .padding(.bottom, 48)
                    .allowsHitTesting(false)
                    .transition(.opacity)
            }
        }
        .animation(.easeOut(duration: 0.15), value: controller.toast)
        .sheet(isPresented: $controller.showSettings) {
            SessionSettingsSheet(controller: controller)
        }
        #if os(iOS)
        .overlay(alignment: .topTrailing) { SessionMenuButton(controller: controller) }
        .statusBarHidden()
        .persistentSystemOverlays(.hidden)
        #else
        // Full screen is a state to reach, not a toggle: a window already full
        // screen before connecting must stay that way, and only a window this
        // view put into full screen is taken back out of it.
        .onAppear {
            guard let w = Self.window, !w.styleMask.contains(.fullScreen) else { return }
            enteredFullScreen = true
            w.toggleFullScreen(nil)
        }
        .onDisappear {
            guard enteredFullScreen else { return }
            enteredFullScreen = false
            if let w = Self.window, w.styleMask.contains(.fullScreen) { w.toggleFullScreen(nil) }
        }
        #endif
    }
}

#if os(iOS)
/// Touch has no chord to reach the session actions, so a small corner control
/// carries them. Kept faint so it does not sit over host content visibly.
struct SessionMenuButton: View {
    @ObservedObject var controller: StreamController

    var body: some View {
        Menu {
            Button("Settings") { controller.showSettings = true }
            Button("Show keyboard") { controller.showKeyboard?() }
            Button(controller.micOn ? "Microphone off" : "Microphone on") { controller.perform(.toggleMicrophone) }
            Button(controller.cameraOn ? "Camera off" : "Camera on") { controller.perform(.toggleCamera) }
            Button("Disconnect") { controller.disconnect() }
            Button("Quit session", role: .destructive) { controller.quitSession() }
        } label: {
            Image(systemName: "ellipsis")
                .font(.system(size: 14, weight: .semibold))
                .foregroundStyle(SP.gray400)
                .frame(width: 36, height: 28)
                .background(SP.surface.opacity(0.55))
                .clipShape(RoundedRectangle(cornerRadius: SP.radius))
        }
        .padding(10)
    }
}
#endif

/// Brief confirmation for a shortcut toggle. Never takes clicks, so it cannot
/// sit between the pointer and the stream.
struct ToastView: View {
    let text: String

    var body: some View {
        Text(text.uppercased())
            .font(.system(size: 12, weight: .semibold, design: .monospaced))
            .tracking(1.5)
            .foregroundStyle(SP.white)
            .padding(.horizontal, 16)
            .padding(.vertical, 9)
            .background(SP.surface.opacity(0.92))
            .overlay(Rectangle().fill(SP.red).frame(width: 2), alignment: .leading)
            .overlay(Rectangle().stroke(SP.border))
    }
}

struct SessionSettingsSheet: View {
    @ObservedObject var controller: StreamController

    var body: some View {
        VStack(alignment: .leading, spacing: 20) {
            SP.eyebrow("Session")
            Text("Settings").font(.system(size: 22, weight: .bold)).foregroundStyle(SP.white)

            VStack(alignment: .leading, spacing: 1) {
                SettingRow(title: "Camera", detail: cameraDetail, on: $controller.cameraOn)
                DevicePickerRow(title: "Camera source", devices: controller.cameras,
                                selection: Binding(get: { controller.cameraSelection },
                                                   set: { controller.chooseCamera($0) }))
                SettingRow(title: "Microphone", detail: "Sent to the host with the camera", on: $controller.micOn)
                DevicePickerRow(title: "Microphone source", devices: controller.microphones,
                                selection: Binding(get: { controller.microphoneSelection },
                                                   set: { controller.chooseMicrophone($0) }))
            }

            VStack(alignment: .leading, spacing: 8) {
                SP.eyebrow("Shortcuts")
                ShortcutRow(chord: SessionShortcut.releasePointerLabel, action: "Release pointer")
                ForEach(SessionShortcut.allCases, id: \.self) { s in
                    ShortcutRow(chord: s.chordLabel, action: s.title)
                }
            }

            HStack {
                Spacer()
                Button("DONE") { controller.showSettings = false }
                    .buttonStyle(SPButtonStyle())
                    .keyboardShortcut(.cancelAction)
            }
        }
        .padding(28)
        .frame(width: 460)
        .background(SP.black)
        .onAppear { controller.refreshDevices() }
    }

    private var cameraDetail: String {
        switch controller.cameraState {
        case nil: "Host did not offer camera forwarding"
        case .live: "Camera link up"
        case .connecting, .idle: "Camera link connecting"
        case let .failed(why): "Camera link failed: \(why)"
        }
    }
}

private struct SettingRow: View {
    let title: String
    let detail: String
    @Binding var on: Bool

    var body: some View {
        HStack(spacing: 12) {
            VStack(alignment: .leading, spacing: 3) {
                Text(title).font(.system(size: 13, weight: .semibold)).foregroundStyle(SP.white)
                Text(detail).font(.system(size: 11)).foregroundStyle(SP.gray400)
            }
            Spacer()
            Button { on.toggle() } label: {
                Text(on ? "ON" : "OFF")
                    .font(.system(size: 11, weight: .semibold, design: .monospaced))
                    .tracking(1)
                    .frame(width: 44)
                    .padding(.vertical, 5)
                    .foregroundStyle(on ? SP.black : SP.gray400)
                    .background(on ? SP.red : SP.elevated)
                    .clipShape(RoundedRectangle(cornerRadius: SP.radius))
            }
            .buttonStyle(.plain)
        }
        .padding(12)
        .background(SP.surface)
    }
}

/// Fixed device choice, so the system default input (which follows the last
/// headset to connect) never decides what the host hears.
private struct DevicePickerRow: View {
    let title: String
    let devices: [CaptureDeviceInfo]
    @Binding var selection: String

    var body: some View {
        HStack(spacing: 12) {
            Text(title).font(.system(size: 13, weight: .semibold)).foregroundStyle(SP.white)
            Spacer()
            Picker(title, selection: $selection) {
                Text("System default").tag(CaptureDeviceChoice.systemDefault)
                ForEach(devices) { d in Text(d.name).tag(d.id) }
            }
            .labelsHidden()
            .pickerStyle(.menu)
            .frame(width: 220)
        }
        .padding(12)
        .background(SP.surface)
    }
}

private struct ShortcutRow: View {
    let chord: String
    let action: String

    var body: some View {
        HStack {
            Text(chord).font(.system(size: 11, design: .monospaced)).foregroundStyle(SP.gray200)
            Spacer()
            Text(action).font(.system(size: 11)).foregroundStyle(SP.gray400)
        }
    }
}

#if os(macOS)
/// The same actions as the in-stream chords, reachable from the menu bar once
/// the pointer is released. While the stream view has focus it handles the
/// chord first, so a menu item never fires twice.
struct SessionCommands: Commands {
    let controller: StreamController?

    var body: some Commands {
        CommandMenu("Session") {
            ForEach(SessionShortcut.allCases, id: \.self) { s in
                Button(s.title) { controller?.perform(s) }
                    .keyboardShortcut(KeyEquivalent(s.letter), modifiers: [.control, .option, .shift])
                    .disabled(controller == nil)
            }
        }
    }
}
#endif
