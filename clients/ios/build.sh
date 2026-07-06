#!/usr/bin/env bash
# Archive + export the Vessel iPad app for App Store Connect (TestFlight).
#
# Manual signing with the "Vessel App Store" profile that make_profile.py creates
# via the ASC API and installs locally. Prerequisites (see clients/ios/README.md):
#   1. run make_profile.py once (registers the App ID + installs the profile)
#   2. unlock the login keychain in this shell (KEYCHAIN_PWD = Mac login password):
#        security unlock-keychain -p "$KEYCHAIN_PWD" ~/Library/Keychains/login.keychain-db
#        security set-key-partition-list -S apple-tool:,apple:,codesign:,unsigned: -s \
#          -k "$KEYCHAIN_PWD" ~/Library/Keychains/login.keychain-db
set -euo pipefail
cd "$(dirname "$0")"

TEAM_ID="KVJL9RB8BY"
XCODEGEN="${XCODEGEN:-$HOME/tools/XcodeGen/.build/release/xcodegen}"
ARCHIVE=build/Vessel.xcarchive
EXPORT=build/export

"$XCODEGEN" generate
rm -rf "$ARCHIVE" "$EXPORT"

echo "==> Archiving (manual signing)"
xcodebuild -project Vessel.xcodeproj -scheme Vessel -configuration Release \
  -destination 'generic/platform=iOS' -archivePath "$ARCHIVE" \
  CODE_SIGN_STYLE=Manual DEVELOPMENT_TEAM="$TEAM_ID" archive

echo "==> Exporting IPA"
xcodebuild -exportArchive -archivePath "$ARCHIVE" -exportPath "$EXPORT" \
  -exportOptionsPlist ExportOptions.plist

echo "IPA: $EXPORT/Vessel.ipa"
