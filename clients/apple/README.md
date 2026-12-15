# Vessel: Apple clients

## Layout (Workstream D)

- `VesselCore/`: Swift package. `CMoonlight` compiles the vendored `third_party/moonlight-common-c` submodule (with enet and nanors) plus a small OpenSSL/libopus shim; `VesselCore` is the Swift API: `HostDiscovery` (mDNS `_nvstream._tcp`), `HostClient` (serverinfo, pairing via upstream `LiNextPairingStep`, app list, launch, cancel; mTLS with a Keychain-stored identity and a Keychain-pinned host certificate), `StreamSession` (LiStartConnection with video, audio and connection callbacks bridged to Swift), `SampleBufferBuilder`, `OpusAudioPlayer`, `KeyMap`, `CameraForwarder` (camera and microphone to the host over TelePresence, through the Rust `VesselCamera-rs` static library).
- `Vessel-macOS/`: native SwiftUI client. No Moonlight UI or code beyond the vendored protocol library. Keyboard shortcuts: [SHORTCUTS.md](SHORTCUTS.md).
- `Vessel-iOS/`: the earlier skeleton; links VesselKit only for now.
- `VesselKit/`: Vocal Cord, Quill, Spectrum.
- `project.yml`: `xcodegen generate` produces `Vessel.xcodeproj` with both app targets.

Build on a Mac: `brew install openssl@3 opus xcodegen`, a Rust toolchain from rustup, `git submodule update --init --recursive`, `sh VesselCore/VesselCamera-rs/build-universal.sh`, then `xcodegen generate && xcodebuild -scheme Vessel-macOS build`. The cargo step builds `libvessel_camera.a`, the TelePresence sender behind camera forwarding (`docs/PROTOCOL.md` section 3); SwiftPM cannot run cargo, so it has to come first and again after any change under `VesselCamera-rs/`. OpenSSL and libopus are linked from `/opt/homebrew` and are not embedded in the app bundle, so the build runs only on a Mac with those formulae installed. A prebuilt xcframework replaces them before iOS work or distribution.

Submodule clones: `git clone --recurse-submodules`, or `git submodule update --init --recursive` after a plain clone.

---

Earlier notes, from before the move out of `clients/ios`:

- **`VesselKit/`** — Vessel-authored Swift library. Drops into a Moonlight-iOS fork as a Swift package. Owns the headline features: Vocal Cord (audio session orchestrator), Quill (Apple Pencil → Wintab), Spectrum (ICC profile transmission). Built and tested independently of the streaming engine.
- **`Vessel/`** — App-shell skeleton. Xcode project assets, Specter Point UI baseline, app delegate. The full streaming engine fork-merges from `moonlight-stream/moonlight-ios`; that submodule lands at `clients/ios/moonlight-ios/` when Phase 3.1 starts.

## Why split

`VesselKit` is pure logic — no UIKit dependencies in the headline modules (Quill touches UIKit for `UIPencilInteraction`, Vocal Cord touches `AVFoundation`, but neither owns a view). That makes them testable in isolation and trivially relocatable if the fork base changes.

The app shell stays minimal because Moonlight-iOS is the actual streaming engine; Vessel's job is to graft productivity features onto it without reinventing the protocol stack.

## Status

**Scaffolding.** Build / test wiring requires Xcode 15+ on a Mac (over SSH from the dev box). The Swift files here are syntactically valid and structurally complete; what's needed before ship is:

1. Open `VesselKit/Package.swift` in Xcode, confirm it builds.
2. Wire VesselKit as a local Swift package dependency from the Moonlight-iOS fork.
3. Adapter shim in the Moonlight fork that calls VesselKit on inbound `MIC_DEMAND_*` and routes outbound `MIC_AVAIL_*` through VesselKit's `VesselControlChannel` protocol.
4. App Store submission prep (icons, screenshots, capabilities — see BUILD_PLAN §3.9).

## Architecture

```
┌─────────────────────────────────────────────────────────────┐
│  Moonlight-iOS fork (clients/ios/moonlight-ios/)             │
│  Owns: pairing, RTSP, ENet control, AVCaptureSession-driven  │
│        video decode, audio decode.                           │
│                                                              │
│  Calls into VesselKit:                                       │
│    • onMicDemandStart / Stop / Heartbeat — Vocal Cord        │
│    • forwardPencilEvent — Quill                              │
│    • displayDidChange — Spectrum                             │
│                                                              │
│  Implements VesselControlChannel:                            │
│    • sendMicAvail(state, reason) → MIC_AVAIL_* frame         │
│    • sendQuillFrame(payload)    → control-channel opcode     │
│    • sendSpectrum(payload)      → control-channel opcode     │
└─────────────────────────────────────────────────────────────┘
                            ▲
                            │ Swift package dependency
                            │
┌─────────────────────────────────────────────────────────────┐
│  VesselKit (clients/ios/VesselKit/)                          │
│                                                              │
│  VocalCord  — AVAudioSession state machine, AVAudioEngine    │
│               capture, Opus encode (placeholder), MIC_AVAIL  │
│               responses based on iOS audio-route changes.    │
│                                                              │
│  Quill      — UIPencilInteraction + UIScreen.didCorrect →    │
│               Wintab/Windows Ink-shaped event payload.       │
│                                                              │
│  Spectrum   — UIScreen.currentMode + ColorSync ICC profile   │
│               byte extraction, host-side color match.        │
│                                                              │
│  Protocol   — DemandBridgeEvent, MicAvailState, etc. —       │
│               wire-protocol-shaped types.                    │
└─────────────────────────────────────────────────────────────┘
```

## Threat model

Same envelope as the rest of Vessel (see `docs/SECURITY.md`). VesselKit does not handle pairing material directly; the Moonlight-iOS fork owns the session crypto and exposes per-frame send/receive entry points to VesselKit.

The control-channel frames VesselKit emits land inside the host's existing AEAD wrapper. No additional sensitive material crosses the VesselKit boundary.

## License

GPLv3.
