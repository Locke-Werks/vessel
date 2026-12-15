// Vessel: productivity remote desktop
// Copyright (C) 2026 Locke Werks
// GPLv3, see LICENSE
//
// C helpers that need OpenSSL or libopus. Keeping them behind this header
// means the Swift module never imports either library's headers, so the
// eventual swap from Homebrew to a prebuilt xcframework touches only the
// package manifest.

#ifndef VESSEL_SHIM_H
#define VESSEL_SHIM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Generated client identity. All buffers are malloc'd; free with
// vs_identity_free(). p12 is a DER PKCS#12 blob protected by the fixed
// password ("vessel") so SecPKCS12Import can turn it into a SecIdentity.
typedef struct {
    char* cert_pem;
    char* key_pem;
    uint8_t* p12;
    size_t p12_len;
} vs_identity;

// Creates a 2048-bit RSA key and a self-signed X.509 certificate valid for
// 20 years, matching what GameStream hosts expect from a client.
// Returns 0 on success.
int vs_identity_generate(const char* common_name, vs_identity* out);

// Rebuilds the PKCS#12 blob from stored PEMs (Keychain holds PEM text).
int vs_identity_p12_from_pem(const char* cert_pem, const char* key_pem, uint8_t** p12, size_t* p12_len);

void vs_identity_free(vs_identity* id);
void vs_free(void* p);

// DER bytes of the first certificate in a PEM string. Used for pinning.
int vs_pem_to_der(const char* pem, uint8_t** der, size_t* der_len);

// Opus multistream decoder wrapper. Output is interleaved int16 PCM.
typedef struct vs_opus vs_opus;
vs_opus* vs_opus_create(int sample_rate, int channels, int streams, int coupled_streams, const unsigned char* mapping);
// Returns samples per channel decoded, or a negative libopus error.
int vs_opus_decode(vs_opus* dec, const unsigned char* data, int len, int16_t* pcm, int frame_size);
void vs_opus_destroy(vs_opus* dec);

// Opus encoder for the forwarded microphone. Low-delay application, CBR.
typedef struct vs_opus_enc vs_opus_enc;
vs_opus_enc* vs_opus_enc_create(int sample_rate, int channels, int bitrate_bps);
// `frame_size` samples per channel of interleaved int16 PCM. Returns the
// packet length, or a negative libopus error.
int vs_opus_enc_encode(vs_opus_enc* enc, const int16_t* pcm, int frame_size, uint8_t* out, int max_out);
void vs_opus_enc_destroy(vs_opus_enc* enc);

// Vessel SDP attributes (docs/PROTOCOL.md sections 1 and 3.1).
// The client mask goes into the next RTSP ANNOUNCE; the host's values are
// recorded from the most recent DESCRIBE.
void vs_rtsp_set_client_vessel_flags(uint32_t flags);
uint32_t vs_rtsp_client_vessel_flags(void);
uint32_t vs_rtsp_host_vessel_flags(void);
// a=x-vessel-camera.port, or 0 when the host sent none.
uint16_t vs_rtsp_camera_port(void);
void vs_rtsp_reset_host(void);
void vs_rtsp_record_describe(const char* sdp);

// Finds `a=<name>:<decimal>` at the start of a line. Returns 1 when found.
int vs_sdp_find_uint(const char* sdp, const char* name, uint32_t* out);
// Copy of `sdp` with `a=<name>:<value>` inserted before the `t=0 0` line (or
// appended when there is none). malloc'd and NUL terminated; free with
// vs_free(). `out_len` excludes the terminator.
char* vs_sdp_insert_attribute(const char* sdp, int len, const char* name, const char* value, int* out_len);

#ifdef __cplusplus
}
#endif

#endif
