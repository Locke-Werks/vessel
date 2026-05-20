// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

// Stage 4 — ENet control channel client.
//
// Opens an ENet peer to the host's control listener at base + 10.
// After the ENet handshake completes, receives encrypted control
// frames, decrypts with AES-128-GCM keyed off `rikey`, identifies
// MIC_DEMAND_* / MIC_AVAIL_* opcodes, prints them to stdout.
//
// Stage 5 layers MIC_AVAIL_* sending on top of this.

#pragma once

#include <cstdint>
#include <string>

#include "state.h"

namespace vtc::control {

  struct config_t {
    std::string host;
    std::uint16_t port = 47989;       // base port; control listener at base + 10
    state::dir_t state;
    /// How many seconds to keep the connection open before exiting.
    /// 0 means "until the host disconnects us or an error occurs".
    int run_seconds = 0;
    /// If non-empty, after a brief idle send a MIC_AVAIL_* reply with
    /// the given state ("ready" / "degraded" / "none"). For Stage 5.
    std::string respond_with;
    /// reason_code byte for MIC_AVAIL_DEGRADED / NONE. 0 for default.
    std::uint8_t respond_reason = 0;
  };

  enum class result_e {
    ok,
    not_paired,
    no_session,
    transport_error,
    protocol_error,
    handshake_timeout,
  };

  /**
   * Connect, decrypt, dispatch. Blocks until run_seconds elapses or
   * the host disconnects. Returns ok on clean exit, transport_error
   * on connection / send / receive failures, handshake_timeout if the
   * ENet connect doesn't complete within 5 seconds.
   */
  result_e listen(const config_t &cfg);

  const char *describe(result_e r);

}  // namespace vtc::control
