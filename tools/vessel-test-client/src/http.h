// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

// Minimal HTTP client built on libcurl. The pairing handshake against
// Apollo / Vessel hosts only needs GET with query params and TLS
// certificate-pinning behavior that matches what Moonlight does:
//
//   * Stage 2a (this file): plain HTTP GET on the unencrypted port.
//   * Stage 2b: HTTPS GET on the encrypted port with peer-cert pinning
//     against the server cert returned by getservercert.
//
// Errors flow through std::optional + a stderr log line; pairing-level
// orchestration in pairing.cpp interprets them.

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vtc::http {

  struct response_t {
    long status_code = 0;
    std::string body;
  };

  /**
   * Optional client-side mutual-TLS material. Apollo's HTTPS endpoints
   * (/serverinfo, /applist, /launch, /resume, /pair?phrase=pairchallenge)
   * require the client to present a paired cert during the TLS
   * handshake. Use the cert + key from the pairing dance.
   */
  struct mtls_t {
    std::string client_cert_pem;
    std::string client_key_pem;
  };

  /**
   * Perform an HTTP GET against `url`. Returns the response body and
   * status code on success, std::nullopt on transport failure (DNS,
   * connection refused, TLS error, etc.). HTTP-level non-2xx responses
   * are returned as a populated response_t with the non-2xx status; the
   * caller decides how to interpret them.
   *
   * `pinned_server_cert_pem`, if non-empty, switches the request to
   * HTTPS verification mode that requires the peer cert to match the
   * given PEM cert. Use {} for plain HTTP.
   *
   * `client_auth`, if provided, presents the client cert + key during
   * the TLS handshake (mTLS). Required for paired HTTPS endpoints.
   */
  std::optional<response_t> get(
    std::string_view url,
    std::string_view pinned_server_cert_pem = {},
    const mtls_t *client_auth = nullptr
  );

  /**
   * Tiny query-string builder. Percent-escapes values via libcurl.
   * Returns "k1=v1&k2=v2&..." with no leading "?".
   */
  std::string query_string(
    const std::vector<std::pair<std::string, std::string>> &kv
  );

}  // namespace vtc::http
