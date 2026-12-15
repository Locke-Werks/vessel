// swift-tools-version: 6.0
// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE

import Foundation
import PackageDescription

let packageDir = URL(fileURLWithPath: #filePath).deletingLastPathComponent().path

// OpenSSL (libcrypto) and libopus are universal static libraries built from
// pinned source by clients/apple/scripts/build-deps.sh into deps/. Only .a
// files are installed there, so both link statically and the app depends on
// nothing outside the system. moonlight-common-c needs libcrypto for stream
// encryption and pairing, and expat for the pairing XML; expat ships in the
// Apple SDKs.
let depsDir = "\(packageDir)/deps"
let externalCFlags = ["-I\(depsDir)/include"]
let externalLinkFlags = ["-L\(depsDir)/lib", "-lcrypto", "-lopus"]

// The camera sender is Rust (VesselCamera-rs, a thin C ABI over TelePresence's
// tp-proto). SwiftPM cannot run cargo, so VesselCamera-rs/build-universal.sh
// has to have produced the static library before this package builds.
let cameraLibDir = "\(packageDir)/VesselCamera-rs/target/universal"

let package = Package(
    name: "VesselCore",
    platforms: [
        .macOS(.v15),
        .iOS(.v18),
    ],
    products: [
        .library(name: "VesselCore", targets: ["VesselCore"]),
    ],
    targets: [
        // moonlight-common-c, enet and nanors compiled from the vendored
        // submodule, plus a small shim (certificate generation, Opus) so Swift
        // never imports OpenSSL or libopus headers directly.
        .target(
            name: "CMoonlight",
            path: "third_party",
            // Compiled through shim/vessel_sdp_*.c instead, which wrap one
            // entry point each to carry Vessel's SDP attributes.
            exclude: [
                "moonlight-common-c/src/SdpGenerator.c",
                "moonlight-common-c/src/VideoFormats.c",
            ],
            sources: [
                "moonlight-common-c/src",
                "moonlight-common-c/enet/callbacks.c",
                "moonlight-common-c/enet/compress.c",
                "moonlight-common-c/enet/host.c",
                "moonlight-common-c/enet/list.c",
                "moonlight-common-c/enet/packet.c",
                "moonlight-common-c/enet/peer.c",
                "moonlight-common-c/enet/protocol.c",
                "moonlight-common-c/enet/unix.c",
                "moonlight-common-c/nanors/rs.c",
                "moonlight-common-c/nanors/deps/obl/oblas_common.c",
                "moonlight-common-c/nanors/deps/obl/oblas_lite.c",
                "shim",
            ],
            publicHeadersPath: "include",
            cSettings: [
                .headerSearchPath("moonlight-common-c/src"),
                .headerSearchPath("moonlight-common-c/enet/include"),
                .headerSearchPath("moonlight-common-c/nanors"),
                .headerSearchPath("moonlight-common-c/nanors/deps"),
                .headerSearchPath("moonlight-common-c/nanors/deps/obl"),
                .define("HAS_SOCKLEN_T", to: "1"),
                .define("HAS_FCNTL", to: "1"),
                .define("HAS_IOCTL", to: "1"),
                .define("HAS_POLL", to: "1"),
                .define("HAS_GETADDRINFO", to: "1"),
                .define("HAS_GETNAMEINFO", to: "1"),
                .define("HAS_INET_PTON", to: "1"),
                .define("HAS_INET_NTOP", to: "1"),
                .define("HAS_MSGHDR_FLAGS", to: "1"),
                .define("NDEBUG", to: "1"),
                .unsafeFlags(externalCFlags + ["-Wno-everything"]),
            ],
            linkerSettings: [
                .linkedLibrary("expat"),
                .unsafeFlags(externalLinkFlags),
            ]
        ),
        .systemLibrary(
            name: "CVesselCamera",
            path: "VesselCamera-rs/include"
        ),
        .target(
            name: "VesselCore",
            dependencies: ["CMoonlight", "CVesselCamera"],
            path: "Sources/VesselCore",
            linkerSettings: [
                .unsafeFlags(["-L\(cameraLibDir)"]),
            ]
        ),
        .testTarget(
            name: "VesselCoreTests",
            dependencies: ["VesselCore", "CMoonlight"],
            path: "Tests/VesselCoreTests"
        ),
    ],
    swiftLanguageModes: [.v5]
)
