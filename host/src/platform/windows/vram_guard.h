/**
 * @file src/platform/windows/vram_guard.h
 * @brief Best-effort protection of the encoder's own video memory against other processes.
 *
 * Windows has no hard VRAM partition on GeForce. What WDDM offers are hints: a per-process
 * reservation, documented as "the amount of physical memory they cannot go without", and
 * per-allocation eviction priority, where a resource at maximum priority "is only evicted if
 * there is no other way of resolving the incoming memory request". Apollo runs as a background
 * process, which is the case where Windows promises the least, so neither is a guarantee; they
 * only change whose memory VidMm demotes first. Neither reaches NVENC's driver-internal buffers
 * or the CUDA staging surface of the 4:4:4 10-bit path.
 */
#pragma once

// standard includes
#include <algorithm>
#include <mutex>

// platform includes
#include <d3d11.h>
#include <dxgi1_4.h>

// local includes
#include "src/config.h"
#include "src/logging.h"
#include "src/utility.h"

namespace vram_guard {

  struct state_t {
    std::mutex mutex;
    IDXGIAdapter3 *adapter = nullptr;
    int sessions = 0;
    UINT64 reserved = 0;
  };

  inline state_t &state() {
    // Never destroyed: detached encoder teardown threads can outlive static destruction at exit.
    static state_t &s = *new state_t;
    return s;
  }

  inline bool enabled() {
    return config::video.nv.vram_protect;
  }

  /**
   * @brief Give a resource maximum eviction priority.
   * @param resource Texture or buffer to protect; null is ignored.
   */
  inline void protect(ID3D11Resource *resource) {
    if (resource && enabled()) {
      resource->SetEvictionPriority(DXGI_RESOURCE_PRIORITY_MAXIMUM);
    }
  }

  inline void log_state_locked(state_t &s, const char *why) {
    if (!s.adapter) {
      return;
    }
    DXGI_QUERY_VIDEO_MEMORY_INFO local {};
    DXGI_QUERY_VIDEO_MEMORY_INFO nonlocal {};
    if (FAILED(s.adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local)) ||
        FAILED(s.adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &nonlocal))) {
      return;
    }
    constexpr UINT64 mib = 1024 * 1024;
    BOOST_LOG(info) << "vramguard: " << why
                    << ": local budget " << local.Budget / mib
                    << " MiB, usage " << local.CurrentUsage / mib
                    << " MiB, reserved " << local.CurrentReservation / mib
                    << " MiB of " << local.AvailableForReservation / mib
                    << " MiB available; non-local usage " << nonlocal.CurrentUsage / mib << " MiB";
  }

  /**
   * @brief Log this process's budget, usage and reservation on the encode adapter.
   *        Skipped if another thread holds the lock: the caller is the encode thread mid-stall.
   * @param why Context for the log line.
   */
  inline void log_state(const char *why) {
    auto &s = state();
    std::unique_lock lk(s.mutex, std::try_to_lock);
    if (lk.owns_lock()) {
      log_state_locked(s, why);
    }
  }

  /**
   * @brief Grow the reservation to what this process holds now, plus 10%.
   *        It never shrinks while a session is alive: local usage falls exactly when Windows pages
   *        this process out, and following it down would hand the memory over. It is released only
   *        when the last session ends. Skipped if the lock is busy; the next refresh catches up.
   * @param why Context for the log line, written only when the reservation changes.
   */
  inline void refresh(const char *why) {
    if (!enabled()) {
      return;
    }
    auto &s = state();
    std::unique_lock lk(s.mutex, std::try_to_lock);
    if (!lk.owns_lock() || !s.adapter || s.sessions == 0) {
      return;
    }
    DXGI_QUERY_VIDEO_MEMORY_INFO local {};
    if (FAILED(s.adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local))) {
      return;
    }
    const UINT64 target = std::min<UINT64>(local.CurrentUsage + local.CurrentUsage / 10, local.AvailableForReservation);
    // Re-reserve only on growth of more than 5%, so steady state stays quiet.
    if (target <= s.reserved + s.reserved / 20) {
      return;
    }
    const auto hr = s.adapter->SetVideoMemoryReservation(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, target);
    if (FAILED(hr)) {
      BOOST_LOG(warning) << "vramguard: SetVideoMemoryReservation failed [0x" << util::hex(hr).to_string_view() << ']';
      return;
    }
    s.reserved = target;
    log_state_locked(s, why);
  }

  /**
   * @brief One per encode session. Declare it as the first member of the owning class so it is
   *        destroyed last: the reservation is released only after the session's memory is freed.
   */
  class session_t {
  public:
    session_t() {
      std::lock_guard lg(state().mutex);
      ++state().sessions;
    }

    ~session_t() {
      auto &s = state();
      std::lock_guard lg(s.mutex);
      if (--s.sessions > 0) {
        return;
      }
      if (s.adapter && s.reserved) {
        s.adapter->SetVideoMemoryReservation(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, 0);
        BOOST_LOG(info) << "vramguard: released the video memory reservation";
      }
      s.reserved = 0;
      if (s.adapter) {
        s.adapter->Release();
        s.adapter = nullptr;
      }
    }

    session_t(const session_t &) = delete;
    session_t &operator=(const session_t &) = delete;

    /**
     * @brief Remember the adapter the encoder runs on. The first session's adapter wins.
     * @param adapter Encode adapter.
     */
    void attach(IDXGIAdapter *adapter) {
      if (!adapter || !enabled()) {
        return;
      }
      auto &s = state();
      std::lock_guard lg(s.mutex);
      if (s.adapter) {
        return;
      }
      IDXGIAdapter3 *adapter3 = nullptr;
      if (SUCCEEDED(adapter->QueryInterface(__uuidof(IDXGIAdapter3), (void **) &adapter3))) {
        s.adapter = adapter3;
        log_state_locked(s, "attached to the encode adapter");
      }
    }
  };

}  // namespace vram_guard
