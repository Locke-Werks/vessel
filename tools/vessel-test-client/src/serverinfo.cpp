// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

#include "serverinfo.h"

#include <cstdio>
#include <regex>
#include <string>

#include "http.h"

namespace vtc::serverinfo {

  namespace {

    /**
     * Pull the inner text of a single XML leaf element by tag name.
     * Same flat-XML approach used by the pairing parser — Apollo's
     * /serverinfo response has no nesting beyond root and no namespaces.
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

  }  // namespace

  const char *describe(result_e r) {
    switch (r) {
      case result_e::ok: return "ok";
      case result_e::not_paired: return "no paired creds in state-dir (run `pair` first)";
      case result_e::transport_error: return "transport error";
      case result_e::protocol_error: return "protocol error";
      case result_e::server_says_not_paired: return "host returned PairStatus=0 (pairing did not persist server-side)";
    }
    return "unknown";
  }

  result_e run(const config_t &cfg) {
    auto paired_marker = state::read(cfg.state, "paired");
    auto client_cert = state::read(cfg.state, "client-cert.pem");
    auto client_key = state::read(cfg.state, "client-key.pem");
    auto server_cert = state::read(cfg.state, "server-cert.pem");

    if (paired_marker.find("yes") == std::string::npos ||
        client_cert.empty() || client_key.empty() || server_cert.empty()) {
      return result_e::not_paired;
    }

    const std::uint16_t https_port = static_cast<std::uint16_t>(cfg.port - 5);
    char url[256];
    std::snprintf(url, sizeof(url), "https://%s:%u/serverinfo", cfg.host.c_str(), https_port);

    std::printf("→ GET %s\n", url);

    http::mtls_t auth {client_cert, client_key};
    auto resp = http::get(url, server_cert, &auth);
    if (!resp) return result_e::transport_error;
    if (resp->status_code != 200) {
      std::fprintf(stderr, "serverinfo: HTTP %ld\n", resp->status_code);
      return result_e::protocol_error;
    }

    auto pair_status = xml_extract(resp->body, "PairStatus");
    auto hostname = xml_extract(resp->body, "hostname");
    auto appversion = xml_extract(resp->body, "appversion");
    auto state_str = xml_extract(resp->body, "state");
    auto current_game = xml_extract(resp->body, "currentgame");
    auto perm = xml_extract(resp->body, "Permission");

    std::printf("\n");
    std::printf("  hostname     : %s\n", hostname.empty() ? "(missing)" : hostname.c_str());
    std::printf("  appversion   : %s\n", appversion.empty() ? "(missing)" : appversion.c_str());
    std::printf("  state        : %s\n", state_str.empty() ? "(missing)" : state_str.c_str());
    std::printf("  currentgame  : %s\n", current_game.empty() ? "0" : current_game.c_str());
    std::printf("  PairStatus   : %s\n", pair_status.empty() ? "(missing)" : pair_status.c_str());
    std::printf("  Permission   : %s\n", perm.empty() ? "(missing)" : perm.c_str());
    std::printf("\n");

    if (pair_status != "1") {
      return result_e::server_says_not_paired;
    }

    return result_e::ok;
  }

}  // namespace vtc::serverinfo
