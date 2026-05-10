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
    /**
     * Read one complete RTSP message off the connection. Reads headers
     * up to \r\n\r\n, parses Content-Length if present, reads the body.
     * Returns the full message on success, empty string on failure
     * (with conn.last_error() populated).
     */
    std::string recv_message(tcp::client_t &conn) {
      auto headers = conn.recv_until("\r\n\r\n", 16384);
      if (headers.empty()) return {};

      // Find Content-Length in the headers we just read.
      std::regex re(R"X((?:^|\r\n)Content-Length:[ \t]*(\d+)\r\n)X", std::regex::icase);
      std::smatch m;
      std::size_t body_len = 0;
      if (std::regex_search(headers, m, re)) {
        body_len = static_cast<std::size_t>(std::strtoul(m[1].str().c_str(), nullptr, 10));
      }

      if (body_len == 0) return headers;

      auto body = conn.recv_exact(body_len);
      if (body.size() != body_len) return {};
      return headers + body;
    }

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

  namespace {

    /**
     * Build the ANNOUNCE SDP body. Mirrors what Moonlight sends. The
     * load-bearing line for our purposes is x-vessel-general.featureFlags
     * — that's the cap bit the host's emit_demand_change_to_sessions
     * gates on (PR #23).
     *
     * Most other fields are stream config the host parses into
     * stream::config_t. Values are picked to be valid but minimal:
     * 1080p60, H.264, stereo audio, no encryption.
     */
    std::string build_announce_sdp(const std::string &session_url) {
      std::string sdp;
      sdp.reserve(2048);

      // SDP shell (v/o/s/t are required, c/m are conventional).
      sdp.append("v=0\r\n");
      sdp.append("o=android 0 14 IN IPv4 0.0.0.0\r\n");
      sdp.append("s=NVIDIA Streaming Client\r\n");
      sdp.append("t=0 0\r\n");

      // Vessel: this is the wire-level advertisement of CAP_AUDIO_DEMAND.
      // Host parses via util::from_view(args.at("x-vessel-general.featureFlags")).
      sdp.append("a=x-vessel-general.featureFlags:1\r\n");

      // Standard NVIDIA / Moonlight fields. Values here keep the host
      // happy without being sensible streaming params — we never PLAY,
      // so encoder settings don't actually run.
      sdp.append("a=x-nv-general.serverAddress:");
      // Strip "rtsp://" prefix and trailing :port for serverAddress.
      // Apollo doesn't strictly validate this but Moonlight populates it.
      sdp.append("0.0.0.0\r\n");
      sdp.append("a=x-nv-general.featureFlags:135\r\n");
      sdp.append("a=x-ml-general.featureFlags:0\r\n");
      sdp.append("a=x-nv-general.useReliableUdp:13\r\n");
      sdp.append("a=x-nv-video[0].clientViewportWd:1920\r\n");
      sdp.append("a=x-nv-video[0].clientViewportHt:1080\r\n");
      sdp.append("a=x-nv-video[0].maxFPS:60\r\n");
      sdp.append("a=x-nv-video[0].packetSize:1024\r\n");
      sdp.append("a=x-nv-video[0].rateControlMode:4\r\n");
      sdp.append("a=x-nv-video[0].timeoutLengthMs:7000\r\n");
      sdp.append("a=x-nv-video[0].framesWithInvalidRefThreshold:0\r\n");
      sdp.append("a=x-nv-video[0].initialBitrateKbps:20000\r\n");
      sdp.append("a=x-nv-video[0].initialPeakBitrateKbps:20000\r\n");
      sdp.append("a=x-ml-video.configuredBitrateKbps:20000\r\n");
      sdp.append("a=x-nv-vqos[0].bw.minimumBitrateKbps:20000\r\n");
      sdp.append("a=x-nv-vqos[0].bw.maximumBitrateKbps:20000\r\n");
      sdp.append("a=x-nv-vqos[0].fec.enable:1\r\n");
      sdp.append("a=x-nv-vqos[0].fec.minRequiredFecPackets:0\r\n");
      sdp.append("a=x-nv-vqos[0].videoQualityScoreUpdateTime:5000\r\n");
      sdp.append("a=x-nv-vqos[0].qosTrafficType:5\r\n");
      sdp.append("a=x-nv-vqos[0].bitStreamFormat:0\r\n");
      sdp.append("a=x-nv-video[0].videoEncoderSlicesPerFrame:1\r\n");
      sdp.append("a=x-nv-video[0].maxNumReferenceFrames:1\r\n");
      sdp.append("a=x-nv-video[0].clientRefreshRateX100:6000\r\n");
      sdp.append("a=x-nv-video[0].encoderCscMode:0\r\n");
      sdp.append("a=x-nv-video[0].dynamicRangeMode:0\r\n");
      sdp.append("a=x-ss-video[0].chromaSamplingType:0\r\n");
      sdp.append("a=x-ss-video[0].intraRefresh:0\r\n");
      sdp.append("a=x-nv-aqos.packetDuration:5\r\n");
      sdp.append("a=x-nv-aqos.qosTrafficType:4\r\n");
      sdp.append("a=x-nv-aqos.enableAudioStats:1\r\n");
      sdp.append("a=x-nv-audio.surround.numChannels:2\r\n");
      sdp.append("a=x-nv-audio.surround.channelMask:3\r\n");
      sdp.append("a=x-nv-audio.surround.AudioQuality:0\r\n");
      sdp.append("a=x-ss-general.encryptionEnabled:0\r\n");

      sdp.append("t=0 0\r\n");
      sdp.append("m=video 47998  \r\n");

      (void) session_url;  // currently unused; reserved for SETUP wiring
      return sdp;
    }

    /**
     * Send an RTSP request and read the response on `conn`. Used for
     * each leg of the multi-message dance.
     */
    result_e exchange(tcp::client_t &conn, const std::string &req,
                       int expected_cseq, std::string *out_response) {
      std::printf("\n--- request ---\n%s", req.c_str());
      if (!conn.send_all(req)) {
        std::fprintf(stderr, "rtsp: send failed: %s\n", conn.last_error().c_str());
        return result_e::transport_error;
      }
      auto resp = recv_message(conn);
      if (resp.empty()) {
        std::fprintf(stderr, "rtsp: recv failed: %s\n", conn.last_error().c_str());
        return result_e::transport_error;
      }
      std::printf("--- response ---\n%s\n", resp.c_str());

      long status = parse_status(resp);
      if (status != 200) {
        std::fprintf(stderr, "rtsp: status %ld\n", status);
        return result_e::protocol_error;
      }
      auto cseq = header_value(resp, "CSeq");
      if (cseq != std::to_string(expected_cseq)) {
        std::fprintf(stderr, "rtsp: CSeq mismatch (expected %d, got %s)\n",
                     expected_cseq, cseq.c_str());
        return result_e::protocol_error;
      }
      if (out_response) *out_response = std::move(resp);
      return result_e::ok;
    }

  }  // namespace

  result_e announce_session(const config_t &cfg) {
    auto session_url = state::read(cfg.state, "session-url");
    if (session_url.empty()) return result_e::no_session;

    const std::uint16_t rtsp_port = static_cast<std::uint16_t>(cfg.port + RTSP_PORT_OFFSET);
    std::printf("→ TCP %s:%u  (RTSP base+%u, persistent for OPTIONS+DESCRIBE+ANNOUNCE)\n",
                cfg.host.c_str(), rtsp_port, RTSP_PORT_OFFSET);

    tcp::client_t conn;
    if (!conn.connect(cfg.host, rtsp_port)) {
      std::fprintf(stderr, "rtsp: connect failed: %s\n", conn.last_error().c_str());
      return result_e::transport_error;
    }

    // OPTIONS — CSeq=1
    {
      std::string req = "OPTIONS " + session_url + " RTSP/1.0\r\n"
                        "CSeq: 1\r\n"
                        "\r\n";
      if (auto r = exchange(conn, req, 1, nullptr); r != result_e::ok) return r;
    }

    // DESCRIBE — CSeq=2
    std::string describe_resp;
    {
      std::string req = "DESCRIBE " + session_url + " RTSP/1.0\r\n"
                        "CSeq: 2\r\n"
                        "Accept: application/sdp\r\n"
                        "If-Modified-Since: Thu, 01 Jan 1970 00:00:00 GMT\r\n"
                        "\r\n";
      if (auto r = exchange(conn, req, 2, &describe_resp); r != result_e::ok) return r;
    }

    // Scan the server's SDP for the Vessel cap bit it advertised. If
    // the host shipped PR #23, we'll see "x-vessel-general.featureFlags:1"
    // in the DESCRIBE body. Diagnostic only — we proceed regardless.
    if (describe_resp.find("x-vessel-general.featureFlags:1") != std::string::npos) {
      std::printf("  [host advertises x-vessel-general.featureFlags:1 ✓]\n");
    } else {
      std::printf("  [host did NOT advertise x-vessel-general.featureFlags — pre-#23 build?]\n");
    }

    // ANNOUNCE — CSeq=3, body carries our SDP including the cap bit.
    {
      auto body = build_announce_sdp(session_url);
      std::string req = "ANNOUNCE " + session_url + " RTSP/1.0\r\n"
                        "CSeq: 3\r\n"
                        "Content-Type: application/sdp\r\n"
                        "Content-Length: " + std::to_string(body.size()) + "\r\n"
                        "\r\n" + body;
      if (auto r = exchange(conn, req, 3, nullptr); r != result_e::ok) return r;
    }

    std::printf("\n  ANNOUNCE accepted — host has session_t allocated with our\n"
                "  x-vessel-general.featureFlags=1. SETUP+PLAY land in Stage 3e.\n");

    conn.close();
    return result_e::ok;
  }

  result_e play_session(const config_t &cfg) {
    auto session_url = state::read(cfg.state, "session-url");
    if (session_url.empty()) return result_e::no_session;

    const std::uint16_t rtsp_port = static_cast<std::uint16_t>(cfg.port + RTSP_PORT_OFFSET);
    std::printf("→ TCP %s:%u  (RTSP base+%u, full handshake through PLAY)\n",
                cfg.host.c_str(), rtsp_port, RTSP_PORT_OFFSET);

    tcp::client_t conn;
    if (!conn.connect(cfg.host, rtsp_port)) {
      std::fprintf(stderr, "rtsp: connect failed: %s\n", conn.last_error().c_str());
      return result_e::transport_error;
    }

    int cseq = 1;
    auto next_cseq = [&]() { return cseq++; };

    {
      int n = next_cseq();
      std::string req = "OPTIONS " + session_url + " RTSP/1.0\r\n"
                        "CSeq: " + std::to_string(n) + "\r\n\r\n";
      if (auto r = exchange(conn, req, n, nullptr); r != result_e::ok) return r;
    }

    {
      int n = next_cseq();
      std::string req = "DESCRIBE " + session_url + " RTSP/1.0\r\n"
                        "CSeq: " + std::to_string(n) + "\r\n"
                        "Accept: application/sdp\r\n\r\n";
      if (auto r = exchange(conn, req, n, nullptr); r != result_e::ok) return r;
    }

    // SETUP × 3 — audio, video, control. UDP ports are deterministic
    // offsets from the base port (VIDEO=base+9, CONTROL=base+10,
    // AUDIO=base+11), so the client-port hint Apollo doesn't really
    // care about; the field still has to be present for SETUP to parse.
    auto setup = [&](const char *streamid) {
      int n = next_cseq();
      std::string req = "SETUP streamid=" + std::string(streamid) +
                        " RTSP/1.0\r\n"
                        "CSeq: " + std::to_string(n) + "\r\n"
                        "Transport:  unicast;X-GS-ClientPort=50000-50001\r\n"
                        "If-Modified-Since: Thu, 01 Jan 1970 00:00:00 GMT\r\n"
                        "\r\n";
      return exchange(conn, req, n, nullptr);
    };
    if (auto r = setup("audio"); r != result_e::ok) return r;
    if (auto r = setup("video"); r != result_e::ok) return r;
    if (auto r = setup("control"); r != result_e::ok) return r;

    // ANNOUNCE — full SDP body with x-vessel-general.featureFlags=1.
    {
      int n = next_cseq();
      auto body = build_announce_sdp(session_url);
      std::string req = "ANNOUNCE streamid=video RTSP/1.0\r\n"
                        "CSeq: " + std::to_string(n) + "\r\n"
                        "Session:  DEADBEEFCAFE;timeout = 90\r\n"
                        "Content-type: application/sdp\r\n"
                        "Content-length: " + std::to_string(body.size()) + "\r\n"
                        "\r\n" + body;
      if (auto r = exchange(conn, req, n, nullptr); r != result_e::ok) return r;
    }

    // PLAY — kicks off the host's stream startup.
    {
      int n = next_cseq();
      std::string req = "PLAY " + session_url + "/0 RTSP/1.0\r\n"
                        "CSeq: " + std::to_string(n) + "\r\n"
                        "Session:  DEADBEEFCAFE;timeout = 90\r\n"
                        "\r\n";
      if (auto r = exchange(conn, req, n, nullptr); r != result_e::ok) return r;
    }

    std::printf("\n  PLAY accepted — host streaming session is live.\n"
                "  Control / audio / video UDP listeners are bound.\n"
                "  Stage 4 wires the control-channel UDP consumer to read\n"
                "  MIC_DEMAND_* frames (currently they fire into the void).\n");

    conn.close();
    return result_e::ok;
  }

}  // namespace vtc::rtsp
