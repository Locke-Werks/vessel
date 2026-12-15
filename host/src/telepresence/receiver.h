/**
 * @file src/telepresence/receiver.h
 * @brief Camera forwarding: lifetime of the TelePresence receiver per session.
 *
 * A client that negotiates VESSEL_FF_CAMERA_FWD sends its camera and
 * microphone to the host over TelePresence's QUIC protocol. The host accepts
 * exactly the certificate that client paired with over Vessel, so no second
 * pairing step is shown to the user.
 */
#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace telepresence {
  /// Offset from the base port (net::map_port) of the QUIC listener.
  constexpr int CAMERA_PORT = 22;

  /// True when this build links the receiver (CMake VESSEL_TELEPRESENCE).
  bool built_in();

  /**
   * @brief Whether a session should start the receiver.
   * @param client_flags x-vessel-general.featureFlags the client sent.
   * @param host_flags Mask the host advertised.
   * @param config_enabled The camera_forwarding config option.
   * @param built Whether the receiver is compiled in.
   * @param have_client_cert Whether the session maps to a paired client cert.
   */
  bool should_start(int client_flags, int host_flags, bool config_enabled, bool built, bool have_client_cert);

  /// Capability bits the host may advertise for camera forwarding, given config and build.
  int host_camera_flags(bool config_enabled, bool built);

  /// Lowercase hex SHA-256 of the DER form of the first certificate in `pem`.
  std::optional<std::string> cert_pin(const std::string &pem);

  /// Called once a stream session is running. Starts the receiver if gated in.
  void on_session_start(std::uint32_t session_id, int client_flags, const std::string &client_cert_pem);

  /// Called as a stream session is torn down. Stops the receiver it owns.
  void on_session_end(std::uint32_t session_id);
}  // namespace telepresence
