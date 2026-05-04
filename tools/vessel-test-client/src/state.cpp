// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

#include "state.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace vtc::state {

  namespace fs = std::filesystem;

  namespace {
    fs::path default_root() {
#if defined(_WIN32)
      const char *t = std::getenv("TEMP");
      if (!t) t = std::getenv("TMP");
      if (!t) t = "C:/Temp";
#else
      const char *t = std::getenv("TMPDIR");
      if (!t) t = "/tmp";
#endif
      return fs::path(t) / "vessel-test-client";
    }
  }  // namespace

  std::optional<dir_t> ensure(const std::string &cli_override) {
    fs::path root = cli_override.empty() ? default_root() : fs::path(cli_override);

    std::error_code ec;
    fs::create_directories(root, ec);
    if (ec) {
      std::fprintf(stderr, "state: failed to create %s: %s\n",
                   root.string().c_str(), ec.message().c_str());
      return std::nullopt;
    }

    return dir_t {std::move(root)};
  }

  std::string read(const dir_t &dir, std::string_view name) {
    std::ifstream in(dir.root / std::string(name), std::ios::binary);
    if (!in) return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
  }

  bool write(const dir_t &dir, std::string_view name, std::string_view contents) {
    std::ofstream out(dir.root / std::string(name), std::ios::binary | std::ios::trunc);
    if (!out) {
      std::fprintf(stderr, "state: failed to open %s for write\n", std::string(name).c_str());
      return false;
    }
    out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    return out.good();
  }

}  // namespace vtc::state
