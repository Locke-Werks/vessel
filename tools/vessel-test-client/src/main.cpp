// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

// vessel-test-client — CLI counterparty for the Vessel host's demand-bridge
// protocol. See ../README.md for the staged roadmap.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

#include "control.h"
#include "launch.h"
#include "pairing.h"
#include "rtsp.h"
#include "serverinfo.h"
#include "state.h"

namespace {

  struct cli_options_t {
    std::string host = "127.0.0.1";
    std::uint16_t port = 47989;        // HTTP base port
    std::string state_dir;
    int appid = 0;                     // for `launch`
    int run_seconds = 0;               // for `listen` / `respond`
    std::string respond_with;          // for `respond`
    std::uint8_t respond_reason = 0;
    bool show_help = false;
    bool show_version = false;
    std::string subcommand;
  };

  void print_help() {
    std::puts(
      "vessel-test-client — Vessel protocol validation tool\n"
      "\n"
      "Usage:\n"
      "  vessel-test-client [global-opts] <subcommand> [subcommand-opts]\n"
      "\n"
      "Global options:\n"
      "  --host <addr>          Host address (default 127.0.0.1)\n"
      "  --port <port>          HTTP base port on host (default 47989 = Apollo;\n"
      "                         48989 for a Vessel host on its default port shift).\n"
      "  --state-dir <path>     Where to persist creds (default %TEMP%/vessel-test-client)\n"
      "  --help, -h             This message\n"
      "  --version              Print version and exit\n"
      "\n"
      "Subcommands:\n"
      "  pair                   Pair with the host. One-time per state-dir.\n"
      "  serverinfo             GET /serverinfo via HTTPS mTLS (paired check).\n"
      "  launch [--appid N]     Start a streaming session. Persists session-url +\n"
      "                         rikey/rikeyid. WARNING: spins up SudoVDA + encoder.\n"
      "  rtsp                   Full RTSP handshake — OPTIONS, DESCRIBE, SETUP × 3,\n"
      "                         ANNOUNCE, PLAY. Lands x-vessel-general.featureFlags=1.\n"
      "  listen [--for N]       Open ENet control channel and print MIC_DEMAND_*\n"
      "                         frames. --for N stops after N seconds (default: until\n"
      "                         host disconnects).\n"
      "  respond <state>        Listen + on first MIC_DEMAND_START, send\n"
      "                         MIC_AVAIL_<state>. <state> is ready | degraded | none.\n"
      "                         Add --reason 0xNN to set the reason byte.\n"
    );
  }

  int parse_cli(int argc, char *argv[], cli_options_t &out) {
    for (int i = 1; i < argc; ++i) {
      std::string_view a = argv[i];

      auto next = [&]() -> const char * {
        if (i + 1 >= argc) {
          std::fprintf(stderr, "vessel-test-client: %.*s requires an argument\n",
                       static_cast<int>(a.size()), a.data());
          std::exit(2);
        }
        return argv[++i];
      };

      if (a == "--help" || a == "-h") {
        out.show_help = true;
      } else if (a == "--version") {
        out.show_version = true;
      } else if (a == "--host") {
        out.host = next();
      } else if (a == "--port") {
        out.port = static_cast<std::uint16_t>(std::atoi(next()));
      } else if (a == "--state-dir") {
        out.state_dir = next();
      } else if (a == "--appid") {
        out.appid = std::atoi(next());
      } else if (a == "--for") {
        out.run_seconds = std::atoi(next());
      } else if (a == "--reason") {
        out.respond_reason = static_cast<std::uint8_t>(std::strtoul(next(), nullptr, 0));
      } else if (a.starts_with("-")) {
        std::fprintf(stderr, "vessel-test-client: unknown flag: %.*s\n",
                     static_cast<int>(a.size()), a.data());
        return 2;
      } else if (out.subcommand.empty()) {
        out.subcommand = std::string(a);
      } else if (out.subcommand == "respond" && out.respond_with.empty()) {
        out.respond_with = std::string(a);
      } else {
        std::fprintf(stderr, "vessel-test-client: ignoring positional arg: %.*s\n",
                     static_cast<int>(a.size()), a.data());
      }
    }
    return 0;
  }

}  // namespace

int main(int argc, char *argv[]) {
  cli_options_t opts;
  if (int rc = parse_cli(argc, argv, opts); rc != 0) {
    return rc;
  }

  if (opts.show_version) {
    std::puts("vessel-test-client 0.0.9 (Stage 4/5 — ENet control channel + MIC_AVAIL_*)");
    return 0;
  }

  if (opts.show_help || opts.subcommand.empty()) {
    print_help();
    return 0;
  }

  if (opts.subcommand == "pair") {
    auto state = vtc::state::ensure(opts.state_dir);
    if (!state) return 70;
    vtc::pairing::config_t cfg {
      .host = opts.host,
      .port = opts.port,
      .state = *state,
    };
    auto result = vtc::pairing::run(cfg);
    std::printf("pair: %s (state-dir: %s)\n",
                vtc::pairing::describe(result),
                state->root.string().c_str());
    if (result == vtc::pairing::result_e::ok ||
        result == vtc::pairing::result_e::not_implemented_yet) return 0;
    return 1;
  }

  if (opts.subcommand == "serverinfo") {
    auto state = vtc::state::ensure(opts.state_dir);
    if (!state) return 70;
    vtc::serverinfo::config_t cfg {
      .host = opts.host,
      .port = opts.port,
      .state = *state,
    };
    auto result = vtc::serverinfo::run(cfg);
    std::printf("serverinfo: %s\n", vtc::serverinfo::describe(result));
    return result == vtc::serverinfo::result_e::ok ? 0 : 1;
  }

  if (opts.subcommand == "launch") {
    auto state = vtc::state::ensure(opts.state_dir);
    if (!state) return 70;
    vtc::launch::config_t cfg {
      .host = opts.host,
      .port = opts.port,
      .state = *state,
      .appid = opts.appid,
    };
    auto result = vtc::launch::run(cfg);
    std::printf("launch: %s\n", vtc::launch::describe(result));
    return result == vtc::launch::result_e::ok ? 0 : 1;
  }

  if (opts.subcommand == "rtsp") {
    auto state = vtc::state::ensure(opts.state_dir);
    if (!state) return 70;
    vtc::rtsp::config_t cfg {
      .host = opts.host,
      .port = opts.port,
      .state = *state,
    };
    auto result = vtc::rtsp::play_session(cfg);
    std::printf("rtsp play_session: %s\n", vtc::rtsp::describe(result));
    return result == vtc::rtsp::result_e::ok ? 0 : 1;
  }

  if (opts.subcommand == "listen" || opts.subcommand == "respond") {
    if (opts.subcommand == "respond" && opts.respond_with.empty()) {
      std::fprintf(stderr, "respond: missing <state> (ready | degraded | none)\n");
      return 2;
    }
    if (!opts.respond_with.empty() &&
        opts.respond_with != "ready" &&
        opts.respond_with != "degraded" &&
        opts.respond_with != "none") {
      std::fprintf(stderr, "respond: <state> must be ready, degraded, or none\n");
      return 2;
    }

    auto state = vtc::state::ensure(opts.state_dir);
    if (!state) return 70;
    vtc::control::config_t cfg {
      .host = opts.host,
      .port = opts.port,
      .state = *state,
      .run_seconds = opts.run_seconds,
      .respond_with = opts.respond_with,
      .respond_reason = opts.respond_reason,
    };
    auto result = vtc::control::listen(cfg);
    std::printf("%s: %s\n", opts.subcommand.c_str(),
                vtc::control::describe(result));
    return result == vtc::control::result_e::ok ? 0 : 1;
  }

  std::fprintf(stderr, "vessel-test-client: unknown subcommand: %s\n",
               opts.subcommand.c_str());
  return 2;
}
