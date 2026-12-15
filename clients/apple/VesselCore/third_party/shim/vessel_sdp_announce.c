// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE
//
// Compiles upstream SdpGenerator.c (excluded from the CMoonlight sources in
// Package.swift) with its entry point renamed, and wraps it so the RTSP
// ANNOUNCE carries the client's x-vessel-general.featureFlags.

#define getSdpPayloadForStreamConfig upstream_getSdpPayloadForStreamConfig
#include "../moonlight-common-c/src/SdpGenerator.c"
#undef getSdpPayloadForStreamConfig

#include "../include/VesselShim.h"

char* getSdpPayloadForStreamConfig(int rtspClientVersion, int* length);

char* getSdpPayloadForStreamConfig(int rtspClientVersion, int* length) {
    char* payload = upstream_getSdpPayloadForStreamConfig(rtspClientVersion, length);
    uint32_t flags = vs_rtsp_client_vessel_flags();
    if (payload == NULL || flags == 0) {
        return payload;
    }
    char value[16];
    snprintf(value, sizeof(value), "%u", flags);
    int new_len = 0;
    char* out = vs_sdp_insert_attribute(payload, *length, "x-vessel-general.featureFlags", value, &new_len);
    if (out == NULL) {
        // Without the attribute the host treats this client as flags 0, which
        // is a working session minus Vessel extensions.
        return payload;
    }
    free(payload);
    *length = new_len;
    return out;
}
