# "Vessel Camera": the Media Foundation virtual camera under drivers/vcam.
#
# The host builds with MinGW, but the camera DLL is loaded by FrameServer and
# uses WRL and mfvirtualcamera.h, so it is built with MSVC in a nested CMake
# build using the Visual Studio generator. The two binaries share no ABI: they
# meet only at the shared-memory section named in drivers/vcam/src/guids.h.
#
# Installed to drivers/vcam. Registering it (vessel-camera-register.exe, from an
# elevated prompt) is a deploy step, not a build step.

option(VESSEL_CAMERA_DRIVER "Build and install the Vessel Camera (needs Visual Studio 2022)" ON)
if(NOT WIN32 OR NOT VESSEL_CAMERA_DRIVER)
    return()
endif()

set(_vswhere "$ENV{ProgramFiles\(x86\)}/Microsoft Visual Studio/Installer/vswhere.exe")
set(_vs_install "")
if(EXISTS "${_vswhere}")
    execute_process(
            COMMAND "${_vswhere}" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64
                    -property installationPath
            OUTPUT_VARIABLE _vs_install
            OUTPUT_STRIP_TRAILING_WHITESPACE)
    execute_process(
            COMMAND "${_vswhere}" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64
                    -property installationVersion
            OUTPUT_VARIABLE _vs_version
            OUTPUT_STRIP_TRAILING_WHITESPACE)
endif()
if(NOT _vs_install)
    message(WARNING "Vessel Camera: no Visual Studio C++ toolset found; drivers/vcam is not built or installed")
    return()
endif()
# The generator names the release, so it has to follow whichever Visual Studio
# vswhere found: GitHub's windows-latest moved from 2022 to 2026.
if(_vs_version MATCHES "^18\\.")
    set(_vs_generator "Visual Studio 18 2026")
else()
    set(_vs_generator "Visual Studio 17 2022")
endif()

set(VESSEL_CAMERA_SOURCE_DIR "${CMAKE_SOURCE_DIR}/../drivers/vcam")
set(VESSEL_CAMERA_BINARY_DIR "${CMAKE_BINARY_DIR}/vessel-camera")
set(VESSEL_CAMERA_OUTPUTS
        "${VESSEL_CAMERA_BINARY_DIR}/Release/vessel-camera.dll"
        "${VESSEL_CAMERA_BINARY_DIR}/Release/vessel-camera-register.exe")
file(GLOB_RECURSE _vcam_sources CONFIGURE_DEPENDS
        "${VESSEL_CAMERA_SOURCE_DIR}/src/*"
        "${VESSEL_CAMERA_SOURCE_DIR}/tools/*"
        "${VESSEL_CAMERA_SOURCE_DIR}/common/*")

# The nested configure must not inherit this build's MinGW compilers.
add_custom_command(
        OUTPUT ${VESSEL_CAMERA_OUTPUTS}
        COMMAND "${CMAKE_COMMAND}" -E env --unset=CC --unset=CXX
                "${CMAKE_COMMAND}" -S "${VESSEL_CAMERA_SOURCE_DIR}" -B "${VESSEL_CAMERA_BINARY_DIR}"
                -G "${_vs_generator}" -A x64
        COMMAND "${CMAKE_COMMAND}" --build "${VESSEL_CAMERA_BINARY_DIR}" --config Release
        DEPENDS ${_vcam_sources} "${VESSEL_CAMERA_SOURCE_DIR}/CMakeLists.txt"
        COMMENT "Building Vessel Camera (MSVC)"
        USES_TERMINAL
        VERBATIM)
add_custom_target(vessel_camera ALL DEPENDS ${VESSEL_CAMERA_OUTPUTS})

install(FILES ${VESSEL_CAMERA_OUTPUTS} DESTINATION "drivers/vcam" COMPONENT vessel_camera)
message(STATUS "Vessel Camera: building with ${_vs_install} (${_vs_generator})")
