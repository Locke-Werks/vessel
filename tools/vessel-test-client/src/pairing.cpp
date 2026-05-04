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
#include <regex>
#include <string>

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
      case result_e::not_implemented_yet: return "not yet implemented (Stage 2b)";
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

    // Step 1: getservercert
    {
      std::printf("[1/6] sending getservercert to %s:%u…\n"
                  "      (the host holds this request open — go enter the PIN now:\n"
                  "       click the Apollo / Vessel tray icon → \"Insert PIN\" →\n"
                  "       type any 4-digit PIN. The number itself only matters for\n"
                  "       Stage 2b; for Stage 2a we just need step 1 to complete.)\n",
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
      std::string server_cert_pem(reinterpret_cast<const char *>(server_cert_bytes.data()),
                                   server_cert_bytes.size());
      if (!state::write(cfg.state, "server-cert.pem", server_cert_pem)) {
        return result_e::transport_error;
      }

      std::printf("      ok — server cert saved (%zu bytes)\n", server_cert_pem.size());
    }

    // Stage 2b will pick up here: prompt for PIN, derive AES key, run
    // clientchallenge / serverchallengeresp / clientpairingsecret /
    // pairchallenge. For now we stop and tell the caller.
    std::printf("[2/6] PIN entry, [3/6] clientchallenge, [4/6] serverchallengeresp,\n"
                "      [5/6] clientpairingsecret, [6/6] pairchallenge — Stage 2b.\n");
    return result_e::not_implemented_yet;
  }

}  // namespace vtc::pairing
