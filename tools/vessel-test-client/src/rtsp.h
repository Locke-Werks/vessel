// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

// Stage 3c — RTSP exchange against the host's RTSP listener (base + 21).
//
// This PR wires only the OPTIONS round-trip — proves TCP plumbing,
// message framing, and that the host's RTSP listener accepts our
// connection. Stage 3d adds DESCRIBE / ANNOUNCE / SETUP / PLAY (the
// SDP-heavy work where x-vessel-general.featureFlags=1 lands).
//
// Plain RTSP only. The encrypted variant (rtspenc://) wraps every
// message in Apollo's custom AES-GCM envelope keyed off the rikey;
// the test client uses corever=0 in /launch to opt out (see launch.cpp).
//
// Persists nothing — RTSP state is per-session, dies with the process.

#pragma once

#include <cstdint>
#include <string>

#include "state.h"

namespace vtc::rtsp {

  struct config_t {
    std::string host;
    std::uint16_t port = 47989;       // base port; RTSP is at base + 21
    state::dir_t state;
  };

  enum class result_e {
    ok,
    not_paired,
    no_session,            ///< no `session-url` in state-dir (run `launch` first)
    transport_error,
    protocol_error,
  };

  /**
   * Send an RTSP OPTIONS request, parse the response, print the
   * server's advertised method list. Returns ok on a 200 OK with the
   * Public: header populated.
   */
  result_e options(const config_t &cfg);

  /**
   * Run the full Stage 3d dance: open one TCP connection and send
   * OPTIONS → DESCRIBE → ANNOUNCE on it. The ANNOUNCE message
   * carries x-vessel-general.featureFlags=1 — the actual capability
   * bit landing on the wire.
   *
   * After this returns ok, the host has session_t allocated with our
   * caps negotiated, but no streams have started (no SETUP, no PLAY).
   * Stage 3e adds those.
   */
  result_e announce_session(const config_t &cfg);

  /**
   * Run the full handshake through PLAY: OPTIONS → DESCRIBE →
   * SETUP × 3 → ANNOUNCE → PLAY. After this returns ok, the host's
   * session is started and the control / audio / video UDP listeners
   * are bound. Stage 4 wires the control-channel UDP consumer.
   */
  result_e play_session(const config_t &cfg);

  const char *describe(result_e r);

}  // namespace vtc::rtsp
