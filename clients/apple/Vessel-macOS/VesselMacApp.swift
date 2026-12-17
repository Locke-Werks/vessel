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
        .commands { SessionCommands(controller: model.streaming) }
    }
}

