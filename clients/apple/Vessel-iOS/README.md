# Vessel for iPad

The iPad client. It shares `VesselCore` (pairing, streaming, decode, audio, camera forwarding) and the SwiftUI screens in `../Shared/` with the Mac app; this directory holds what differs on iPadOS:

- `VesselApp.swift`: UIKit scene entry, the root controller that requests pointer lock while streaming, the audio session policy, and disconnect-on-background with reconnect on return.
- `StreamView.swift`: the stream surface. Hardware keys go to the host by position (HID usage to Windows VK), the software keyboard sends typed text, a trackpad or mouse is read raw through GameController while the pointer is locked, and touch works as a trackpad.
- `ClipboardSync.swift`: text clipboard shared with the host, exchanged as the app enters and leaves the foreground.

iPad only (`TARGETED_DEVICE_FAMILY` 2).

## Building

On a Mac, from `clients/apple`:

```
scripts/build-deps.sh
VesselCore/VesselCamera-rs/build-universal.sh
xcodegen generate
xcodebuild -scheme Vessel-iOS -destination generic/platform=iOS CODE_SIGNING_ALLOWED=NO build
```

An Ad Hoc IPA for registered test devices:

```
PROFILE=<path to Ad Hoc .mobileprovision> KEYCHAIN=<keychain> scripts/build-adhoc.sh
xcrun devicectl device install app --device <UDID> build/adhoc/Vessel-<version>-<build>.ipa
```
