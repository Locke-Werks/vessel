#!/bin/sh
# Builds libvessel_camera.a for every Apple slice the clients ship on and
# packages it, with its header and module map, as
# target/VesselCamera.xcframework, which VesselCore consumes as a binary
# target. Run before `swift build` or `xcodebuild`; SwiftPM cannot drive cargo
# itself.
#
#   macOS          aarch64-apple-darwin + x86_64-apple-darwin (lipo'd)
#   iOS device     aarch64-apple-ios
#   iOS simulator  aarch64-apple-ios-sim
set -eu
cd "$(dirname "$0")"
export MACOSX_DEPLOYMENT_TARGET=15.0
export IPHONEOS_DEPLOYMENT_TARGET=18.0
targets="aarch64-apple-darwin x86_64-apple-darwin aarch64-apple-ios aarch64-apple-ios-sim"
for t in $targets; do
    rustup target add "$t" >/dev/null 2>&1 || true
    cargo build --release --locked --target "$t"
done

rm -rf target/universal target/headers target/VesselCamera.xcframework
mkdir -p target/universal target/headers
lipo -create \
    target/aarch64-apple-darwin/release/libvessel_camera.a \
    target/x86_64-apple-darwin/release/libvessel_camera.a \
    -output target/universal/libvessel_camera.a
cp include/vessel_camera.h target/headers/
# The xcframework's module map carries no link directive: the binary target
# links the archive itself.
cat > target/headers/module.modulemap <<'EOF'
module CVesselCamera {
    header "vessel_camera.h"
    export *
}
EOF

xcodebuild -create-xcframework \
    -library target/universal/libvessel_camera.a -headers target/headers \
    -library target/aarch64-apple-ios/release/libvessel_camera.a -headers target/headers \
    -library target/aarch64-apple-ios-sim/release/libvessel_camera.a -headers target/headers \
    -output target/VesselCamera.xcframework >/dev/null
echo "target/VesselCamera.xcframework"
