# Vessel — Build Plan

> Productivity-first remote desktop. Inherits the Sunshine/Moonlight low-latency streaming pipeline; rebuilds the input, audio, and peripheral layer around how people actually work.

---

## 1. Project Charter

### Thesis

Vessel is a self-hosted remote desktop platform for productivity workloads. It inherits the streaming pipeline that the Sunshine/Apollo lineage proved out for gaming — sub-frame latency, hardware-accelerated HEVC/AV1, HDR, high refresh rates, virtual displays via SudoVDA — and rebuilds the input, audio, and peripheral layer around the assumption that the user is working, not gaming.

The defining feature is **demand-aware bidirectional audio**. When a host application opens a microphone, the host signals the iPad client, which brings up a high-quality capture route on the user's AirPods without disturbing playback. Both directions stay full-fidelity at once: stereo LC3 out, high-quality LC3 mic in. No profile switch, no quality collapse — Bluetooth LE Audio carries both streams simultaneously. No other remote desktop protocol carries this demand signal; LE Audio is what makes acting on it free. The iPad already knows how to keep both streams live — Vessel is the wire that tells it when.

This rides Apple's `bluetoothHighQualityRecording` audio-session path (iPadOS 26+), and the scope is deliberate: **iPad client, AirPods, LE Audio — no fallback.** A client that can't bring up a high-quality capture route reports no mic for the session and the host falls back to its local mic or silence; the client never drops to narrowband HFP. iPhone is out of scope on purpose — CallKit-aware apps don't get LE Audio routing there, which would reintroduce exactly the compromise this design exists to avoid.

### Differentiators (the wedge)

1. **Demand-aware audio** with bidirectional, encrypted, per-client-keyed transport
2. **Native iPad client** built for productivity — trackpad, hardware keyboard, Apple Pencil → Wintab/Windows Ink passthrough, color profile awareness
3. **Sharp, opinionated UX** in the Specter Point design language — cinematic registration, dense product portal, no gaming chrome
4. **Self-hosted only.** No cloud. No accounts. No telemetry. Pairs once, runs forever.

### Non-goals (do not build these without explicit direction)

- Game streaming features: gamepad emulation, rumble passthrough, gyro mouse, Steam integration, on-screen touch controllers
- Cloud orchestration, account systems, subscription tiers, billing
- Telemetry, analytics, crash reporting (zero, period — opt-in or otherwise)
- Per-app launching (apps.json model). Productivity users want "the desktop," not "this app." Defer reshaping until Phase 4.
- Mobile-style OSD overlays designed for game streaming
- iPhone client. CallKit-aware apps don't get LE Audio routing on iPhone, which breaks the demand-audio model. iPad-only is a design constraint, not a backlog item.

### License

GPLv3. Matches Sunshine/Moonlight upstream. Header on every first-party source file:

```
// Vessel — productivity remote desktop
// Copyright (C) <year> Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.
```

### Stack

- **Host (Windows):** C++17, building on Apollo's foundation
- **Drivers:** C/C++ (WDM/KMDF for Diaphragm virtual mic; SudoVDA inherited as-is)
- **iOS client:** Objective-C / Objective-C++ (forked from Artemis)
- **Desktop client:** C++ / Qt (forked from Moonlight-qt)
- **WebUI:** Apollo's existing Vue stack, restyled to Specter Point language
- **Build:** CMake (host/desktop), Xcode (iOS), MSBuild + WDK (drivers)
- **CI:** GitHub Actions — Windows runners for host/desktop/drivers, macOS runners for iOS
- **Signing:** Azure Trusted Signing under Specter Point Intelligence LLC for Windows binaries; Apple Developer account under Locke Werks for iOS

### Brand surfaces

Every surface inherits the Specter Point design language. References are in `docs/design/` (a copy of the design handoff lives here for the project — see §11).

- WebUI (host control panel) → portal register (sticky sidebar, dense data, sharp cards)
- Marketing site / GitHub README → marketing register (cinematic, scan lines, denial-as-claim copy)
- iOS client → portal register, adapted for touch
- Desktop client → portal register
- Installer chrome → minimal portal register

---

## 2. Repo Layout (Monorepo)

```
vessel/
├── README.md                          ← public-facing, marketing register
├── BUILD_PLAN.md                      ← this file
├── LICENSE                            ← GPLv3
├── CHANGELOG.md
├── .gitignore
├── .gitattributes
├── .editorconfig
├── .clang-format                      ← C++ style baseline
├── CMakeLists.txt                     ← top-level orchestrator
│
├── docs/
│   ├── CONVENTIONS.md                 ← engineering conventions (committed)
│   ├── PROTOCOL.md                    ← wire format spec, including new control messages
│   ├── AUDIO_DEMAND_SPEC.md           ← the demand-bridge state machine and protocol
│   ├── DRIVER_NOTES.md                ← Diaphragm dev notes, signing, WDK setup
│   ├── IOS_AUDIO_SESSION.md           ← AVAudioSession orchestration spec
│   ├── ARCHITECTURE.md                ← high-level component diagram and dataflow
│   └── design/                        ← Specter Point design handoff (vendored)
│       ├── README.md
│       ├── COMPONENTS.md
│       ├── VOICE.md
│       ├── tokens/
│       ├── specimens/
│       ├── ui_kits/
│       └── assets/
│
├── host/                              ← Windows host service (Apollo fork)
│   ├── CMakeLists.txt
│   ├── src/
│   │   ├── main.cpp
│   │   ├── audio/                     ← rebuilt audio pipeline (Phase 2)
│   │   │   ├── capture.cpp            ← virtual speaker capture (host → client)
│   │   │   ├── playback.cpp           ← Diaphragm injection (client → host)
│   │   │   ├── demand_monitor.cpp     ← WASAPI session watcher (Larynx)
│   │   │   └── opus_pipeline.cpp
│   │   ├── protocol/                  ← extended control protocol
│   │   │   ├── messages.h             ← MIC_DEMAND_*, CAP_AUDIO_DEMAND
│   │   │   ├── negotiation.cpp
│   │   │   └── encryption.cpp         ← AEAD per-client keying
│   │   ├── video/                     ← inherited from Apollo, minimal changes
│   │   ├── input/                     ← keyboard/mouse/pencil; gamepad gutted
│   │   ├── display/                   ← SudoVDA integration (inherited)
│   │   └── webui/                     ← Specter Point-restyled config UI
│   ├── third_party/
│   │   └── apollo_upstream/           ← submodule, vendored bits we don't fork
│   └── tests/
│
├── drivers/
│   ├── diaphragm/                     ← virtual mic driver (Phase 2)
│   │   ├── CMakeLists.txt
│   │   ├── src/
│   │   ├── inf/
│   │   ├── signing/                   ← signing pipeline scripts
│   │   └── tests/
│   └── sudovda/                       ← submodule of upstream
│
├── clients/
│   ├── ios/                           ← Artemis fork, productivity-coded
│   │   ├── Vessel.xcodeproj
│   │   ├── Vessel/
│   │   │   ├── Audio/                 ← AVAudioSession orchestrator
│   │   │   ├── Input/                 ← trackpad, keyboard, Pencil
│   │   │   ├── Network/               ← protocol client
│   │   │   ├── UI/                    ← Specter Point design system
│   │   │   └── Resources/
│   │   └── Tests/
│   │
│   └── desktop/                       ← Moonlight-qt fork
│       ├── CMakeLists.txt
│       ├── src/
│       └── resources/
│
├── shared/                            ← cross-component code
│   ├── protocol/                      ← canonical message definitions (header-only)
│   │   ├── messages.h
│   │   └── codec_ids.h
│   └── crypto/                        ← shared crypto primitives
│
├── installer/
│   ├── windows/                       ← WiX or NSIS, Specter Point chrome
│   └── ios/                           ← TestFlight + App Store artifacts
│
├── ci/
│   ├── github-actions/
│   │   ├── host-build.yml
│   │   ├── ios-build.yml
│   │   ├── driver-build.yml
│   │   └── release.yml
│   └── scripts/
│
└── scripts/
    ├── bootstrap.sh                   ← clone, init submodules, fetch deps
    ├── format.sh                      ← run clang-format across the tree
    └── verify-clean.sh                ← pre-commit hygiene check
```

### Submodule strategy

Three things are vendored as submodules, not forked into the tree:

- `host/third_party/apollo_upstream` — pinned Apollo commit. We rebase changes from upstream into our `host/src/` rather than maintaining a divergent fork inside the submodule.
- `drivers/sudovda` — used as-is. We don't touch it.
- Apollo's WebUI Vue components we keep — vendored separately under `host/src/webui/vendored/` with a clear divider from our restyled components.

---

## 3. Phase 0 — Spike (1–2 weeks)

**Goal:** prove the demand signal works end-to-end before committing to the fork.

### Concrete tasks

| # | Task | Deliverable |
|---|------|-------------|
| 0.1 | Clone Apollo locally (no fork yet, just a working copy) | Local clone, builds clean on a clean Windows VM |
| 0.2 | Walk Apollo's control channel code. Map every message type, every handler, every place a new message could be inserted | `docs/spike/apollo_protocol_map.md` (private, not committed to public repo) |
| 0.3 | Hack a single new control message into Apollo's protocol — `0xFF` opcode, payload "MIC_DEMAND_TEST" | Local Apollo build with the new opcode |
| 0.4 | Fork Moonlight-qt locally, add matching message handler that logs receipt | Local Moonlight-qt build that prints a line when the host fires the test message |
| 0.5 | Build a minimal WASAPI session monitor in a standalone C++ harness using `IAudioSessionManager2` and `IAudioSessionNotification`. Fire a callback whenever any process opens the default capture endpoint | Standalone `mic_watcher.exe` that prints session events to stdout |
| 0.6 | Wire `mic_watcher` into the hacked Apollo build. Mic open → fire test message → Moonlight-qt logs it | End-to-end demo: open Voice Recorder on host, see the message arrive on the client |
| 0.7 | Measure latency: mic-open-event → message-received-on-client | Latency report. Target <100ms p95 |
| 0.8 | Walk Artemis's iOS source. Same exercise as 0.2 — map the protocol layer and identify the file we'd modify | `docs/spike/artemis_protocol_map.md` (private) |

### Pass criteria

- The new opcode roundtrips cleanly. No protocol corruption, no session resets.
- p95 latency under 100ms.
- Apollo's protocol layer turns out to be extensible enough that the work in Phases 1–3 looks tractable.
- Artemis's iOS source is in a state where forking and stripping is reasonable, OR we have enough information to commit to Moonlight-iOS instead.

### Kill criteria

- Apollo's protocol is too entangled to extend without rewriting half of it. (Reconsider whether this is a fork or a from-scratch protocol on top of inherited primitives.)
- WASAPI session events are unreliable or carry insufficient information. (Reconsider whether the demand bridge is the right abstraction at all.)
- Artemis turns out to be effectively abandoned and Moonlight-iOS is also missing critical productivity primitives we'd need. (Reconsider iOS strategy entirely.)

### Time budget

20–30 hours of evenings. Stop and reassess if it's eating more than that.

### Deliverables back to the plan

A go/no-go decision and three pieces of writing:
1. The protocol map for Apollo
2. The protocol map for Artemis (or Moonlight-iOS, if we pivot)
3. A latency report

If go, proceed to Phase 1. If no-go, this build plan gets revised before any public fork is created.

---

## 4. Phase 1 — Fork & Foundation (4–6 weeks)

**Goal:** Vessel exists as a real project. Builds, signs, releases. No new features yet.

### Tasks

#### 1.1 Initialize the repo

- Create `Locke-Werks/vessel` on GitHub. **Private through Phase 1/2/3.** Flips public at first external binary distribution — App Store submission for iOS, first external installer drop for Windows. Solo developer and solo TestFlight tester until that point.
- Push initial commit: this build plan, the LICENSE, the README scaffold (in marketing register), the design handoff vendored under `docs/design/`.
- Branch model: `main` is always-releasable; feature work happens on `feat/<short-name>` branches; integration via PR with squash merge.

#### 1.2 Fork Apollo into `host/`

- `git submodule add` Apollo upstream at the pinned commit identified in Phase 0
- Copy the relevant source paths from Apollo into `host/src/`. The split between "vendored upstream we leave alone" and "forked code we own" is documented in `docs/ARCHITECTURE.md`.
- Verify the host builds via the existing CMake config, with our top-level `CMakeLists.txt` orchestrating.

#### 1.3 Strip the gaming layer

In order, with a separate PR per concern:

- Remove gamepad emulation (`ViGEm` integration, gamepad enumeration, mapping UIs)
- Remove rumble passthrough
- Remove gyro mouse handling
- Remove on-screen touch controller pipeline
- Remove Steam-specific shortcuts and Steam Streaming Speakers integration
- Remove `apps.json` launcher pipeline (keep the desktop session model only — defer reshape to Phase 4)
- Sweep the WebUI for gaming-coded language and gut the affordances tied to removed features

After each PR: smoke test the host with a Moonlight-qt client to confirm desktop streaming still works.

#### 1.4 Restyle the WebUI to the Specter Point portal register

- Replace the existing color tokens with Specter Point tokens (`docs/design/tokens/`)
- Apply the type system: Chakra Petch + Outfit, with the eyebrow + H2 pattern on every section
- Apply the sharp-corner rule everywhere (`border-radius: 2px`)
- Apply the red-glow shadow rule, kill all neutral drop shadows
- Replace icons with `lucide-react` (or lucide SVGs inline if React isn't already in play)
- Sidebar navigation in the portal pattern (260px sticky, group labels, active = red-tinted pill)
- Sweep all copy through the Specter Point voice rules (`docs/design/VOICE.md`): no exclamation points, no emoji, denial-as-claim where appropriate

#### 1.5 CI/CD

- GitHub Actions workflow for host: build, lint, unit test, package
- Code signing wired to Azure Trusted Signing under Specter Point Intelligence LLC. Cert reference, not the cert itself, in CI secrets.
- Release workflow: tag `vX.Y.Z` triggers a signed Windows installer artifact attached to the GitHub release
- Branch protection on `main`: required reviews, required status checks, no force-push

#### 1.6 Installer

- WiX or NSIS — pick in the spike's follow-up. Apollo uses NSIS; matching keeps the install/uninstall behavior consistent for users coming from Apollo.
- Installer chrome restyled to Specter Point: black background, red accent, Chakra Petch headings, sharp corners, no rounded buttons
- Service registration as `vessel-host` (not `sunshine` or `apollo`)
- Default port unchanged (47984/47989/47990) for protocol compatibility with existing Moonlight-qt during Phase 1

#### 1.7 Ship v0.1.0

- A signed Windows installer that installs the host service, starts it, exposes the restyled WebUI
- Streams a desktop session to a stock Moonlight-qt client at full quality
- No new features yet. The point is proving the fork is alive and the release pipeline works.

### Phase 1 exit criteria

- v0.1.0 ships with signed installer
- WebUI is unmistakably Specter Point on first glance
- A new contributor could clone the repo and build the host on their own machine following only `docs/CONVENTIONS.md`
- CI is green on main; releases are reproducible

---

## 5. Phase 2 — Audio Pipeline (6–10 weeks)

**Goal:** the actual differentiator. Bidirectional audio with the demand bridge.

This is the meatiest phase. Driver development is unforgiving. Budget 10 weeks; hope for 6.

### 2.1 Diaphragm — virtual microphone driver

A standalone driver project at `drivers/diaphragm/`. Open-source under GPLv3. Could be useful to other projects independently of Vessel; we should treat it that way (clean public API, documented contract).

**Architecture:**
- WDM/KMDF driver, modern Windows audio stack (Audio Engine + AVStream)
- Exposes a virtual capture endpoint named `Vessel Microphone` (canonical) and optionally `Vessel Microphone N` for multi-client
- Per-client instance: each Vessel session can spin up its own endpoint instance, key-separated
- Format: 48kHz, 16/24/32-bit float, mono and stereo modes negotiated at session start
- IPC from user-mode host service to driver: ring buffer in shared memory, lock-free SPSC

**Tasks:**
- 2.1.1 Set up WDK/EWDK build environment in CI
- 2.1.2 Skeleton driver: registers, loads, exposes a static-silence endpoint
- 2.1.3 IPC layer: shared memory ring buffer, host-service-side producer
- 2.1.4 Format negotiation
- 2.1.5 Multi-instance support
- 2.1.6 Code signing pipeline (test signing for dev, Azure Trusted Signing for releases)
- 2.1.7 Smoke test on Windows 10 22H2, Windows 11 23H2, Windows 11 24H2
- 2.1.8 Ship Diaphragm v0.1.0 as its own GitHub release (decoupled from Vessel)

**Kill criterion:** if WDK signing through Azure Trusted Signing turns out to require dance steps we can't automate (e.g., manual portal submissions per build), reconsider — there are alternatives (cross-signing, EV cert, Microsoft attestation signing) but each has its own pain.

### 2.2 Bidirectional Opus pipeline

**Host → client (existing, mostly inherited):**
- Apollo's existing virtual speaker capture
- Opus encode at 48kHz stereo, 96–192 kbps depending on client capability
- Existing transport in Apollo's audio stream

**Client → host (new):**
- iOS / desktop client captures from its OS audio session
- Opus encode at 48kHz, mono or stereo per negotiation
- New transport stream multiplexed alongside existing audio
- AEAD encryption (ChaCha20-Poly1305) with per-client keys derived from pairing

**Tasks:**
- 2.2.1 Define the wire format for client→host audio stream (`docs/PROTOCOL.md`)
- 2.2.2 Per-client key derivation (extends Apollo's pairing handshake)
- 2.2.3 AEAD frame structure: nonce + ciphertext + auth tag
- 2.2.4 Host: receive, decrypt, decode, inject into Diaphragm endpoint
- 2.2.5 Client (desktop first): capture, encode, encrypt, transmit
- 2.2.6 Reconnect / packet loss handling: silence frames during gap, never inject stale audio

### 2.3 Demand bridge — the headline feature

This is what no one else has.

**Host side (Larynx — host service component):**
- WASAPI `IAudioSessionManager2::RegisterSessionNotification` for the default capture endpoint
- Per-process tracking: which PIDs currently hold an active mic session
- Configurable filter:
  - Default: fire `MIC_DEMAND_START` on any non-empty session set, `MIC_DEMAND_STOP` on empty
  - Optional: per-process whitelist (only fire for Oracle, Teams, Zoom, etc.)
  - Optional: per-process blacklist (suppress for known noisy daemons)
- Heartbeat every 5 seconds while demand is active, so a dropped client gets a definitive state on reconnect
- Fail-safe: if the session monitor crashes or stalls, host fires `MIC_DEMAND_STOP` and stops sending heartbeats, so the client releases the capture route and returns to playback-only automatically

**Protocol (extends `docs/PROTOCOL.md`):**

```
CAP_AUDIO_DEMAND      capability flag, negotiated at handshake
                      both sides set it = demand bridge active

MIC_DEMAND_START      host → client: any process opened default capture
  payload: { reason_code: u8, process_count: u8 }

MIC_DEMAND_STOP       host → client: all capture sessions closed
  payload: {}

MIC_DEMAND_HEARTBEAT  host → client: still want mic, every 5s
  payload: { active_for_ms: u32 }

MIC_AVAIL_READY       client → host: I've reconfigured for capture, send away
  payload: { sample_rate: u32, channels: u8 }

MIC_AVAIL_DEGRADED    client → host: I can't bring up a capture route right now
  payload: { reason_code: u8 }

MIC_AVAIL_NONE        client → host: I don't have a mic at all (e.g. tablet w/o mic)
  payload: {}
```

**Tasks:**
- 2.3.1 Larynx WASAPI monitor implementation
- 2.3.2 Protocol message encode/decode in `shared/protocol/`
- 2.3.3 Capability negotiation at session handshake
- 2.3.4 Host-side state machine: idle → demand_active → demand_pending_ack → streaming
- 2.3.5 Configurable filter UI in WebUI (whitelist/blacklist per process)
- 2.3.6 Heartbeat + reconnect handling
- 2.3.7 Desktop client implementation (validate the protocol on a desktop client first — see §6 Phase 3 for iOS)

### 2.4 Encryption hardening

The thing ClassicOldSong wouldn't merge: do it right.

- ChaCha20-Poly1305 AEAD on every audio frame (both directions)
- Per-client keys derived during pairing via HKDF from the existing pairing secret
- Key rotation every 24 hours of session uptime, signaled via control channel
- Replay protection: nonce monotonically increases, receiver tracks high-water mark
- Document the threat model in `docs/SECURITY.md`

### Phase 2 exit criteria

- Diaphragm driver signs, installs, exposes a virtual mic endpoint
- A desktop Moonlight-derived client can capture local mic, transmit to host, and have it appear in Diaphragm
- Demand bridge fires correctly: open Voice Recorder on host, client logs the START, close it, client logs the STOP
- All audio paths are AEAD-encrypted and key-separated per client
- Multi-client smoke test: two clients connected simultaneously, each to its own Diaphragm instance, no cross-talk

---

## 6. Phase 3 — iOS Client (10–14 weeks)

**Goal:** the Vessel experience that makes it feel like a different product.

### 3.1 Fork Moonlight-iOS

- Decision: `moonlight-stream/moonlight-ios` as the base. ClassicOldSong has no iOS fork; "Artemis-iOS" on the App Store is a separate closed-source paid app from a third party. Confirmed in Phase 0.8 (`docs/spike/artemis_protocol_map.md`).
- Create `clients/ios/` from `moonlight-stream/moonlight-ios`
- Bring up Xcode project, signing under Locke Werks Apple Developer account
- TestFlight pipeline wired in CI
- First TestFlight build: rebranded Moonlight-iOS (Vessel name, Specter Point splash, no functional changes) — proves the build/sign/deliver pipeline works

### 3.2 Strip gaming UX

- Remove on-screen gamepad widget system
- Remove gyro mouse mapping UI
- Remove gamepad layout editor
- Remove stream-discovery UI elements designed for game library browsing
- Replace the "stream picker" with a single-host pairing flow (you connect to *your* Vessel host, not a list of game hosts)

### 3.3 Audio session orchestrator (the headline feature)

The thing that makes AirPods Just Work.

**State machine (full spec in `docs/IOS_AUDIO_SESSION.md`):**

```
INACTIVE
  ↓ (session start)
PLAYBACK              ← AVAudioSession category .playback, mode .default
  ↑                     iPad routes stereo LC3 to AirPods over LE Audio, full fidelity
  | (MIC_DEMAND_STOP)
  ↓ (MIC_DEMAND_START)
PLAY_AND_RECORD       ← .playAndRecord + option .bluetoothHighQualityRecording
                        iPad opens an LC3 capture route over LE Audio
                        Playback stays full-fidelity stereo — no profile switch
                        Capture starts, MIC_AVAIL_READY sent
```

**Apple-specific details:**
- `.playAndRecord` with the `.bluetoothHighQualityRecording` category option (iPadOS 26+) keeps AirPods on LE Audio for capture instead of collapsing to HFP — this is the call that makes the feature work
- Deliberately do **not** set `.allowBluetoothHFP`: with no HFP fallback option present, a route that can't do high-quality capture yields no Bluetooth input, and the client reports `MIC_AVAIL_DEGRADED` rather than transmitting narrowband audio
- `.defaultToSpeaker` if no headphones connected, so iPad speakers/mic handle the session
- Listen for `AVAudioSession.routeChangeNotification` and re-evaluate on hardware changes (AirPods connect/disconnect mid-session)
- On `MIC_DEMAND_STOP`, deactivate with `.notifyOthersOnDeactivation` — releases the capture route cleanly; stereo playback continues
- Detect high-quality availability from the activated input format (sample rate / route port type) and report the negotiated rate in `MIC_AVAIL_READY`; iPadOS 26 exposes no direct "hi-fi active" query, so confirming this is a Phase 3.3 validation item
- Background audio entitlement required (we are streaming audio in the background); document the App Review justification clearly

**Tasks:**
- 3.3.1 Audio session controller class with the state machine above
- 3.3.2 Bind to protocol messages: `MIC_DEMAND_START` triggers transition, etc.
- 3.3.3 Microphone capture pipeline (AVAudioEngine), Opus encode, AEAD encrypt, transmit
- 3.3.4 Route change handling — graceful response when AirPods drop or a wired mic is plugged in mid-session
- 3.3.5 `MIC_AVAIL_DEGRADED` path — when a high-quality capture route can't be brought up (pre-26 OS, non-LE-Audio output, mic busy, permission denied), signal cleanly so the host falls back to host-local mic if available. There is no HFP fallback on the client; degraded means no client mic for the session.

### 3.4 Trackpad / pointer support

- iOS 13.4+ pointer support on iPad
- Native trackpad cursor → mouse delta mapping (not gamepad-relative)
- Right-click via two-finger tap
- Scroll wheel via two-finger drag
- Acceleration curves match macOS feel, not iOS finger-touch feel

### 3.5 Hardware keyboard support

- Full key event passthrough including modifiers
- Configurable Cmd↔Ctrl remap (so users can use Mac muscle memory or Windows muscle memory)
- Function keys, arrow keys, modifier combos — all clean
- Don't swallow system shortcuts the user actually wants on the host (e.g., Cmd+Tab)
- Provide an in-client modifier "lock" toggle for sticky-keys workflows

### 3.6 Apple Pencil → Wintab/Windows Ink

The sleeper killer feature.

- Pencil events → Windows Ink protocol on the host
- Pressure (4096 levels), tilt (X and Y), hover detection, barrel button (where present)
- Reports as a Windows tablet device on the host side
- Software that reads Windows Ink — Photoshop, Illustrator, OneNote, Resolve's color page, Affinity, signing PDFs in Adobe — Just Works

### 3.7 Color profile awareness

- Client transmits its display ICC profile at session start
- Host renders accordingly when possible (color-managed pipeline in the encoder, where supported)
- Important for color-critical work (Resolve, Photoshop)

### 3.8 Specter Point UI

- Portal register, adapted for touch
- Sharp corners (2px radius), red-glow shadows only
- Chakra Petch headings, Outfit body, mono labels for product affordances
- Eyebrow + H2 pattern on every modal and pane
- The hover signature — adapted for touch as a brief red text-shadow on tap-active state
- Lucide icons, never emoji

### 3.9 App Store submission prep

- Privacy nutrition label: zero data collection (which is the truth)
- Background audio entitlement justification: clear, technical, not hand-wavy
- Demo Vessel host accessible to App Review (a temporary host with a known pairing code, scoped down to a sandboxed account)
- Marketing screenshots in Specter Point design language
- App Store copy in the Specter Point voice — operator-confident, no "seamless," no "magic"

### Phase 3 exit criteria

- TestFlight build with full feature set
- High-quality LE Audio capture comes up reliably on the supported iPad + AirPods matrix (iPadOS 26+), across the hardware the developer owns and tests
- Sub-100ms latency on the demand bridge end-to-end
- Trackpad, hardware keyboard, Apple Pencil all functional
- 30 days of daily personal use across the owned iPad / AirPods test matrix without P0 issues. **Solo testing — no external TestFlight beta.**
- Submitted to App Store. The act of submission flips the repo public; the outreach to ClassicOldSong precedes the submission by hours, not weeks.

---

## 7. Phase 4 — Productivity Polish (ongoing)

Stuff that matters but doesn't block v1.

- **Clipboard sync** — text first (easy), images (harder), files (hardest). All optional, all per-direction toggleable.
- **File drag-and-drop** — both directions
- **Multi-monitor topology** — proper per-monitor DPI, proper extended desktop behavior, per-monitor color profiles
- **Wake-on-LAN integration** — host advertises MAC, client can wake it
- **Per-client display preferences** — iPad always wants 120Hz native res; laptop always wants 60Hz 1440p; remember per pairing
- **Reshape the apps.json model** for productivity — workspaces instead of game launches (e.g., "Work" workspace launches Outlook + Slack + browser with specific window arrangement)
- **Health monitoring** — service uptime, encoder health, latency stats — surfaced in the WebUI portal in proper Specter Point dense-data style

---

## 8. Phase 5 — Desktop Client Parity (4–6 weeks)

Fork Moonlight-qt for Windows/Mac/Linux desktop.

- Less work because the protocol is proven from Phase 0/2
- Mostly UX strip and audio session handling parity (CoreAudio on macOS, PipeWire/ALSA on Linux, WASAPI on Windows)
- Specter Point portal styling on the Qt UI
- Same demand bridge, same encrypted audio path, same trackpad/keyboard/pencil-where-applicable

---

## 9. Protocol Specification (Draft)

Lives in `docs/PROTOCOL.md`. Phase 2 produces the canonical version. Sketch:

### Capability negotiation

At session handshake (extends Apollo's existing handshake), each side sends a capability bitmask:

```
CAP_AUDIO_DEMAND        0x0001   demand-bridge protocol supported
CAP_AUDIO_BIDIRECTIONAL 0x0002   client→host audio stream supported
CAP_AUDIO_AEAD          0x0004   AEAD-encrypted audio frames
CAP_PENCIL_INK          0x0008   Apple Pencil → Windows Ink passthrough
CAP_COLOR_PROFILE       0x0010   ICC profile transmission
CAP_KEY_ROTATION        0x0020   24h key rotation supported
```

Any cap not set on both sides is disabled for the session. Clients without `CAP_AUDIO_DEMAND` get the legacy host-side virtual mic only (back-compat with stock Moonlight-qt).

### Control message frame

```
+--------+--------+----------------+--------+
| opcode | length | payload (var)  | crc32  |
| u8     | u16    |                | u32    |
+--------+--------+----------------+--------+
```

Reserved opcode range for Vessel extensions: `0x6000–0x60FF` (256 messages, **16-bit** opcode space — `control_header_v2.type` is `std::uint16_t`). Existing namespaces in Apollo's control protocol: `0x01xx`–`0x03xx` (GameStream legacy), `0x30xx` (Apollo extensions), `0x55xx` (Sunshine extensions). Vessel's `0x6000–0x60FF` is unallocated. Confirmed in Phase 0.2 (`docs/spike/apollo_protocol_map.md`).

### Audio frame (data channel)

Existing Apollo audio framing extended with:
- Direction bit (host→client vs client→host)
- AEAD nonce (24 bits, monotonically increasing per direction per session)
- Auth tag (16 bytes, ChaCha20-Poly1305)

Full bytes spec produced in Phase 2.

---

## 10. Driver Development Notes

Lives in `docs/DRIVER_NOTES.md`. Highlights:

### Toolchain

- WDK matching the latest LTSC build of Windows that we support
- EWDK for CI (no installer required, archive-based)
- MSBuild via CMake — there are workable patterns for this; `cmake -G "Visual Studio 17 2022" -A x64` with platform toolset overrides

### Signing

- Test signing during development (`bcdedit /set testsigning on` on dev machines)
- Azure Trusted Signing (Specter Point Intelligence LLC cert) for release signing
- WHQL certification deferred until v1.0 — the test-signed driver is fine for self-hosters; WHQL matters for unattended distribution
- Document the unsigned-driver workaround for users who can't enable test signing (none — they wait for v1.0 WHQL)

### Compatibility matrix

| OS | Status |
|----|--------|
| Windows 10 22H2 | Supported |
| Windows 11 23H2 | Supported |
| Windows 11 24H2 | Supported |
| Windows 11 25H1+ | Supported on a best-effort basis until tested |
| Server SKUs | Not supported (audio stack assumptions don't hold) |

### Test gates

- Unit tests for the IPC ring buffer
- Driver Verifier enabled on every PR build
- Static analysis: SDV (Static Driver Verifier) clean
- Manual smoke on three Windows versions before merging to main

---

## 11. Design System Integration

The Specter Point design language is the source of truth for every visible surface.

### Vendoring strategy

The design handoff is copied into `docs/design/` at project init. Single read path. When the upstream design system at `~/projects/SpecterPointDesignLanguage` evolves, we re-vendor — manually, with a changelog entry — rather than pulling automatically. Two reasons: (1) we want explicit decisions about whether new Specter Point components fit Vessel; (2) Vessel may need component variants the parent system doesn't have, and we want a clear local copy to extend.

### Token references

All UI surfaces — WebUI, iOS, desktop client, installer chrome — pull from the same token set. Three forms exist:

| Form | Path | Used by |
|------|------|---------|
| CSS vars | `docs/design/tokens/colors_and_type.css` | WebUI, marketing site, README badges |
| TypeScript export | `docs/design/tokens/tokens.ts` | WebUI build pipeline |
| Tailwind preset | `docs/design/tokens/tailwind.preset.cjs` | WebUI Tailwind config |

For non-web surfaces (iOS, Qt desktop client, installer), we maintain platform-specific token files that mirror the same values:

- `clients/ios/Vessel/UI/Tokens/SPTokens.swift` — Swift constants matching `tokens.ts`
- `clients/desktop/src/ui/sp_tokens.h` — C++ constants for Qt
- `installer/windows/sp_tokens.wxi` — WiX include for installer chrome

These are *generated* from the canonical tokens in `docs/design/tokens/` via a script in `scripts/generate-platform-tokens.sh`. Single source of truth, multiple platform outputs.

### Voice integration

- All UI strings flow through a copy review against `docs/design/VOICE.md`
- All marketing surfaces (README, GitHub release notes, App Store description) are written in the operator-confident voice
- All commit messages are in plain technical English — not the marketing voice (commits are not user-facing copy)

### Risk-tier color usage in Vessel

Vessel doesn't have risk tiers in the Specter Point sense, but the color tokens are reused for operational status:

| State | Color | Usage |
|-------|-------|-------|
| Healthy / connected | `success` (#00CC66) | Connection indicator green dot |
| Degraded / reconnecting | `warning` (#FFB800) | Reconnect spinner |
| Critical / disconnected | `red` (#FF0000) | Error states, disconnected indicator |
| Idle / inactive | `gray-400` (#8A8A8A) | Inactive UI |

Same palette discipline as Specter Point: **status colors, never decorative.**

### Anti-patterns

Hard rules, drawn from the Specter Point design language and adapted for Vessel:

- No medium radii (8/12/16px) anywhere. Sharp corners only.
- No neutral drop shadows. Red-glow shadows only, or no shadow.
- No emoji, anywhere — UI, READMEs, commit messages, code comments.
- No exclamation points in any user-facing copy.
- No gradient fills as primary backgrounds. Solid black or solid surface only.
- No blue/purple/teal/orange anywhere except the documented semantic status colors.
- No double, dotted, or dashed borders. Solid hairlines only.
- No emoji-style status indicators. Use the system color tokens with a 8px circle dot.

---

## 12. Risk Register

| # | Risk | Likelihood | Impact | Mitigation |
|---|------|------------|--------|------------|
| R1 | Apollo's protocol layer too entangled to extend cleanly | Low | High | Phase 0 spike specifically tests this. Kill criterion in place. |
| R2 | WDK signing through Azure Trusted Signing requires manual portal steps per build | Medium | High | Validate signing pipeline early in Phase 2. Have cross-signing fallback path identified. |
| R3 | App Store rejection on background audio entitlement | Medium | High | Document the technical justification cleanly. Voidlink and Moonlight cleared review with similar entitlements; precedent exists. Budget two rejection cycles in the timeline. |
| R4 | LE Audio high-quality capture doesn't behave as documented on the target hardware | Low | Medium | Largely retired: simultaneous stereo-out + hi-fi mic-in over LE Audio confirmed in daily use on iPad + AirPods Pro 3. Residual risk is wiring Vessel's `AVAudioSession` correctly (`bluetoothHighQualityRecording`, iPadOS 26+); validated in Phase 3.3. |
| R5 | iOS base unavailable / unbuildable | Low | Medium | Phase 0.8 resolved: pivoted to `moonlight-stream/moonlight-ios`. Closed. |
| R6 | Bus factor — solo developer, baby on the way, day job | High | High | Document obsessively. Local backups + offline doc rigor through closed dev. Public-mirror coverage begins at launch, not before — closed-source phase concentrates the bus-factor risk. |
| R7 | ClassicOldSong reaction to the fork | Low | Low | Outreach is the last act before flipping public, polished product in hand. Offer to upstream the AEAD encryption work to Apollo if he wants it. Lands as "here's what I built" rather than "here's what I'm planning." |
| R8 | iOS audio session quirks across iPad models / iOS versions | Medium | Medium | Multi-device test matrix in Phase 3 limited to hardware the developer owns. Coverage gaps surface post-launch through public bug reports — accept narrower pre-launch surface as a tradeoff of solo testing. |
| R9 | Diaphragm driver causes audio glitches on user systems | Medium | High | Driver Verifier on every PR. Manual smoke on three Windows versions. Slow rollout — Diaphragm v0.1 ships before integration into Vessel main release. |
| R10 | Specter Point design tokens evolve in ways that break Vessel UI | Low | Low | Vendored copy with explicit re-vendoring discipline. Vessel UI pinned to a known-good token version. |

---

## 13. Naming Within the Project

Mythic-anatomical, fits Locke Werks register.

| Component | Name | Lives at | Role |
|-----------|------|----------|------|
| Project | **Vessel** | repo root | The whole thing — projection of you, into another body |
| Host audio session monitor | **Larynx** | `host/src/audio/demand_monitor.cpp` | Opens the airway when something wants to speak |
| Virtual mic driver | **Diaphragm** | `drivers/diaphragm/` | Pushes air to make sound happen |
| iOS audio session orchestrator | **Vocal Cord** (working name) | `clients/ios/Vessel/Audio/VocalCord.swift` | Modulates what comes out — open for output, tense for capture |
| Pencil/Ink bridge | **Quill** (working name) | `clients/ios/Vessel/Input/Quill.swift` | Captures pressure, tilt, intent |
| Color profile transmitter | **Spectrum** (working name) | `host/src/video/spectrum.cpp` | What the eye actually sees |

These names are internal — they appear in the codebase, in commit subject prefixes (`feat(larynx): ...`), and in architecture docs. User-facing surfaces use plain language ("microphone passthrough," "stylus support," "color management").

---

## 14. Timeline Summary

| Phase | Duration | Calendar (assuming start Jan 2026) |
|-------|----------|-------------------------------------|
| 0 — Spike | 1–2 weeks | Jan 2026 |
| 1 — Fork & Foundation | 4–6 weeks | Feb–Mar 2026 |
| 2 — Audio Pipeline | 6–10 weeks | Mar–Jun 2026 |
| 3 — iOS Client | 10–14 weeks | Jun–Oct 2026 |
| 4 — Productivity Polish | ongoing | Oct 2026 onward |
| 5 — Desktop Client Parity | 4–6 weeks | Oct–Dec 2026 |

**TestFlight v0.9 (Phase 3 done):** ~Oct 2026
**App Store v1.0 (with Phase 4 polish + Phase 5 desktop parity):** ~Q1 2027

These are nights-and-weekends estimates with realistic life-event padding. Don't compress them in the moment; respect the schedule, ship the project.

---

## 15. Working Cadence

- One feature branch per logical change. Squash merge to main.
- Every PR has a description that maps to a task ID in this build plan (e.g., "Phase 2.3.1: Larynx WASAPI monitor implementation").
- Every PR has at least one passing CI run before merge.
- Every public release has a CHANGELOG entry in the operator-confident voice.
- No telemetry, ever. Not even "anonymized." Not even "opt-in." Zero.
- Engineering output stands on its own — code, comments, commits, and release notes carry no scaffolding, no first-person voice, no flourish.

---

## 16. Open Questions

Originally a "Before Phase 0" set; updated as decisions land. Resolved questions stay here so future contributors can see the reasoning trail.

### Resolved

1. **NSIS or WiX for the Windows installer?** → **NSIS.** Matches Apollo upstream's choice; keeps install/uninstall behavior consistent for users migrating off Apollo. Configured via `host/cmake/packaging/windows_nsis.cmake`. ViGEmBus + gamepad scripts stripped in PR #37 since Vessel doesn't ship a virtual gamepad.

2. **Outreach to ClassicOldSong before or after public fork?** → **After.** Solo dev through Phase 1/2/3 with the polished product as the artifact when the message goes out. The "here's what I'm planning" framing replaced by "here's what I built." Repo stays private until first external binary. Working draft at `docs/private/outreach_classicoldsong.md` (rewrite when Phase 3 nears the finish line).

3. **Diaphragm as a separately-released project?** → **Separate release artifacts, monorepo source.** Driver is independently useful for any developer who wants a virtual mic on Windows; releasing it standalone widens its usefulness. Source lives in `drivers/diaphragm/` inside the Vessel monorepo so it can be developed alongside the host that uses it. GitHub release pipeline emits two artifacts per tag: `vessel-host-<v>.exe` and `diaphragm-<v>.zip`.

4. **License header script?** → **Yes**, shipped in PR #36. Lives at `scripts/add-license.sh`. CI license-headers job runs `--check` against an explicit allow-list of substantially-modified host files plus the entire Vessel-authored subtree under `host/src/audio/` (extended to `tools/vessel-test-client/` and future Vessel-authored paths as they land). Carved-Apollo files cross the threshold one PR at a time and get added to the explicit list when they do.

5. **`moonlight-common-c` fork strategy?** → **Vessel-owned fork.** Land it at `shared/moonlight-common-c/` when the iOS client (Phase 3) needs it. ClassicOldSong's fork carries Apollo-specific changes; canonical upstream lacks the AEAD work. Vessel's protocol divergence is the whole point — owning that surface end-to-end is the right tradeoff against the maintenance cost of carrying a fork. Cherry-pick fixes upstream where appropriate; do not auto-rebase. Re-vendoring discipline matches the apollo_upstream submodule per `docs/ARCHITECTURE.md`.

---

## End of plan

Phase 0 starts when the spike clone is on a clean dev VM and the WASAPI monitor harness compiles. Until then, this document is a draft and changes are expected. After Phase 0, every change to this plan goes through a PR like any other.
