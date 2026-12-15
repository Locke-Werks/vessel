/**
 * @file src/telepresence/mic_out.h
 * @brief Plays the forwarded client microphone into a host audio endpoint.
 *
 * The client's Opus microphone stream is decoded, held back by av_sync_t so it
 * lines up with the forwarded camera, and rendered into a WASAPI output
 * endpoint chosen by name. The default is VB-Audio Virtual Cable's
 * "CABLE Input": host applications then select "CABLE Output" as their
 * microphone. Vessel ships no virtual microphone driver of its own yet (see
 * docs/PROTOCOL.md section 3).
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace telepresence {
  /// True when `friendly_name` matches the configured device: a
  /// case-insensitive substring match, so "CABLE Input" finds
  /// "CABLE Input (VB-Audio Virtual Cable)". An empty pattern matches nothing.
  bool device_name_matches(const std::string &friendly_name, const std::string &pattern);

  class mic_out_t {
  public:
    /// Starts the playout thread. Opening the device happens there; when no
    /// endpoint matches `device_pattern` the thread logs once and discards
    /// audio, so the rest of camera forwarding keeps working.
    explicit mic_out_t(std::string device_pattern);
    ~mic_out_t();
    mic_out_t(const mic_out_t &) = delete;
    mic_out_t &operator=(const mic_out_t &) = delete;

    void on_audio_config(std::uint8_t codec, std::uint32_t sample_rate, std::uint16_t channels);
    void on_audio(const std::uint8_t *data, std::size_t len, std::uint64_t timestamp_us);
    void on_video_presented(std::uint64_t timestamp_us);

    struct impl_t;

  private:
    std::unique_ptr<impl_t> impl;
  };
}  // namespace telepresence
