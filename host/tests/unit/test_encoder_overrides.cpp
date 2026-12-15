/**
 * @file tests/unit/test_encoder_overrides.cpp
 * @brief Parsing, validation and NVENC mapping of the vs_* launch parameters.
 */
#include "src/video_encoder_overrides.h"

#include "../tests_common.h"

#include <map>

namespace {

  using video::encoder_overrides_t;
  using video::override_rc_e;
  using video::override_two_pass_e;

  encoder_overrides_t parse(const std::map<std::string, std::string, std::less<>> &q) {
    return video::parse_encoder_overrides([&q](std::string_view key) -> std::optional<std::string> {
      auto it = q.find(key);
      if (it == q.end()) {
        return std::nullopt;
      }
      return it->second;
    });
  }

}  // namespace

TEST(EncoderOverrides, NoParametersMeansNoOverrides) {
  auto o = parse({});
  EXPECT_TRUE(o.empty());
  EXPECT_EQ(o.describe(), "");
}

TEST(EncoderOverrides, UnrelatedParametersAreIgnored) {
  EXPECT_TRUE(parse({{"mode", "1920x1080x60"}, {"bitrate", "20000"}, {"vs_unknown", "1"}}).empty());
}

TEST(EncoderOverrides, ParsesEveryKeyInRange) {
  auto o = parse({
    {"vs_rc", "vbr"},
    {"vs_preset", "4"},
    {"vs_gop", "120"},
    {"vs_twopass", "full"},
    {"vs_aq", "1"},
    {"vs_vbv", "150"},
    {"vs_slices", "2"},
    {"vs_minqp", "18"},
  });
  EXPECT_EQ(o.rc, override_rc_e::vbr);
  EXPECT_EQ(o.preset, 4);
  EXPECT_EQ(o.gop, 120);
  EXPECT_EQ(o.two_pass, override_two_pass_e::full);
  EXPECT_EQ(o.aq, true);
  EXPECT_EQ(o.vbv_percent, 150);
  EXPECT_EQ(o.slices, 2);
  EXPECT_EQ(o.min_qp, 18);
  EXPECT_EQ(o.describe(), "rc=vbr preset=4 gop=120 twopass=full aq=1 vbv=150% slices=2 minqp=18");
}

TEST(EncoderOverrides, EnumWordsAreCaseInsensitive) {
  auto o = parse({{"vs_rc", "CBR"}, {"vs_twopass", "Quarter"}});
  EXPECT_EQ(o.rc, override_rc_e::cbr);
  EXPECT_EQ(o.two_pass, override_two_pass_e::quarter);
  EXPECT_EQ(parse({{"vs_twopass", "OFF"}}).two_pass, override_two_pass_e::off);
}

TEST(EncoderOverrides, AqZeroIsAnExplicitOff) {
  auto o = parse({{"vs_aq", "0"}});
  ASSERT_TRUE(o.aq.has_value());
  EXPECT_FALSE(*o.aq);
}

struct clamp_case_t {
  const char *key;
  const char *value;
  int expected;
};

class EncoderOverridesClamp: public ::testing::TestWithParam<clamp_case_t> {};

TEST_P(EncoderOverridesClamp, ClampsToDocumentedRange) {
  const auto &c = GetParam();
  auto o = parse({{c.key, c.value}});
  std::optional<int> got;
  std::string_view key = c.key;
  if (key == "vs_preset") {
    got = o.preset;
  } else if (key == "vs_gop") {
    got = o.gop;
  } else if (key == "vs_vbv") {
    got = o.vbv_percent;
  } else if (key == "vs_slices") {
    got = o.slices;
  } else if (key == "vs_minqp") {
    got = o.min_qp;
  }
  ASSERT_TRUE(got.has_value()) << c.key << '=' << c.value;
  EXPECT_EQ(*got, c.expected) << c.key << '=' << c.value;
}

INSTANTIATE_TEST_SUITE_P(
  Ranges,
  EncoderOverridesClamp,
  ::testing::Values(
    clamp_case_t {"vs_preset", "0", 1},
    clamp_case_t {"vs_preset", "1", 1},
    clamp_case_t {"vs_preset", "7", 7},
    clamp_case_t {"vs_preset", "99", 7},
    clamp_case_t {"vs_preset", "-3", 1},
    clamp_case_t {"vs_gop", "0", 0},
    clamp_case_t {"vs_gop", "600", 600},
    clamp_case_t {"vs_gop", "601", 600},
    clamp_case_t {"vs_gop", "-1", 0},
    clamp_case_t {"vs_gop", "99999999999999999", 600},
    clamp_case_t {"vs_vbv", "10", 50},
    clamp_case_t {"vs_vbv", "50", 50},
    clamp_case_t {"vs_vbv", "400", 400},
    clamp_case_t {"vs_vbv", "1000", 400},
    clamp_case_t {"vs_slices", "0", 1},
    clamp_case_t {"vs_slices", "4", 4},
    clamp_case_t {"vs_slices", "16", 4},
    clamp_case_t {"vs_minqp", "1", 1},
    clamp_case_t {"vs_minqp", "51", 51},
    clamp_case_t {"vs_minqp", "80", 51}
  )
);

TEST(EncoderOverrides, MinQpZeroIsTheSameAsAbsent) {
  EXPECT_FALSE(parse({{"vs_minqp", "0"}}).min_qp.has_value());
  EXPECT_FALSE(parse({{"vs_minqp", "-5"}}).min_qp.has_value());
}

class EncoderOverridesMalformed: public ::testing::TestWithParam<std::pair<const char *, const char *>> {};

TEST_P(EncoderOverridesMalformed, MalformedValueDropsOnlyThatKey) {
  auto [key, value] = GetParam();
  // A valid neighbour must survive the bad key.
  auto o = parse({{key, value}, {"vs_slices", "3"}});
  encoder_overrides_t expected;
  expected.slices = 3;
  if (std::string_view(key) == "vs_slices") {
    // The bad value replaces the neighbour in the map, so nothing survives.
    expected.slices.reset();
  }
  EXPECT_EQ(o, expected) << key << "=[" << value << "] parsed to " << o.describe();
}

INSTANTIATE_TEST_SUITE_P(
  Values,
  EncoderOverridesMalformed,
  ::testing::Values(
    std::make_pair("vs_rc", "cqp"),
    std::make_pair("vs_rc", ""),
    std::make_pair("vs_rc", "cbr "),
    std::make_pair("vs_preset", "fast"),
    std::make_pair("vs_preset", "4.5"),
    std::make_pair("vs_preset", "+4"),
    std::make_pair("vs_preset", " 4"),
    std::make_pair("vs_preset", ""),
    std::make_pair("vs_gop", "60frames"),
    std::make_pair("vs_gop", "1e3"),
    std::make_pair("vs_gop", "0x10"),
    std::make_pair("vs_twopass", "half"),
    std::make_pair("vs_twopass", "1"),
    std::make_pair("vs_aq", "2"),
    std::make_pair("vs_aq", "-1"),
    std::make_pair("vs_aq", "true"),
    std::make_pair("vs_vbv", "150%"),
    std::make_pair("vs_minqp", "abc"),
    std::make_pair("vs_slices", "two")
  )
);

TEST(EncoderOverrides, NvencMappingLeavesHostConfigWhenEmpty) {
  nvenc::nvenc_config host;
  host.quality_preset = 3;
  host.two_pass = nvenc::nvenc_two_pass::full_resolution;
  host.adaptive_quantization = true;
  host.vbv_percentage_increase = 20;
  auto out = video::apply_nvenc_overrides(host, {}, 1);
  EXPECT_EQ(out.quality_preset, 3);
  EXPECT_EQ(out.two_pass, nvenc::nvenc_two_pass::full_resolution);
  EXPECT_TRUE(out.adaptive_quantization);
  EXPECT_EQ(out.vbv_percentage_increase, 20);
  EXPECT_FALSE(out.enable_min_qp);
}

TEST(EncoderOverrides, NvencMappingAppliesPresentKeys) {
  nvenc::nvenc_config host;
  encoder_overrides_t o;
  o.preset = 6;
  o.two_pass = override_two_pass_e::off;
  o.aq = true;
  o.vbv_percent = 50;
  o.min_qp = 22;

  auto h264 = video::apply_nvenc_overrides(host, o, 0);
  EXPECT_EQ(h264.quality_preset, 6);
  EXPECT_EQ(h264.two_pass, nvenc::nvenc_two_pass::disabled);
  EXPECT_TRUE(h264.adaptive_quantization);
  EXPECT_EQ(h264.vbv_percentage_increase, -50);
  EXPECT_TRUE(h264.enable_min_qp);
  EXPECT_EQ(h264.min_qp_h264, 22u);
  EXPECT_EQ(h264.min_qp_hevc, host.min_qp_hevc);

  auto hevc = video::apply_nvenc_overrides(host, o, 1);
  EXPECT_EQ(hevc.min_qp_hevc, 22u);
  EXPECT_EQ(hevc.min_qp_h264, host.min_qp_h264);

  // Min QP is H.264/HEVC only.
  auto av1 = video::apply_nvenc_overrides(host, o, 2);
  EXPECT_FALSE(av1.enable_min_qp);
  EXPECT_EQ(av1.min_qp_av1, host.min_qp_av1);
}

TEST(EncoderOverrides, NvencAqOverrideCanDisableHostAq) {
  nvenc::nvenc_config host;
  host.adaptive_quantization = true;
  encoder_overrides_t o;
  o.aq = false;
  EXPECT_FALSE(video::apply_nvenc_overrides(host, o, 0).adaptive_quantization);
}
