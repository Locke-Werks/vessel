#!/bin/bash
# Builds a distributable Vessel for macOS: universal Release build, Developer ID
# signature with the hardened runtime and a secure timestamp, notarized and
# stapled, then packaged as a DMG that is itself signed, notarized and stapled.
#
# Output: clients/apple/build/release/Vessel-<version>.dmg
#
# Environment:
#   VERSION         marketing version; default from GITHUB_REF_NAME (v1.2.3) or
#                   MARKETING_VERSION in project.yml
#   BUILD_NUMBER    CFBundleVersion; default the commit count
#   SIGN_IDENTITY   default "Developer ID Application: Joseph Hancuff (KVJL9RB8BY)"
#   KEYCHAIN        keychain holding the identity (optional)
# Notarization, one of:
#   NOTARY_PROFILE (+ NOTARY_KEYCHAIN)        a stored notarytool profile
#   ASC_KEY_PATH + ASC_KEY_ID + ASC_ISSUER_ID an App Store Connect API key
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
APPLE="$(cd "$HERE/.." && pwd)"
OUT="$APPLE/build/release"
DERIVED="$APPLE/build/release-dd"
SIGN_IDENTITY="${SIGN_IDENTITY:-Developer ID Application: Joseph Hancuff (KVJL9RB8BY)}"

if [ -z "${VERSION:-}" ]; then
    case "${GITHUB_REF_NAME:-}" in
        v*) VERSION="${GITHUB_REF_NAME#v}" ;;
        *) VERSION="$(sed -n 's/^ *MARKETING_VERSION: *"\{0,1\}\([^"]*\)"\{0,1\}$/\1/p' "$APPLE/project.yml" | head -1)" ;;
    esac
fi
# CFBundleShortVersionString takes at most three integers, so a prerelease
# suffix (0.2.0-rc.1) is dropped there and kept in the DMG name.
SHORT_VERSION="$(echo "$VERSION" | sed -E 's/^([0-9]+(\.[0-9]+){0,2}).*/\1/')"
BUILD_NUMBER="${BUILD_NUMBER:-$(git -C "$APPLE" rev-list --count HEAD)}"
echo "Vessel $VERSION (bundle $SHORT_VERSION, build $BUILD_NUMBER)"

notary_auth=()
if [ -n "${NOTARY_PROFILE:-}" ]; then
    notary_auth=(--keychain-profile "$NOTARY_PROFILE")
    [ -n "${NOTARY_KEYCHAIN:-}" ] && notary_auth+=(--keychain "$NOTARY_KEYCHAIN")
elif [ -n "${ASC_KEY_PATH:-}" ]; then
    notary_auth=(--key "$ASC_KEY_PATH" --key-id "$ASC_KEY_ID" --issuer "$ASC_ISSUER_ID")
else
    echo "set NOTARY_PROFILE or ASC_KEY_PATH/ASC_KEY_ID/ASC_ISSUER_ID" >&2
    exit 1
fi
keychain_arg=()
[ -n "${KEYCHAIN:-}" ] && keychain_arg=(--keychain "$KEYCHAIN")

notarize() { # path
    xcrun notarytool submit "$1" "${notary_auth[@]}" --wait --timeout 30m \
        --output-format json > "$OUT/notary.json"
    cat "$OUT/notary.json"; echo
    if ! grep -q '"status" *: *"Accepted"' "$OUT/notary.json"; then
        id="$(sed -n 's/.*"id" *: *"\([^"]*\)".*/\1/p' "$OUT/notary.json")"
        [ -n "$id" ] && xcrun notarytool log "$id" "${notary_auth[@]}" || true
        exit 1
    fi
}

rm -rf "$OUT" "$DERIVED"
mkdir -p "$OUT"

# Dependencies: static OpenSSL and Opus, and the Rust camera library.
"$HERE/build-deps.sh"
"$APPLE/VesselCore/VesselCamera-rs/build-universal.sh"

(cd "$APPLE" && xcodegen generate)
xcodebuild -project "$APPLE/Vessel.xcodeproj" -scheme Vessel-macOS \
    -configuration Release -destination 'generic/platform=macOS' \
    -derivedDataPath "$DERIVED" \
    ARCHS="arm64 x86_64" ONLY_ACTIVE_ARCH=NO \
    MARKETING_VERSION="$SHORT_VERSION" CURRENT_PROJECT_VERSION="$BUILD_NUMBER" \
    CODE_SIGNING_ALLOWED=NO \
    build > "$OUT/xcodebuild.log" 2>&1 || {
        grep -E 'error:|fatal' "$OUT/xcodebuild.log" | sort -u | head -40 >&2
        tail -40 "$OUT/xcodebuild.log" >&2
        exit 1
    }
xcodebuild -version
tail -3 "$OUT/xcodebuild.log"

APP="$OUT/Vessel.app"
ditto "$DERIVED/Build/Products/Release/Vessel.app" "$APP"
lipo -info "$APP/Contents/MacOS/Vessel"

# Nothing outside /usr/lib and /System may be linked.
# Indented lines are load commands; the unindented ones head each architecture.
if otool -L "$APP/Contents/MacOS/Vessel" | grep -E '^[[:space:]]' \
    | grep -vE '^[[:space:]]+(/usr/lib/|/System/Library/)'; then
    echo "binary links a non-system library" >&2
    exit 1
fi

# Sign nested code inside-out, then the bundle. --options runtime and
# --timestamp are both required for notarization.
sign() {
    codesign ${keychain_arg[@]+"${keychain_arg[@]}"} -s "$SIGN_IDENTITY" --options runtime \
        --timestamp -f "$@"
}
if [ -d "$APP/Contents/Frameworks" ]; then
    find "$APP/Contents/Frameworks" -depth \( -name '*.dylib' -o -name '*.framework' \) \
        -print0 | while IFS= read -r -d '' f; do sign "$f"; done
fi
sign --entitlements "$APPLE/Vessel-macOS/Vessel.entitlements" "$APP"
codesign --verify --deep --strict --verbose=2 "$APP"

ditto -c -k --sequesterRsrc --keepParent "$APP" "$OUT/upload.zip"
notarize "$OUT/upload.zip"
rm -f "$OUT/upload.zip"
xcrun stapler staple "$APP"
spctl -a -vvv -t exec "$APP"

# DMG: the app, an /Applications link to drag onto, and the app icon as the
# volume icon.
DMG="$OUT/Vessel-$VERSION.dmg"
STAGE="$OUT/dmg"
MOUNT="$OUT/mnt"
mkdir -p "$STAGE" "$MOUNT"
ditto "$APP" "$STAGE/Vessel.app"
ln -s /Applications "$STAGE/Applications"
cp "$APP/Contents/Resources/AppIcon.icns" "$STAGE/.VolumeIcon.icns"
hdiutil create -volname Vessel -srcfolder "$STAGE" -fs HFS+ -format UDRW \
    -ov "$OUT/rw.dmg" >/dev/null
hdiutil attach "$OUT/rw.dmg" -mountpoint "$MOUNT" -nobrowse -noautoopen >/dev/null
xcrun SetFile -a C "$MOUNT" || echo "SetFile unavailable; volume icon not set" >&2
hdiutil detach "$MOUNT" >/dev/null
hdiutil convert "$OUT/rw.dmg" -format UDZO -imagekey zlib-level=9 -o "$DMG" >/dev/null
rm -rf "$OUT/rw.dmg" "$STAGE" "$MOUNT"

codesign ${keychain_arg[@]+"${keychain_arg[@]}"} -s "$SIGN_IDENTITY" --timestamp -f "$DMG"
notarize "$DMG"
xcrun stapler staple "$DMG"
xcrun stapler validate "$DMG"
spctl -a -vvv -t open --context context:primary-signature "$DMG"

(cd "$(dirname "$DMG")" && shasum -a 256 "$(basename "$DMG")") | tee "$DMG.sha256"
echo "$DMG"
