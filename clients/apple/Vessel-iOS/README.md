# Vessel — iOS app shell

Brand frame + VesselKit consumer. The actual streaming engine lands as the Moonlight-iOS fork at `clients/ios/moonlight-ios/` (submodule, queued for Phase 3.1). This directory holds:

- `VesselApp.swift` — SwiftUI app entry point + Specter Point design tokens
- `Info.plist` — bundle metadata, mic / Bluetooth / local-network usage strings, Bonjour discovery for `_nvstream._tcp`, audio + voip background modes for Vocal Cord
- `Assets.xcassets/` — app icon + brand assets (placeholders pending Specter Point asset pass)
- `UI/` — Specter Point view components (sidebar, eyebrow + H2 pattern, etc.)

## Building

Requires Xcode 15+ on a Mac (over SSH from the dev box). Create a new Xcode project with:

- Product Name: `Vessel`
- Organization Identifier: `com.lockewerks`
- Interface: SwiftUI
- Language: Swift
- Storage: None

Then:
1. Replace `Vessel/Info.plist` with the one here.
2. Replace the default `VesselApp.swift` with the one here.
3. File → Add Package Dependencies → "Add Local" → select `../VesselKit/`.
4. Add `import VesselKit` where needed.

Once the Moonlight-iOS fork lands as a submodule, its source files merge into this Xcode target and VesselKit becomes the integration point for inbound MIC_DEMAND_*, outbound MIC_AVAIL_*, Pencil events, and ICC profile transmission.
