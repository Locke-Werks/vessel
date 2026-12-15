/**
 * @file src/telepresence/av_sync.cpp
 * @brief Playout clock for forwarded audio against forwarded video.
 */
#include "av_sync.h"

#include <algorithm>

namespace telepresence {
  av_sync_t::av_sync_t():
      av_sync_t(params_t {}) {}

  av_sync_t::av_sync_t(params_t p):
      p_(p) {}

  void av_sync_t::reset() {
    dv_.reset();
    da_peak_.reset();
    last_video_us_ = 0;
    base_.reset();
  }

  void av_sync_t::on_video_presented(std::uint64_t ts_us, std::int64_t now_us) {
    const auto sample = now_us - static_cast<std::int64_t>(ts_us);
    // After a timeout the old estimate describes a stream that no longer
    // exists, so the first new sample replaces it outright.
    if (!dv_ || !video_active(now_us)) {
      dv_ = sample;
    } else {
      *dv_ += (sample - *dv_) / p_.video_smoothing;
    }
    last_video_us_ = now_us;
  }

  void av_sync_t::on_audio_arrival(std::uint64_t ts_us, std::int64_t now_us) {
    const auto sample = now_us - static_cast<std::int64_t>(ts_us);
    // Peak follower: jumps up at once to a late packet so the buffer covers
    // it, then eases back down so one spike does not cost latency forever.
    if (!da_peak_ || sample >= *da_peak_) {
      da_peak_ = sample;
    } else {
      *da_peak_ -= (*da_peak_ - sample) / p_.audio_peak_decay;
    }
  }

  bool av_sync_t::video_active(std::int64_t now_us) const {
    return dv_ && now_us - last_video_us_ <= p_.video_timeout_us;
  }

  std::int64_t av_sync_t::target(std::int64_t now_us) const {
    const auto floor = *da_peak_ + p_.jitter_margin_us;
    if (!video_active(now_us)) {
      return floor;
    }
    return std::clamp(*dv_, floor, floor + p_.max_extra_delay_us);
  }

  std::optional<std::int64_t> av_sync_t::due_at(std::uint64_t ts_us, std::int64_t now_us) {
    if (!da_peak_) {
      return std::nullopt;
    }
    const auto t = target(now_us);
    const auto floor = *da_peak_ + p_.jitter_margin_us;
    if (!base_) {
      base_ = t;
    } else if (*base_ < floor - p_.jitter_margin_us) {
      // Audio is arriving after its slot: the buffer is already empty, so
      // move at once rather than wait out the hysteresis band.
      base_ = t;
    } else if (*base_ - t > p_.hysteresis_us || t - *base_ > p_.hysteresis_us) {
      base_ = t;
    }
    return static_cast<std::int64_t>(ts_us) + *base_;
  }

  std::int64_t av_sync_t::audio_delay_us() const {
    if (!base_ || !da_peak_) {
      return 0;
    }
    return std::max<std::int64_t>(0, *base_ - (*da_peak_ + p_.jitter_margin_us));
  }
}  // namespace telepresence
