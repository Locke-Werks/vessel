/**
 * @file tests/unit/test_av_sync.cpp
 * @brief Playout clock for forwarded camera audio.
 */
#include "src/telepresence/av_sync.h"

#include "../tests_common.h"

using telepresence::av_sync_t;

namespace {
  constexpr std::int64_t MS = 1000;

  // Simulates a sender whose clock sits `offset` ahead of the host, with fixed
  // per-path latencies. Feeds `seconds` of 50 fps video and 50 pps audio.
  struct sim_t {
    av_sync_t sync;
    std::int64_t offset = 0;
    std::int64_t now = 1'000'000 * MS;

    void run(std::int64_t video_lat, std::int64_t audio_lat, int packets, bool video = true) {
      for (int i = 0; i < packets; ++i) {
        now += 20 * MS;
        const auto ts = static_cast<std::uint64_t>(now + offset);
        if (video) {
          sync.on_video_presented(ts - video_lat, now);
        }
        sync.on_audio_arrival(ts - audio_lat, now);
        last_ts = ts - audio_lat;
        sync.due_at(last_ts, now);
      }
    }

    /// When the latest audio packet will be heard, relative to its capture.
    std::int64_t playout_latency() {
      return *sync.due_at(last_ts, now) - (static_cast<std::int64_t>(last_ts) - offset);
    }

    std::uint64_t last_ts = 0;
  };
}  // namespace

TEST(AvSync, NothingDueBeforeAudio) {
  av_sync_t s;
  EXPECT_FALSE(s.due_at(1000, 0));
  s.on_video_presented(1000, 50 * MS);
  EXPECT_FALSE(s.due_at(1000, 50 * MS));
}

TEST(AvSync, AudioOnlyPlaysAtArrivalPlusJitterMargin) {
  sim_t sim;
  sim.run(0, 30 * MS, 100, false);
  EXPECT_EQ(sim.playout_latency(), 30 * MS + 20 * MS);
  EXPECT_EQ(sim.sync.audio_delay_us(), 0);
}

TEST(AvSync, AudioIsDelayedToMatchSlowerVideo) {
  sim_t sim;
  sim.run(150 * MS, 30 * MS, 200);
  // Heard when the matching picture is shown.
  EXPECT_NEAR(sim.playout_latency(), 150 * MS, 2 * MS);
  EXPECT_NEAR(sim.sync.audio_delay_us(), 100 * MS, 2 * MS);
}

TEST(AvSync, ClockOffsetCancels) {
  sim_t a, b;
  b.offset = 987'654'321 * MS;
  a.run(120 * MS, 40 * MS, 200);
  b.run(120 * MS, 40 * MS, 200);
  EXPECT_EQ(a.playout_latency(), b.playout_latency());
}

TEST(AvSync, NegativeOffsetCancels) {
  sim_t a, b;
  b.offset = -500'000 * MS;
  a.run(120 * MS, 40 * MS, 200);
  b.run(120 * MS, 40 * MS, 200);
  EXPECT_EQ(a.playout_latency(), b.playout_latency());
}

TEST(AvSync, FasterVideoNeverStarvesAudio) {
  sim_t sim;
  sim.run(10 * MS, 60 * MS, 200);
  EXPECT_EQ(sim.playout_latency(), 60 * MS + 20 * MS);
}

TEST(AvSync, SmallDriftDoesNotMoveBase) {
  sim_t sim;
  sim.run(150 * MS, 30 * MS, 200);
  const auto before = *sim.sync.base();
  sim.run(160 * MS, 30 * MS, 400);
  EXPECT_EQ(*sim.sync.base(), before);
}

TEST(AvSync, LargeDriftMovesBase) {
  sim_t sim;
  sim.run(150 * MS, 30 * MS, 200);
  sim.run(220 * MS, 30 * MS, 400);
  EXPECT_NEAR(sim.playout_latency(), 220 * MS, 16 * MS);
}

TEST(AvSync, VideoTimeoutFallsBackToAudioOnly) {
  sim_t sim;
  sim.run(150 * MS, 30 * MS, 200);
  sim.run(0, 30 * MS, 150, false);  // 3 s without pictures
  EXPECT_FALSE(sim.sync.video_active(sim.now));
  EXPECT_EQ(sim.playout_latency(), 50 * MS);
}

TEST(AvSync, VideoReturnReplacesStaleEstimate) {
  sim_t sim;
  sim.run(400 * MS, 30 * MS, 200);
  sim.run(0, 30 * MS, 150, false);
  sim.run(90 * MS, 30 * MS, 1);
  EXPECT_NEAR(sim.playout_latency(), 90 * MS, 1 * MS);
}

TEST(AvSync, ExtraDelayIsCapped) {
  sim_t sim;
  sim.run(3000 * MS, 30 * MS, 400);
  EXPECT_EQ(sim.sync.audio_delay_us(), 500 * MS);
}

TEST(AvSync, LateAudioRaisesBaseAtOnce) {
  sim_t sim;
  sim.run(0, 30 * MS, 100, false);
  // One packet 100 ms late: the next due time must not already be past.
  sim.now += 20 * MS;
  const auto ts = static_cast<std::uint64_t>(sim.now - 130 * MS);
  sim.sync.on_audio_arrival(ts, sim.now);
  EXPECT_GE(*sim.sync.due_at(ts, sim.now), sim.now);
}

TEST(AvSync, AudioPeakDecaysAfterSpike) {
  sim_t sim;
  sim.run(0, 30 * MS, 50, false);
  sim.run(0, 200 * MS, 1, false);
  sim.run(0, 30 * MS, 3000, false);
  EXPECT_LT(sim.playout_latency(), 70 * MS);
}

TEST(AvSync, ResetForgetsState) {
  sim_t sim;
  sim.run(150 * MS, 30 * MS, 100);
  sim.sync.reset();
  EXPECT_FALSE(sim.sync.base());
  EXPECT_FALSE(sim.sync.due_at(1, sim.now));
}

#include "src/telepresence/mic_out.h"

TEST(MicOut, DeviceNameMatchesCaseInsensitiveSubstring) {
  using telepresence::device_name_matches;
  EXPECT_TRUE(device_name_matches("CABLE Input (VB-Audio Virtual Cable)", "CABLE Input"));
  EXPECT_TRUE(device_name_matches("CABLE Input (VB-Audio Virtual Cable)", "cable input"));
  EXPECT_FALSE(device_name_matches("CABLE Output (VB-Audio Virtual Cable)", "CABLE Input"));
  EXPECT_FALSE(device_name_matches("Speakers (Realtek)", ""));
}
