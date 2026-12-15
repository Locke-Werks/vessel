/**
 * @file src/telepresence/av_sync.h
 * @brief Playout clock that keeps forwarded microphone audio in step with the
 *        forwarded camera.
 *
 * Both streams carry sender capture timestamps from one sender clock
 * (docs/PROTOCOL.md section 3). The sender and host clocks have an unknown
 * offset, but it is the same for both streams, so it cancels:
 *
 *   video latency  dv = host time a picture is presented - its sender timestamp
 *   audio arrival  da = host time a packet arrives       - its sender timestamp
 *
 * An audio packet captured at sender time ts is due out of the speaker at
 * host time ts + base, where base tracks dv. The audio is thereby delayed by
 * (video latency - audio latency), and lands next to the picture captured at
 * the same instant. base never drops below da's recent peak plus a jitter
 * margin, so the playout buffer does not run dry when audio is the slower
 * path. With no video (camera off, stream paused), base is just that jitter
 * floor.
 *
 * base moves only when the target drifts past a hysteresis band, because every
 * move is an audible skip or gap. Pure logic, no clock of its own: every call
 * takes "now" so tests can drive it.
 */
#pragma once

#include <cstdint>
#include <optional>

namespace telepresence {
  class av_sync_t {
  public:
    struct params_t {
      /// Added on top of the audio arrival peak, to absorb jitter.
      std::int64_t jitter_margin_us = 20'000;
      /// base changes only when the target is further than this from it.
      std::int64_t hysteresis_us = 15'000;
      /// Largest delay applied on top of the audio arrival peak. Beyond this
      /// the video path is broken, and holding audio longer helps nobody.
      std::int64_t max_extra_delay_us = 500'000;
      /// No presented picture for this long: drop back to audio-only timing.
      std::int64_t video_timeout_us = 2'000'000;
      /// Smoothing for the video latency, as 1/n per sample.
      int video_smoothing = 16;
      /// Per-sample decay of the audio arrival peak toward the latest sample.
      int audio_peak_decay = 200;
    };

    av_sync_t();
    explicit av_sync_t(params_t p);

    /// A picture with sender timestamp ts was presented at host time now.
    void on_video_presented(std::uint64_t ts_us, std::int64_t now_us);

    /// An audio packet with sender timestamp ts arrived at host time now.
    void on_audio_arrival(std::uint64_t ts_us, std::int64_t now_us);

    /// Host time the audio captured at ts should be heard, or nullopt before
    /// any audio has arrived. Also commits a new base if the target drifted
    /// past the hysteresis band.
    std::optional<std::int64_t> due_at(std::uint64_t ts_us, std::int64_t now_us);

    /// Delay currently applied to audio on top of its own arrival latency.
    /// 0 without video. For logs and the stats line.
    std::int64_t audio_delay_us() const;

    bool video_active(std::int64_t now_us) const;

    /// Committed offset from sender time to host playout time.
    std::optional<std::int64_t> base() const {
      return base_;
    }

    /// Forget everything, as on a new session or a sender clock reset.
    void reset();

  private:
    std::int64_t target(std::int64_t now_us) const;

    params_t p_;
    std::optional<std::int64_t> dv_;
    std::optional<std::int64_t> da_peak_;
    std::int64_t last_video_us_ = 0;
    std::optional<std::int64_t> base_;
  };
}  // namespace telepresence
