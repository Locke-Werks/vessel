// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE
//
// Vessel's SDP attributes (docs/PROTOCOL.md sections 1 and 3.1). Upstream
// moonlight-common-c knows nothing about them, so the two places it touches
// SDP are wrapped without editing the submodule: vessel_sdp_announce.c and
// vessel_sdp_describe.c compile the upstream files with the entry point
// renamed and define a wrapper under the original name, which the rest of the
// library links against unchanged.

#include "../include/VesselShim.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static _Atomic uint32_t client_vessel_flags;
static _Atomic uint32_t host_vessel_flags;
static _Atomic uint32_t host_camera_port;

void vs_rtsp_set_client_vessel_flags(uint32_t flags) { atomic_store(&client_vessel_flags, flags); }
uint32_t vs_rtsp_client_vessel_flags(void) { return atomic_load(&client_vessel_flags); }
uint32_t vs_rtsp_host_vessel_flags(void) { return atomic_load(&host_vessel_flags); }
uint16_t vs_rtsp_camera_port(void) { return (uint16_t)atomic_load(&host_camera_port); }

void vs_rtsp_reset_host(void) {
    atomic_store(&host_vessel_flags, 0);
    atomic_store(&host_camera_port, 0);
}

void vs_rtsp_record_describe(const char* sdp) {
    uint32_t v = 0;
    atomic_store(&host_vessel_flags, vs_sdp_find_uint(sdp, "x-vessel-general.featureFlags", &v) ? v : 0);
    v = 0;
    atomic_store(&host_camera_port,
                 (vs_sdp_find_uint(sdp, "x-vessel-camera.port", &v) && v > 0 && v < 65536) ? v : 0);
}

int vs_sdp_find_uint(const char* sdp, const char* name, uint32_t* out) {
    if (!sdp || !name || !out) return 0;
    size_t name_len = strlen(name);
    const char* line = sdp;
    while (*line) {
        // Attributes only count at the start of a line, so a name that is a
        // suffix of another attribute's name cannot match by accident.
        if (line[0] == 'a' && line[1] == '=' && strncmp(line + 2, name, name_len) == 0 && line[2 + name_len] == ':') {
            const char* p = line + 3 + name_len;
            while (*p == ' ') p++;
            if (*p < '0' || *p > '9') return 0;
            uint64_t v = 0;
            while (*p >= '0' && *p <= '9') {
                v = v * 10 + (uint64_t)(*p - '0');
                if (v > UINT32_MAX) return 0;
                p++;
            }
            *out = (uint32_t)v;
            return 1;
        }
        const char* nl = strchr(line, '\n');
        if (!nl) break;
        line = nl + 1;
    }
    return 0;
}

char* vs_sdp_insert_attribute(const char* sdp, int len, const char* name, const char* value, int* out_len) {
    if (!sdp || len < 0 || !name || !value || !out_len) return NULL;
    // Same shape upstream writes, trailing space included.
    size_t attr_len = 2 + strlen(name) + 1 + strlen(value) + 3;
    char* attr = malloc(attr_len + 1);
    if (!attr) return NULL;
    snprintf(attr, attr_len + 1, "a=%s:%s \r\n", name, value);

    // Attributes go before the timing line that opens the SDP tail.
    size_t at = (size_t)len;
    for (int i = 0; i + 7 <= len; i++) {
        if ((i == 0 || sdp[i - 1] == '\n') && memcmp(sdp + i, "t=0 0\r\n", 7) == 0) {
            at = (size_t)i;
            break;
        }
    }
    char* out = malloc((size_t)len + attr_len + 1);
    if (!out) { free(attr); return NULL; }
    memcpy(out, sdp, at);
    memcpy(out + at, attr, attr_len);
    memcpy(out + at + attr_len, sdp + at, (size_t)len - at);
    out[(size_t)len + attr_len] = '\0';
    free(attr);
    *out_len = (int)((size_t)len + attr_len);
    return out;
}
