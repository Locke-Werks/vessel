/**
 * @file src/telepresence/tp_ffi.h
 * @brief C ABI of host/telepresence-ffi (Rust staticlib).
 *
 * Hand-maintained mirror of host/telepresence-ffi/src/lib.rs. Struct layout and
 * signatures must match it exactly; there is no generator in the build.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TP_ERROR_LEN 256

typedef struct tp_receiver tp_receiver;

typedef struct tp_receiver_config {
  /** UDP port for the QUIC listener. 0 picks an ephemeral port. */
  uint16_t listen_port;
  /** 64 hex characters: SHA-256 of the one client certificate (DER) to accept. */
  const char *peer_cert_sha256_hex;
  /** Host certificate, PEM. */
  const char *local_cert_pem;
  /** Host private key, PEM (PKCS#8 or PKCS#1). */
  const char *local_key_pem;
  /** Display name sent in Hello; may be NULL. */
  const char *name;
} tp_receiver_config;

typedef struct tp_receiver_status {
  uint8_t connected;
  float fps;
  uint64_t bitrate_bps;
  char last_error[TP_ERROR_LEN];
} tp_receiver_status;

/** Returns NULL on failure with a NUL-terminated reason in err (if non-NULL). */
tp_receiver *tp_receiver_start(const tp_receiver_config *cfg, char *err, size_t err_len);

/** Stops and frees. NULL is ignored. The pointer is invalid afterwards. */
void tp_receiver_stop(tp_receiver *r);

/** Returns 0 on success, -1 on a NULL argument. */
int tp_receiver_status(const tp_receiver *r, tp_receiver_status *out);

#ifdef __cplusplus
}
#endif
