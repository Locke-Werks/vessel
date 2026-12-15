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

#ifdef __cplusplus
}
#endif

#endif
