// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

/**
 * @file src/vessel_flags.h
 * @brief Vessel capability bits negotiated in x-vessel-general.featureFlags.
 *
 * Kept in a dependency-free header so the wire contract can be unit-tested
 * without pulling in the full streaming stack.
 */
#pragma once

namespace stream {
  // Vessel feature-flag bits exchanged via x-vessel-general.featureFlags in
  // RTSP setup. A capability is active for a session only if both ends
  // advertise it (spec: docs/AUDIO_DEMAND_SPEC.md §2). Default 0 = legacy.
  constexpr int VESSEL_FF_AUDIO_DEMAND        = 0x0001;
  constexpr int VESSEL_FF_AUDIO_BIDIRECTIONAL = 0x0002;
  constexpr int VESSEL_FF_AUDIO_AEAD          = 0x0004;  ///< Phase 2.4 — ChaCha20-Poly1305 on demand-bridge frames
  constexpr int VESSEL_FF_KEY_ROTATION        = 0x0020;  ///< Phase 2.4 — 24h key rotation via control opcode
  // 0x0008 and 0x0010 are reserved for PENCIL_INK and COLOR_PROFILE (BUILD_PLAN.md).
  constexpr int VESSEL_FF_CAMERA_FWD          = 0x0040;  ///< Client camera/mic over TelePresence QUIC (docs/PROTOCOL.md)

  // The host advertises this mask in x-vessel-general.featureFlags. Only bits
  // the host actually honors on the wire belong here: a client that negotiates
  // a capability expects the host to act on it, so advertising an unimplemented
  // bit is a wire bug. AUDIO_AEAD (task 2.4.3) and KEY_ROTATION (task 2.4.4) are
  // defined above but not yet on the wire — the send path still uses the legacy
  // AES-GCM envelope and there is no rotation opcode — so they are deliberately
  // absent. Each is re-added here in the same change that makes it real. The
  // test_vessel_flags tripwire fails the build if this mask ever advertises a
  // bit outside the implemented allowlist maintained alongside it.
  //
  // CAMERA_FWD is not part of this constant because whether the host honors it
  // depends on the build and on the camera_forwarding option; rtsp.cpp ORs in
  // telepresence::host_camera_flags() at runtime.
  constexpr int VESSEL_FF_HOST_SUPPORTED =
    VESSEL_FF_AUDIO_DEMAND;
}  // namespace stream
