// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

// Minimal OpenSSL helpers for the test client. Mirrors a subset of
// host/src/crypto.h without dragging in the host's full dep tree.
//
// Stage 2a:  rand_bytes, generate_self_signed_cert, hex_encode/decode.
// Stage 2b:  sha256, aes_key_from_pin, AES-128-ECB, cert_signature,
//            rsa_sign_sha256, rsa_verify_sha256.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vtc::crypto {

  /**
   * Produce `n` cryptographically random bytes.
   */
  std::vector<std::uint8_t> rand_bytes(std::size_t n);

  /**
   * Lowercase hex encode of `bytes`. No prefix, no separators.
   * Apollo / Sunshine wire format wraps cert blobs and challenges in
   * exactly this format.
   */
  std::string hex_encode(std::string_view bytes);
  std::string hex_encode(const std::vector<std::uint8_t> &bytes);

  /**
   * Decode a lowercase-or-uppercase hex string. Returns empty on
   * any invalid input (odd length, non-hex char). Mirrors Apollo's
   * util::from_hex_vec.
   */
  std::vector<std::uint8_t> hex_decode(std::string_view s);

  struct keypair_t {
    std::string cert_pem;   ///< X.509 certificate, PEM-encoded
    std::string key_pem;    ///< RSA private key, PEM-encoded (PKCS#8)
  };

  /**
   * Generate a self-signed RSA-2048 certificate suitable for use as a
   * Sunshine pairing client cert. Common Name is fixed to the value
   * Moonlight uses ("NVIDIA GameStream Client"). Lifetime is 20 years.
   * Returns std::nullopt on OpenSSL failure.
   */
  std::optional<keypair_t> generate_self_signed_cert();

  // ─── Stage 2b primitives ────────────────────────────────────────────

  /// SHA-256 of `data`. 32 bytes out, always.
  std::vector<std::uint8_t> sha256(std::string_view data);

  /**
   * Derive a 16-byte AES-128 key from a 16-byte salt and a PIN string.
   * Mirrors host/src/crypto.cpp gen_aes_key: SHA-256(salt || pin) truncated
   * to 16 bytes. The salt argument is the raw salt bytes, not hex.
   */
  std::vector<std::uint8_t> aes_key_from_pin(std::string_view salt_bytes,
                                              std::string_view pin);

  /**
   * AES-128-ECB encrypt / decrypt. **No padding** — both functions
   * require plaintext / ciphertext to be a multiple of 16 bytes. This
   * matches Apollo's crypto::cipher::ecb_t(key, false) used in the
   * pairing dance.
   */
  std::vector<std::uint8_t> aes_128_ecb_encrypt(const std::vector<std::uint8_t> &key,
                                                  std::string_view plaintext);
  std::vector<std::uint8_t> aes_128_ecb_decrypt(const std::vector<std::uint8_t> &key,
                                                  std::string_view ciphertext);

  /**
   * Extract the signatureValue bytes from an X.509 certificate (PEM).
   * Mirrors host/src/crypto.cpp signature(). The returned bytes are the
   * raw signature payload, not BER-wrapped.
   */
  std::vector<std::uint8_t> cert_signature(std::string_view cert_pem);

  /**
   * RSA sign `data` with the SHA-256 digest using the private key in
   * `key_pem` (PKCS#8 PEM, PKCS#1 v1.5 padding — matches Apollo's
   * crypto::sign256).
   */
  std::vector<std::uint8_t> rsa_sign_sha256(std::string_view key_pem,
                                              std::string_view data);

  /**
   * RSA verify the signature of `data` against the public key embedded
   * in the X.509 cert at `cert_pem`. Returns true on valid signature.
   */
  bool rsa_verify_sha256(std::string_view cert_pem,
                          std::string_view data,
                          std::string_view sig);

}  // namespace vtc::crypto
