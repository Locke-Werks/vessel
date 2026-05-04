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
// Stage 2a uses: rand_bytes, generate_self_signed_cert, hex_encode.
// Stages 2b+ will add: gen_aes_key, ecb_t, hash, x509 sign/verify.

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

}  // namespace vtc::crypto
