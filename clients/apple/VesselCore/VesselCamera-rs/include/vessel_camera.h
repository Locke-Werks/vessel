// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE
//
// C ABI over a TelePresence Sender (VesselCamera-rs/src/lib.rs). Kept in step
// with the Rust side by hand. The wire format is TelePresence protocol
// version 1; Vessel's use of it is docs/PROTOCOL.md section 3.

#ifndef VESSEL_CAMERA_H
#define VESSEL_CAMERA_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct vcam_sender vcam_sender;

enum {
    VCAM_STATE_CONNECTING = 0,
    VCAM_STATE_CONNECTED = 1,
    VCAM_STATE_FAILED = 2,
    VCAM_STATE_CLOSED = 3,
};

// Starts connecting to the host's camera listener in the background and
// returns at once. `identity_pem` is the Vessel client certificate followed by
// its private key; `host_cert_sha256` is the 32-byte SHA-256 of the host
// certificate DER pinned at Vessel pairing. Returns NULL on bad arguments.
vcam_sender* vcam_sender_start(const char* host, uint16_t port, const char* identity_pem,
                               const uint8_t host_cert_sha256[32], const char* name);

// One of VCAM_STATE_*.
int vcam_sender_state(const vcam_sender* s);

// Copies the last connection error (NUL terminated, possibly empty).
void vcam_sender_last_error(const vcam_sender* s, char* buf, size_t len);

// Announces the stream (StreamConfig). Width/height/fps of zero, or
// sample_rate of zero, omit that half. Safe before the connection is up; the
// latest config is sent once it is.
void vcam_sender_set_config(vcam_sender* s, uint32_t width, uint32_t height, uint32_t fps,
                            uint32_t sample_rate, uint16_t channels);

// One H.264 access unit, Annex B, SPS/PPS in front of every IDR.
// `timestamp_us` is the capture time on the shared capture clock.
// Returns 0 when queued, -1 when not connected or the send failed.
int vcam_sender_send_video(vcam_sender* s, const uint8_t* data, size_t len, uint64_t timestamp_us,
                           int keyframe);

// One Opus packet. `timestamp_us` is the capture time of its first sample on
// the same clock as video.
int vcam_sender_send_audio(vcam_sender* s, const uint8_t* data, size_t len, uint64_t timestamp_us);

// 1 if the host asked for a keyframe since the last call, then clears it.
int vcam_sender_take_keyframe_request(vcam_sender* s);

// Last Stats from the host. Either pointer may be NULL.
void vcam_sender_stats(const vcam_sender* s, float* loss, uint32_t* rtt_ms);

// Sends Bye, closes the connection and frees the sender. Blocks for at most
// about a second.
void vcam_sender_stop(vcam_sender* s);

#ifdef __cplusplus
}
#endif

#endif
