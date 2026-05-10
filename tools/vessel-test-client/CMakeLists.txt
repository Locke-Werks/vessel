# Vessel — productivity remote desktop
# Copyright (C) 2026 Locke Werks
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, version 3.
#
# Distributed without warranty; see LICENSE for details.

# vessel-test-client — minimal CLI client for end-to-end demand-bridge testing.
# Builds independently of host/. See README.md for roadmap.

cmake_minimum_required(VERSION 3.25)

project(vessel-test-client
        VERSION 0.0.6
        DESCRIPTION "Minimal CLI client for Vessel protocol validation."
        LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Stage 2a deps:
#   OpenSSL — self-signed cert generation, future PIN crypto, cipher work
#   libcurl — HTTP/HTTPS client for the pairing handshake (and later the
#             RTSP fallback that some Sunshine versions still gate behind
#             plain HTTP). Apollo's host already depends on libcurl so the
#             system package is guaranteed present in MSYS2 UCRT64.
#
# Stages 4+ will add the moonlight-common-c ENet vendored under
# host/third_party/apollo_upstream/third-party/moonlight-common-c/enet.

find_package(OpenSSL REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(CURL REQUIRED libcurl)

add_executable(vessel-test-client
        src/main.cpp
        src/http.cpp
        src/crypto.cpp
        src/launch.cpp
        src/pairing.cpp
        src/rtsp.cpp
        src/serverinfo.cpp
        src/state.cpp
        src/tcp.cpp
)

target_include_directories(vessel-test-client PRIVATE
        ${CURL_INCLUDE_DIRS}
)

target_link_libraries(vessel-test-client PRIVATE
        OpenSSL::SSL
        OpenSSL::Crypto
        ${CURL_LIBRARIES}
        ws2_32   # Winsock — used by tcp.cpp for the RTSP TCP client
)

target_compile_options(vessel-test-client PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wno-unused-parameter
        ${CURL_CFLAGS_OTHER}
)

# Install: deliberately omitted. This tool is not part of the host
# distribution and is not packaged by the NSIS installer.
