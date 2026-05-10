// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

#include "tcp.h"

#include <cstdio>
#include <cstring>

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

namespace vtc::tcp {

  namespace {
    bool g_winsock_inited = false;

    std::string winsock_err(int err) {
      char buf[256] = {0};
      FormatMessageA(
        FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, static_cast<DWORD>(err),
        MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        buf, sizeof(buf), nullptr);
      // Strip trailing newlines that FormatMessage likes to add.
      std::size_t n = std::strlen(buf);
      while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r' || buf[n - 1] == ' ')) {
        buf[--n] = '\0';
      }
      return std::string(buf);
    }
  }  // namespace

  bool client_t::ensure_winsock() {
    if (g_winsock_inited) return true;
    WSADATA d {};
    if (WSAStartup(MAKEWORD(2, 2), &d) != 0) {
      _last_err = "WSAStartup failed";
      return false;
    }
    g_winsock_inited = true;
    return true;
  }

  client_t::~client_t() {
    close();
  }

  bool client_t::connect(const std::string &host, std::uint16_t port) {
    if (!ensure_winsock()) return false;

    addrinfo hints {};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    char port_str[16];
    std::snprintf(port_str, sizeof(port_str), "%u", port);

    addrinfo *result = nullptr;
    int rc = getaddrinfo(host.c_str(), port_str, &hints, &result);
    if (rc != 0) {
      _last_err = "getaddrinfo: " + winsock_err(rc);
      return false;
    }

    SOCKET s = INVALID_SOCKET;
    for (auto *p = result; p; p = p->ai_next) {
      s = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
      if (s == INVALID_SOCKET) continue;
      if (::connect(s, p->ai_addr, static_cast<int>(p->ai_addrlen)) == 0) break;
      closesocket(s);
      s = INVALID_SOCKET;
    }
    freeaddrinfo(result);

    if (s == INVALID_SOCKET) {
      _last_err = "connect: " + winsock_err(WSAGetLastError());
      return false;
    }

    // 30-second send + receive timeout. Apollo's RTSP server is
    // effectively local; if anything takes longer we want to fail
    // visibly rather than block the test client forever.
    DWORD timeout_ms = 30000;
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO,
                reinterpret_cast<const char *>(&timeout_ms), sizeof(timeout_ms));
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO,
                reinterpret_cast<const char *>(&timeout_ms), sizeof(timeout_ms));

    _sock = static_cast<std::uintptr_t>(s);
    return true;
  }

  bool client_t::send_all(std::string_view data) {
    if (_sock == static_cast<std::uintptr_t>(-1)) {
      _last_err = "send: socket not open";
      return false;
    }
    SOCKET s = static_cast<SOCKET>(_sock);
    std::size_t sent = 0;
    while (sent < data.size()) {
      int n = ::send(s, data.data() + sent,
                       static_cast<int>(data.size() - sent), 0);
      if (n == SOCKET_ERROR) {
        _last_err = "send: " + winsock_err(WSAGetLastError());
        return false;
      }
      sent += static_cast<std::size_t>(n);
    }
    return true;
  }

  std::string client_t::recv_until_close_or(std::size_t max_bytes) {
    if (_sock == static_cast<std::uintptr_t>(-1)) {
      _last_err = "recv: socket not open";
      return {};
    }
    SOCKET s = static_cast<SOCKET>(_sock);
    std::string out = std::move(_buf);
    _buf.clear();
    out.reserve(std::min<std::size_t>(max_bytes, 8192));

    char buf[4096];
    while (out.size() < max_bytes) {
      int n = recv(s, buf,
                    static_cast<int>(std::min<std::size_t>(sizeof(buf), max_bytes - out.size())),
                    0);
      if (n == 0) break;  // peer closed, clean
      if (n == SOCKET_ERROR) {
        int err = WSAGetLastError();
        // Treat receive timeout as graceful close — the host's RTSP
        // server replies and waits for the next message; on a single
        // round-trip we hit timeout after the response arrives.
        if (err == WSAETIMEDOUT) break;
        _last_err = "recv: " + winsock_err(err);
        return out;
      }
      out.append(buf, static_cast<std::size_t>(n));
    }
    return out;
  }

  bool client_t::fill_buffer_more(std::size_t hint) {
    SOCKET s = static_cast<SOCKET>(_sock);
    char buf[4096];
    int want = static_cast<int>(std::min<std::size_t>(sizeof(buf), std::max<std::size_t>(hint, 1024)));
    int n = recv(s, buf, want, 0);
    if (n == 0) {
      _last_err = "recv: peer closed before message complete";
      return false;
    }
    if (n == SOCKET_ERROR) {
      _last_err = "recv: " + winsock_err(WSAGetLastError());
      return false;
    }
    _buf.append(buf, static_cast<std::size_t>(n));
    return true;
  }

  std::string client_t::drain_buffer(std::size_t n) {
    if (n > _buf.size()) n = _buf.size();
    std::string out(_buf.data(), n);
    _buf.erase(0, n);
    return out;
  }

  std::string client_t::recv_until(std::string_view delim, std::size_t max_bytes) {
    if (_sock == static_cast<std::uintptr_t>(-1)) {
      _last_err = "recv: socket not open";
      return {};
    }
    while (true) {
      auto pos = _buf.find(delim);
      if (pos != std::string::npos) {
        return drain_buffer(pos + delim.size());
      }
      if (_buf.size() >= max_bytes) {
        _last_err = "recv: delimiter not found within max_bytes";
        return {};
      }
      if (!fill_buffer_more(max_bytes - _buf.size())) {
        return {};
      }
    }
  }

  std::string client_t::recv_exact(std::size_t n) {
    if (_sock == static_cast<std::uintptr_t>(-1)) {
      _last_err = "recv: socket not open";
      return {};
    }
    while (_buf.size() < n) {
      if (!fill_buffer_more(n - _buf.size())) {
        return {};
      }
    }
    return drain_buffer(n);
  }

  void client_t::close() {
    if (_sock != static_cast<std::uintptr_t>(-1)) {
      shutdown(static_cast<SOCKET>(_sock), SD_BOTH);
      closesocket(static_cast<SOCKET>(_sock));
      _sock = static_cast<std::uintptr_t>(-1);
    }
  }

}  // namespace vtc::tcp
