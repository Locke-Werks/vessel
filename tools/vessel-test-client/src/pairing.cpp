// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

#include "pairing.h"

#include <cstdio>
#include <iostream>
#include <regex>
#include <string>
#include <string_view>

#include "crypto.h"
#include "http.h"

namespace vtc::pairing {

  namespace {

    /**
     * Pull the inner text of a single XML leaf element by tag name. The
     * Sunshine pair response is a flat <root status_code="200"><paired>1
     * </paired><plaincert>...</plaincert></root>, no namespaces, no
     * nesting beyond root — a regex is honest here. If we ever need to
     * parse anything richer, swap to pugixml or boost.property_tree.
     */
    std::string xml_extract(const std::string &xml, std::string_view tag) {
      std::string pattern = "<";
      pattern.append(tag);
      pattern.append(">([^<]*)</");
      pattern.append(tag);
      pattern.append(">");
      std::regex re(pattern);
      std::smatch m;
      if (std::regex_search(xml, m, re)) {
        return m[1].str();
      }
      return {};
    }

    std::string xml_status_code(const std::string &xml) {
      // <root status_code="200" ...>
      std::regex re(R"X(status_code="(\d+)")X");
      std::smatch m;
      if (std::regex_search(xml, m, re)) {
        return m[1].str();
      }
      return {};
    }

    /**
     * Load or generate the client identity. Persisted on first call so
     * the same identity is reused across re-pairings — matches what
     * Moonlight does (one keypair per device, reused across hosts).
     */
    bool ensure_client_identity(const state::dir_t &dir,
                                 std::string &uniqueid_out,
                                 std::string &cert_pem_out,
                                 std::string &key_pem_out) {
      uniqueid_out = state::read(dir, "uniqueid");
      cert_pem_out = state::read(dir, "client-cert.pem");
      key_pem_out = state::read(dir, "client-key.pem");

      if (!uniqueid_out.empty() && !cert_pem_out.empty() && !key_pem_out.empty()) {
        return true;
      }

      auto kp = crypto::generate_self_signed_cert();
      if (!kp) {
        std::fprintf(stderr, "pairing: failed to generate client cert\n");
        return false;
      }

      uniqueid_out = crypto::hex_encode(crypto::rand_bytes(8));  // 16 hex chars

      if (!state::write(dir, "uniqueid", uniqueid_out)) return false;
      if (!state::write(dir, "client-cert.pem", kp->cert_pem)) return false;
      if (!state::write(dir, "client-key.pem", kp->key_pem)) return false;

      cert_pem_out = std::move(kp->cert_pem);
      key_pem_out = std::move(kp->key_pem);
      return true;
    }

  }  // namespace

  const char *describe(result_e r) {
    switch (r) {
      case result_e::ok: return "ok";
      case result_e::transport_error: return "transport error";
      case result_e::protocol_error: return "protocol error";
      case result_e::user_error: return "user error";
      case result_e::not_implemented_yet: return "not yet implemented";
    }
    return "unknown";
  }

  result_e run(const config_t &cfg) {
    std::string uniqueid, client_cert_pem, client_key_pem;
    if (!ensure_client_identity(cfg.state, uniqueid, client_cert_pem, client_key_pem)) {
      return result_e::transport_error;
    }

    // 16-byte salt fresh on every pairing attempt.
    auto salt_bytes = crypto::rand_bytes(16);
    auto salt_hex = crypto::hex_encode(salt_bytes);
    if (!state::write(cfg.state, "salt", salt_hex)) {
      return result_e::transport_error;
    }

    // Sunshine wants the client cert as the entire PEM (BEGIN/END headers
    // and all) hex-encoded. The host decodes it back via util::from_hex_vec.
    auto client_cert_hex = crypto::hex_encode(client_cert_pem);

    std::string server_cert_pem;

    // Step 1: getservercert
    {
      std::printf("[1/6] sending getservercert to %s:%u…\n"
                  "      (the host holds this request open — go enter the PIN now:\n"
                  "       click the Apollo / Vessel tray icon → \"Insert PIN\" →\n"
                  "       type a 4-digit PIN. You'll be asked for the same PIN here\n"
                  "       in a moment so the AES key derivation matches.)\n",
                  cfg.host.c_str(), cfg.port);
      std::fflush(stdout);

      auto qs = http::query_string({
        {"uniqueid", uniqueid},
        {"uuid", crypto::hex_encode(crypto::rand_bytes(16))},
        {"devicename", "vessel-test-client"},
        {"updateState", "1"},
        {"phrase", "getservercert"},
        {"salt", salt_hex},
        {"clientcert", client_cert_hex},
      });

      char url[512];
      std::snprintf(url, sizeof(url), "http://%s:%u/pair?%s",
                    cfg.host.c_str(), cfg.port, qs.c_str());

      auto resp = http::get(url);
      if (!resp) return result_e::transport_error;
      if (resp->status_code != 200) {
        std::fprintf(stderr, "pairing: getservercert returned HTTP %ld\n", resp->status_code);
        return result_e::protocol_error;
      }

      auto status = xml_status_code(resp->body);
      auto paired = xml_extract(resp->body, "paired");
      if (status != "200" || paired != "1") {
        std::fprintf(stderr, "pairing: getservercert XML status=%s paired=%s\n",
                     status.c_str(), paired.c_str());
        std::fprintf(stderr, "pairing: full body:\n%s\n", resp->body.c_str());
        return result_e::protocol_error;
      }

      auto server_cert_hex = xml_extract(resp->body, "plaincert");
      if (server_cert_hex.empty()) {
        std::fprintf(stderr, "pairing: getservercert response missing <plaincert>\n");
        return result_e::protocol_error;
      }

      auto server_cert_bytes = crypto::hex_decode(server_cert_hex);
      if (server_cert_bytes.empty()) {
        std::fprintf(stderr, "pairing: server cert hex decode failed\n");
        return result_e::protocol_error;
      }
      server_cert_pem.assign(reinterpret_cast<const char *>(server_cert_bytes.data()),
                              server_cert_bytes.size());
      if (!state::write(cfg.state, "server-cert.pem", server_cert_pem)) {
        return result_e::transport_error;
      }

      std::printf("      ok — server cert saved (%zu bytes)\n", server_cert_pem.size());
    }

    // Step 2: PIN entry on the client side (the host already got the PIN
    // via tray dialog or stdin, that's how step 1 unblocked).
    std::string pin;
    {
      std::printf("[2/6] enter the same PIN you typed on the host (4 digits): ");
      std::fflush(stdout);
      std::getline(std::cin, pin);
      while (!pin.empty() && (pin.back() == '\n' || pin.back() == '\r')) pin.pop_back();
      if (pin.size() != 4) {
        std::fprintf(stderr, "pairing: PIN must be exactly 4 characters, got %zu\n", pin.size());
        return result_e::user_error;
      }
    }

    auto aes_key = crypto::aes_key_from_pin(
      std::string_view(reinterpret_cast<const char *>(salt_bytes.data()), salt_bytes.size()),
      pin);
    if (aes_key.size() != 16) {
      std::fprintf(stderr, "pairing: AES key derivation failed\n");
      return result_e::transport_error;
    }
    state::write(cfg.state, "pin-key.bin",
                 std::string_view(reinterpret_cast<const char *>(aes_key.data()), aes_key.size()));

    // Step 3: clientchallenge — encrypt a 16-byte random challenge with
    // the PIN-derived AES key, send hex-encoded.
    auto client_challenge = crypto::rand_bytes(16);
    std::vector<std::uint8_t> serverchallenge;  // 16 bytes — extracted from response
    std::vector<std::uint8_t> server_response_hash;  // 32 bytes — for verification later
    {
      std::printf("[3/6] sending clientchallenge…\n");
      auto encrypted = crypto::aes_128_ecb_encrypt(
        aes_key,
        std::string_view(reinterpret_cast<const char *>(client_challenge.data()),
                          client_challenge.size()));
      if (encrypted.empty()) return result_e::transport_error;

      auto qs = http::query_string({
        {"uniqueid", uniqueid},
        {"clientchallenge", crypto::hex_encode(encrypted)},
      });
      char url[512];
      std::snprintf(url, sizeof(url), "http://%s:%u/pair?%s",
                    cfg.host.c_str(), cfg.port, qs.c_str());
      auto resp = http::get(url);
      if (!resp) return result_e::transport_error;
      if (resp->status_code != 200) {
        std::fprintf(stderr, "pairing: clientchallenge returned HTTP %ld\n", resp->status_code);
        return result_e::protocol_error;
      }

      auto cr_hex = xml_extract(resp->body, "challengeresponse");
      auto paired = xml_extract(resp->body, "paired");
      if (cr_hex.empty() || paired != "1") {
        std::fprintf(stderr, "pairing: clientchallenge response missing challengeresponse / paired=0\n");
        std::fprintf(stderr, "pairing: full body:\n%s\n", resp->body.c_str());
        return result_e::protocol_error;
      }

      auto cr_bytes = crypto::hex_decode(cr_hex);
      auto decrypted = crypto::aes_128_ecb_decrypt(
        aes_key,
        std::string_view(reinterpret_cast<const char *>(cr_bytes.data()), cr_bytes.size()));
      if (decrypted.size() != 48) {  // 32 hash + 16 challenge
        std::fprintf(stderr, "pairing: decrypted challengeresponse wrong size %zu (expected 48)\n",
                     decrypted.size());
        return result_e::protocol_error;
      }
      server_response_hash.assign(decrypted.begin(), decrypted.begin() + 32);
      serverchallenge.assign(decrypted.begin() + 32, decrypted.end());
      std::printf("      ok — server hash + challenge decrypted\n");
    }

    // Step 4: serverchallengeresp — build the mirror hash of
    // (serverchallenge || client_cert_signature || clientsecret),
    // encrypt with the PIN key, send.
    auto client_secret = crypto::rand_bytes(16);
    {
      std::printf("[4/6] sending serverchallengeresp…\n");
      auto client_cert_sig = crypto::cert_signature(client_cert_pem);
      if (client_cert_sig.empty()) {
        std::fprintf(stderr, "pairing: failed to extract client cert signature\n");
        return result_e::transport_error;
      }

      std::string buf;
      buf.reserve(serverchallenge.size() + client_cert_sig.size() + client_secret.size());
      buf.append(reinterpret_cast<const char *>(serverchallenge.data()), serverchallenge.size());
      buf.append(reinterpret_cast<const char *>(client_cert_sig.data()), client_cert_sig.size());
      buf.append(reinterpret_cast<const char *>(client_secret.data()), client_secret.size());

      auto our_hash = crypto::sha256(buf);  // 32 bytes
      auto encrypted = crypto::aes_128_ecb_encrypt(
        aes_key,
        std::string_view(reinterpret_cast<const char *>(our_hash.data()), our_hash.size()));
      if (encrypted.empty()) return result_e::transport_error;

      auto qs = http::query_string({
        {"uniqueid", uniqueid},
        {"serverchallengeresp", crypto::hex_encode(encrypted)},
      });
      char url[512];
      std::snprintf(url, sizeof(url), "http://%s:%u/pair?%s",
                    cfg.host.c_str(), cfg.port, qs.c_str());
      auto resp = http::get(url);
      if (!resp) return result_e::transport_error;
      if (resp->status_code != 200) {
        std::fprintf(stderr, "pairing: serverchallengeresp returned HTTP %ld\n", resp->status_code);
        return result_e::protocol_error;
      }

      auto pairing_secret_hex = xml_extract(resp->body, "pairingsecret");
      auto paired = xml_extract(resp->body, "paired");
      if (pairing_secret_hex.empty() || paired != "1") {
        std::fprintf(stderr, "pairing: serverchallengeresp missing pairingsecret / paired=0\n");
        std::fprintf(stderr, "pairing: full body:\n%s\n", resp->body.c_str());
        return result_e::protocol_error;
      }

      // pairingsecret = serversecret(16) || rsa_sign(serversecret, server_pkey)
      auto ps_bytes = crypto::hex_decode(pairing_secret_hex);
      if (ps_bytes.size() <= 16) {
        std::fprintf(stderr, "pairing: pairingsecret too short (%zu)\n", ps_bytes.size());
        return result_e::protocol_error;
      }
      std::string_view server_secret(reinterpret_cast<const char *>(ps_bytes.data()), 16);
      std::string_view server_secret_sig(reinterpret_cast<const char *>(ps_bytes.data() + 16),
                                          ps_bytes.size() - 16);

      // Verify the server's signature on serversecret with the server cert's pubkey.
      if (!crypto::rsa_verify_sha256(server_cert_pem, server_secret, server_secret_sig)) {
        std::fprintf(stderr, "pairing: server signature on serversecret failed verification\n");
        return result_e::protocol_error;
      }

      // Verify the server's hash matches what we'd compute. Mirror of what
      // host's clientchallenge() did:
      //   hash = SHA256(client_challenge || server_cert_sig || server_secret)
      auto server_cert_sig_bytes = crypto::cert_signature(server_cert_pem);
      std::string check_buf;
      check_buf.reserve(client_challenge.size() + server_cert_sig_bytes.size() + server_secret.size());
      check_buf.append(reinterpret_cast<const char *>(client_challenge.data()),
                        client_challenge.size());
      check_buf.append(reinterpret_cast<const char *>(server_cert_sig_bytes.data()),
                        server_cert_sig_bytes.size());
      check_buf.append(server_secret);
      auto expected_hash = crypto::sha256(check_buf);
      if (expected_hash.size() != server_response_hash.size() ||
          !std::equal(expected_hash.begin(), expected_hash.end(), server_response_hash.begin())) {
        std::fprintf(stderr, "pairing: server hash mismatch — wrong PIN or MITM\n");
        return result_e::protocol_error;
      }

      std::printf("      ok — pairingsecret verified (signature + hash both match)\n");
    }

    // Step 5: clientpairingsecret — send our 16-byte secret + RSA
    // signature of it with the client private key. Server verifies
    // both the signature and the hash chain.
    {
      std::printf("[5/6] sending clientpairingsecret…\n");
      auto client_sec_sig = crypto::rsa_sign_sha256(
        client_key_pem,
        std::string_view(reinterpret_cast<const char *>(client_secret.data()),
                          client_secret.size()));
      if (client_sec_sig.empty()) {
        std::fprintf(stderr, "pairing: failed to sign client secret\n");
        return result_e::transport_error;
      }

      std::string payload;
      payload.reserve(client_secret.size() + client_sec_sig.size());
      payload.append(reinterpret_cast<const char *>(client_secret.data()), client_secret.size());
      payload.append(reinterpret_cast<const char *>(client_sec_sig.data()), client_sec_sig.size());

      auto qs = http::query_string({
        {"uniqueid", uniqueid},
        {"clientpairingsecret", crypto::hex_encode(payload)},
      });
      char url[512];
      std::snprintf(url, sizeof(url), "http://%s:%u/pair?%s",
                    cfg.host.c_str(), cfg.port, qs.c_str());
      auto resp = http::get(url);
      if (!resp) return result_e::transport_error;
      if (resp->status_code != 200) {
        std::fprintf(stderr, "pairing: clientpairingsecret returned HTTP %ld\n", resp->status_code);
        return result_e::protocol_error;
      }
      auto paired = xml_extract(resp->body, "paired");
      if (paired != "1") {
        std::fprintf(stderr, "pairing: server rejected clientpairingsecret (paired=%s)\n",
                     paired.c_str());
        std::fprintf(stderr, "pairing: full body:\n%s\n", resp->body.c_str());
        return result_e::protocol_error;
      }
      std::printf("      ok — host accepted the pairing secret\n");
    }

    // Step 6: pairchallenge — final HTTPS round-trip, pinned to the
    // server cert we received in step 1. Confirms the cert presented
    // by the HTTPS endpoint matches what we trust, then asks the server
    // to confirm we're paired.
    {
      const std::uint16_t https_port = static_cast<std::uint16_t>(cfg.port - 5);
      std::printf("[6/6] sending pairchallenge over HTTPS to %s:%u…\n",
                  cfg.host.c_str(), https_port);
      auto qs = http::query_string({
        {"uniqueid", uniqueid},
        {"phrase", "pairchallenge"},
      });
      char url[512];
      std::snprintf(url, sizeof(url), "https://%s:%u/pair?%s",
                    cfg.host.c_str(), https_port, qs.c_str());
      auto resp = http::get(url, server_cert_pem);
      if (!resp) return result_e::transport_error;
      if (resp->status_code != 200) {
        std::fprintf(stderr, "pairing: pairchallenge returned HTTP %ld\n", resp->status_code);
        return result_e::protocol_error;
      }
      auto paired = xml_extract(resp->body, "paired");
      if (paired != "1") {
        std::fprintf(stderr, "pairing: pairchallenge paired=%s\n", paired.c_str());
        return result_e::protocol_error;
      }
      std::printf("      ok — fully paired\n");
    }

    state::write(cfg.state, "paired", "yes\n");
    return result_e::ok;
  }

}  // namespace vtc::pairing
