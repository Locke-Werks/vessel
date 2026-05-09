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

  // ─── Stage 2b ──────────────────────────────────────────────────────

  std::vector<std::uint8_t> sha256(std::string_view data) {
    std::vector<std::uint8_t> out(32);
    EVP_Digest(data.data(), data.size(), out.data(), nullptr, EVP_sha256(), nullptr);
    return out;
  }

  std::vector<std::uint8_t> aes_key_from_pin(std::string_view salt_bytes,
                                              std::string_view pin) {
    std::string concat;
    concat.reserve(salt_bytes.size() + pin.size());
    concat.append(salt_bytes);
    concat.append(pin);
    auto hash = sha256(concat);
    hash.resize(16);
    return hash;
  }

  namespace {

    using cipher_ctx_ptr = std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)>;
    using bio_ptr = std::unique_ptr<BIO, decltype(&BIO_free)>;
    using x509_ptr = std::unique_ptr<X509, decltype(&X509_free)>;
    using pkey_ptr = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
    using md_ctx_ptr = std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)>;

    x509_ptr load_cert_pem(std::string_view pem) {
      bio_ptr bio {BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size())), BIO_free};
      if (!bio) return {nullptr, X509_free};
      X509 *raw = PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr);
      return {raw, X509_free};
    }

    pkey_ptr load_key_pem(std::string_view pem) {
      bio_ptr bio {BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size())), BIO_free};
      if (!bio) return {nullptr, EVP_PKEY_free};
      EVP_PKEY *raw = PEM_read_bio_PrivateKey(bio.get(), nullptr, nullptr, nullptr);
      return {raw, EVP_PKEY_free};
    }

  }  // namespace

  std::vector<std::uint8_t> aes_128_ecb_encrypt(const std::vector<std::uint8_t> &key,
                                                  std::string_view plaintext) {
    if (key.size() != 16 || plaintext.size() % 16 != 0) return {};
    cipher_ctx_ptr ctx {EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free};
    if (!ctx) return {};
    if (EVP_EncryptInit_ex(ctx.get(), EVP_aes_128_ecb(), nullptr, key.data(), nullptr) != 1) return {};
    EVP_CIPHER_CTX_set_padding(ctx.get(), 0);

    std::vector<std::uint8_t> out(plaintext.size());
    int outlen = 0, finlen = 0;
    if (EVP_EncryptUpdate(ctx.get(), out.data(), &outlen,
                           reinterpret_cast<const std::uint8_t *>(plaintext.data()),
                           static_cast<int>(plaintext.size())) != 1) return {};
    if (EVP_EncryptFinal_ex(ctx.get(), out.data() + outlen, &finlen) != 1) return {};
    out.resize(outlen + finlen);
    return out;
  }

  std::vector<std::uint8_t> aes_128_ecb_decrypt(const std::vector<std::uint8_t> &key,
                                                  std::string_view ciphertext) {
    if (key.size() != 16 || ciphertext.size() % 16 != 0) return {};
    cipher_ctx_ptr ctx {EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free};
    if (!ctx) return {};
    if (EVP_DecryptInit_ex(ctx.get(), EVP_aes_128_ecb(), nullptr, key.data(), nullptr) != 1) return {};
    EVP_CIPHER_CTX_set_padding(ctx.get(), 0);

    std::vector<std::uint8_t> out(ciphertext.size());
    int outlen = 0, finlen = 0;
    if (EVP_DecryptUpdate(ctx.get(), out.data(), &outlen,
                           reinterpret_cast<const std::uint8_t *>(ciphertext.data()),
                           static_cast<int>(ciphertext.size())) != 1) return {};
    if (EVP_DecryptFinal_ex(ctx.get(), out.data() + outlen, &finlen) != 1) return {};
    out.resize(outlen + finlen);
    return out;
  }

  std::vector<std::uint8_t> cert_signature(std::string_view cert_pem) {
    auto cert = load_cert_pem(cert_pem);
    if (!cert) return {};

    // X509_get0_signature returns const pointers to the signature ASN1_BIT_STRING
    // and the signature algorithm. We only want the raw signatureValue bytes.
    const ASN1_BIT_STRING *sig_str = nullptr;
    const X509_ALGOR *alg = nullptr;
    X509_get0_signature(&sig_str, &alg, cert.get());
    if (!sig_str || !sig_str->data) return {};

    return std::vector<std::uint8_t>(
      sig_str->data, sig_str->data + sig_str->length);
  }

  std::vector<std::uint8_t> rsa_sign_sha256(std::string_view key_pem,
                                              std::string_view data) {
    auto pkey = load_key_pem(key_pem);
    if (!pkey) return {};

    md_ctx_ptr md {EVP_MD_CTX_new(), EVP_MD_CTX_free};
    if (!md) return {};
    if (EVP_DigestSignInit(md.get(), nullptr, EVP_sha256(), nullptr, pkey.get()) != 1) return {};
    if (EVP_DigestSignUpdate(md.get(), data.data(), data.size()) != 1) return {};

    std::size_t siglen = 0;
    if (EVP_DigestSignFinal(md.get(), nullptr, &siglen) != 1) return {};
    std::vector<std::uint8_t> sig(siglen);
    if (EVP_DigestSignFinal(md.get(), sig.data(), &siglen) != 1) return {};
    sig.resize(siglen);
    return sig;
  }

  bool rsa_verify_sha256(std::string_view cert_pem,
                          std::string_view data,
                          std::string_view sig) {
    auto cert = load_cert_pem(cert_pem);
    if (!cert) return false;
    pkey_ptr pkey {X509_get_pubkey(cert.get()), EVP_PKEY_free};
    if (!pkey) return false;

    md_ctx_ptr md {EVP_MD_CTX_new(), EVP_MD_CTX_free};
    if (!md) return false;
    if (EVP_DigestVerifyInit(md.get(), nullptr, EVP_sha256(), nullptr, pkey.get()) != 1) return false;
    if (EVP_DigestVerifyUpdate(md.get(), data.data(), data.size()) != 1) return false;

    return EVP_DigestVerifyFinal(
      md.get(),
      reinterpret_cast<const std::uint8_t *>(sig.data()),
      sig.size()) == 1;
  }

}  // namespace vtc::crypto
