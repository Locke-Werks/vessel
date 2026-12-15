#!/bin/bash
# Builds OpenSSL (libcrypto) and libopus from pinned source tarballs as
# universal (arm64 + x86_64) static libraries for macOS, installed into
# clients/apple/VesselCore/deps/{include,lib}. VesselCore links them from there,
# so a release build carries no dependency on Homebrew or any other dylib
# outside the system.
#
# Idempotent: a stamp file records the versions built, and a matching stamp
# skips the build. CI caches the deps directory keyed on this file's hash.
set -euo pipefail

OPENSSL_VERSION=3.5.10
OPENSSL_SHA256=809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03
OPUS_VERSION=1.6.1
OPUS_SHA256=6ffcb593207be92584df15b32466ed64bbec99109f007c82205f0194572411a1

export MACOSX_DEPLOYMENT_TARGET=15.0
ARCHS="arm64 x86_64"

HERE="$(cd "$(dirname "$0")" && pwd)"
PREFIX="$HERE/../VesselCore/deps"
WORK="$HERE/../build/deps"
STAMP="$PREFIX/.stamp"
WANT="openssl-$OPENSSL_VERSION opus-$OPUS_VERSION macos-$MACOSX_DEPLOYMENT_TARGET $ARCHS"

if [ -f "$STAMP" ] && [ "$(cat "$STAMP")" = "$WANT" ] \
    && [ -f "$PREFIX/lib/libcrypto.a" ] && [ -f "$PREFIX/lib/libopus.a" ]; then
    echo "deps up to date: $WANT"
    exit 0
fi

JOBS="$(sysctl -n hw.ncpu)"
rm -rf "$WORK" "$PREFIX"
mkdir -p "$WORK/src" "$PREFIX/include" "$PREFIX/lib"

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

for arch in $ARCHS; do
    # OpenSSL. Only libcrypto is linked; no-shared keeps the build static,
    # and build_libs skips the apps, tests and docs.
    case "$arch" in
        arm64) target=darwin64-arm64-cc ;;
        x86_64) target=darwin64-x86_64-cc ;;
    esac
    src="$WORK/openssl-$arch"
    mkdir -p "$src"
    tar -xzf "$WORK/src/openssl.tar.gz" -C "$src" --strip-components 1
    (
        cd "$src"
        ./Configure "$target" no-shared no-tests no-docs no-legacy no-module \
            --prefix="$WORK/out-$arch" --openssldir=/private/etc/ssl \
            "-mmacosx-version-min=$MACOSX_DEPLOYMENT_TARGET" >/dev/null
        make -j"$JOBS" build_libs >/dev/null
        make install_dev >/dev/null
    )

    # Opus. Built per architecture rather than in one multi-arch CMake pass,
    # because its SIMD detection probes the compiler for one target at a time.
    # Opus has no runtime NEON detection on Apple platforms, and every arm64
    # Mac has NEON, so it is presumed.
    opus_arch_flags=()
    [ "$arch" = arm64 ] && opus_arch_flags=(-DOPUS_PRESUME_NEON=ON)
    src="$WORK/opus-$arch"
    mkdir -p "$src"
    tar -xzf "$WORK/src/opus.tar.gz" -C "$src" --strip-components 1
    cmake -S "$src" -B "$src/build" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_OSX_ARCHITECTURES="$arch" \
        -DCMAKE_OSX_DEPLOYMENT_TARGET="$MACOSX_DEPLOYMENT_TARGET" \
        -DCMAKE_INSTALL_PREFIX="$WORK/out-$arch" \
        -DBUILD_SHARED_LIBS=OFF -DOPUS_BUILD_SHARED_LIBRARY=OFF \
        -DOPUS_BUILD_TESTING=OFF -DOPUS_BUILD_PROGRAMS=OFF \
        ${opus_arch_flags[@]+"${opus_arch_flags[@]}"} >/dev/null
    cmake --build "$src/build" -j"$JOBS" >/dev/null
    cmake --install "$src/build" >/dev/null
done

# The installed headers must be identical across architectures to share one
# include directory; OpenSSL's generated configuration.h is the one at risk.
diff -r "$WORK/out-arm64/include" "$WORK/out-x86_64/include" >/dev/null \
    || { echo "headers differ between architectures" >&2; exit 1; }
cp -R "$WORK/out-arm64/include/openssl" "$WORK/out-arm64/include/opus" "$PREFIX/include/"

for lib in libcrypto.a libopus.a; do
    lipo -create "$WORK/out-arm64/lib/$lib" "$WORK/out-x86_64/lib/$lib" \
        -output "$PREFIX/lib/$lib"
    lipo -info "$PREFIX/lib/$lib"
done

echo "$WANT" > "$STAMP"
echo "deps installed in $PREFIX"
