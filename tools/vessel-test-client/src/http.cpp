// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

#include "http.h"

#include <cstdio>
#include <memory>

#include <curl/curl.h>

namespace vtc::http {

  namespace {

    struct curl_init_t {
      curl_init_t() {
        curl_global_init(CURL_GLOBAL_DEFAULT);
      }
      ~curl_init_t() {
        curl_global_cleanup();
      }
    };

    // One-shot global init lives until process exit. Cheap; safe across
    // the multiple GETs the pairing dance fires.
    void ensure_curl_init() {
      static curl_init_t init;
      (void) init;
    }

    using curl_handle_t =
      std::unique_ptr<CURL, decltype(&curl_easy_cleanup)>;

    std::size_t write_cb(char *ptr, std::size_t size, std::size_t nmemb, void *userdata) {
      auto *out = static_cast<std::string *>(userdata);
      out->append(ptr, size * nmemb);
      return size * nmemb;
    }

  }  // namespace

  std::optional<response_t> get(std::string_view url,
                                 std::string_view pinned_server_cert_pem,
                                 const mtls_t *client_auth) {
    ensure_curl_init();

    curl_handle_t curl {curl_easy_init(), curl_easy_cleanup};
    if (!curl) {
      std::fprintf(stderr, "http: curl_easy_init failed\n");
      return std::nullopt;
    }

    response_t resp;
    std::string url_str(url);

    curl_easy_setopt(curl.get(), CURLOPT_URL, url_str.c_str());
    curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &resp.body);
    // 5-minute ceiling. The pairing dance's getservercert request
    // long-polls until the operator enters the PIN on the host
    // (Apollo tray "Insert PIN", or stdin if PIN_STDIN is set).
    // 5 minutes is a generous budget for someone to find the menu.
    curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT, 300L);
    curl_easy_setopt(curl.get(), CURLOPT_FOLLOWLOCATION, 1L);
    // No User-Agent default — Moonlight clients don't send one and
    // matching that keeps the request fingerprint identical.
    curl_easy_setopt(curl.get(), CURLOPT_USERAGENT, "");

    // TLS pinning: if a server cert was provided, verify against it
    // using CURLOPT_CAINFO_BLOB. Otherwise (plain HTTP path), the
    // option is a no-op.
    curl_blob ca_blob {};
    if (!pinned_server_cert_pem.empty()) {
      ca_blob.data = const_cast<char *>(pinned_server_cert_pem.data());
      ca_blob.len = pinned_server_cert_pem.size();
      ca_blob.flags = CURL_BLOB_COPY;
      curl_easy_setopt(curl.get(), CURLOPT_CAINFO_BLOB, &ca_blob);
      curl_easy_setopt(curl.get(), CURLOPT_SSL_VERIFYPEER, 1L);
      // Apollo's server cert has CN "Sunshine" with no subjectAltName
      // matching the IP we connect to, so hostname verification would
      // always fail. Disable it; the cert blob pin is the actual gate.
      curl_easy_setopt(curl.get(), CURLOPT_SSL_VERIFYHOST, 0L);
    }

    // mTLS: present the paired client cert + key so the host accepts
    // us as an authenticated client. Required for the /serverinfo,
    // /applist, /launch, /resume, /pair?phrase=pairchallenge endpoints.
    curl_blob client_cert_blob {};
    curl_blob client_key_blob {};
    if (client_auth) {
      client_cert_blob.data = const_cast<char *>(client_auth->client_cert_pem.data());
      client_cert_blob.len = client_auth->client_cert_pem.size();
      client_cert_blob.flags = CURL_BLOB_COPY;
      curl_easy_setopt(curl.get(), CURLOPT_SSLCERT_BLOB, &client_cert_blob);
      curl_easy_setopt(curl.get(), CURLOPT_SSLCERTTYPE, "PEM");

      client_key_blob.data = const_cast<char *>(client_auth->client_key_pem.data());
      client_key_blob.len = client_auth->client_key_pem.size();
      client_key_blob.flags = CURL_BLOB_COPY;
      curl_easy_setopt(curl.get(), CURLOPT_SSLKEY_BLOB, &client_key_blob);
      curl_easy_setopt(curl.get(), CURLOPT_SSLKEYTYPE, "PEM");
    }

    auto rc = curl_easy_perform(curl.get());
    if (rc != CURLE_OK) {
      std::fprintf(stderr, "http: GET %s failed: %s\n",
                   url_str.c_str(), curl_easy_strerror(rc));
      return std::nullopt;
    }

    curl_easy_getinfo(curl.get(), CURLINFO_RESPONSE_CODE, &resp.status_code);
    return resp;
  }

  std::string query_string(const std::vector<std::pair<std::string, std::string>> &kv) {
    ensure_curl_init();

    std::string out;
    bool first = true;
    for (const auto &[k, v] : kv) {
      char *escaped_v = curl_easy_escape(nullptr, v.c_str(), static_cast<int>(v.size()));
      if (!escaped_v) continue;
      if (!first) out.push_back('&');
      out.append(k);
      out.push_back('=');
      out.append(escaped_v);
      curl_free(escaped_v);
      first = false;
    }
    return out;
  }

}  // namespace vtc::http
