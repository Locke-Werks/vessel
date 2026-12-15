/**
 * @file tests/unit/test_admin_token.cpp
 * @brief The admin token is accepted only from loopback, only as an exact Bearer match.
 */
#include "src/admin_token.h"

#include "../tests_common.h"

namespace {
  boost::asio::ip::address addr(const char *s) {
    return boost::asio::ip::make_address(s);
  }

  const std::string kToken(64, 'a');
}  // namespace

TEST(AdminToken, ConstantTimeEqual) {
  EXPECT_TRUE(admin_token::constant_time_equal("", ""));
  EXPECT_TRUE(admin_token::constant_time_equal("abc123", "abc123"));
  EXPECT_FALSE(admin_token::constant_time_equal("abc123", "abc124"));
  EXPECT_FALSE(admin_token::constant_time_equal("abc123", "Abc123"));
  EXPECT_FALSE(admin_token::constant_time_equal("abc", "abc123"));
  EXPECT_FALSE(admin_token::constant_time_equal("abc123", "abc"));
  EXPECT_FALSE(admin_token::constant_time_equal("", "a"));
}

TEST(AdminToken, LoopbackDetection) {
  EXPECT_TRUE(admin_token::is_loopback(addr("127.0.0.1")));
  EXPECT_TRUE(admin_token::is_loopback(addr("127.10.20.30")));
  EXPECT_TRUE(admin_token::is_loopback(addr("::1")));
  EXPECT_TRUE(admin_token::is_loopback(addr("::ffff:127.0.0.1")));
  EXPECT_FALSE(admin_token::is_loopback(addr("192.168.1.10")));
  EXPECT_FALSE(admin_token::is_loopback(addr("10.0.0.1")));
  EXPECT_FALSE(admin_token::is_loopback(addr("::ffff:192.168.1.10")));
  EXPECT_FALSE(admin_token::is_loopback(addr("fe80::1")));
  EXPECT_FALSE(admin_token::is_loopback(addr("0.0.0.0")));
  EXPECT_FALSE(admin_token::is_loopback(addr("::")));
}

TEST(AdminToken, AuthorizesExactBearerFromLoopback) {
  EXPECT_TRUE(admin_token::authorize("Bearer " + kToken, addr("127.0.0.1"), kToken));
  EXPECT_TRUE(admin_token::authorize("Bearer " + kToken, addr("::1"), kToken));
  EXPECT_TRUE(admin_token::authorize("Bearer " + kToken, addr("::ffff:127.0.0.1"), kToken));
}

TEST(AdminToken, RejectsRemotePeersEvenWithTheToken) {
  EXPECT_FALSE(admin_token::authorize("Bearer " + kToken, addr("192.168.1.10"), kToken));
  EXPECT_FALSE(admin_token::authorize("Bearer " + kToken, addr("::ffff:192.168.1.10"), kToken));
  EXPECT_FALSE(admin_token::authorize("Bearer " + kToken, addr("fe80::1"), kToken));
}

TEST(AdminToken, RejectsMalformedOrWrongHeaders) {
  const auto lo = addr("127.0.0.1");
  EXPECT_FALSE(admin_token::authorize("", lo, kToken));
  EXPECT_FALSE(admin_token::authorize("Bearer ", lo, kToken));
  EXPECT_FALSE(admin_token::authorize("Bearer", lo, kToken));
  EXPECT_FALSE(admin_token::authorize(kToken, lo, kToken));
  EXPECT_FALSE(admin_token::authorize("bearer " + kToken, lo, kToken));
  EXPECT_FALSE(admin_token::authorize("Basic " + kToken, lo, kToken));
  EXPECT_FALSE(admin_token::authorize("Bearer " + kToken + "x", lo, kToken));
  EXPECT_FALSE(admin_token::authorize("Bearer " + kToken.substr(1), lo, kToken));
  EXPECT_FALSE(admin_token::authorize("Bearer  " + kToken, lo, kToken));
}

TEST(AdminToken, EmptyExpectedTokenAuthorizesNothing) {
  // A host that failed to write the file has no token; loopback alone must not pass.
  EXPECT_FALSE(admin_token::authorize("Bearer ", addr("127.0.0.1"), ""));
  EXPECT_FALSE(admin_token::authorize("", addr("127.0.0.1"), ""));
}
