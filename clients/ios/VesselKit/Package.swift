// swift-tools-version: 5.9
// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3 — see LICENSE

import PackageDescription

let package = Package(
    name: "VesselKit",
    platforms: [
        .iOS(.v16),
        .macOS(.v13),  // for unit-test-on-Mac of the audio + protocol modules
    ],
    products: [
        .library(name: "VesselKit", targets: ["VesselKit"]),
    ],
    targets: [
        .target(
            name: "VesselKit",
            path: "Sources/VesselKit"
        ),
        .testTarget(
            name: "VesselKitTests",
            dependencies: ["VesselKit"],
            path: "Tests/VesselKitTests"
        ),
    ]
)
