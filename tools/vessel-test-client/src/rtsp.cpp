// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

#include "rtsp.h"

#include <cstdio>
#include <regex>
#include <string>

#include "tcp.h"

namespace vtc::rtsp {

  namespace {

    constexpr std::uint16_t RTSP_PORT_OFFSET = 21;  // matches host RTSP_SETUP_PORT

    /**
     * Parse the status line of an RTSP response — "RTSP/1.0 200 OK\r\n".
     * Returns the numeric status code, or -1 if the response is malformed.
     */
    long parse_status(const std::string &response) {
      std::regex re(R"X(^RTSP/1\.0[ \t]+(\d+))X");
      std::smatch m;
      if (std::regex_search(response, m, re)) {
        return std::strtol(m[1].str().c_str(), nullptr, 10);
      }
      return -1;
    }

    /**
     * Pull the value of a header by case-insensitive name.
     * Empty string if not present.
     */
    std::string header_value(const std::string &response, std::string_view name) {
      std::string pattern = "(?:^|\r\n)";
      pattern.append(name);
      pattern.append(R"X(:[ \t]*([^\r\n]*)\r\n)X");
      std::regex re(pattern, std::regex::icase);
      std::smatch m;
      if (std::regex_search(response, m, re)) {
        return m[1].str();
      }
      return {};
    }

  }  // namespace

  const char *describe(result_e r) {
    switch (r) {
      case result_e::ok: return "ok";
      case result_e::not_paired: return "no paired creds in state-dir (run `pair` first)";
      case result_e::no_session: return "no session-url in state-dir (run `launch` first)";
      case result_e::transport_error: return "transport error";
      case result_e::protocol_error: return "protocol error";
    }
    return "unknown";
  }

  result_e options(const config_t &cfg) {
    auto session_url = state::read(cfg.state, "session-url");
    if (session_url.empty()) {
      return result_e::no_session;
    }

    const std::uint16_t rtsp_port = static_cast<std::uint16_t>(cfg.port + RTSP_PORT_OFFSET);

    std::printf("→ TCP %s:%u  (RTSP base+%u)\n",
                cfg.host.c_str(), rtsp_port, RTSP_PORT_OFFSET);

    tcp::client_t conn;
    if (!conn.connect(cfg.host, rtsp_port)) {
      std::fprintf(stderr, "rtsp: connect failed: %s\n", conn.last_error().c_str());
      return result_e::transport_error;
    }

    // Build OPTIONS message. CSeq=1 for the first message in the session.
    // The Request-URI is the session_url we got back from /launch — Apollo
    // tolerates `*` here too, but using the real URL matches what
    // Moonlight does and verifies the URL we persisted is well-formed.
    std::string req;
    req.reserve(256);
    req.append("OPTIONS ").append(session_url).append(" RTSP/1.0\r\n");
    req.append("CSeq: 1\r\n");
    req.append("\r\n");

    std::printf("\n--- request ---\n%s", req.c_str());

    if (!conn.send_all(req)) {
      std::fprintf(stderr, "rtsp: send failed: %s\n", conn.last_error().c_str());
      return result_e::transport_error;
    }

    auto resp = conn.recv_until_close_or(8192);
    conn.close();

    if (resp.empty()) {
      std::fprintf(stderr, "rtsp: empty response\n");
      return result_e::transport_error;
    }

    std::printf("--- response ---\n%s\n", resp.c_str());

    long status = parse_status(resp);
    if (status != 200) {
      std::fprintf(stderr, "rtsp: OPTIONS status %ld\n", status);
      return result_e::protocol_error;
    }

    // Apollo's OPTIONS response carries CSeq echo + a Public: header
    // that lists the supported methods. We don't strictly need the
    // method list, but printing it is the load-bearing diagnostic.
    auto cseq = header_value(resp, "CSeq");
    auto public_hdr = header_value(resp, "Public");
    std::printf("\n");
    std::printf("  CSeq         : %s\n", cseq.empty() ? "(missing)" : cseq.c_str());
    std::printf("  Public       : %s\n", public_hdr.empty() ? "(missing)" : public_hdr.c_str());
    std::printf("\n");

    if (cseq != "1") {
      std::fprintf(stderr, "rtsp: server CSeq echo mismatch (expected 1, got %s)\n", cseq.c_str());
      return result_e::protocol_error;
    }

    return result_e::ok;
  }

}  // namespace vtc::rtsp
