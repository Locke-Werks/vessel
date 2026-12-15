# Camera forwarding: builds host/telepresence-ffi with cargo and links it.
#
# Included from compile_definitions/common.cmake after SUNSHINE_TARGET_FILES is
# set, so both sunshine and the test binary pick up the sources, the define and
# the library. With VESSEL_TELEPRESENCE OFF the receiver sources still compile
# (the gating logic is unit-tested either way) but the FFI is not linked and the
# capability bit is never advertised.

list(APPEND SUNSHINE_TARGET_FILES
        "${CMAKE_SOURCE_DIR}/src/telepresence/receiver.cpp"
        "${CMAKE_SOURCE_DIR}/src/telepresence/receiver.h"
        "${CMAKE_SOURCE_DIR}/src/telepresence/tp_ffi.h"
        "${CMAKE_SOURCE_DIR}/src/telepresence/av_sync.cpp"
        "${CMAKE_SOURCE_DIR}/src/telepresence/av_sync.h"
        "${CMAKE_SOURCE_DIR}/src/telepresence/mic_out.cpp"
        "${CMAKE_SOURCE_DIR}/src/telepresence/mic_out.h")

if(NOT VESSEL_TELEPRESENCE)
    message(STATUS "Camera forwarding (TelePresence receiver): disabled")
    return()
endif()

find_program(CARGO_EXECUTABLE cargo HINTS "$ENV{USERPROFILE}/.cargo/bin" "$ENV{HOME}/.cargo/bin" REQUIRED)

# The host is built with MinGW, so the Rust side must use the GNU target or the
# two runtimes disagree on unwinding and CRT symbols at link time.
if(WIN32)
    set(VESSEL_TP_RUST_TARGET "x86_64-pc-windows-gnu")
    set(VESSEL_TP_LIB_NAME "libvessel_telepresence_ffi.a")
else()
    set(VESSEL_TP_RUST_TARGET "")
    set(VESSEL_TP_LIB_NAME "libvessel_telepresence_ffi.a")
endif()

set(VESSEL_TP_CRATE_DIR "${CMAKE_SOURCE_DIR}/telepresence-ffi")
set(VESSEL_TP_TARGET_DIR "${CMAKE_BINARY_DIR}/telepresence-ffi")
if(VESSEL_TP_RUST_TARGET)
    set(VESSEL_TP_TARGET_ARG --target ${VESSEL_TP_RUST_TARGET})
    set(VESSEL_TP_LIB "${VESSEL_TP_TARGET_DIR}/${VESSEL_TP_RUST_TARGET}/release/${VESSEL_TP_LIB_NAME}")
else()
    set(VESSEL_TP_TARGET_ARG)
    set(VESSEL_TP_LIB "${VESSEL_TP_TARGET_DIR}/release/${VESSEL_TP_LIB_NAME}")
endif()

file(GLOB_RECURSE VESSEL_TP_RUST_SOURCES CONFIGURE_DEPENDS "${VESSEL_TP_CRATE_DIR}/src/*.rs")

# The repository is private, so cargo goes through the git CLI and whatever
# credential helper is configured rather than its own libgit2 fetch.
add_custom_command(
        OUTPUT "${VESSEL_TP_LIB}"
        COMMAND ${CMAKE_COMMAND} -E env CARGO_NET_GIT_FETCH_WITH_CLI=true
                "${CARGO_EXECUTABLE}" build --release --locked --lib
                ${VESSEL_TP_TARGET_ARG}
                --manifest-path "${VESSEL_TP_CRATE_DIR}/Cargo.toml"
                --target-dir "${VESSEL_TP_TARGET_DIR}"
        DEPENDS ${VESSEL_TP_RUST_SOURCES} "${VESSEL_TP_CRATE_DIR}/Cargo.toml" "${VESSEL_TP_CRATE_DIR}/Cargo.lock"
        WORKING_DIRECTORY "${VESSEL_TP_CRATE_DIR}"
        COMMENT "Building telepresence-ffi (cargo)"
        USES_TERMINAL
        VERBATIM)
add_custom_target(vessel_telepresence_ffi DEPENDS "${VESSEL_TP_LIB}")

add_library(vessel::telepresence STATIC IMPORTED GLOBAL)
set_target_properties(vessel::telepresence PROPERTIES IMPORTED_LOCATION "${VESSEL_TP_LIB}")
if(WIN32)
    # System libraries the Rust std, tokio and ring pull in on Windows, plus
    # COM and Media Foundation for the H.264 decoder.
    set_property(TARGET vessel::telepresence PROPERTY INTERFACE_LINK_LIBRARIES
            ws2_32 userenv ntdll bcrypt advapi32 kernel32 synchronization ole32 mfplat mfuuid)
endif()

list(APPEND SUNSHINE_TARGET_DEPENDENCIES vessel_telepresence_ffi)
list(APPEND SUNSHINE_EXTERNAL_LIBRARIES vessel::telepresence)
list(APPEND SUNSHINE_DEFINITIONS VESSEL_TELEPRESENCE=1)
message(STATUS "Camera forwarding (TelePresence receiver): enabled, rust target ${VESSEL_TP_RUST_TARGET}")
