// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE
//
// Compiles upstream VideoFormats.c (excluded from the CMoonlight sources in
// Package.swift) with chooseVideoFormat renamed. RtspConnection.c calls
// chooseVideoFormat with the full DESCRIBE payload and nothing else sees it,
// so the wrapper records the host's Vessel attributes on the way through.

#define chooseVideoFormat upstream_chooseVideoFormat
#include "../moonlight-common-c/src/VideoFormats.c"
#undef chooseVideoFormat

#include "../include/VesselShim.h"

int chooseVideoFormat(int supportedVideoFormats, int serverCodecModeSupport, const char* sdpPayload);

int chooseVideoFormat(int supportedVideoFormats, int serverCodecModeSupport, const char* sdpPayload) {
    vs_rtsp_record_describe(sdpPayload);
    return upstream_chooseVideoFormat(supportedVideoFormats, serverCodecModeSupport, sdpPayload);
}
