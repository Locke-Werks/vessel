// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

/**
 * @file src/stream.h
 * @brief Declarations for the streaming protocols.
 */
#pragma once

// standard includes
#include <utility>

// lib includes
#include <boost/asio.hpp>

// local includes
#include "audio.h"
#include "audio/demand_monitor.h"
#include "crypto.h"
#include "video.h"

namespace stream {
  constexpr auto VIDEO_STREAM_PORT = 9;
  constexpr auto CONTROL_PORT = 10;
  constexpr auto AUDIO_STREAM_PORT = 11;

  // Vessel feature-flag bits exchanged via x-vessel-general.featureFlags in
  // RTSP setup. A capability is active for a session only if both ends
  // advertise it (spec: docs/AUDIO_DEMAND_SPEC.md §2). Default 0 = legacy.
  constexpr int VESSEL_FF_AUDIO_DEMAND       = 0x0001;
  constexpr int VESSEL_FF_AUDIO_BIDIRECTIONAL = 0x0002;
  constexpr int VESSEL_FF_AUDIO_AEAD         = 0x0004;  ///< Phase 2.4 — ChaCha20-Poly1305 on demand-bridge frames
  constexpr int VESSEL_FF_KEY_ROTATION       = 0x0020;  ///< Phase 2.4 — 24h key rotation via control opcode
  constexpr int VESSEL_FF_HOST_SUPPORTED =
    VESSEL_FF_AUDIO_DEMAND |
    VESSEL_FF_AUDIO_AEAD |
    VESSEL_FF_KEY_ROTATION;

  /**
   * Vessel: notify the broadcast layer that the host's demand state has
   * changed (Larynx fired a callback). Stores the new state in a small
   * cache; the next iteration of controlBroadcastThread emits the
   * appropriate MIC_DEMAND_* wire frames to every connected session.
   * Safe to call from any thread.
   *
   * Spec: docs/AUDIO_DEMAND_SPEC.md sections 3.1 and 4.
   */
  void broadcast_demand_state_change(::audio::demand_state_e state,
                                     std::uint8_t reason_code,
                                     std::uint8_t proc_count);

  struct session_t;

  struct config_t {
    audio::config_t audio;
    video::config_t monitor;

    int packetsize;
    int minRequiredFecPackets;
    int mlFeatureFlags;
    int vesselFeatureFlags;  ///< Vessel-specific capability bits (VESSEL_FF_*) negotiated at SETUP.
    int controlProtocolType;
    int audioQosType;
    int videoQosType;

    uint32_t encryptionFlagsEnabled;

    std::optional<int> gcmap;
  };

  namespace session {
    enum class state_e : int {
      STOPPED,  ///< The session is stopped
      STOPPING,  ///< The session is stopping
      STARTING,  ///< The session is starting
      RUNNING,  ///< The session is running
    };

    std::shared_ptr<session_t> alloc(config_t &config, rtsp_stream::launch_session_t &launch_session);
    std::string uuid(const session_t& session);
    bool uuid_match(const session_t& session, const std::string_view& uuid);
    bool update_device_info(session_t& session, const std::string& name, const crypto::PERM& newPerm);
    int start(session_t &session, const std::string &addr_string);
    void stop(session_t &session);
    void graceful_stop(session_t& session);
    void join(session_t &session);
    state_e state(session_t &session);
    inline bool send(session_t& session, const std::string_view &payload);
  }  // namespace session
}  // namespace stream
