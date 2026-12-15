/**
 * @file src/video_encoder_overrides.h
 * @brief Per-session encoder overrides requested by the client at launch.
 *
 * Standard Moonlight launch and RTSP negotiation already carry bitrate,
 * resolution, framerate, codec, HDR, 4:4:4 and colorspace. The knobs here have
 * no wire path of their own, so a Vessel client passes them as optional `vs_*`
 * query parameters on /launch and /resume. See docs/PROTOCOL.md section 4.
 *
 * Every field is optional: an absent field means the host configuration
 * applies. Values arrive from the network and are validated here; nothing
 * downstream re-checks ranges.
 */
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "nvenc/nvenc_config.h"

namespace video {

  enum class override_rc_e {
    cbr,
    vbr,
  };

  enum class override_two_pass_e {
    off,
    quarter,
    full,
  };

  struct encoder_overrides_t {
    static constexpr int PRESET_MIN = 1;
    static constexpr int PRESET_MAX = 7;
    static constexpr int GOP_MIN = 0;
    static constexpr int GOP_MAX = 600;
    static constexpr int VBV_MIN = 50;
    static constexpr int VBV_MAX = 400;
    static constexpr int SLICES_MIN = 1;
    static constexpr int SLICES_MAX = 4;
    static constexpr int MIN_QP_MAX = 51;

    std::optional<override_rc_e> rc;
    std::optional<int> preset;  ///< 1 fastest .. 7 best
    std::optional<int> gop;  ///< frames; 0 = infinite, IDR on demand only
    std::optional<override_two_pass_e> two_pass;
    std::optional<bool> aq;
    std::optional<int> vbv_percent;  ///< percent of one frame's average size
    std::optional<int> slices;
    std::optional<int> min_qp;  ///< 1..51; vs_minqp=0 parses to nullopt

    [[nodiscard]] bool empty() const;

    /// Compact `key=value` list of the fields present, for logging.
    [[nodiscard]] std::string describe() const;

    bool operator==(const encoder_overrides_t &) const = default;
  };

  /// Returns the raw value for a query key, or nullopt when the key is absent.
  using query_lookup_t = std::function<std::optional<std::string>(std::string_view)>;

  /**
   * @brief Parse the `vs_*` query parameters.
   *
   * Out-of-range numbers are clamped to the documented range. A value that is
   * not parseable (non-numeric, trailing garbage, unknown enum word) drops that
   * key alone and logs a warning; the other keys still apply.
   */
  encoder_overrides_t parse_encoder_overrides(const query_lookup_t &lookup);

  /**
   * @brief Fold the overrides that map onto host NVENC settings into a copy of them.
   *
   * Covers preset, two-pass, spatial AQ, VBV size and min QP. Rate control mode
   * and GOP have no host setting to fold into and are applied by the encoder
   * itself. VBV is expressed through `vbv_percentage_increase`, which goes
   * negative for sizes below one frame. Min QP is dropped for AV1.
   */
  nvenc::nvenc_config apply_nvenc_overrides(nvenc::nvenc_config config, const encoder_overrides_t &o, int video_format);

  const char *to_string(override_rc_e rc);
  const char *to_string(override_two_pass_e two_pass);

}  // namespace video
