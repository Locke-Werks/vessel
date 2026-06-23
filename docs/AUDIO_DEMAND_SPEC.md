# Audio Demand Bridge — Specification

> The defining feature of Vessel. When a host application opens the default capture endpoint, the iPad client brings up a high-quality LE Audio capture route on the user's AirPods; when the demand ends, it releases the route and playback continues uninterrupted. Both directions stay full-fidelity — no profile switch, no quality collapse. The iPad already knows how to keep both streams live — Vessel is the wire that tells it when.

**Status:** authoritative draft. Phase 2 implementation reads from this doc. Changes go through PRs scoped to `docs(audio-demand-spec): ...`.

**Lives at:** `docs/AUDIO_DEMAND_SPEC.md`. Cross-references `docs/PROTOCOL.md` (full wire format), `BUILD_PLAN.md` §5 / §6 / §9, `docs/spike/apollo_protocol_map.md` (existing protocol structure), `docs/spike/moonlight_qt_protocol_map.md` (client-side protocol library).

---

## 1. Goals and non-goals

### Goals

1. **The host signals demand.** When any host process opens the default audio capture endpoint, the host emits a control message to the connected client. When the last process releases capture, the host emits a stop message.
2. **The client adapts its audio session in response.** On the iPad, that means switching `AVAudioSession` from `.playback` to `.playAndRecord` with the `bluetoothHighQualityRecording` category option (iPadOS 26+), which brings up a high-quality LC3 capture route on AirPods over LE Audio without disturbing stereo playback. On desktop clients, it means the equivalent audio-stack reconfiguration for the selected input device.
3. **Round-trip latency under 100 ms p95** from the moment a host process opens capture to the moment the client confirms readiness.
4. **Encrypted on the wire.** Every demand-bridge control frame is AEAD-encrypted with a per-client key (Phase 2.4). Replay-protected by monotonic nonce.
5. **Fail safe.** Any error in the bridge — host crash, network drop, client unable to comply — leaves the client's audio session in playback mode (the high-fidelity default), not stuck mid-call.

### Non-goals

- The bridge does **not** carry audio samples. It is a control signal only. Audio sample transport is the bidirectional Opus pipeline (BUILD_PLAN.md §5.2), which uses the demand bridge as one input among others (capability negotiation, encryption keys, etc.).
- The bridge does **not** implement client-side mic capture. That is `Vocal Cord` on iOS (BUILD_PLAN.md §6.3), and the equivalent on desktop clients.
- The bridge does **not** filter on application identity by default. Any process opening capture is a trigger. A whitelist / blacklist filter is configurable (see §8.2).
- The bridge does **not** assume the client has a microphone. Clients without a mic respond with `MIC_AVAIL_NONE` and the host suppresses retries for the session lifetime.

### Target hardware (the client mic path)

The demand-driven *client mic* path is scoped to **iPad + AirPods + Bluetooth LE Audio, iPadOS 26+. No fallback.** The high-quality capture route relies on Apple's `bluetoothHighQualityRecording` audio-session option; hardware or OS that can't provide it yields `MIC_AVAIL_DEGRADED`, and the host uses its local mic or silence. The client never drops to HFP — narrowband Bluetooth capture is a non-goal, not a degraded mode. iPhone is excluded: CallKit-aware apps don't get LE Audio routing there.

Audio *output* (host to client) is unaffected and works on any client with any headphones — it is ordinary playback. Desktop clients (BUILD_PLAN.md §8) capture from their selected OS input device and are not subject to the LE Audio constraint.

---

## 2. Capability negotiation

Demand bridge support is gated by a capability bit exchanged at session handshake. Capability bits live in the existing pairing handshake, extended for Vessel.

| Bit | Name | Meaning |
|---|---|---|
| `0x0001` | `CAP_AUDIO_DEMAND` | Demand bridge protocol supported (this spec) |
| `0x0002` | `CAP_AUDIO_BIDIRECTIONAL` | Client→host audio stream supported (depends on `CAP_AUDIO_DEMAND`) |
| `0x0004` | `CAP_AUDIO_AEAD` | AEAD-encrypted audio frames + AEAD-encrypted demand-bridge control |
| `0x0020` | `CAP_KEY_ROTATION` | 24h key rotation supported |

A capability is **active for a session** only if both ends advertise it. If `CAP_AUDIO_DEMAND` is not active:
- Host MUST NOT send `MIC_DEMAND_*` frames.
- Client MUST NOT send `MIC_AVAIL_*` frames.
- The legacy host-side virtual-mic capture path stays in effect (BUILD_PLAN.md §5.2).

Older Moonlight-stream clients without Vessel extensions advertise no capability bits and operate as legacy clients.

---

## 3. Wire messages

All demand-bridge messages are control-channel frames (ENet over UDP, reliable). They use Vessel's reserved 16-bit opcode range `0x6000–0x60FF` (BUILD_PLAN.md §9, confirmed in `docs/spike/apollo_protocol_map.md`).

### 3.1 Host → client

#### `MIC_DEMAND_START` — opcode `0x6010`

Sent when the host's set of active default-capture sessions transitions from empty to non-empty.

```
+---------+----------------+--------------+
| header  | reason_code u8 | proc_count u8|
| (V2)    |                |              |
+---------+----------------+--------------+
```

- `reason_code` (1 byte):
  - `0x01` — first capture session opened (cold start)
  - `0x02` — additional process joined an already-active demand (informational; client may ignore)
  - `0x03` — recovered after `MIC_DEMAND_STOP` was sent erroneously (rare)
- `proc_count` (1 byte): how many host processes currently hold an open default-capture session. Capped at 255; clients shouldn't depend on the exact value.

#### `MIC_DEMAND_STOP` — opcode `0x6011`

Sent when the host's set of active default-capture sessions transitions from non-empty to empty. No payload after the header.

#### `MIC_DEMAND_HEARTBEAT` — opcode `0x6012`

Sent every 5 seconds while demand remains active. Empty payload. Intended for client to confirm the demand is still real (vs. host crashed silently). If client misses 3 consecutive heartbeats while demand is active, client treats as `MIC_DEMAND_STOP` (defensive).

```
+---------+--------------------+
| header  | active_for_ms u32  |
| (V2)    | (little-endian)    |
+---------+--------------------+
```

`active_for_ms` is the duration the current demand has been active. Useful for client logging and UX ("call has been recording for 12:34"). Wraps at u32 max (~49 days; not a real concern).

### 3.2 Client → host

#### `MIC_AVAIL_READY` — opcode `0x6020`

Sent by the client after it has reconfigured its audio session for capture and is ready to transmit microphone samples. The host MUST NOT begin treating client mic samples as the virtual-mic source until this message arrives.

```
+---------+------------------+--------------+
| header  | sample_rate u32  | channels u8  |
| (V2)    | (little-endian)  |              |
+---------+------------------+--------------+
```

- `sample_rate` (4 bytes, little-endian): the rate the client will encode at. LE Audio LC3 capture reports 24000 or 48000; the host resamples as needed.
- `channels` (1 byte): 1 for mono, 2 for stereo. LC3 capture is typically mono.

#### `MIC_AVAIL_DEGRADED` — opcode `0x6021`

Sent by the client when the OS denied the requested audio-session profile. The host treats this like "client has no usable mic for this demand" and falls back to host-local mic if available, or no mic if not.

```
+---------+----------------+
| header  | reason_code u8 |
| (V2)    |                |
+---------+----------------+
```

- `reason_code` (1 byte):
  - `0x01` — system permission denied (e.g., no mic permission granted to the app)
  - `0x02` — high-quality capture route unavailable (no LE Audio AirPods attached, pre-26 OS, or the link can't carry high-quality input)
  - `0x03` — client mic in use by another app (e.g., user is on a phone call already)
  - `0x04` — client OS rejected the requested format
  - `0x05` — unknown / other (free-form; details in client log)

#### `MIC_AVAIL_NONE` — opcode `0x6022`

Sent by the client when the client device has no microphone hardware available at all (e.g., a tablet without a mic, an in-car display without a mic). Empty payload.

The host MUST suppress further demand-bridge attempts for the lifetime of the session after receiving this. (Client mic state cannot transition from "no hardware" to "hardware present" mid-session.)

---

## 4. Host-side state machine

```
                 demand stream goes empty
        ┌────────────────────────────────────────┐
        ▼                                        │
    ┌─────┐  process opens capture       ┌──────────┐
    │IDLE │ ──────────────────────────▶  │ ACTIVE   │
    └─────┘                              └──────────┘
        ▲                                  │   ▲
        │                                  │   │
        │                  ack timeout     │   │  MIC_AVAIL_READY
        │              (3 sec, no AVAIL)   │   │
        │                                  ▼   │
        │                              ┌────────────┐
        │                              │ANTICIPATING│
        │           MIC_AVAIL_DEGRADED │            │
        └──────────────────────────────│            │
                  or NONE              └────────────┘
```

### State definitions

| State | Meaning |
|---|---|
| `IDLE` | No host processes hold default-capture sessions. Last published wire state was `MIC_DEMAND_STOP` (or never published). |
| `ANTICIPATING` | Host has emitted `MIC_DEMAND_START` and is waiting on the client's `MIC_AVAIL_READY` / `_DEGRADED` / `_NONE`. The mic samples produced during this window are dropped — the client is mid-reconfiguration. |
| `ACTIVE` | Client confirmed `MIC_AVAIL_READY`. Mic samples flow client → host. Heartbeats fire every 5 seconds. |

### Transitions

- `IDLE → ANTICIPATING`: triggered by WASAPI `IAudioSessionNotification::OnSessionCreated` or `IAudioSessionEvents::OnStateChanged` to `Active` for any process on the default capture endpoint. Host emits `MIC_DEMAND_START` with `reason_code = 0x01`.
- `ANTICIPATING → ACTIVE`: triggered by `MIC_AVAIL_READY` from client. Host begins consuming client-supplied mic frames as the virtual-mic source.
- `ANTICIPATING → IDLE`:
  - `MIC_AVAIL_DEGRADED` from client (host falls back to local-mic-or-silence).
  - `MIC_AVAIL_NONE` from client (host suppresses further demand attempts for the session).
  - 3-second timeout with no client response (host falls back, retries on next demand).
- `ACTIVE → IDLE`: triggered when host's set of default-capture sessions transitions to empty. Host emits `MIC_DEMAND_STOP`.
- `ACTIVE → ACTIVE` (additive): another host process opens capture while one is already active. Host emits `MIC_DEMAND_START` with `reason_code = 0x02`. Client may treat as no-op.

### Timing constants

| Constant | Value | Rationale |
|---|---|---|
| Heartbeat period | 5,000 ms | Long enough to be cheap, short enough to detect host crash within reasonable bounds. |
| Heartbeat miss threshold | 3 missed heartbeats | ~15 seconds of silence; client reverts to playback. |
| `ANTICIPATING` timeout | 3,000 ms | Round-trip + iOS audio session reconfigure should be under 1.5 sec realistically; 3-sec gives margin. |
| Demand-debounce | 50 ms | Don't fire `MIC_DEMAND_START` if a process closes capture within 50 ms of opening (avoids spurious flap from probing apps). |

---

## 5. Client-side state machine (iPadOS — Vocal Cord)

iPad-specific. The same conceptual states apply on desktop clients with platform-specific audio APIs (CoreAudio on macOS, PipeWire/PulseAudio on Linux, WASAPI on Windows).

```
                 MIC_DEMAND_STOP  /
                 heartbeat-miss-timeout
        ┌──────────────────────────────────────┐
        ▼                                      │
    ┌────────┐  MIC_DEMAND_START      ┌────────────┐
    │PLAYBACK│ ─────────────────────▶ │ RECONFIG   │
    └────────┘                        └────────────┘
                                            │
                                            │  AVAudioSession.setCategory(
                                            │     .playAndRecord,
                                            │     mode: .default,
                                            │     options: [.bluetoothHighQualityRecording,
                                            │               .defaultToSpeaker])
                                            │  → iPad opens an LC3 capture route
                                            │    over LE Audio; playback unaffected
                                            ▼
                                       ┌──────────┐
                                       │ CAPTURING│
                                       └──────────┘
```

### State definitions

| State | iPad audio session |
|---|---|
| `PLAYBACK` | Category `.playback`, mode `.default`. AirPods on LE Audio. Full-fidelity stereo. No mic. |
| `RECONFIG` | Transition state. `setCategory(.playAndRecord, options: .bluetoothHighQualityRecording)` is in flight. The iPad is bringing up an LC3 capture route; playback is not interrupted. iPadOS owns the timing; expected to be quick since the LE Audio link is already live, but measure in Phase 3. |
| `CAPTURING` | Category `.playAndRecord`, mode `.default` with `.bluetoothHighQualityRecording`. High-quality LC3 mic input plus full-fidelity stereo output, simultaneously, over LE Audio. No quality penalty. |

### Transitions

- `PLAYBACK → RECONFIG`: triggered by `MIC_DEMAND_START`. Client calls `setCategory(.playAndRecord, mode: .default, options: [.bluetoothHighQualityRecording, .defaultToSpeaker])` then `setActive(true)`. The HFP fallback option (`.allowBluetoothHFP`) is deliberately omitted — see §5.1.
- `RECONFIG → CAPTURING`: triggered by `AVAudioSession.routeChangeNotification` confirming a high-quality input route is active. Client verifies the input is high-quality (see §5.1), then emits `MIC_AVAIL_READY` with the negotiated sample rate.
- `RECONFIG → degraded path`: if `setCategory` throws, the route change times out (1.5 sec), or the activated input is not high-quality, client emits `MIC_AVAIL_DEGRADED` with the appropriate reason code and stays in `PLAYBACK`. The client does not transmit narrowband Bluetooth audio.
- `CAPTURING → PLAYBACK`: triggered by `MIC_DEMAND_STOP` *or* by `heartbeat-miss-timeout` (3 missed heartbeats). Client calls `setCategory(.playback, mode: .default)` then `setActive(false, options: .notifyOthersOnDeactivation)`. The capture route is released; stereo playback continues.

### 5.1 No HFP fallback (by design)

Apple's `bluetoothHighQualityRecording` option treats `allowBluetoothHFP` as an automatic fallback: if the high-quality route is unavailable, the OS silently drops to narrowband HFP. Vessel does not want that. The client requests `bluetoothHighQualityRecording` **without** `allowBluetoothHFP`, so the OS has no HFP path to fall back to — capture either comes up high-quality over LE Audio or does not come up over Bluetooth at all.

iPadOS 26 exposes no direct "is high-quality recording active" query, so the client confirms quality from the activated input: the `currentRoute` input port type and the input node's sample rate. A rate at or below 16 kHz, or a route that resolved to an HFP port, is treated as not-high-quality and yields `MIC_AVAIL_DEGRADED` (`reason_code = 0x02`). The exact, reliable detection signal is a Phase 3.3 validation item.

This encodes the project scope decision: **iPad + AirPods + LE Audio, no fallback.** Narrowband Bluetooth capture is a non-goal, not a degraded mode.

### Edge cases

- **Hardware change mid-session.** User unplugs wired mic, AirPods disconnect, etc. Client receives `AVAudioSession.routeChangeNotification` and re-evaluates. If still in `CAPTURING` and the new route can't carry high-quality input, client emits `MIC_AVAIL_DEGRADED` (`reason_code = 0x02`) and transitions to `PLAYBACK`.
- **Permission revoked mid-session.** User goes into Settings and revokes mic permission. Next `setCategory(.playAndRecord)` will fail. Client emits `MIC_AVAIL_DEGRADED` (`reason_code = 0x01`).
- **Background suspension.** iOS may suspend the app even with the background audio entitlement (rare, but possible under memory pressure). On resume, client recomputes state from the most recent `MIC_DEMAND_*` message it has received and reconciles. If the client missed a `MIC_DEMAND_STOP` while suspended, the heartbeat-miss timer kicks it back to `PLAYBACK` cleanly.

---

## 6. Failure modes and recovery

### 6.1 Network loss during `ACTIVE`

- Client side: heartbeat-miss timer (15 sec) → revert to `PLAYBACK`. The capture route is released; stereo playback continues.
- Host side: ENet's connection-loss detection fires → host considers the client gone, transitions all state to `IDLE`. Next mic-open event after reconnect re-fires `MIC_DEMAND_START`.

### 6.2 Host process crash

- Host service `vessel-host.exe` exits without sending `MIC_DEMAND_STOP`.
- Client heartbeat-miss timer kicks in within 15 sec. Client returns to `PLAYBACK`.
- On host service restart, first new client connection re-negotiates capabilities and re-runs the protocol from `IDLE`.

### 6.3 Client app foreground/background flap

- iOS sends the app to the background. Background audio entitlement keeps the audio session alive; demand-bridge messages keep flowing.
- iOS sends the app to the foreground. State should be unchanged.
- iOS suspends the app (memory pressure or other). On wake, app reconciles via heartbeat-miss timer if the host's demand changed during the suspend window.

### 6.4 Both ends fail

- Both host and client are dead. Stream is dead. Nothing to recover until the user pairs again.

### 6.5 Replay attempt

- AEAD nonce is monotonically increasing per direction per session (Phase 2.4). Any frame with a nonce ≤ the receiver's high-water mark is dropped silently.

### 6.6 Client unable to comply (no mic)

- Client emits `MIC_AVAIL_NONE` once, on the first demand. Host marks the session as "no client mic" for the session lifetime and falls back to host-local mic (or silence) for any active demand.

---

## 7. Latency budget

Target: **< 100 ms p95** from "host process opens default capture endpoint" to "client confirms `MIC_AVAIL_READY`."

| Phase | Component | Budget (ms) | Notes |
|---|---|---|---|
| Detect | WASAPI session event → Larynx callback | 10 | Real cost on idle hardware: ~1–5 ms. Spike measured this. |
| Encode | Build `MIC_DEMAND_START` frame | 1 | Trivial. |
| Encrypt | AEAD encrypt control frame | 1 | ChaCha20-Poly1305 on a tiny payload. |
| Network | ENet send + travel + receive | 20 | Typical LAN RTT is 1–5 ms; 20 ms gives margin for Wi-Fi or worse. |
| Decrypt + parse | Client side | 1 | Trivial. |
| iPad reconfigure | `setCategory(.playAndRecord, .bluetoothHighQualityRecording)` route-up | 30 | iPadOS owns this. No A2DP→HFP teardown happens — the LE Audio link is already live for playback, so bringing up the capture direction should be quick. Treat 30 ms as a hypothesis until measured on hardware in Phase 3. |
| Confirm | `MIC_AVAIL_READY` round trip | 7 | Same as detect path in reverse. |
| **Total** | | **~70 ms** | |

Under the old HFP design the AirPods profile renegotiation (200–500 ms) blew this budget; eliminating the profile switch is what brings p95 < 100 ms into reach. The capability is sound — simultaneous high-quality playback and capture over LE Audio is confirmed in daily use on iPad + AirPods Pro 3 — but the route-up *latency* under Vessel's specific session configuration is unmeasured. Acceptance criteria for Phase 2.3 stays: demand → client mic capture is reliable, with no dropped audio while the route comes up. If the route-up lags, the worst case is a brief silence at the start of capture, not a quality drop.

---

## 8. Configuration

### 8.1 Per-host settings (config file)

```ini
# Demand bridge enabled by default. Set false to disable the entire feature
# and fall back to legacy virtual-mic-only behavior.
demand_bridge_enabled = true

# Default fires for any process opening default-capture. Set to "whitelist" to
# only fire for processes named in demand_bridge_filter, or "blacklist" to
# suppress for processes named there.
demand_bridge_filter_mode = none

# Process names (just the .exe basename, case-insensitive). Up to 32 entries.
demand_bridge_filter = teams.exe, zoom.exe, oracle.exe, slack.exe, discord.exe

# Heartbeat interval in milliseconds. 5000 default. Lower values catch host
# crashes faster but cost a tiny bit more network.
demand_bridge_heartbeat_ms = 5000
```

### 8.2 Per-client settings (iOS app)

The iPad client surfaces a single toggle for the user: "Let the desktop use your microphone automatically when it needs it." Default on. Off disables the demand-bridge capability negotiation from the client side; the client behaves as legacy.

No per-client filter rules. Filtering is host-side only; the host knows which apps wanted the mic, the client doesn't.

---

## 9. Security

- Every `MIC_DEMAND_*` and `MIC_AVAIL_*` frame is wrapped in `control_encrypted_t` with ChaCha20-Poly1305 AEAD.
- Per-client keys derived during pairing via HKDF from the existing pairing secret + a domain-separation tag (`"vessel-demand-bridge-v1"`).
- Nonce is monotonically increasing (24-bit; rotation every 24 hours via `CAP_KEY_ROTATION` keeps nonce well below exhaustion).
- Receiver tracks high-water-mark nonce; any frame at or below it is dropped.
- No replay-tolerant fields. The same nonce-and-payload twice is invalid.
- The threat model is documented in `docs/SECURITY.md` (Phase 2.4 deliverable).

---

## 10. What this spec does **not** decide

These are deferred to other docs / future PRs:

- **Wire-format byte-level details** (header struct field offsets, alignment, version field): defer to `docs/PROTOCOL.md` (Phase 2.2).
- **Pairing handshake extension** for the new capability bits: defer to `docs/PROTOCOL.md` (Phase 2.2).
- **Diaphragm driver details** (the host-side virtual mic that consumes client mic samples): defer to `docs/DRIVER_NOTES.md` (Phase 2.1) and BUILD_PLAN.md §10.
- **iOS audio session orchestration code structure** (Vocal Cord internals): defer to `docs/IOS_AUDIO_SESSION.md` (Phase 3.3).
- **Filter UI in the host control panel**: deferred — companion-binary control panel may handle this differently than the current WebUI.

---

## 11. Open questions

| # | Question | Resolution path |
|---|---|---|
| 1 | What is the reliable signal that `bluetoothHighQualityRecording` actually produced a high-quality LC3 route (vs. silently failing)? | Phase 3.3 on-hardware validation. iPadOS 26 exposes no direct query; candidate signals are the input sample rate and the `currentRoute` port type (§5.1). The platform capability itself — simultaneous stereo-out + hi-fi mic-in over LE Audio — is already confirmed in daily use. |
| 2 | What is the route-up latency for `bluetoothHighQualityRecording` under Vessel's session config? | Measure in Phase 3. The LE Audio link is already live for playback, so bringing up capture should be far faster than the old HFP renegotiation, but the §7 30 ms figure is a hypothesis until measured. |
| 3 | Does the `MIC_DEMAND_HEARTBEAT` need a sequence number to detect lost-but-not-disconnected gaps? | Probably not, given monotonic nonce already gives ordering. Revisit if real-world testing shows missed-heartbeat false positives. |
| 4 | Is 3-second `ANTICIPATING` timeout too aggressive on slow Bluetooth links? | Validate in Phase 3 testing. Easy to bump to 5 sec if real numbers say so. |
| 5 | Minimum iPadOS / AirPods matrix to state as a hard requirement? | `bluetoothHighQualityRecording` is iPadOS 26+. Pin the exact supported AirPods models in Phase 3 once tested; the design assumes AirPods Pro 3 and treats LE Audio as mandatory. |

---

## 12. Acceptance criteria for Phase 2.3 completion

- Demand bridge fires correctly: open Voice Recorder on host, client logs the START within latency budget; close it, client logs the STOP.
- Heartbeat plumbing works: stop the host service mid-demand → client returns to PLAYBACK within 15 sec.
- AEAD encryption is in place per Phase 2.4; no plaintext demand-bridge frames on the wire.
- Multi-process demand: open Teams + Zoom simultaneously → one START fires (with `proc_count = 2`), one STOP fires after both close.
- Filter modes work: whitelist with `teams.exe` + open Voice Recorder → no demand fires.
- Failure modes per §6 all behave as documented in real testing.
- Sub-100 ms p95 latency on the host portion of the path (host detect → wire send). End-to-end on AirPods is best-effort per §7.
