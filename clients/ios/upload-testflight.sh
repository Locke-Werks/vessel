#!/usr/bin/env bash
# Validate + upload the Vessel IPA to App Store Connect (TestFlight).
#
# The app record for com.lockewerks.vessel must already exist in App Store Connect
# (App Store Connect -> Apps -> +, pick the bundle ID). That step is manual and
# cannot be done via the API; do it before the first upload.
set -euo pipefail
cd "$(dirname "$0")"

API_KEY_ID="ASC_KEY_ID"
API_ISSUER="ASC_ISSUER_ID"
IPA="build/export/Vessel.ipa"

echo "==> Validating"
xcrun altool --validate-app --type ios --file "$IPA" \
  --apiKey "$API_KEY_ID" --apiIssuer "$API_ISSUER"

echo "==> Uploading"
xcrun altool --upload-app --type ios --file "$IPA" \
  --apiKey "$API_KEY_ID" --apiIssuer "$API_ISSUER"

echo "Uploaded. Apple processes the build (~5-15 min); watch the TestFlight tab."
