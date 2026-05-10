// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

// Minimal TCP client built on Winsock2. Used by rtsp.cpp to talk to
// the host's RTSP listener on base + 21. Boost.Asio would be cleaner
// but pulling Boost into the test client cmake adds ~150 MB of
// FetchContent the host already pays for; raw Winsock keeps the test
// client lean.
//
// API is one-shot: each tcp::client_t is a single connection, single
// send/receive cycle. RTSP exchanges open one connection per command
// (matches what GameStream clients do — short-lived TCP per request).

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace vtc::tcp {

  class client_t {
  public:
    client_t() = default;
    ~client_t();

    client_t(const client_t &) = delete;
    client_t &operator=(const client_t &) = delete;

    /**
     * Open a TCP connection to host:port. Returns false on failure
     * (DNS, connect refused, etc.) — see last_error() for details.
     * Timeout is 30 seconds.
     */
    bool connect(const std::string &host, std::uint16_t port);

    /**
     * Send the entire buffer. Returns false on partial / failed write.
     */
    bool send_all(std::string_view data);

    /**
     * Read until either `max_bytes` is hit or the peer closes. Useful
     * when the response length is bounded and known not to exceed
     * `max_bytes`. Returns the bytes received (possibly empty on close
     * with no payload).
     */
    std::string recv_until_close_or(std::size_t max_bytes);

    /**
     * Read until the buffer contains `delim` or `max_bytes` is hit.
     * Returns the buffered bytes (including the delimiter on success).
     * Empty on transport failure / timeout / max-bytes-hit-without-delim.
     * The caller can then drain bytes off the buffer with take_bytes().
     */
    std::string recv_until(std::string_view delim, std::size_t max_bytes);

    /**
     * Read exactly `n` bytes (drains them from the internal buffer if
     * present, otherwise reads from the socket until satisfied).
     * Returns fewer than `n` bytes only on transport failure.
     */
    std::string recv_exact(std::size_t n);

    /**
     * Close the socket if open. Idempotent.
     */
    void close();

    const std::string &last_error() const { return _last_err; }

  private:
    bool ensure_winsock();
    std::string drain_buffer(std::size_t n);
    bool fill_buffer_more(std::size_t hint);

    // Stored as void* to avoid leaking <winsock2.h> through this header
    // (SOCKET is uintptr_t on Windows).
    std::uintptr_t _sock = static_cast<std::uintptr_t>(-1);
    std::string _last_err;
    std::string _buf;  ///< unread bytes already pulled off the socket
  };

}  // namespace vtc::tcp
