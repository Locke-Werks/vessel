/**
 * @file tests/unit/test_crypto.cpp
 * @brief Vessel crypto primitives — RFC test vectors and the cross-stack golden.
 *
 * ChaCha20-Poly1305 (RFC 7539) and HKDF-SHA256 (RFC 5869) back the Phase 2.4
 * demand-bridge AEAD and per-purpose key derivation. These vectors pin the
 * primitives so a regression is caught in the build, and the demand-bridge
 * golden is the exact contract the iOS client's key derivation must reproduce.
 *
 * The ChaCha vectors use an EMPTY AAD (the host cipher API takes no AAD). The
 * ciphertext is the RFC 7539 section 2.8.2 value (ciphertext is independent of
 * AAD); the tag is the empty-AAD tag, generated once and pinned.
 */

#include "src/crypto.h"

#include "../tests_common.h"

namespace {

  std::string hex_to_str(std::string_view hex) {
    std::string out;
    out.reserve(hex.size() / 2);
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
      out.push_back(static_cast<char>(std::stoi(std::string(hex.substr(i, 2)), nullptr, 16)));
    }
    return out;
  }

  crypto::aes_t hex_to_bytes(std::string_view hex) {
    auto s = hex_to_str(hex);
    return crypto::aes_t(s.begin(), s.end());
  }

  template<class Bytes>
  std::string to_hex(const Bytes &bytes) {
    static const char *d = "0123456789abcdef";
    std::string out;
    for (unsigned char b : bytes) {
      out.push_back(d[b >> 4]);
      out.push_back(d[b & 0xf]);
    }
    return out;
  }

  // RFC 7539 section 2.8.2 inputs.
  const std::string kChaChaKeyHex = "808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f";
  const std::string kChaChaNonceHex = "070000004041424344454647";
  const std::string kChaChaPlain =
      "Ladies and Gentlemen of the class of '99: If I could offer you only one "
      "tip for the future, sunscreen would be it.";
  const std::string kChaChaCipherHex =
      "d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d63dbea45e"
      "8ca9671282fafb69da92728b1a71de0a9e060b2905d6a5b67ecd3b3692ddbd7f2d778b8c"
      "9803aee328091b58fab324e4fad675945585808b4831d7bc3ff4def08e4b7a9de576d265"
      "86cec64b6116";
  const std::string kChaChaTagHex = "6a23a4681fd59456aea1d29f82477216";  // empty AAD

}  // namespace

TEST(CryptoChaCha20Poly1305, Rfc7539CiphertextAndTagEmptyAad) {
  auto key = hex_to_bytes(kChaChaKeyHex);
  crypto::aes_t iv = hex_to_bytes(kChaChaNonceHex);
  crypto::cipher::chacha20poly1305_t cipher(key);

  std::vector<std::uint8_t> ciphertext(kChaChaPlain.size());
  std::array<std::uint8_t, crypto::cipher::tag_size> tag {};
  int n = cipher.encrypt(kChaChaPlain, tag.data(), ciphertext.data(), &iv);

  ASSERT_EQ(n, static_cast<int>(kChaChaPlain.size()));
  EXPECT_EQ(to_hex(ciphertext), kChaChaCipherHex);
  EXPECT_EQ(to_hex(tag), kChaChaTagHex);
}

TEST(CryptoChaCha20Poly1305, RoundTrip) {
  auto key = hex_to_bytes(kChaChaKeyHex);
  crypto::aes_t iv = hex_to_bytes(kChaChaNonceHex);
  crypto::cipher::chacha20poly1305_t cipher(key);

  std::vector<std::uint8_t> tagged(kChaChaPlain.size() + crypto::cipher::tag_size);
  int n = cipher.encrypt(kChaChaPlain, tagged.data(), &iv);
  ASSERT_GT(n, 0);

  std::vector<std::uint8_t> recovered;
  crypto::aes_t iv2 = hex_to_bytes(kChaChaNonceHex);
  int r = cipher.decrypt(std::string_view(reinterpret_cast<char *>(tagged.data()), tagged.size()),
                         recovered, &iv2);
  ASSERT_EQ(r, 0);
  EXPECT_EQ(std::string(recovered.begin(), recovered.end()), kChaChaPlain);
}

TEST(CryptoChaCha20Poly1305, TamperedTagFailsAuth) {
  auto key = hex_to_bytes(kChaChaKeyHex);
  crypto::aes_t iv = hex_to_bytes(kChaChaNonceHex);
  crypto::cipher::chacha20poly1305_t cipher(key);

  std::vector<std::uint8_t> tagged(kChaChaPlain.size() + crypto::cipher::tag_size);
  ASSERT_GT(cipher.encrypt(kChaChaPlain, tagged.data(), &iv), 0);
  tagged[0] ^= 0x01;  // flip a tag bit

  std::vector<std::uint8_t> out;
  crypto::aes_t iv2 = hex_to_bytes(kChaChaNonceHex);
  int r = cipher.decrypt(std::string_view(reinterpret_cast<char *>(tagged.data()), tagged.size()),
                         out, &iv2);
  EXPECT_EQ(r, -1);
}

TEST(CryptoChaCha20Poly1305, TamperedCiphertextFailsAuth) {
  auto key = hex_to_bytes(kChaChaKeyHex);
  crypto::aes_t iv = hex_to_bytes(kChaChaNonceHex);
  crypto::cipher::chacha20poly1305_t cipher(key);

  std::vector<std::uint8_t> tagged(kChaChaPlain.size() + crypto::cipher::tag_size);
  ASSERT_GT(cipher.encrypt(kChaChaPlain, tagged.data(), &iv), 0);
  tagged.back() ^= 0x01;  // flip a ciphertext bit

  std::vector<std::uint8_t> out;
  crypto::aes_t iv2 = hex_to_bytes(kChaChaNonceHex);
  int r = cipher.decrypt(std::string_view(reinterpret_cast<char *>(tagged.data()), tagged.size()),
                         out, &iv2);
  EXPECT_EQ(r, -1);
}

TEST(CryptoChaCha20Poly1305, RoundTripAcrossSizes) {
  auto key = hex_to_bytes(kChaChaKeyHex);
  for (std::size_t sz : {std::size_t {0}, std::size_t {1}, std::size_t {16},
                         std::size_t {63}, std::size_t {1399}}) {
    std::string plain(sz, '\x5a');
    crypto::cipher::chacha20poly1305_t cipher(key);
    crypto::aes_t iv = hex_to_bytes(kChaChaNonceHex);
    std::vector<std::uint8_t> tagged(sz + crypto::cipher::tag_size);
    // Returns ciphertext byte count (0 for empty plaintext — a stream cipher
    // adds no padding); only -1 signals failure.
    ASSERT_NE(cipher.encrypt(plain, tagged.data(), &iv), -1) << "size " << sz;

    std::vector<std::uint8_t> out;
    crypto::aes_t iv2 = hex_to_bytes(kChaChaNonceHex);
    ASSERT_EQ(cipher.decrypt(std::string_view(reinterpret_cast<char *>(tagged.data()), tagged.size()),
                             out, &iv2),
              0)
        << "size " << sz;
    EXPECT_EQ(std::string(out.begin(), out.end()), plain) << "size " << sz;
  }
}

// ---- HKDF-SHA256 (RFC 5869) ----

TEST(CryptoHkdfSha256, Rfc5869Case1) {
  std::string ikm1(22, '\x0b');
  auto salt = hex_to_str("000102030405060708090a0b0c");
  auto info = hex_to_str("f0f1f2f3f4f5f6f7f8f9");
  auto okm = crypto::hkdf_sha256(ikm1, salt, info, 42);
  EXPECT_EQ(to_hex(okm),
            "3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf34007208d5b887185865");
}

TEST(CryptoHkdfSha256, Rfc5869Case2LongInputs) {
  std::string ikm, salt, info;
  for (int i = 0x00; i <= 0x4f; ++i) ikm.push_back(static_cast<char>(i));
  for (int i = 0x60; i <= 0xaf; ++i) salt.push_back(static_cast<char>(i));
  for (int i = 0xb0; i <= 0xff; ++i) info.push_back(static_cast<char>(i));
  auto okm = crypto::hkdf_sha256(ikm, salt, info, 82);
  EXPECT_EQ(to_hex(okm),
            "b11e398dc80327a1c8e7f78c596a49344f012eda2d4efad8a050cc4c19afa97c59045a99cac7827271cb4"
            "1c65e590e09da3275600c2f09b8367793a9aca3db71cc30c58179ec3e87c14c01d5c1f3434f1d87");
}

TEST(CryptoHkdfSha256, Rfc5869Case3ZeroSaltAndInfo) {
  std::string ikm(22, '\x0b');
  auto okm = crypto::hkdf_sha256(ikm, "", "", 42);
  EXPECT_EQ(to_hex(okm),
            "8da4e775a563c18f715f802a063c5a31b8a11f5c5ee1879ec3454e5f3c738d2d9d201395faa4b61a96c8");
}

// Cross-stack contract: HKDF over a fixed key with the demand-bridge domain tag.
// The iOS client's per-purpose key derivation must reproduce these exact bytes.
TEST(CryptoHkdfSha256, VesselDemandBridgeGolden) {
  std::string ikm;
  for (int i = 0; i < 16; ++i) ikm.push_back(static_cast<char>(i));
  auto okm = crypto::hkdf_sha256(ikm, "vessel-test-uuid", "vessel-demand-bridge-v1", 32);
  EXPECT_EQ(to_hex(okm),
            "c0f0ed1ce2345ea4b5f365b5dbbfc2d9e24adf50b17e368e78f0803df12fa79e");
}
