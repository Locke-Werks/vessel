#!/bin/bash
# Builds an unsigned Vessel iPad IPA for sideloading. AltStore, SideStore and
# similar tools replace the signature with the installer's own Apple ID, so a
# release needs no certificate or provisioning profile and publishes no device
# list (an Ad Hoc profile embeds the UDIDs of every registered device).
#
# Output: clients/apple/build/ipa/Vessel-iPad-<version>.ipa and .sha256
#
# Environment:
#   VERSION         marketing version; default from GITHUB_REF_NAME (v1.2.3) or
#                   MARKETING_VERSION in project.yml
#   BUILD_NUMBER    CFBundleVersion; default the commit count
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
APPLE="$(cd "$HERE/.." && pwd)"
OUT="$APPLE/build/ipa"

if [ -z "${VERSION:-}" ]; then
    case "${GITHUB_REF_NAME:-}" in
        v*) VERSION="${GITHUB_REF_NAME#v}" ;;
        *) VERSION="$(grep -m1 "MARKETING_VERSION:" "$APPLE/project.yml" | tr -dc "0-9.")" ;;
    esac
fi
SHORT_VERSION="$(echo "$VERSION" | sed -E 's/^([0-9]+(\.[0-9]+){0,2}).*/\1/')"
BUILD_NUMBER="${BUILD_NUMBER:-$(git -C "$APPLE" rev-list --count HEAD)}"

"$HERE/build-deps.sh"
"$APPLE/VesselCore/VesselCamera-rs/build-universal.sh"

rm -rf "$OUT"
mkdir -p "$OUT"
cd "$APPLE"
xcodegen generate --quiet
xcodebuild archive -scheme Vessel-iOS -destination generic/platform=iOS \
    -archivePath "$OUT/Vessel.xcarchive" -derivedDataPath "$APPLE/build/ipa-dd" \
    CODE_SIGNING_ALLOWED=NO MARKETING_VERSION="$SHORT_VERSION" CURRENT_PROJECT_VERSION="$BUILD_NUMBER" -quiet

mkdir -p "$OUT/stage/Payload"
cp -R "$OUT/Vessel.xcarchive/Products/Applications/Vessel.app" "$OUT/stage/Payload/"
IPA="Vessel-iPad-$VERSION.ipa"
(cd "$OUT/stage" && zip -qry "$OUT/$IPA" Payload)
rm -rf "$OUT/stage" "$OUT/Vessel.xcarchive"
(cd "$OUT" && shasum -a 256 "$IPA") | tee "$OUT/$IPA.sha256"
