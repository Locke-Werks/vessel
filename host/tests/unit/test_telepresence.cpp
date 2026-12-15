/**
 * @file tests/unit/test_telepresence.cpp
 * @brief Camera forwarding gating and pin derivation.
 */

#include "src/crypto.h"
#include "src/telepresence/receiver.h"
#include "src/vessel_flags.h"

#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/x509.h>

#include "../tests_common.h"

namespace {
  constexpr int CAM = stream::VESSEL_FF_CAMERA_FWD;
  constexpr int BASE = stream::VESSEL_FF_HOST_SUPPORTED;
}  // namespace

TEST(Telepresence, CameraBitDoesNotCollideWithOtherCapabilities) {
  EXPECT_EQ(CAM & (stream::VESSEL_FF_AUDIO_DEMAND | stream::VESSEL_FF_AUDIO_BIDIRECTIONAL |
                   stream::VESSEL_FF_AUDIO_AEAD | stream::VESSEL_FF_KEY_ROTATION | 0x0008 | 0x0010),
            0);
}

TEST(Telepresence, HostAdvertisesCameraOnlyWhenBuiltAndEnabled) {
  EXPECT_EQ(telepresence::host_camera_flags(true, true), CAM);
  EXPECT_EQ(telepresence::host_camera_flags(false, true), 0);
  EXPECT_EQ(telepresence::host_camera_flags(true, false), 0);
  EXPECT_EQ(telepresence::host_camera_flags(false, false), 0);
}

TEST(Telepresence, StartsOnlyWhenBothSidesNegotiate) {
  const int host = BASE | CAM;
  EXPECT_TRUE(telepresence::should_start(CAM, host, true, true, true));
  EXPECT_TRUE(telepresence::should_start(CAM | stream::VESSEL_FF_AUDIO_DEMAND, host, true, true, true));
  // Client did not ask.
  EXPECT_FALSE(telepresence::should_start(stream::VESSEL_FF_AUDIO_DEMAND, host, true, true, true));
  EXPECT_FALSE(telepresence::should_start(0, host, true, true, true));
  // Host did not advertise.
  EXPECT_FALSE(telepresence::should_start(CAM, BASE, true, true, true));
}

TEST(Telepresence, ConfigAndBuildGateIndependently) {
  const int host = BASE | CAM;
  EXPECT_FALSE(telepresence::should_start(CAM, host, false, true, true));
  EXPECT_FALSE(telepresence::should_start(CAM, host, true, false, true));
}

TEST(Telepresence, RefusesWithoutAPairedCertificate) {
  EXPECT_FALSE(telepresence::should_start(CAM, BASE | CAM, true, true, false));
}

TEST(Telepresence, PinIsSha256OfCertificateDer) {
  auto creds = crypto::gen_creds("vessel-test"sv, 2048);
  auto pin = telepresence::cert_pin(creds.x509);
  ASSERT_TRUE(pin.has_value());
  ASSERT_EQ(pin->size(), 64u);

  // Independent path: X509_digest hashes the same DER encoding, which is what
  // tp-proto's Fingerprint::of computes on the wire certificate.
  BIO *bio = BIO_new_mem_buf(creds.x509.data(), static_cast<int>(creds.x509.size()));
  X509 *x = PEM_read_bio_X509(bio, nullptr, nullptr, nullptr);
  BIO_free(bio);
  ASSERT_NE(x, nullptr);
  unsigned char md[EVP_MAX_MD_SIZE];
  unsigned int n = 0;
  ASSERT_EQ(X509_digest(x, EVP_sha256(), md, &n), 1);
  X509_free(x);
  std::string expect;
  char buf[3];
  for (unsigned i = 0; i < n; ++i) {
    std::snprintf(buf, sizeof(buf), "%02x", md[i]);
    expect += buf;
  }
  EXPECT_EQ(*pin, expect);
}

TEST(Telepresence, PinRejectsGarbage) {
  EXPECT_FALSE(telepresence::cert_pin("").has_value());
  EXPECT_FALSE(telepresence::cert_pin("-----BEGIN CERTIFICATE-----\nnope\n-----END CERTIFICATE-----\n").has_value());
}
