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
        VERSION 0.0.1
        DESCRIPTION "Minimal CLI client for Vessel protocol validation."
        LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Stage 1 has no external runtime dependencies. Stages 2+ pull in
# OpenSSL (pairing, AEAD), Boost.Asio (TCP for HTTP/RTSP), and the
# moonlight-common-c ENet vendored under host/third_party. Add them
# here as each stage lands.

add_executable(vessel-test-client
        src/main.cpp
)

target_compile_options(vessel-test-client PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wno-unused-parameter
)

# Install: deliberately omitted. This tool is not part of the host
# distribution and is not packaged by the NSIS installer.
