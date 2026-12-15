#pragma once

#include <windows.h>

// CLSID of the activator FrameServer instantiates. Changing it orphans every
// existing registration, so treat it as permanent. Distinct from the upstream
// TelePresence camera's CLSID so both can be registered on one machine.
inline constexpr GUID CLSID_VesselCamera = {
    0x116af21c, 0x3df1, 0x4de5, {0x9a, 0x8c, 0x5a, 0x28, 0x42, 0x7b, 0x13, 0x53}};
inline constexpr wchar_t CLSID_VesselCamera_String[] = L"{116AF21C-3DF1-4DE5-9A8C-5A28427B1353}";
inline constexpr wchar_t kCameraFriendlyName[] = L"Vessel Camera";

// Shared-memory section the Vessel host writes NV12 frames into. Same layout
// as the upstream tp-sink video region (common/tp_sink.h), different name, so
// a running TelePresence Receiver and the Vessel host never share a camera.
// Must match VESSEL_CAMERA_SINK in host/telepresence-ffi/src/decode.rs.
#define VESSEL_CAMERA_SINK_NAME L"Global\\Vessel.Camera.Video.v1"

// PINNAME_VIDEO_CAPTURE from ksmedia.h, spelled out to avoid pulling the KS
// headers and their initguid ordering rules into every translation unit.
inline constexpr GUID kPinNameVideoCapture = {
    0xfb6c4281, 0x0353, 0x11d1, {0x90, 0x5f, 0x00, 0x00, 0xc0, 0xcc, 0x16, 0xba}};
