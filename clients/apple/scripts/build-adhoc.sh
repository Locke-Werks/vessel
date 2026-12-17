#!/bin/bash
# Builds a Vessel iPad IPA signed for Ad Hoc distribution, for installing on
# registered test devices.
#
# Output: clients/apple/build/adhoc/Vessel-<version>-<build>.ipa
#
# The archive is built unsigned and the app signed afterwards, so the Swift
# packages never see the provisioning settings (they reject them).
#
# Environment:
#   PROFILE         path to the Ad Hoc .mobileprovision (required)
#   SIGN_IDENTITY   default "Apple Distribution: Joseph Hancuff (KVJL9RB8BY)"
#   KEYCHAIN        keychain holding the identity (optional)
#   BUILD_NUMBER    CFBundleVersion; default the commit count
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
APPLE="$(cd "$HERE/.." && pwd)"
OUT="$APPLE/build/adhoc"
SIGN_IDENTITY="${SIGN_IDENTITY:-Apple Distribution: Joseph Hancuff (KVJL9RB8BY)}"
: "${PROFILE:?set PROFILE to the Ad Hoc .mobileprovision}"
VERSION="$(grep -m1 "MARKETING_VERSION:" "$APPLE/project.yml" | tr -dc "0-9.")"
BUILD_NUMBER="${BUILD_NUMBER:-$(git -C "$APPLE" rev-list --count HEAD)}"
keychain_arg=()
[ -n "${KEYCHAIN:-}" ] && keychain_arg=(--keychain "$KEYCHAIN")

"$HERE/build-deps.sh"
"$APPLE/VesselCore/VesselCamera-rs/build-universal.sh"

rm -rf "$OUT"
mkdir -p "$OUT"
cd "$APPLE"
xcodegen generate --quiet
xcodebuild archive -scheme Vessel-iOS -destination generic/platform=iOS \
    -archivePath "$OUT/Vessel.xcarchive" -derivedDataPath "$APPLE/build/adhoc-dd" \
    CODE_SIGNING_ALLOWED=NO CURRENT_PROJECT_VERSION="$BUILD_NUMBER" -quiet

APP="$OUT/Vessel.xcarchive/Products/Applications/Vessel.app"
cp "$PROFILE" "$APP/embedded.mobileprovision"

# The profile's entitlements are exactly what it permits; signing with them
# keeps the two from drifting apart.
security cms -D -i "$PROFILE" > "$OUT/profile.plist"
/usr/libexec/PlistBuddy -x -c 'Print :Entitlements' "$OUT/profile.plist" > "$OUT/entitlements.plist"

if [ -d "$APP/Frameworks" ]; then
    find "$APP/Frameworks" -maxdepth 1 \( -name '*.framework' -o -name '*.dylib' \) -print0 |
        while IFS= read -r -d '' f; do
            codesign --force --timestamp=none --sign "$SIGN_IDENTITY" "${keychain_arg[@]}" "$f"
        done
fi
codesign --force --timestamp=none --sign "$SIGN_IDENTITY" "${keychain_arg[@]}" \
    --entitlements "$OUT/entitlements.plist" "$APP"
codesign --verify --strict --verbose=2 "$APP"

mkdir -p "$OUT/ipa/Payload"
cp -R "$APP" "$OUT/ipa/Payload/"
IPA="$OUT/Vessel-$VERSION-$BUILD_NUMBER.ipa"
(cd "$OUT/ipa" && zip -qry "$IPA" Payload)
echo "$IPA"
