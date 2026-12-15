/**
 * @file src/video_encoder_overrides.cpp
 * @brief Parsing and validation of per-session encoder overrides.
 */
#include "video_encoder_overrides.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <sstream>

#include "logging.h"

namespace video {

  namespace {

    std::string lower(std::string_view s) {
      std::string out(s);
      std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
      });
      return out;
    }

    // Strict integer parse: the whole value must be a base-10 integer. Leading
    // '+' is rejected along with everything else from_chars rejects, so "12abc",
    // "", " 3" and "1e3" are all malformed rather than silently truncated.
    std::optional<long long> parse_int(std::string_view s) {
      long long v = 0;
      auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
      if (ec != std::errc {} || ptr != s.data() + s.size() || s.empty()) {
        return std::nullopt;
      }
      return v;
    }

    void warn_malformed(std::string_view key, std::string_view value) {
      // Cap the echoed value: it is client-controlled and lands in the log.
      constexpr std::size_t max_echo = 32;
      BOOST_LOG(warning) << "Ignoring malformed encoder override " << key << "=["
                         << value.substr(0, max_echo) << (value.size() > max_echo ? "..." : "") << ']';
    }

    std::optional<int> parse_clamped(const query_lookup_t &lookup, std::string_view key, int lo, int hi) {
      auto raw = lookup(key);
      if (!raw) {
        return std::nullopt;
      }
      auto v = parse_int(*raw);
      if (!v) {
        warn_malformed(key, *raw);
        return std::nullopt;
      }
      auto clamped = std::clamp<long long>(*v, lo, hi);
      if (clamped != *v) {
        BOOST_LOG(info) << "Clamped encoder override " << key << '=' << *v << " to " << clamped;
      }
      return static_cast<int>(clamped);
    }

  }  // namespace

  const char *to_string(override_rc_e rc) {
    return rc == override_rc_e::vbr ? "vbr" : "cbr";
  }

  const char *to_string(override_two_pass_e two_pass) {
    switch (two_pass) {
      case override_two_pass_e::quarter:
        return "quarter";
      case override_two_pass_e::full:
        return "full";
      default:
        return "off";
    }
  }

  bool encoder_overrides_t::empty() const {
    return *this == encoder_overrides_t {};
  }

  std::string encoder_overrides_t::describe() const {
    std::ostringstream out;
    auto sep = [&out, first = true]() mutable -> std::ostringstream & {
      if (!first) {
        out << ' ';
      }
      first = false;
      return out;
    };
    if (rc) {
      sep() << "rc=" << to_string(*rc);
    }
    if (preset) {
      sep() << "preset=" << *preset;
    }
    if (gop) {
      sep() << "gop=" << *gop;
    }
    if (two_pass) {
      sep() << "twopass=" << to_string(*two_pass);
    }
    if (aq) {
      sep() << "aq=" << (*aq ? 1 : 0);
    }
    if (vbv_percent) {
      sep() << "vbv=" << *vbv_percent << '%';
    }
    if (slices) {
      sep() << "slices=" << *slices;
    }
    if (min_qp) {
      sep() << "minqp=" << *min_qp;
    }
    return out.str();
  }

  nvenc::nvenc_config apply_nvenc_overrides(nvenc::nvenc_config config, const encoder_overrides_t &o, int video_format) {
    if (o.preset) {
      config.quality_preset = *o.preset;
    }
    if (o.two_pass) {
      switch (*o.two_pass) {
        case override_two_pass_e::off:
          config.two_pass = nvenc::nvenc_two_pass::disabled;
          break;
        case override_two_pass_e::quarter:
          config.two_pass = nvenc::nvenc_two_pass::quarter_resolution;
          break;
        case override_two_pass_e::full:
          config.two_pass = nvenc::nvenc_two_pass::full_resolution;
          break;
      }
    }
    if (o.aq) {
      config.adaptive_quantization = *o.aq;
    }
    if (o.vbv_percent) {
      config.vbv_percentage_increase = *o.vbv_percent - 100;
    }
    if (o.min_qp && video_format != 2) {
      config.enable_min_qp = true;
      if (video_format == 0) {
        config.min_qp_h264 = *o.min_qp;
      } else {
        config.min_qp_hevc = *o.min_qp;
      }
    }
    return config;
  }

  encoder_overrides_t parse_encoder_overrides(const query_lookup_t &lookup) {
    encoder_overrides_t o;

    if (auto raw = lookup("vs_rc")) {
      auto v = lower(*raw);
      if (v == "cbr") {
        o.rc = override_rc_e::cbr;
      } else if (v == "vbr") {
        o.rc = override_rc_e::vbr;
      } else {
        warn_malformed("vs_rc", *raw);
      }
    }

    o.preset = parse_clamped(lookup, "vs_preset", encoder_overrides_t::PRESET_MIN, encoder_overrides_t::PRESET_MAX);
    o.gop = parse_clamped(lookup, "vs_gop", encoder_overrides_t::GOP_MIN, encoder_overrides_t::GOP_MAX);

    if (auto raw = lookup("vs_twopass")) {
      auto v = lower(*raw);
      if (v == "off") {
        o.two_pass = override_two_pass_e::off;
      } else if (v == "quarter") {
        o.two_pass = override_two_pass_e::quarter;
      } else if (v == "full") {
        o.two_pass = override_two_pass_e::full;
      } else {
        warn_malformed("vs_twopass", *raw);
      }
    }

    if (auto raw = lookup("vs_aq")) {
      // A boolean has no range to clamp into, so anything but 0 or 1 is malformed.
      auto v = parse_int(*raw);
      if (v && (*v == 0 || *v == 1)) {
        o.aq = *v == 1;
      } else {
        warn_malformed("vs_aq", *raw);
      }
    }

    o.vbv_percent = parse_clamped(lookup, "vs_vbv", encoder_overrides_t::VBV_MIN, encoder_overrides_t::VBV_MAX);
    o.slices = parse_clamped(lookup, "vs_slices", encoder_overrides_t::SLICES_MIN, encoder_overrides_t::SLICES_MAX);

    // 0 is the contract's "unset", so it behaves exactly like an absent key.
    if (auto qp = parse_clamped(lookup, "vs_minqp", 0, encoder_overrides_t::MIN_QP_MAX); qp && *qp > 0) {
      o.min_qp = qp;
    }

    return o;
  }

}  // namespace video
