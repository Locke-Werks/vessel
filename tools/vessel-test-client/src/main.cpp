// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

// vessel-test-client — minimal CLI counterparty for the Vessel host's
// demand-bridge protocol. See ../README.md for the staged roadmap; this
// file is the Stage 1 skeleton that establishes the project shape.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

#include "launch.h"
#include "pairing.h"
#include "rtsp.h"
#include "serverinfo.h"
#include "state.h"

namespace {

  struct cli_options_t {
    std::string host = "127.0.0.1";
    std::uint16_t port = 47989;        // Apollo / Sunshine HTTP base port
    std::string state_dir;             // Where to persist pairing creds across runs
    int appid = 0;                     // for `launch` subcommand
    bool show_help = false;
    bool show_version = false;
    std::string subcommand;            // pair | serverinfo | launch | listen | respond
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
      "  --port <port>          HTTP base port on host (default 47989 = Apollo / Sunshine;\n"
      "                         use 48989 for a Vessel host on its default port shift).\n"
      "                         The pairing dance steps 1-5 run on this port; step 6 uses\n"
      "                         the matching HTTPS port at base-5 (47984 / 48984).\n"
      "  --state-dir <path>     Where to persist pairing creds (default $TMPDIR/vessel-test-client)\n"
      "  --help, -h             This message\n"
      "  --version              Print version and exit\n"
      "\n"
      "Subcommands:\n"
      "  pair                   Pair with the host. One-time per state-dir.\n"
      "  serverinfo             GET /serverinfo over HTTPS using paired creds.\n"
      "                         Confirms pairing actually persisted server-side\n"
      "                         (look for PairStatus=1 in the output).\n"
      "  launch [--appid N]     Ask the host to start a streaming session.\n"
      "                         Generates rikey/rikeyid, persists session-url.\n"
      "                         Default appid=0 streams the desktop. WARNING:\n"
      "                         this kicks off SudoVDA + the encoder on the host.\n"
      "  rtsp                   RTSP OPTIONS + DESCRIBE + ANNOUNCE — lands\n"
      "                         x-vessel-general.featureFlags=1 on the wire.\n"
      "                         Stage 3e adds SETUP + PLAY.\n"
      "  listen                 Open the control channel and print MIC_DEMAND_*\n"
      "                         frames (Stage 4 — not yet implemented).\n"
      "  respond <state>        Send MIC_AVAIL_READY|DEGRADED|NONE\n"
      "                         (Stage 5 — not yet implemented).\n"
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
      } else if (a.starts_with("-")) {
        std::fprintf(stderr, "vessel-test-client: unknown flag: %.*s\n",
                     static_cast<int>(a.size()), a.data());
        return 2;
      } else if (out.subcommand.empty()) {
        out.subcommand = std::string(a);
      } else {
        // positional args after the subcommand land in argv for the
        // subcommand handler — Stage 1 has no handlers, so warn.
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
    std::puts("vessel-test-client 0.0.8 (Stage 3e — full RTSP handshake through PLAY)");
    return 0;
  }

  if (opts.show_help || opts.subcommand.empty()) {
    print_help();
    return 0;
  }

  if (opts.subcommand == "pair") {
    auto state = vtc::state::ensure(opts.state_dir);
    if (!state) return 70;  // EX_IOERR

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
        result == vtc::pairing::result_e::not_implemented_yet) {
      return 0;
    }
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
    // Stage 3d: full OPTIONS + DESCRIBE + ANNOUNCE on one persistent
    // connection. ANNOUNCE lands x-vessel-general.featureFlags=1 on
    // the wire so the host registers our cap bit on session_t.
    auto result = vtc::rtsp::play_session(cfg);
    std::printf("rtsp play_session: %s\n", vtc::rtsp::describe(result));
    return result == vtc::rtsp::result_e::ok ? 0 : 1;
  }

  if (opts.subcommand == "listen" || opts.subcommand == "respond") {
    std::fprintf(stderr,
                 "vessel-test-client: '%s' is Stage 4/5 — needs ENet linked\n"
                 "from host/third_party/apollo_upstream/third-party/moonlight-common-c/enet/\n"
                 "and the AES-GCM control-channel decrypt path. See\n"
                 "tools/vessel-test-client/README.md \"Stage 4 path\" for the\n"
                 "implementation outline.\n",
                 opts.subcommand.c_str());
    return 64;  // EX_USAGE
  }

  std::fprintf(stderr, "vessel-test-client: unknown subcommand: %s\n",
               opts.subcommand.c_str());
  return 2;
}
