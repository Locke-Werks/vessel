// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import SwiftUI
import VesselCore

@main
struct VesselMacApp: App {
    @StateObject private var model = AppModel()

    var body: some Scene {
        WindowGroup("Vessel") {
            RootView()
                .environmentObject(model)
                .preferredColorScheme(.dark)
                .onAppear { model.start() }
        }
        .windowStyle(.hiddenTitleBar)
    }
}

struct RootView: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
        ZStack {
            SP.black.ignoresSafeArea()
            if let stream = model.streaming {
                StreamScreen(controller: stream)
            } else {
                HStack(spacing: 0) {
                    HostListView().frame(width: 320)
                    Rectangle().fill(SP.border).frame(width: 1)
                    AppListView()
                }
            }
        }
        .frame(minWidth: 820, minHeight: 520)
        .sheet(isPresented: Binding(get: { model.pairingPIN != nil }, set: { _ in })) {
            PairingSheet(pin: model.pairingPIN ?? "")
        }
    }
}

struct HostListView: View {
    @EnvironmentObject var model: AppModel
    @State private var manual = ""

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            SP.eyebrow("Vessel")
            Text("Hosts").font(.system(size: 24, weight: .bold)).foregroundStyle(SP.white)
            ScrollView {
                VStack(spacing: 1) {
                    ForEach(model.hosts) { h in HostRow(host: h) }
                }
            }
            if model.hosts.isEmpty {
                Text("Searching the local network").font(.system(size: 12)).foregroundStyle(SP.gray400)
            }
            Spacer()
            HStack(spacing: 8) {
                TextField("Address", text: $manual)
                    .textFieldStyle(.plain)
                    .font(.system(size: 12, design: .monospaced))
                    .padding(7)
                    .background(SP.elevated)
                    .overlay(RoundedRectangle(cornerRadius: SP.radius).stroke(SP.border))
                Button("ADD") { model.addManual(address: manual); manual = "" }
                    .buttonStyle(SPButtonStyle(primary: false))
                    .disabled(manual.isEmpty)
            }
            if !model.status.isEmpty {
                Text(model.status).font(.system(size: 11, design: .monospaced)).foregroundStyle(SP.gray400)
            }
        }
        .padding(24)
        .background(SP.surface)
    }
}

struct HostRow: View {
    @EnvironmentObject var model: AppModel
    let host: HostState

    var body: some View {
        let paired = model.isPaired(host)
        HStack(spacing: 10) {
            Rectangle()
                .fill(host.error != nil ? SP.red : (host.info == nil ? SP.gray600 : SP.success))
                .frame(width: 6, height: 6)
            VStack(alignment: .leading, spacing: 2) {
                Text(host.endpoint.name).font(.system(size: 14, weight: .semibold)).foregroundStyle(SP.white)
                Text(host.endpoint.address).font(.system(size: 11, design: .monospaced)).foregroundStyle(SP.gray400)
            }
            Spacer()
            if host.info != nil {
                if paired {
                    Button("OPEN") { model.open(host) }.buttonStyle(SPButtonStyle())
                } else {
                    Button("PAIR") { model.pair(host) }.buttonStyle(SPButtonStyle(primary: false))
                }
            }
        }
        .padding(12)
        .background(model.selected?.id == host.id ? SP.elevated : SP.black)
        .overlay(Rectangle().fill(model.selected?.id == host.id ? SP.red : .clear).frame(width: 2), alignment: .leading)
    }
}

struct AppListView: View {
    @EnvironmentObject var model: AppModel

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            SP.eyebrow(model.selected?.endpoint.name ?? "No host selected")
            Text("Applications").font(.system(size: 24, weight: .bold)).foregroundStyle(SP.white)
            ScrollView {
                LazyVGrid(columns: [GridItem(.adaptive(minimum: 180), spacing: 1)], spacing: 1) {
                    ForEach(model.apps) { app in
                        Button { model.launch(app) } label: {
                            VStack(alignment: .leading, spacing: 6) {
                                Text(app.title).font(.system(size: 14, weight: .semibold)).foregroundStyle(SP.white)
                                if app.hdrSupported { SP.eyebrow("HDR") }
                            }
                            .frame(maxWidth: .infinity, minHeight: 72, alignment: .topLeading)
                            .padding(14)
                            .background(SP.surface)
                            .overlay(Rectangle().stroke(SP.border))
                        }
                        .buttonStyle(.plain)
                    }
                }
            }
            Spacer()
        }
        .padding(24)
    }
}

struct PairingSheet: View {
    let pin: String

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            SP.eyebrow("Pairing")
            Text("Enter this PIN on the host").font(.system(size: 18, weight: .semibold)).foregroundStyle(SP.white)
            Text(pin)
                .font(.system(size: 56, weight: .bold, design: .monospaced))
                .tracking(12)
                .foregroundStyle(SP.red)
                .shadow(color: SP.red.opacity(0.15), radius: 20)
            Text("Waiting for the host to confirm.").font(.system(size: 12)).foregroundStyle(SP.gray400)
        }
        .padding(32)
        .frame(width: 380)
        .background(SP.black)
    }
}

struct StreamScreen: View {
    @ObservedObject var controller: StreamController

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
            if let state = controller.cameraState {
                CameraControls(controller: controller, state: state)
                    .frame(maxWidth: .infinity, alignment: .topTrailing)
                    .padding(16)
            }
        }
        .onAppear {
            NSApp.keyWindow?.toggleFullScreen(nil)
        }
        .onDisappear {
            if NSApp.keyWindow?.styleMask.contains(.fullScreen) == true { NSApp.keyWindow?.toggleFullScreen(nil) }
        }
    }
}

/// Camera and microphone switches, shown only when the host offered camera
/// forwarding. Clickable while the pointer is released (Ctrl+Option).
struct CameraControls: View {
    @ObservedObject var controller: StreamController
    let state: CameraForwarder.State

    var body: some View {
        HStack(spacing: 8) {
            toggle("CAM", on: $controller.cameraOn)
            toggle("MIC", on: $controller.micOn)
            Rectangle().fill(indicator).frame(width: 6, height: 6)
                .help(statusText)
        }
        .padding(6)
        .background(SP.surface.opacity(0.9))
        .overlay(Rectangle().stroke(SP.border))
    }

    private func toggle(_ label: String, on: Binding<Bool>) -> some View {
        Button { on.wrappedValue.toggle() } label: {
            Text(label)
                .font(.system(size: 11, weight: .semibold, design: .monospaced))
                .tracking(1)
                .padding(.horizontal, 8)
                .padding(.vertical, 4)
                .foregroundStyle(on.wrappedValue ? SP.black : SP.gray400)
                .background(on.wrappedValue ? SP.red : SP.elevated)
                .clipShape(RoundedRectangle(cornerRadius: SP.radius))
        }
        .buttonStyle(.plain)
        .help(on.wrappedValue ? "Stop sending \(label == "CAM" ? "camera" : "microphone")" : "Send \(label == "CAM" ? "camera" : "microphone")")
    }

    private var indicator: Color {
        switch state {
        case .live: SP.success
        case .connecting, .idle: SP.gray600
        case .failed: SP.warning
        }
    }

    private var statusText: String {
        switch state {
        case .live: "Camera link up"
        case .connecting, .idle: "Camera link connecting"
        case let .failed(why): "Camera link failed: \(why)"
        }
    }
}
