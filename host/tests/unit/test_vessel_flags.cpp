/**
 * @file tests/unit/test_vessel_flags.cpp
 * @brief Tripwire: the host must advertise only capabilities it honors.
 */

#include "src/vessel_flags.h"

#include "../tests_common.h"

// The host advertises stream::VESSEL_FF_HOST_SUPPORTED to every client in the
// x-vessel-general.featureFlags SDP attribute. A client that sees a bit assumes
// the host acts on it, so the advertised mask must never contain a capability
// the host does not implement on the wire.
//
// `kImplemented` is the allowlist of capabilities that are actually live. When a
// task lands a capability (AUDIO_AEAD in 2.4.3, KEY_ROTATION in 2.4.4,
// BIDIRECTIONAL in 2.2.x, ...) it adds the bit here AND to VESSEL_FF_HOST_SUPPORTED
// in the same change. If the two drift, this test fails — which is the point.
TEST(VesselFlags, HostAdvertisesOnlyImplementedCapabilities) {
  constexpr int kImplemented =
      stream::VESSEL_FF_AUDIO_DEMAND;

  EXPECT_EQ(stream::VESSEL_FF_HOST_SUPPORTED & ~kImplemented, 0)
      << "VESSEL_FF_HOST_SUPPORTED advertises a capability bit that is not in "
         "the implemented allowlist. Either implement it and add its bit to "
         "kImplemented, or remove it from the advertised mask.";
}

// AUDIO_AEAD and KEY_ROTATION are defined but not yet honored; guard against a
// regression that quietly re-adds them to the advertised mask before their
// wire integration lands.
TEST(VesselFlags, UnimplementedCapabilitiesAreNotAdvertised) {
  EXPECT_EQ(stream::VESSEL_FF_HOST_SUPPORTED & stream::VESSEL_FF_AUDIO_AEAD, 0)
      << "AUDIO_AEAD is advertised but the ChaCha20-Poly1305 flip (task 2.4.3) "
         "is not on the wire yet.";
  EXPECT_EQ(stream::VESSEL_FF_HOST_SUPPORTED & stream::VESSEL_FF_KEY_ROTATION, 0)
      << "KEY_ROTATION is advertised but rotation (task 2.4.4) is not "
         "implemented yet.";
}
