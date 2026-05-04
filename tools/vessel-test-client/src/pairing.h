// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

// Sunshine / Apollo pairing handshake, client-side.
//
// The protocol is a 6-step dance over /pair (HTTP) and /pair (HTTPS):
//
//   1. getservercert         this PR (Stage 2a)
//   2. PIN entry on host     interactive — user runs `sunshine.exe pin XXXX`
//                            on the host while we wait
//   3. clientchallenge       Stage 2b
//   4. serverchallengeresp   Stage 2b
//   5. clientpairingsecret   Stage 2b
//   6. pairchallenge (HTTPS) Stage 2b
//
// State persists to the state-dir between runs so subsequent
// invocations of `listen` / `respond` can skip pairing.

#pragma once

#include <cstdint>
#include <string>

#include "state.h"

namespace vtc::pairing {

  struct config_t {
    std::string host;
    std::uint16_t port = 47984;  // Apollo default; Vessel default 48984
    state::dir_t state;
  };

  enum class result_e {
    ok,
    transport_error,
    protocol_error,
    user_error,
    not_implemented_yet,
  };

  /**
   * Run the pairing handshake from start to finish. Stage 2a returns
   * `not_implemented_yet` after step 1 because steps 3-6 still need
   * the PIN crypto to land. The state-dir is fully populated through
   * step 1 either way (uniqueid, client cert + key, salt, server cert).
   */
  result_e run(const config_t &cfg);

  /// String for human-readable output / log lines.
  const char *describe(result_e r);

}  // namespace vtc::pairing
