#!/bin/bash
# Builds OpenSSL (libcrypto) and libopus from pinned source tarballs as static
# libraries for every Apple slice the clients ship on, and packages each as an
# xcframework in clients/apple/VesselCore/deps/:
#
#   macOS              arm64 + x86_64 (lipo'd)
#   iOS device         arm64
#   iOS simulator      arm64
#
# VesselCore consumes them as SwiftPM binary targets, which pick the slice per
# build destination; plain -L flags cannot tell a device build from a
# simulator build. Headers travel inside each slice because OpenSSL's
# generated configuration.h differs between platforms.
#
# Idempotent: a stamp file records the versions built, and a matching stamp
# skips the build. CI caches the deps directory keyed on this file's hash.
set -euo pipefail

OPENSSL_VERSION=3.5.10
OPENSSL_SHA256=809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03
OPUS_VERSION=1.6.1
OPUS_SHA256=6ffcb593207be92584df15b32466ed64bbec99109f007c82205f0194572411a1

MACOS_MIN=15.0
IOS_MIN=18.0

HERE="$(cd "$(dirname "$0")" && pwd)"
PREFIX="$HERE/../VesselCore/deps"
WORK="$HERE/../build/deps"
STAMP="$PREFIX/.stamp"
WANT="openssl-$OPENSSL_VERSION opus-$OPUS_VERSION macos-$MACOS_MIN ios-$IOS_MIN xcframework"

if [ -f "$STAMP" ] && [ "$(cat "$STAMP")" = "$WANT" ] \
    && [ -d "$PREFIX/libcrypto.xcframework" ] && [ -d "$PREFIX/libopus.xcframework" ]; then
    echo "deps up to date: $WANT"
    exit 0
fi

JOBS="$(sysctl -n hw.ncpu)"
rm -rf "$WORK" "$PREFIX"
mkdir -p "$WORK/src" "$PREFIX"

fetch() { # url sha256 file
    local url="$1" sum="$2" out="$WORK/src/$3"
    curl -fsSL --retry 3 -o "$out" "$url"
    echo "$sum  $out" | shasum -a 256 -c - >/dev/null \
        || { echo "checksum mismatch: $3" >&2; exit 1; }
}

fetch "https://github.com/openssl/openssl/releases/download/openssl-$OPENSSL_VERSION/openssl-$OPENSSL_VERSION.tar.gz" \
    "$OPENSSL_SHA256" openssl.tar.gz
fetch "https://downloads.xiph.org/releases/opus/opus-$OPUS_VERSION.tar.gz" \
    "$OPUS_SHA256" opus.tar.gz

# One build per (slice, arch). Fields: name, OpenSSL target, SDK, arch,
# minimum-version flag.
BUILDS="
macos-arm64      darwin64-arm64-cc         macosx          arm64  -mmacosx-version-min=$MACOS_MIN
macos-x86_64     darwin64-x86_64-cc        macosx          x86_64 -mmacosx-version-min=$MACOS_MIN
ios-arm64        ios64-xcrun               iphoneos        arm64  -mios-version-min=$IOS_MIN
iossim-arm64     iossimulator-arm64-xcrun  iphonesimulator arm64  -mios-simulator-version-min=$IOS_MIN
"

echo "$BUILDS" | while read -r name ossl_target sdk arch minflag; do
    [ -z "$name" ] && continue
    out="$WORK/out-$name"
    sysroot="$(xcrun --sdk "$sdk" --show-sdk-path)"

    # OpenSSL. Only libcrypto is linked; no-shared keeps the build static,
    # and build_libs skips the apps, tests and docs.
    src="$WORK/openssl-$name"
    mkdir -p "$src"
    tar -xzf "$WORK/src/openssl.tar.gz" -C "$src" --strip-components 1
    (
        cd "$src"
        ./Configure "$ossl_target" no-shared no-tests no-docs no-legacy no-module \
            no-async --prefix="$out" --openssldir=/private/etc/ssl "$minflag" >/dev/null
        make -j"$JOBS" build_libs >/dev/null
        make install_dev >/dev/null
    )

    # Opus. Built per architecture because its SIMD detection probes the
    # compiler for one target at a time. Opus has no runtime NEON detection on
    # Apple platforms, and every arm64 Apple device has NEON, so it is presumed.
    opus_flags=(-DCMAKE_OSX_ARCHITECTURES="$arch" -DCMAKE_OSX_SYSROOT="$sysroot")
    case "$sdk" in
        macosx) opus_flags+=(-DCMAKE_OSX_DEPLOYMENT_TARGET="$MACOS_MIN") ;;
        *) opus_flags+=(-DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_DEPLOYMENT_TARGET="$IOS_MIN") ;;
    esac
    [ "$arch" = arm64 ] && opus_flags+=(-DOPUS_PRESUME_NEON=ON)
    src="$WORK/opus-$name"
    mkdir -p "$src"
    tar -xzf "$WORK/src/opus.tar.gz" -C "$src" --strip-components 1
    cmake -S "$src" -B "$src/build" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$out" \
        -DBUILD_SHARED_LIBS=OFF -DOPUS_BUILD_SHARED_LIBRARY=OFF \
        -DOPUS_BUILD_TESTING=OFF -DOPUS_BUILD_PROGRAMS=OFF \
        "${opus_flags[@]}" >/dev/null
    cmake --build "$src/build" -j"$JOBS" >/dev/null
    cmake --install "$src/build" >/dev/null
    echo "built $name"
done

# The two macOS architectures share one slice, so their headers must match.
diff -r "$WORK/out-macos-arm64/include" "$WORK/out-macos-x86_64/include" >/dev/null \
    || { echo "macOS headers differ between architectures" >&2; exit 1; }

package() { # lib (crypto|opus) header-dir
    local lib="$1" hdr="$2" args=()
    mkdir -p "$WORK/macos-universal/$lib"
    lipo -create "$WORK/out-macos-arm64/lib/lib$lib.a" "$WORK/out-macos-x86_64/lib/lib$lib.a" \
        -output "$WORK/macos-universal/$lib/lib$lib.a"
    for slice in macos-universal ios-arm64 iossim-arm64; do
        local libdir incdir
        if [ "$slice" = macos-universal ]; then
            libdir="$WORK/macos-universal/$lib"; incdir="$WORK/out-macos-arm64/include"
        else
            libdir="$WORK/out-$slice/lib"; incdir="$WORK/out-$slice/include"
        fi
        # Each slice gets a headers dir holding only this library's headers.
        local h="$WORK/headers-$slice-$lib"
        mkdir -p "$h"
        cp -R "$incdir/$hdr" "$h/"
        args+=(-library "$libdir/lib$lib.a" -headers "$h")
    done
    xcodebuild -create-xcframework "${args[@]}" -output "$PREFIX/lib$lib.xcframework" >/dev/null
    echo "packaged lib$lib.xcframework"
}

package crypto openssl
package opus opus

echo "$WANT" > "$STAMP"
echo "deps installed in $PREFIX"
