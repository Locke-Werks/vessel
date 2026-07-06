# Vessel — iOS client

Two trees plus the archival scaffolding:

- **`VesselKit/`** — Vessel-authored Swift library (SwiftPM). Owns the headline
  features: Vocal Cord (audio-session orchestrator), Quill (Apple Pencil → Windows
  Ink), Spectrum (display colour profile). Built and tested independently of the
  streaming engine; no view ownership, so it drops into any host app.
- **`Vessel/`** — the app: SwiftUI shell (`VesselApp.swift`), `Info.plist`,
  `Assets.xcassets` (1024 AppIcon). Consumes VesselKit. The streaming engine — a
  fork of `moonlight-stream/moonlight-ios` — lands at `clients/ios/moonlight-ios/`
  in Phase 3.1 and merges into this target; today the shell is a brand frame that
  proves the build/sign/archive/upload pipeline.
- **`project.yml`, `ExportOptions.plist`, `build.sh`, `upload-testflight.sh`,
  `make_profile.py`, `make_icon.py`** — XcodeGen project definition and the
  App Store Connect archival flow. See "Building and archiving" below.

## Status

The shell app + VesselKit **compile for iOS** (Xcode 26 on the build box) and the
project is **archival-ready**: bundle id `com.lockewerks.vessel`, team `KVJL9RB8BY`,
manual App Store signing, a valid 1024 icon, `ITSAppUsesNonExemptEncryption=false`.
What remains before a functional client is the streaming-engine fork (Phase 3.1) and
wiring VesselKit's seams to it; the current archive installs as a branded placeholder.

## Building and archiving (App Store Connect / TestFlight)

Runs on the Mac build box (`ssh build-mac`; XcodeGen at `~/tools/XcodeGen/.build/release/xcodegen`).
There is no attached device, so distribution is TestFlight only. Signing is **manual** —
this ASC key cannot do Xcode cloud signing (see `~/IOS_BUILD_REFERENCE.md`).

```sh
# 0. get the sources onto the box (from the dev box):
#    tar czf - -C clients/ios --exclude=build --exclude='*.xcodeproj' . \
#      | ssh build-mac 'rm -rf ~/vessel-ios && mkdir -p ~/vessel-ios && tar xzf - -C ~/vessel-ios'

# 1. one-time per machine: register the App ID + create/install the "Vessel App Store" profile
python3 make_profile.py

# 2. unlock the login keychain in this shell (codesign over SSH needs it).
#    KEYCHAIN_PWD is the Mac login password, supplied at runtime — never stored.
security unlock-keychain -p "$KEYCHAIN_PWD" ~/Library/Keychains/login.keychain-db
security set-key-partition-list -S apple-tool:,apple:,codesign:,unsigned: -s \
  -k "$KEYCHAIN_PWD" ~/Library/Keychains/login.keychain-db

# 3. archive + export a signed .ipa
./build.sh                       # -> build/export/Vessel.ipa

# 4. create the app record in App Store Connect (Apps -> +, bundle com.lockewerks.vessel).
#    This is manual (cannot be done via API) and is a prerequisite for the first upload.

# 5. validate + upload to TestFlight
./upload-testflight.sh
```

Compile-only check (no signing, no keychain, no profile):

```sh
~/tools/XcodeGen/.build/release/xcodegen generate
xcodebuild -project Vessel.xcodeproj -scheme Vessel -configuration Debug \
  -destination 'generic/platform=iOS' \
  CODE_SIGNING_ALLOWED=NO CODE_SIGNING_REQUIRED=NO build
```

## Why the VesselKit / shell split

`VesselKit` is pure logic — no view ownership. Quill touches UIKit for
`UIPencilInteraction`, Vocal Cord touches `AVFoundation`, Spectrum touches
CoreGraphics, but none owns a view. That keeps them testable in isolation and
relocatable if the fork base changes. The shell stays minimal because Moonlight-iOS
is the actual streaming engine; Vessel grafts productivity features onto it rather
than reinventing the protocol stack.

## Architecture

```
┌─────────────────────────────────────────────────────────────┐
│  Moonlight-iOS fork (clients/ios/moonlight-ios/, Phase 3.1)  │
│  Owns: pairing, RTSP, ENet control, video/audio decode.      │
│                                                              │
│  Calls into VesselKit:                                       │
│    • onMicDemandStart / Stop / Heartbeat — Vocal Cord        │
│    • forwardPencilEvent — Quill                              │
│    • displayDidChange — Spectrum                             │
│                                                              │
│  Implements VesselControlChannel:                            │
│    • sendMicAvail(state, reason) → MIC_AVAIL_* frame         │
│    • sendVesselFrame(opcode, payload) → control-channel      │
└─────────────────────────────────────────────────────────────┘
                            ▲
                            │ local Swift package dependency
                            │
┌─────────────────────────────────────────────────────────────┐
│  VesselKit (clients/ios/VesselKit/)                          │
│  VocalCord · Quill · Spectrum · Protocol                     │
└─────────────────────────────────────────────────────────────┘
```

## Threat model

Same envelope as the rest of Vessel (`docs/SECURITY.md`). VesselKit does not handle
pairing material; the Moonlight-iOS fork owns session crypto and exposes per-frame
send/receive entry points. The control frames VesselKit emits ride the host's AEAD
wrapper (`docs/PROTOCOL.md` §2). No additional sensitive material crosses the boundary.

## License

GPLv3.
