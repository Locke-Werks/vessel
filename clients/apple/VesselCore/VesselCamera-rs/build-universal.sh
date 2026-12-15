#!/bin/sh
# Builds libvessel_camera.a for arm64 and x86_64 macOS and merges them into
# target/universal/libvessel_camera.a, which VesselCore links. Run before
# `swift build` or `xcodebuild`; SwiftPM cannot drive cargo itself.
set -eu
cd "$(dirname "$0")"
export MACOSX_DEPLOYMENT_TARGET=15.0
targets="aarch64-apple-darwin x86_64-apple-darwin"
for t in $targets; do
    rustup target add "$t" >/dev/null 2>&1 || true
    cargo build --release --locked --target "$t"
done
mkdir -p target/universal
lipo -create \
    target/aarch64-apple-darwin/release/libvessel_camera.a \
    target/x86_64-apple-darwin/release/libvessel_camera.a \
    -output target/universal/libvessel_camera.a
echo "target/universal/libvessel_camera.a"
