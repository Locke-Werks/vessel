// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

// Larynx — host-side WASAPI demand monitor.
//
// Watches the default audio capture endpoint via IAudioSessionManager2 +
// IAudioSessionEvents. Fires a callback whenever the aggregate demand state
// transitions (no processes capturing -> at least one process capturing, or
// the reverse).
//
// The state machine and contract are documented in
// docs/AUDIO_DEMAND_SPEC.md (sections 4 and 6). This file implements the
// host-side detection layer only; encoding wire frames and pushing them to
// the control channel is a separate component (Phase 2.3.2 +).

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace audio {

  enum class demand_state_e {
    idle,           ///< No host processes hold default-capture sessions
    anticipating,   ///< Demand detected; waiting for client confirmation
    active,         ///< Client confirmed; mic flow live
  };

  /**
   * Per-session record. The monitor maintains the current set; the
   * callback receives a snapshot for diagnostics and filter decisions.
   */
  struct demand_session_t {
    std::uint32_t pid;       ///< Owning process ID. 0 = system session.
    std::string process_name; ///< Basename of the process image, lowercase.
                              ///< Empty string if the lookup failed (denied
                              ///< process access, etc.).
    bool is_active;           ///< Demand-debounced active. True only after the
                              ///< session has held WASAPI Active for the
                              ///< debounce window (spec §4: 50 ms).
  };

  /**
   * Reason codes for `demand_state_e::anticipating` callbacks. Mirrors the
   * MIC_DEMAND_START.reason_code wire field defined in
   * docs/AUDIO_DEMAND_SPEC.md §3.1. For `idle` callbacks, reason is 0
   * (STOP frames carry no reason on the wire).
   */
  constexpr std::uint8_t DEMAND_REASON_COLD_START = 0x01;
  constexpr std::uint8_t DEMAND_REASON_ADDITIVE   = 0x02;
  constexpr std::uint8_t DEMAND_REASON_RECOVERY   = 0x03;  // Reserved; not yet emitted.

  /**
   * Demand-state-change callback. Fires from the COM apartment thread the
   * monitor runs on, NOT the thread that called start(). Implementations
   * must be thread-safe with respect to themselves and any state they
   * touch from other threads.
   *
   * @param new_state         The state the monitor is reporting now.
   * @param reason_code       Spec §3.1 reason code:
   *                            - `0x01` cold-start (first debounced-active session)
   *                            - `0x02` additive (additional process while already active)
   *                            - `0x00` for `idle` callbacks (STOP)
   * @param current_sessions  Snapshot of currently tracked sessions on the
   *                          default capture endpoint at the time the
   *                          callback fires.
   */
  using demand_callback_t = std::function<void(
    demand_state_e new_state,
    std::uint8_t reason_code,
    const std::vector<demand_session_t> &current_sessions
  )>;

  /**
   * Larynx startup configuration. See docs/AUDIO_DEMAND_SPEC.md §8.1.
   * Defaults reproduce "no filter, every process counts" behavior.
   */
  struct demand_monitor_config_t {
    enum class filter_mode_e {
      none,        ///< No filter; any capturing process triggers demand.
      whitelist,   ///< Only processes in `filter` trigger demand.
      blacklist,   ///< Processes in `filter` are excluded from demand.
    };

    filter_mode_e filter_mode {filter_mode_e::none};
    /// Lowercase basenames (e.g. "teams.exe"). Compared case-insensitive.
    std::vector<std::string> filter;
  };

  /**
   * Larynx — the host-side demand monitor.
   *
   * Lifecycle:
   *   1. Construct.
   *   2. Call start(callback). Returns true on success. The monitor begins
   *      watching the default capture endpoint on a dedicated COM apartment
   *      thread. The callback fires for every state transition.
   *   3. Call stop() (or destruct) to tear down.
   *
   * Thread safety:
   *   - start() and stop() are not thread-safe with each other or themselves.
   *     Caller must serialize lifecycle.
   *   - The callback fires from a single thread (the monitor's COM apartment
   *     thread); callbacks are serialized with respect to each other.
   *
   * Failure modes:
   *   - start() returns false if COM init fails, the default capture endpoint
   *     is not accessible, or the IAudioSessionManager2 activation fails. In
   *     those cases the host should log and treat the demand bridge as
   *     unavailable for this session — the legacy host-local mic path stays
   *     in effect.
   *   - Runtime errors during monitoring (a session goes away mid-callback,
   *     COM call returns a transient failure) are logged via BOOST_LOG and
   *     do not propagate through the callback. The monitor continues running.
   */
  class demand_monitor_t {
  public:
    demand_monitor_t();
    ~demand_monitor_t();

    demand_monitor_t(const demand_monitor_t &) = delete;
    demand_monitor_t &operator=(const demand_monitor_t &) = delete;

    [[nodiscard]] bool start(demand_callback_t callback,
                              demand_monitor_config_t config = {});
    void stop();

    // pImpl. The struct itself is declared public so the COM listener
    // classes in demand_monitor.cpp can reference it in their signatures;
    // the struct's body stays opaque to consumers of this header (only
    // the .cpp sees it defined).
    struct impl;

  private:
    std::unique_ptr<impl> _impl;
  };

}  // namespace audio
