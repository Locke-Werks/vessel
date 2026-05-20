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
        VERSION 0.0.9
        DESCRIPTION "Minimal CLI client for Vessel protocol validation."
        LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Deps:
#   OpenSSL — self-signed cert generation, PIN crypto, AES-128 ciphers
#   libcurl — HTTP/HTTPS client for pairing + /serverinfo + /launch
#   ENet    — UDP control channel for Stage 4 (linked from the vendored
#             moonlight-common-c source under host/third_party/...)
#   ws2_32  — Winsock for the RTSP TCP client

find_package(OpenSSL REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(CURL REQUIRED libcurl)

# Pull ENet straight from the apollo_upstream submodule. We don't want
# to install enet headers/libs; we just want it linked statically into
# this binary. ENET_NO_INSTALL keeps its CMakeLists from registering
# install() rules. Disabling tests/examples keeps the build small.
set(ENET_NO_INSTALL ON CACHE BOOL "" FORCE)
add_subdirectory(
  ${CMAKE_CURRENT_SOURCE_DIR}/../../host/third_party/apollo_upstream/third-party/moonlight-common-c/enet
  ${CMAKE_CURRENT_BINARY_DIR}/_enet_build
  EXCLUDE_FROM_ALL
)

add_executable(vessel-test-client
        src/main.cpp
        src/http.cpp
        src/crypto.cpp
        src/control.cpp
        src/launch.cpp
        src/pairing.cpp
        src/rtsp.cpp
        src/serverinfo.cpp
        src/state.cpp
        src/tcp.cpp
)

target_include_directories(vessel-test-client PRIVATE
        ${CURL_INCLUDE_DIRS}
        ${CMAKE_CURRENT_SOURCE_DIR}/../../host/third_party/apollo_upstream/third-party/moonlight-common-c/enet/include
)

target_link_libraries(vessel-test-client PRIVATE
        OpenSSL::SSL
        OpenSSL::Crypto
        ${CURL_LIBRARIES}
        enet
        ws2_32
        winmm  # ENet on Windows uses timeGetTime
)

target_compile_options(vessel-test-client PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wno-unused-parameter
        ${CURL_CFLAGS_OTHER}
)
