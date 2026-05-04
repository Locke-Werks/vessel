// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

#include "crypto.h"

#include <cstdio>
#include <memory>

#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>

namespace vtc::crypto {

  std::vector<std::uint8_t> rand_bytes(std::size_t n) {
    std::vector<std::uint8_t> out(n);
    if (n == 0) return out;
    if (RAND_bytes(out.data(), static_cast<int>(n)) != 1) {
      out.clear();
    }
    return out;
  }

  namespace {
    constexpr char kHex[] = "0123456789abcdef";
  }

  std::string hex_encode(std::string_view bytes) {
    std::string out;
    out.reserve(bytes.size() * 2);
    for (unsigned char c : bytes) {
      out.push_back(kHex[c >> 4]);
      out.push_back(kHex[c & 0x0f]);
    }
    return out;
  }

  std::string hex_encode(const std::vector<std::uint8_t> &bytes) {
    return hex_encode(std::string_view(reinterpret_cast<const char *>(bytes.data()), bytes.size()));
  }

  std::vector<std::uint8_t> hex_decode(std::string_view s) {
    if (s.size() % 2 != 0) return {};
    auto nibble = [](char c) -> int {
      if (c >= '0' && c <= '9') return c - '0';
      if (c >= 'a' && c <= 'f') return c - 'a' + 10;
      if (c >= 'A' && c <= 'F') return c - 'A' + 10;
      return -1;
    };
    std::vector<std::uint8_t> out;
    out.reserve(s.size() / 2);
    for (std::size_t i = 0; i < s.size(); i += 2) {
      int hi = nibble(s[i]);
      int lo = nibble(s[i + 1]);
      if (hi < 0 || lo < 0) return {};
      out.push_back(static_cast<std::uint8_t>((hi << 4) | lo));
    }
    return out;
  }

  std::optional<keypair_t> generate_self_signed_cert() {
    using pkey_ptr = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
    using x509_ptr = std::unique_ptr<X509, decltype(&X509_free)>;
    using bio_ptr = std::unique_ptr<BIO, decltype(&BIO_free)>;
    using ctx_ptr = std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)>;

    ctx_ptr ctx {EVP_PKEY_CTX_new_id(EVP_PKEY_RSA, nullptr), EVP_PKEY_CTX_free};
    if (!ctx) return std::nullopt;
    if (EVP_PKEY_keygen_init(ctx.get()) <= 0) return std::nullopt;
    if (EVP_PKEY_CTX_set_rsa_keygen_bits(ctx.get(), 2048) <= 0) return std::nullopt;

    EVP_PKEY *raw_pkey = nullptr;
    if (EVP_PKEY_keygen(ctx.get(), &raw_pkey) <= 0) return std::nullopt;
    pkey_ptr pkey {raw_pkey, EVP_PKEY_free};

    x509_ptr cert {X509_new(), X509_free};
    if (!cert) return std::nullopt;

    X509_set_version(cert.get(), 2);  // X.509v3
    ASN1_INTEGER_set(X509_get_serialNumber(cert.get()), 1);
    X509_gmtime_adj(X509_getm_notBefore(cert.get()), 0);
    X509_gmtime_adj(X509_getm_notAfter(cert.get()), 60L * 60 * 24 * 365 * 20);  // 20 years
    X509_set_pubkey(cert.get(), pkey.get());

    auto *name = X509_get_subject_name(cert.get());
    X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC,
                                reinterpret_cast<const unsigned char *>("NVIDIA GameStream Client"),
                                -1, -1, 0);
    X509_set_issuer_name(cert.get(), name);

    if (X509_sign(cert.get(), pkey.get(), EVP_sha256()) == 0) {
      return std::nullopt;
    }

    auto pem_dump = [](auto write_fn) -> std::string {
      bio_ptr bio {BIO_new(BIO_s_mem()), BIO_free};
      if (!bio) return {};
      if (write_fn(bio.get()) != 1) return {};
      char *data = nullptr;
      auto len = BIO_get_mem_data(bio.get(), &data);
      return std::string(data, static_cast<std::size_t>(len));
    };

    keypair_t out;
    out.cert_pem = pem_dump([&](BIO *b) { return PEM_write_bio_X509(b, cert.get()); });
    out.key_pem = pem_dump([&](BIO *b) {
      return PEM_write_bio_PKCS8PrivateKey(b, pkey.get(), nullptr, nullptr, 0, nullptr, nullptr);
    });

    if (out.cert_pem.empty() || out.key_pem.empty()) return std::nullopt;
    return out;
  }

}  // namespace vtc::crypto
