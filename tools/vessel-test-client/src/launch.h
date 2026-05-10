// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

// Stage 3b — HTTPS /launch.
//
// Asks the host to spin up a streaming session. This is the gate before
// the RTSP exchange in Stage 3c: the host won't accept RTSP connections
// without a launch_session_t having been created here first.
//
// Side effects on the host: the host fires up SudoVDA's virtual display,
// runs encoder probing if it hasn't yet, and reserves a launch_session.
// To tear all that down again, run `vessel-test-client cancel` (Stage 3c).
//
// The returned material is persisted to <state-dir> for the RTSP /
// control-channel stages to pick up:
//
//   rikey            32 hex chars (16 bytes — AES-128 key for RTSP/control)
//   rikeyid          decimal string (4 bytes — IV prepend for AES)
//   session-url      ASCII text — rtsp://host:port returned by host

#pragma once

#include <cstdint>
#include <string>

#include "state.h"

namespace vtc::launch {

  struct config_t {
    std::string host;
    std::uint16_t port = 47989;
    state::dir_t state;
    /// App ID to launch. 0 (default) is "no app, just stream the desktop".
    /// Use `--appid N` to launch a specific app.
    int appid = 0;
  };

  enum class result_e {
    ok,
    not_paired,
    transport_error,
    protocol_error,
    server_busy,        ///< 423 Locked — host is already streaming to someone
  };

  result_e run(const config_t &cfg);
  const char *describe(result_e r);

}  // namespace vtc::launch
