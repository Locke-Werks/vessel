# Architecture

High-level component map and the fork-vs-vendor split. Updated as component boundaries change. Lives at the same layer as `BUILD_PLAN.md` (intent) and `docs/PROTOCOL.md` (wire format) — this doc describes **how the code is organized**.

---

## Component map

```
┌─────────────────────────────────────────────────────────────────┐
│  Windows host                                                   │
│                                                                 │
│  ┌──────────────┐    ┌──────────────┐    ┌──────────────────┐  │
│  │ Larynx       │───▶│ Control      │───▶│ ENet over UDP    │  │
│  │ (WASAPI      │    │ protocol     │    │ (encrypted)      │  │
│  │  monitor)    │    │ (stream.cpp) │    │                  │  │
│  └──────────────┘    └──────────────┘    └────────┬─────────┘  │
│                                                    │            │
│  ┌──────────────┐    ┌──────────────┐              │            │
│  │ Diaphragm    │◀───│ audio.cpp    │              │            │
│  │ (virtual mic │    │ (capture +   │              │            │
│  │  driver)     │    │  injection)  │              │            │
│  └──────────────┘    └──────────────┘              │            │
│                                                    ▼            │
│  ┌──────────────┐    ┌──────────────┐    ┌──────────────────┐  │
│  │ SudoVDA      │───▶│ video.cpp +  │───▶│ Video stream     │  │
│  │ (virtual     │    │ encoder      │    │ (RTP)            │  │
│  │  display)    │    │ (NVENC/QSV/  │    │                  │  │
│  └──────────────┘    │  AMF/SW)     │    └──────────────────┘  │
│                      └──────────────┘                           │
└─────────────────────────────────────────────────────────────────┘
                                   │
                                   ▼
┌─────────────────────────────────────────────────────────────────┐
│  Client (iPad / Mac / Linux / Windows)                          │
│                                                                 │
│  ┌──────────────────────┐    ┌──────────────────────┐          │
│  │ Vocal Cord           │◀──▶│ moonlight-common-c   │          │
│  │ (audio session       │    │ (control + media     │          │
│  │  orchestrator —      │    │  protocol)           │          │
│  │  iOS only)           │    │                      │          │
│  └──────────────────────┘    └──────────────────────┘          │
│                                                                 │
│  ┌──────────────────────┐    ┌──────────────────────┐          │
│  │ Quill                │    │ Spectrum             │          │
│  │ (Pencil → Wintab/    │    │ (ICC profile         │          │
│  │  Windows Ink — iOS)  │    │  transmission)       │          │
│  └──────────────────────┘    └──────────────────────┘          │
└─────────────────────────────────────────────────────────────────┘
```

The internal naming (Larynx, Diaphragm, Vocal Cord, Quill, Spectrum) lives in the codebase and architecture docs only. User-facing surfaces use plain language ("microphone passthrough," "stylus support," "color management").

---

## Fork-vs-vendor split

Vessel inherits a working streaming stack from Apollo (which inherits from Sunshine). To track upstream cleanly without losing the freedom to diverge, Vessel uses a **two-tier model**:

### Tier 1 — Vendored as submodule, untouched

These exist in the tree as git submodules. Pinned commits, periodically bumped, **never modified in-place**:

| Path | Origin | Purpose |
|------|--------|---------|
| `host/third_party/apollo_upstream/` | `ClassicOldSong/Apollo` | Reference snapshot of the upstream we forked. Used to diff future upstream changes against our `host/src/`. |
| `drivers/sudovda/` *(future)* | `VirtualDrivers/Virtual-Display-Driver` (or Apollo's bundled SudoVDA) | Virtual display driver. Consumed unmodified. |
| `host/third_party/apollo_upstream/third-party/moonlight-common-c/` *(initially)* | `ClassicOldSong/moonlight-common-c` (transitively, via Apollo) | Cross-platform protocol library used by the host's encoder framing. May be promoted to a Vessel-owned fork at `shared/moonlight-common-c/` once Phase 2 protocol changes land — see BUILD_PLAN.md §16 #5. |

### Tier 2 — Forked into our tree, owned

Source files copied out of Apollo into our paths once Phase 1.2 stage 2 lands. Subsequent changes are ours; we do not push back to upstream submodule, we do not pull from it automatically. To pick up an upstream improvement, **diff `host/third_party/apollo_upstream/<path>` against `host/src/<path>` and merge by hand**.

| Vessel path | Origin in Apollo | Reason it's forked |
|-------------|------------------|--------------------|
| `host/src/` | `apollo_upstream/src/` | Every productivity change touches this. Strip gaming code (Phase 1.3), add Larynx (Phase 2), add demand bridge protocol (Phase 2.3). |
| `host/cmake/` | `apollo_upstream/cmake/` | Build-config divergence (Specter Point branding metadata, Vessel signing certificate references, our installer chrome). |
| `host/CMakeLists.txt` | `apollo_upstream/CMakeLists.txt` | Top-level orchestration; project name / FQDN / publisher metadata change. |
| `host/src_assets/` | `apollo_upstream/src_assets/` | Embedded icons and brand assets — replaced with Specter Point. |
| `host/packaging/` | `apollo_upstream/packaging/` | NSIS installer chrome restyled to Specter Point (Phase 1.6). |
| `host/src/webui/` *(future)* | `apollo_upstream/src_assets/common/assets/web/` (or wherever Apollo's Vue lives) | Restyled to Specter Point portal register (Phase 1.4). |

### What stays vendored vs gets forked — the rule

- **If we modify it, fork it.** That includes all gaming-strip changes (Phase 1.3), all Specter Point UI work (Phase 1.4), all demand-bridge code (Phase 2.3), all encryption hardening (Phase 2.4).
- **If we depend on it but don't modify it, vendor it.** Apollo's `third-party/` submodules (boost wrappers, Simple-Web-Server, FEC libraries, codec headers) stay vendored; the build pulls them via the `apollo_upstream/` submodule path.
- **If we replace it entirely, write our own.** Diaphragm (new WDM driver, Phase 2.1) and Larynx (new WASAPI session monitor, Phase 2.3) are not forks of anything; they're net-new code under `drivers/diaphragm/` and `host/src/audio/demand_monitor.cpp`.

### Re-vendoring discipline

When we want to pick up upstream improvements:

1. `cd host/third_party/apollo_upstream && git fetch && git checkout <new-sha>`
2. Diff the relevant subtree: `git diff <old-sha>:src/audio.cpp <new-sha>:src/audio.cpp`
3. Manually merge interesting changes into `host/src/audio.cpp`
4. Run our test suite + manual smoke
5. Commit as `chore(host): rebase apollo_upstream to <new-sha>` with the merged-changes summary in the body
6. Update the submodule pointer at the project level

The discipline is identical for `docs/design/` (Specter Point) and any future `shared/moonlight-common-c/` fork. **No automated upstream pulls.** Every absorption is a deliberate decision.

---

## What lives where (current state)

```
vessel/
├── BUILD_PLAN.md                   ← intent + phase plan
├── README.md                       ← public-facing intro (lighter register)
├── LICENSE                         ← GPLv3
├── .gitignore, .gitattributes      ← repo hygiene
│
├── docs/
│   ├── CONVENTIONS.md              ← engineering style + commit rules
│   ├── ARCHITECTURE.md             ← this file
│   ├── design/                     ← Specter Point design system (vendored)
│   ├── private/                    ← (gitignored) outreach drafts, working notes
│   └── spike/                      ← (gitignored) Phase 0 writeups
│
├── host/
│   └── third_party/
│       └── apollo_upstream/        ← submodule, pinned to dd99a82 (Phase 0 walk SHA)
│
├── scripts/
│   └── add-license.sh              ← GPLv3 header tool with --check mode
│
└── spike/                          ← (gitignored) Phase 0 throwaway code
    ├── mic_watcher/                ← WASAPI session monitor harness
    ├── apollo_upstream/            ← shallow Apollo clone for the protocol walk
    └── moonlight-qt/               ← shallow Moonlight-qt clone for the protocol walk
```

After Phase 1.2 stage 3, the `host/` tree is populated:

```
host/
├── CMakeLists.txt                  ← top-level orchestrator (forked from Apollo)
├── LICENSE                         ← duplicate of root LICENSE — cmake expects it here
├── apollo.{ico,png,svg,icns}       ← Apollo branding placeholders, replaced in Phase 1.4 (Specter Point restyle)
├── package.json, vite.config.js    ← WebUI build (Vite + Vue)
├── package-lock.json               ← committed for reproducible WebUI builds
├── cmake/                          ← forked build config (find_package, target setup, packaging)
├── src/                            ← forked source (still mostly flat, Apollo's layout)
│   └── audio/                      ← Phase 2 audio components (subdir created Phase 2.3)
│       ├── demand_monitor.h        ← Larynx public interface
│       └── demand_monitor.cpp      ← Larynx WASAPI session watcher
├── src_assets/                     ← embedded assets (icons, shaders, etc.) — replaced/restyled in Phase 1.4
├── tests/                          ← test scaffold from Apollo
├── tools/                          ← sunshinesvc, audio-info helpers
├── third-party/                    ← Windows junction → host/third_party/apollo_upstream/third-party (gitignored, build-only)
└── third_party/
    └── apollo_upstream/            ← submodule, pinned at dd99a82
```

`clients/`, `drivers/`, `shared/`, `installer/`, `ci/` remain **not yet populated** — they land in Phase 2 / Phase 3 / Phase 5.

The `host/third-party` junction (Windows directory junction, gitignored) exists so Apollo's relative `third-party/...` cmake paths resolve from `host/` without us patching every reference. The actual content lives in the submodule.

---

## Build dependency layer

Apollo's documented Windows build path is **MSYS2 UCRT64 + MinGW-W64 + ninja**. Apollo's `cmake/dependencies/windows.cmake` hardcodes MinGW static-library naming (`libMinHook.a`), so MSVC + vcpkg requires a CMake patch to coexist — diverging from upstream day one is the wrong move for Phase 1.

Phase 1.2 stage 2 installed MSYS2 + the Apollo dep package set, then verified upstream Apollo from the submodule builds clean (after patching three real upstream bugs documented in `docs/spike/apollo_build_notes.md`).

Phase 1.2 stage 3 carved the source into `host/`. The same three permanent fixes are applied in `host/src/video.cpp` and `host/cmake/dependencies/common.cmake`. The submodule itself is reverted to its pristine pinned state and is reference-only.

To build from scratch on a fresh checkout:

```bash
# Inside MSYS2 UCRT64 shell (or bash with MSYSTEM=UCRT64)
cd host
cmake -B build -G Ninja -S . \
  -DCUDA_FAIL_ON_MISSING=OFF \
  -DBUILD_DOCS=OFF \
  -DBUILD_TESTS=OFF \
  -DCMAKE_BUILD_TYPE=Release
ninja -C build
# Output: build/sunshine.exe (~57 MB)
```

The host/third-party junction must exist before configure. On Windows:

```bash
cd host
cmd /c "mklink /J third-party third_party\apollo_upstream\third-party"
```

This is a one-time setup step on a fresh clone; the junction does not survive cross-OS checkouts.

---

## License-header policy for carved Apollo code

CONVENTIONS.md mandates the GPLv3 Vessel header on every first-party source file. The carved Apollo code in `host/src/` originally has no per-file headers (Apollo relies on the project-root LICENSE). For Phase 1.2 stage 3 the carved files keep their original state — adding Vessel headers en masse to ~50 unmodified Apollo files is overreach.

**Policy:** when we substantially modify a file in `host/src/` (Phase 1.3 strip, Phase 2 audio rework, etc.), we add the Vessel header at that point. Files we author from scratch (Larynx, future modules) get the header at creation. The CI license-check (Phase 1.5) skips files in `host/src/` initially via an exclusion list, removed gradually as files cross the modification threshold.

---

## Phase 2 progress (snapshot)

The demand bridge — Vessel's headline feature — is being built incrementally. Status as of this revision (Phase 2.3 host-side feature-complete; Phase 2.4 foundation in, wire integration pending):

| Component | File / area | State |
|-----------|-------------|-------|
| Demand bridge spec | `docs/AUDIO_DEMAND_SPEC.md` | ✅ written; the contract every Phase 2 implementation reads from |
| Larynx (WASAPI demand monitor) | `host/src/audio/demand_monitor.{h,cpp}` | ✅ wired into `main.cpp` startup; per-process transitions + 50 ms spec §4 debounce; reason codes 0x01 (cold start) and 0x02 (additive) emitted |
| Wire frame encoders | `host/src/stream.cpp` | ✅ MIC_DEMAND_START / STOP / HEARTBEAT (host→client), MIC_AVAIL_READY / DEGRADED / NONE (client→host) |
| Heartbeat | `host/src/stream.cpp` | ✅ emitted every `demand_bridge_heartbeat_ms` (default 5000, configurable [500, 60000]) while demand active |
| Late-joiner sync | `host/src/stream.cpp` | ✅ per-session `last_published_demand_state`; clients connecting mid-demand get the START on the next broadcast tick |
| No-mic suppression | `host/src/stream.cpp` | ✅ MIC_AVAIL_NONE latches `demand_suppressed_no_mic` for the session lifetime |
| Capability negotiation | `host/src/rtsp.cpp`, `host/src/stream.h` | ✅ `x-vessel-general.featureFlags` SDP attribute; `VESSEL_FF_AUDIO_DEMAND` (0x0001) gates emission to consenting clients only; legacy clients see no MIC_DEMAND_* frames |
| Filter config | `host/src/config.{h,cpp}`, `host/src/audio/demand_monitor.{h,cpp}` | ✅ `demand_bridge_enabled`, `demand_bridge_filter_mode` (none/whitelist/blacklist), `demand_bridge_filter` list per spec §8.1 |
| Latency harness | `host/src/audio/demand_monitor.cpp`, `host/src/stream.cpp` | ✅ `Larynx-detect-lat=` and `Larynx-emit-lat=` info-level log lines for spec §7 budget validation |
| Replay protection | `host/src/stream.cpp` | ✅ monotonic seq high-water mark on encrypted control frames; spec §6.5 |
| ChaCha20-Poly1305 + HKDF-SHA256 | `host/src/crypto.{h,cpp}`, `host/tests/unit/test_crypto.cpp` | ✅ primitives landed; RFC 7539 / RFC 5869 vectors + demand-bridge derivation golden verified in `test_crypto.cpp` |
| AEAD wire integration | `host/src/stream.cpp` | ⏳ apply ChaCha20-Poly1305 to demand-bridge frames specifically; gated on a future `CAP_AUDIO_AEAD` capability |
| Per-purpose key derivation at pairing | `host/src/nvhttp.cpp` (pairing path) | ⏳ HKDF with domain-separation `info` strings (`"vessel-demand-bridge-v1"`, etc.) |
| 24h key rotation | new control opcode | ⏳ |
| `docs/SECURITY.md` | `docs/SECURITY.md` | ✅ threat model written; updates inline with crypto / wire-format changes |
| Diaphragm (virtual mic driver) | `drivers/diaphragm/` | ⏳ — separate WDK project, not started |
| Bidirectional Opus pipeline | `host/src/audio/opus_pipeline.cpp` (new) + client | ⏳ — Phase 2.2 |
| Vocal Cord (iOS audio session orchestrator) | `clients/ios/Vessel/Audio/VocalCord.swift` | ⏳ — Phase 3 |

The internal naming (Larynx, Diaphragm, Vocal Cord, Quill, Spectrum) lives in the codebase, the spec, and this doc only. User-facing surfaces use plain language.

### Larynx public interface (current)

```cpp
namespace audio {
  enum class demand_state_e { idle, anticipating, active };

  struct demand_session_t {
    std::uint32_t pid;
    std::string process_name;   // lowercased exe basename, "" on lookup denial
    bool is_active;             // demand-debounced active (held >= 50 ms)
  };

  // Reason codes mirror MIC_DEMAND_START.reason_code (spec §3.1).
  constexpr std::uint8_t DEMAND_REASON_COLD_START = 0x01;
  constexpr std::uint8_t DEMAND_REASON_ADDITIVE   = 0x02;
  constexpr std::uint8_t DEMAND_REASON_RECOVERY   = 0x03;  // reserved; not yet emitted

  using demand_callback_t = std::function<void(
    demand_state_e,
    std::uint8_t reason_code,
    const std::vector<demand_session_t> &)>;

  struct demand_monitor_config_t {
    enum class filter_mode_e { none, whitelist, blacklist };
    filter_mode_e filter_mode {filter_mode_e::none};
    std::vector<std::string> filter;  // lowercase basenames
  };

  class demand_monitor_t {
   public:
    demand_monitor_t();
    ~demand_monitor_t();
    [[nodiscard]] bool start(demand_callback_t,
                              demand_monitor_config_t = {});
    void stop();
   private:
    struct impl;
    std::unique_ptr<impl> _impl;
  };
}
```

The callback fires from the monitor's COM apartment thread, not the caller's. It only reports `idle` ↔ `anticipating`; the `active` transition is owned by the wire layer once it sees `MIC_AVAIL_READY` from the client. State semantics match `docs/AUDIO_DEMAND_SPEC.md` §4.

`is_active` in the snapshot means *demand-debounced* active — a session that held WASAPI Active for at least the spec §4 50 ms debounce window. Probing apps that open and close capture inside that window produce no callback at all.

### Demand-bridge config surface (host)

The keys below live in `audio_t` (`host/src/config.h`) and are parsed from `sunshine.conf`. Defaults reproduce spec §8.1.

| Key | Type | Default | Effect |
|-----|------|---------|--------|
| `demand_bridge_enabled` | bool | `true` | `false` skips Larynx startup entirely; legacy virtual-mic-only path stays in effect |
| `demand_bridge_filter_mode` | string | `none` | `none` / `whitelist` / `blacklist` |
| `demand_bridge_filter` | list of strings | `[]` | Lowercased basenames matched case-insensitive against the captured process |
| `demand_bridge_heartbeat_ms` | int | `5000` | Heartbeat period; clamped at parse time to `[500, 60000]` |

## CI

GitHub Actions workflow at `.github/workflows/host-build.yml` configured to build `host/sunshine.exe` on Windows runner via MSYS2 UCRT64. **Currently paused** until the first `v*` tag — fires only on tag push or manual `workflow_dispatch`. Restore PR/main triggers + the `pull-requests: read` permission when v0.1.0 ships. License-header check job at `scripts/add-license.sh --check` is wired the same way; gates the build job via `needs:` when CI is back on.

## Test client (`tools/vessel-test-client/`)

Standalone CLI tool that talks the GameStream wire protocol to a Vessel host. Built independently of `host/`, same MSYS2 UCRT64 toolchain. Lives outside the host binary distribution and is never installed.

Stage progress (per its own `README.md` roadmap):

| Stage | What | State |
|-------|------|-------|
| 1     | Skeleton — cmake + arg parser | ✅ |
| 2a    | Pairing step 1 — `getservercert` round-trip + self-signed RSA-2048 client cert | ✅ |
| 2b    | Pairing steps 2–6 — PIN-derived AES-128, ECB challenges, RSA pairing-secret signing, HTTPS pairchallenge | ✅ |
| 3a    | `serverinfo` mTLS check — confirms pairing persisted server-side via `<PairStatus>` | ✅ |
| 3b    | `/launch` HTTPS — generates rikey/rikeyid, persists session-url for RTSP | ✅ |
| 3c    | RTSP `OPTIONS` — TCP plumbing via Winsock, message framing, status parse | ✅ |
| 3d    | RTSP `DESCRIBE` + `ANNOUNCE` — `x-vessel-general.featureFlags=1` lands on the wire | ✅ |
| 3e    | RTSP `SETUP` × 3 + `PLAY` — host's UDP control / audio / video listeners go live | ✅ |
| 4     | ENet control channel + AES-GCM frame decrypt + `MIC_DEMAND_*` parser | ⏳ deferred — needs vendored ENet linked + handshake + opcode dispatch (~1000 lines, multi-PR) |
| 5     | `MIC_AVAIL_READY` / `_DEGRADED` / `_NONE` send | ⏳ after Stage 4 |
| 6     | Drive Phase 2.4 wire validation | ⏳ after Stage 4 |

Subcommands wired through Stage 3e:

```
vessel-test-client pair                  # full pairing dance
vessel-test-client serverinfo            # mTLS sanity check
vessel-test-client launch [--appid N]    # /launch + persist rikey/rikeyid/session-url
vessel-test-client rtsp                  # OPTIONS+DESCRIBE+SETUP×3+ANNOUNCE+PLAY
```

State persisted to `<state-dir>` (default `%TEMP%/vessel-test-client/`):
`uniqueid`, `client-cert.pem`, `client-key.pem`, `salt`, `server-cert.pem`, `pin-key.bin`, `paired`, `rikey`, `rikeyid`, `session-url`.

The Stage 4 path is documented in `tools/vessel-test-client/README.md` for whoever picks it up next. Alternative for ground-truthing the demand bridge end-to-end without building a full ENet client: a real Moonlight build will log "unknown opcode 0x6010" when the host emits `MIC_DEMAND_START`, which is positive verification the host is wired correctly.

## Future revisions

This doc is updated whenever component boundaries change. Notable events that trigger a revision:

- Phase 2.4 wire integration of ChaCha20-Poly1305 + per-purpose HKDF keys + 24h rotation
- Phase 2.1 lands Diaphragm driver scaffolding
- Phase 2.2 lands the bidirectional Opus pipeline
- Phase 3 lands the iOS client (Vocal Cord, Quill, Spectrum become real)
- Any time a new submodule joins the tier-1 vendored set
- Any time the WebUI gets replaced by the companion-binary control panel (post-v1.0; see project memory)
- Test client Stage 4+ — the control-channel listener that actually reads `MIC_DEMAND_*` frames
- CI un-pause when v0.1.0 tags
- Test scaffolding wiring up — turns the CI build job into build-then-test
