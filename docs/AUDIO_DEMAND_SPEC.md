# Audio Demand Bridge — Specification

> The defining feature of Vessel. When a host application opens the default capture endpoint, the client device's audio session reconfigures for capture; when the demand ends, it reverts to playback fidelity. iOS already knows the dance — Vessel is the wire that tells it when.

**Status:** authoritative draft. Phase 2 implementation reads from this doc. Changes go through PRs scoped to `docs(audio-demand-spec): ...`.

**Lives at:** `docs/AUDIO_DEMAND_SPEC.md`. Cross-references `docs/PROTOCOL.md` (full wire format), `BUILD_PLAN.md` §5 / §6 / §9, `docs/spike/apollo_protocol_map.md` (existing protocol structure), `docs/spike/moonlight_qt_protocol_map.md` (client-side protocol library).

---

## 1. Goals and non-goals

### Goals

1. **The host signals demand.** When any host process opens the default audio capture endpoint, the host emits a control message to the connected client. When the last process releases capture, the host emits a stop message.
2. **The client adapts its audio session in response.** On iOS, that means switching `AVAudioSession` from `.playback` to `.playAndRecord` with mode `.voiceChat`, which causes iOS to renegotiate AirPods to HFP automatically. On other clients (desktop, Android), it means whatever the equivalent audio-stack reconfiguration is.
3. **Round-trip latency under 100 ms p95** from the moment a host process opens capture to the moment the client confirms readiness.
4. **Encrypted on the wire.** Every demand-bridge control frame is AEAD-encrypted with a per-client key (Phase 2.4). Replay-protected by monotonic nonce.
5. **Fail safe.** Any error in the bridge — host crash, network drop, client unable to comply — leaves the client's audio session in playback mode (the high-fidelity default), not stuck mid-call.

### Non-goals

- The bridge does **not** carry audio samples. It is a control signal only. Audio sample transport is the bidirectional Opus pipeline (BUILD_PLAN.md §5.2), which uses the demand bridge as one input among others (capability negotiation, encryption keys, etc.).
- The bridge does **not** implement client-side mic capture. That is `Vocal Cord` on iOS (BUILD_PLAN.md §6.3), and the equivalent on desktop clients.
- The bridge does **not** filter on application identity by default. Any process opening capture is a trigger. A whitelist / blacklist filter is configurable (see §8.2).
- The bridge does **not** assume the client has a microphone. Clients without a mic respond with `MIC_AVAIL_NONE` and the host suppresses retries for the session lifetime.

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

- `sample_rate` (4 bytes, little-endian): the rate the client will encode at. Typical values: 16000, 24000, 48000.
- `channels` (1 byte): 1 for mono (HFP-typical), 2 for stereo (rare on capture).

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
  - `0x02` — comms profile unavailable (e.g., no Bluetooth headset attached, or Bluetooth in error state)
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

## 5. Client-side state machine (iOS — Vocal Cord)

iOS-specific. The same conceptual states apply on desktop clients with platform-specific audio APIs (CoreAudio on macOS, PipeWire/PulseAudio on Linux, WASAPI on Windows).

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
                                            │     mode: .voiceChat,
                                            │     options: [.allowBluetooth,
                                            │               .defaultToSpeaker])
                                            │  → iOS routes AirPods to HFP
                                            ▼
                                       ┌──────────┐
                                       │ CAPTURING│
                                       └──────────┘
```

### State definitions

| State | iOS audio session |
|---|---|
| `PLAYBACK` | Category `.playback`, mode `.default`. AirPods on A2DP. Full-fidelity stereo. No mic. |
| `RECONFIG` | Transition state. `setCategory(.playAndRecord, mode: .voiceChat)` is in flight. AirPods are switching from A2DP to HFP. iOS owns the timing here (typically 200–800 ms). |
| `CAPTURING` | Category `.playAndRecord`, mode `.voiceChat`. AirPods on HFP. Mono mic input + mono output. Audio quality drops (it's HFP), but mic is alive. |

### Transitions

- `PLAYBACK → RECONFIG`: triggered by `MIC_DEMAND_START`. Client calls `setCategory(.playAndRecord, mode: .voiceChat, options: [.allowBluetooth, .defaultToSpeaker])` then `setActive(true)`.
- `RECONFIG → CAPTURING`: triggered by `AVAudioSession.routeChangeNotification` confirming the new route is active. Client emits `MIC_AVAIL_READY` to host.
- `RECONFIG → degraded path`: if `setCategory` throws or the route change times out (1.5 sec), client emits `MIC_AVAIL_DEGRADED` with the appropriate reason code and stays in `PLAYBACK`.
- `CAPTURING → PLAYBACK`: triggered by `MIC_DEMAND_STOP` *or* by `heartbeat-miss-timeout` (3 missed heartbeats). Client calls `setCategory(.playback, mode: .default)` then `setActive(false, options: .notifyOthersOnDeactivation)`. AirPods return to A2DP.

### Edge cases

- **Hardware change mid-session.** User unplugs wired mic, AirPods disconnect, etc. Client receives `AVAudioSession.routeChangeNotification` and re-evaluates. If still in `CAPTURING` and the new route lacks input capability, client emits `MIC_AVAIL_DEGRADED` (`reason_code = 0x02`) and transitions to `PLAYBACK`.
- **Permission revoked mid-session.** User goes into Settings and revokes mic permission. Next `setCategory(.playAndRecord)` will fail. Client emits `MIC_AVAIL_DEGRADED` (`reason_code = 0x01`).
- **Background suspension.** iOS may suspend the app even with the background audio entitlement (rare, but possible under memory pressure). On resume, client recomputes state from the most recent `MIC_DEMAND_*` message it has received and reconciles. If the client missed a `MIC_DEMAND_STOP` while suspended, the heartbeat-miss timer kicks it back to `PLAYBACK` cleanly.

---

## 6. Failure modes and recovery

### 6.1 Network loss during `ACTIVE`

- Client side: heartbeat-miss timer (15 sec) → revert to `PLAYBACK`. AirPods return to A2DP.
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
| iOS reconfigure | `setCategory(.playAndRecord)` + AirPods HFP renegotiate | 60 | iOS owns this. AirPods Pro Gen 2 on iOS 18 measured 200–500 ms in informal testing — **this is the variable component and the reason p95 < 100 ms is aspirational on AirPods specifically.** Wired headsets and built-in iPad mic should hit the budget cleanly. |
| Confirm | `MIC_AVAIL_READY` round trip | 7 | Same as detect path in reverse. |
| **Total** | | **~100 ms** | |

The budget is tight specifically because of the AirPods HFP renegotiation. Acceptance criteria for Phase 2.3 success is: "demand → audio in client mic capture is reliable, with no dropped audio when the renegotiation lags." If p95 doesn't hit 100 ms, the protocol still works; AirPods users just experience a brief silence at the start of the call. That's acceptable.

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

iOS client surfaces a single toggle for the user: "Switch to phone-call mode automatically when the desktop wants the mic." Default on. Off disables the demand-bridge capability negotiation from the client side; the client behaves as legacy.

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
| 1 | Does iOS reliably switch AirPods to HFP within a usable budget on every supported iOS version? | Phase 0.8 follow-up validation on real hardware. Currently assumed "yes." If not, the latency budget in §7 needs revising and the user-visible behavior may need to be "first half-second of the call is silent" with explicit UX. |
| 2 | What does the host do if the client mic is sample-rate-locked at 8 kHz (older HFP) but the host expects 48 kHz mono? | Resampling on host. Already standard in Apollo's audio path; no new code. Document in DRIVER_NOTES.md when Diaphragm sample-rate handling is implemented. |
| 3 | Does the `MIC_DEMAND_HEARTBEAT` need a sequence number to detect lost-but-not-disconnected gaps? | Probably not, given monotonic nonce already gives ordering. Revisit if real-world testing shows missed-heartbeat false positives. |
| 4 | Is 3-second `ANTICIPATING` timeout too aggressive on slow Bluetooth links? | Validate in Phase 3 testing. Easy to bump to 5 sec if real numbers say so. |

---

## 12. Acceptance criteria for Phase 2.3 completion

- Demand bridge fires correctly: open Voice Recorder on host, client logs the START within latency budget; close it, client logs the STOP.
- Heartbeat plumbing works: stop the host service mid-demand → client returns to PLAYBACK within 15 sec.
- AEAD encryption is in place per Phase 2.4; no plaintext demand-bridge frames on the wire.
- Multi-process demand: open Teams + Zoom simultaneously → one START fires (with `proc_count = 2`), one STOP fires after both close.
- Filter modes work: whitelist with `teams.exe` + open Voice Recorder → no demand fires.
- Failure modes per §6 all behave as documented in real testing.
- Sub-100 ms p95 latency on the host portion of the path (host detect → wire send). End-to-end on AirPods is best-effort per §7.
