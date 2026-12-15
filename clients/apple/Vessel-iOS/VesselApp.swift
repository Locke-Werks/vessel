// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3 — see LICENSE

import SwiftUI
import VesselKit

/// App shell. Specter Point design baseline — sharp corners, black
/// surfaces, red accent, no neutral drop shadows. The streaming engine
/// fork from moonlight-stream/moonlight-ios lands at
/// clients/ios/moonlight-ios/ and the real ContentView host-list lives
/// there; what's below is the brand frame and the VesselKit instance
/// the Moonlight fork will call into per session.

@main
struct VesselApp: App {
    var body: some Scene {
        WindowGroup {
            ContentView()
                .preferredColorScheme(.dark)
        }
    }
}

struct ContentView: View {
    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            // Eyebrow / brand mark — Specter Point pattern.
            Text("VESSEL")
                .font(.system(size: 14, weight: .semibold, design: .monospaced))
                .tracking(2)
                .foregroundColor(SpecterPoint.red)
                .padding(.bottom, 8)

            Text("Productivity remote desktop")
                .font(.system(size: 32, weight: .bold, design: .default))
                .foregroundColor(SpecterPoint.foreground)

            Spacer()

            Text("Streaming engine lands at clients/ios/moonlight-ios/")
                .font(.system(size: 12, design: .monospaced))
                .foregroundColor(SpecterPoint.foregroundMuted)
        }
        .padding(24)
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        .background(SpecterPoint.background.ignoresSafeArea())
    }
}

/// Specter Point design tokens. Sharp corners (2 px radius only),
/// black surfaces, red accent. Mirrors `docs/design/tokens/` from the
/// vendored design language source.
enum SpecterPoint {
    static let background       = Color(red: 0.02, green: 0.02, blue: 0.02)
    static let backgroundElev   = Color(red: 0.06, green: 0.06, blue: 0.06)
    static let foreground       = Color(red: 0.95, green: 0.95, blue: 0.95)
    static let foregroundMuted  = Color(red: 0.55, green: 0.55, blue: 0.55)
    static let red              = Color(red: 0.92, green: 0.16, blue: 0.20)
    static let redGlow          = Color(red: 0.92, green: 0.16, blue: 0.20).opacity(0.40)
}
