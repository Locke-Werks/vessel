// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

#include "launch.h"

#include <cstdio>
#include <regex>
#include <string>

#include "crypto.h"
#include "http.h"

namespace vtc::launch {

  namespace {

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
      std::regex re(R"X(status_code="(\d+)")X");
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
      case result_e::server_busy: return "host is already streaming (HTTP 423 Locked)";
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

    // Generate the streaming-session crypto material.
    //
    //   rikey    16-byte AES-128 key used for the RTSP control / video /
    //            audio cipher contexts
    //   rikeyid  4-byte big-endian counter that becomes the IV prepend
    //            for AES-GCM operations on those streams
    //
    // The host receives both, derives the same cipher state on its end,
    // and the rest of the session encrypts/decrypts symmetrically.
    auto rikey_bytes = crypto::rand_bytes(16);
    auto rikeyid_bytes = crypto::rand_bytes(4);
    std::uint32_t rikeyid =
      (static_cast<std::uint32_t>(rikeyid_bytes[0]) << 24) |
      (static_cast<std::uint32_t>(rikeyid_bytes[1]) << 16) |
      (static_cast<std::uint32_t>(rikeyid_bytes[2]) << 8) |
       static_cast<std::uint32_t>(rikeyid_bytes[3]);

    // Persist the keying material before sending — if /launch fails, we
    // still want the keys available for retry.
    auto rikey_hex = crypto::hex_encode(rikey_bytes);
    auto rikeyid_str = std::to_string(rikeyid);
    state::write(cfg.state, "rikey", rikey_hex);
    state::write(cfg.state, "rikeyid", rikeyid_str);

    // Build query string. Required params per host's launch handler:
    //
    //   uniqueid           the same uniqueid we used during pairing
    //   appid              app to launch; 0 means "stream the desktop"
    //   rikey              hex-encoded AES key
    //   rikeyid            decimal string of the IV prepend uint32
    //   localAudioPlayMode 0 = play on host too, 1 = host audio off
    //   mode               WxHxFPS preferred display mode
    //   corever            >= 1 enables encrypted RTSP. We pick 1.
    auto uniqueid = state::read(cfg.state, "uniqueid");

    auto qs = http::query_string({
      {"uniqueid", uniqueid},
      {"appid", std::to_string(cfg.appid)},
      {"rikey", rikey_hex},
      {"rikeyid", rikeyid_str},
      {"localAudioPlayMode", "0"},
      {"mode", "1920x1080x60"},
      // corever=0 → plain RTSP (rtsp://). corever>=1 would use rtspenc://
      // which wraps every RTSP message in Apollo's custom AES-GCM
      // envelope keyed off rikey. The test client implements plain RTSP
      // only — the demand-bridge validation does not depend on the RTSP
      // *transport* being encrypted, only on the control-channel AEAD
      // that lives below RTSP.
      {"corever", "0"},
      {"surroundAudioInfo", "196610"},  // 2-channel stereo (matches Moonlight default)
    });

    const std::uint16_t https_port = static_cast<std::uint16_t>(cfg.port - 5);
    char url[1024];
    std::snprintf(url, sizeof(url), "https://%s:%u/launch?%s",
                  cfg.host.c_str(), https_port, qs.c_str());

    std::printf("→ POST/GET %s\n", url);
    std::printf("  appid=%d  rikeyid=%u  mode=1920x1080x60\n", cfg.appid, rikeyid);

    http::mtls_t auth {client_cert, client_key};
    auto resp = http::get(url, server_cert, &auth);
    if (!resp) return result_e::transport_error;

    if (resp->status_code == 423) {
      std::fprintf(stderr, "launch: host returned 423 Locked — already streaming\n");
      return result_e::server_busy;
    }
    if (resp->status_code != 200) {
      std::fprintf(stderr, "launch: HTTP %ld\n", resp->status_code);
      std::fprintf(stderr, "launch: body:\n%s\n", resp->body.c_str());
      return result_e::protocol_error;
    }

    auto status = xml_status_code(resp->body);
    auto game_session = xml_extract(resp->body, "gamesession");
    auto session_url = xml_extract(resp->body, "sessionUrl0");

    if (status != "200" || game_session != "1" || session_url.empty()) {
      std::fprintf(stderr, "launch: status=%s gamesession=%s sessionUrl0=%s\n",
                   status.c_str(), game_session.c_str(),
                   session_url.empty() ? "(missing)" : session_url.c_str());
      std::fprintf(stderr, "launch: body:\n%s\n", resp->body.c_str());
      return result_e::protocol_error;
    }

    state::write(cfg.state, "session-url", session_url);

    std::printf("\n");
    std::printf("  status_code  : %s\n", status.c_str());
    std::printf("  gamesession  : %s\n", game_session.c_str());
    std::printf("  sessionUrl0  : %s\n", session_url.c_str());
    std::printf("\n");
    std::printf("  Launch OK. Stage 3c (RTSP DESCRIBE/ANNOUNCE) picks up from\n"
                "  the session-url and rikey persisted to %s\n",
                cfg.state.root.string().c_str());

    return result_e::ok;
  }

}  // namespace vtc::launch
