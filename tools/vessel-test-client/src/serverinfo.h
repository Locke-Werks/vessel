// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

// Stage 3a — post-pair HTTPS check.
//
// Calls /serverinfo on the host's HTTPS port (base - 5) using mTLS with
// the cert + key persisted by `pair`. Surfaces the bits we need to
// believe pairing actually persisted server-side: PairStatus, hostname,
// app version, current state.
//
// This is the gate before we attempt /launch + RTSP in Stage 3b — if
// PairStatus == 0 here, the pair flow lied somewhere and we want to
// know now, not while debugging RTSP.

#pragma once

#include <cstdint>
#include <string>

#include "state.h"

namespace vtc::serverinfo {

  struct config_t {
    std::string host;
    std::uint16_t port = 47989;       // base port; HTTPS endpoint is base - 5
    state::dir_t state;
  };

  enum class result_e {
    ok,
    not_paired,            ///< no `paired` marker / missing creds in state-dir
    transport_error,
    protocol_error,
    server_says_not_paired, ///< /serverinfo returned PairStatus=0
  };

  /**
   * Fetch /serverinfo and print a human summary. Returns ok on success
   * (including server_says_not_paired — diagnostic, not a transport
   * failure). Caller maps to exit codes.
   */
  result_e run(const config_t &cfg);

  const char *describe(result_e r);

}  // namespace vtc::serverinfo
