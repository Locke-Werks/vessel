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
  /** Handed back to every callback. Must stay valid, and be safe to use from
   *  any thread, until tp_receiver_stop returns. */
  void *user;
  /** Sender's audio StreamConfig: codec 0 Opus, 1 PCM s16. May be NULL. */
  void (*on_audio_config)(void *user, uint8_t codec, uint32_t sample_rate, uint16_t channels);
  /** One audio packet with its sender capture timestamp (us). Receiver thread; must not block. May be NULL. */
  void (*on_audio)(void *user, const uint8_t *data, size_t len, uint64_t timestamp_us);
  /** A picture with this sender timestamp was just presented to the camera. Decode thread. May be NULL. */
  void (*on_video_presented)(void *user, uint64_t timestamp_us);
} tp_receiver_config;

typedef struct tp_receiver_stats {
  uint8_t connected;
  float fps;
  uint64_t bitrate_bps;
  char last_error[TP_ERROR_LEN];
} tp_receiver_stats;

/** Returns NULL on failure with a NUL-terminated reason in err (if non-NULL). */
tp_receiver *tp_receiver_start(const tp_receiver_config *cfg, char *err, size_t err_len);

/** Stops and frees. NULL is ignored. The pointer is invalid afterwards. */
void tp_receiver_stop(tp_receiver *r);

/** Returns 0 on success, -1 on a NULL argument. */
int tp_receiver_status(const tp_receiver *r, tp_receiver_stats *out);

#ifdef __cplusplus
}
#endif
