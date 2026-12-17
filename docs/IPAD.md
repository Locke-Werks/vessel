# Installing Vessel on an iPad

Vessel for iPad is not on the App Store. Apple allows an iPad to run an app
from outside the store only when the app is signed for that specific device,
so every route below comes down to who signs it and for how long.

Requirements in every case: iPadOS 18 or later, and a Vessel host reachable on
the network.

| Route | Needs | Signature lasts | Limit |
| --- | --- | --- | --- |
| [Build it yourself](#build-it-yourself) | A Mac with Xcode, a free Apple ID | 7 days (free ID), 1 year (paid) | 3 apps per device on a free ID |
| [Sideload a release IPA](#sideload-a-release-ipa) | A Mac or PC, AltStore or SideStore, a free Apple ID | 7 days, refreshed by the tool | 3 apps per device on a free ID |
| [Ad Hoc build from a developer](#ad-hoc-build-from-a-developer) | Sending your iPad's UDID to someone with a paid account | Until their certificate or profile expires (up to 1 year) | 100 iPads per developer account per year |

A free Apple ID works for the first two. "Signature lasts" is when Vessel stops
opening and has to be signed again; nothing is lost when it does.

## Build it yourself

1. Install Xcode from the Mac App Store, then the tools the build uses:
   `brew install xcodegen cmake` and Rust from <https://rustup.rs>.
2. Clone the repository with submodules:
   `git clone --recurse-submodules https://github.com/Locke-Werks/vessel`
3. From `clients/apple`, build the native libraries once:
   ```
   scripts/build-deps.sh
   VesselCore/VesselCamera-rs/build-universal.sh
   xcodegen generate
   ```
4. Open `Vessel.xcodeproj`. Select the **Vessel-iOS** target, then under
   **Signing & Capabilities** tick **Automatically manage signing**, choose your
   Apple ID as the team (Xcode, Settings, Accounts adds it), and change the
   bundle identifier to something unique to you, such as
   `com.yourname.vessel`.
5. Connect the iPad by cable, trust the Mac when asked, and pick the iPad as the
   run destination. Press Run.
6. On the iPad, turn on Developer Mode when prompted (Settings, Privacy &
   Security, Developer Mode) and restart. Then trust your certificate under
   Settings, General, VPN & Device Management.

With a free Apple ID, repeat step 5 every 7 days.

## Sideload a release IPA

AltStore (<https://altstore.io>) and SideStore (<https://sidestore.io>) sign an
IPA with your own Apple ID and re-sign it before the 7 days run out, so the app
keeps working without a rebuild.

1. Download `Vessel-iPad-<version>.ipa` from the releases page
   (<https://github.com/Locke-Werks/vessel/releases>). It is unsigned on
   purpose: the tool signs it with your Apple ID.
2. Install AltStore or SideStore on the iPad, following that tool's own guide.
   AltStore needs AltServer running on a Mac or PC on the same network to
   refresh; SideStore refreshes from the iPad itself.
3. Open the IPA in the tool and sign in with your Apple ID when asked.
4. Turn on Developer Mode if prompted (Settings, Privacy & Security), and trust
   the certificate under Settings, General, VPN & Device Management.

## Ad Hoc build from a developer

Someone with a paid Apple Developer account can register your iPad and send you
a build signed for it. This is how test builds of Vessel go out.

1. Find the iPad's UDID: connect it to a Mac, open it in Finder, and click the
   line under the device name until the UDID shows. Right-click to copy it.
2. Send the UDID to the developer. They register it, build with
   `clients/apple/scripts/build-adhoc.sh`, and send back an IPA.
3. Install the IPA by any of these:
   - Finder on a Mac: drag the IPA onto the connected iPad's window.
   - Apple Configurator on a Mac: Add, Apps, choose the IPA.
   - `xcrun devicectl device install app --device <UDID> Vessel.ipa`
4. No trust step is needed. If the iPad says the app cannot be verified, its
   UDID is missing from the profile the build was signed with.

## First run

Open Vessel and allow local network access when asked; without it no host is
found. Pick the host, then **PAIR**. A host that trusts your network pairs at
once, otherwise enter the PIN Vessel shows in the host's admin panel. Camera,
microphone and paste permissions are asked the first time each is used.

For the clipboard to sync without a prompt on every switch, set Settings,
Vessel, Paste from Other Apps to **Allow**.
