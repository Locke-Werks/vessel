# vessel-test-client

A minimal CLI client that talks to a Vessel host over the GameStream wire protocol, just enough to validate the demand bridge end-to-end without a real Moonlight or iOS client in the loop.

**Why this exists:** Phase 2.4 (ChaCha20-Poly1305 + HKDF + 24h key rotation on demand-bridge frames) and Phase 2.2 (bidirectional Opus pipeline) both need a counterparty that speaks the protocol. Until the iOS client lands in Phase 3, every claim like "demand bridge fires correctly" is open-loop. This tool closes that loop on the developer's box.

**Why not a real Moonlight build:** Moonlight already works end-to-end against Apollo. To exercise the *Vessel* extensions (capability negotiation via `x-vessel-general.featureFlags`, `MIC_DEMAND_*` / `MIC_AVAIL_*` opcodes, the AEAD wrapper that replaces the AES-GCM control envelope) we need a client that knows about those. Moonlight upstream doesn't, and forking the GUI client for protocol verification is overkill.

## Roadmap

| Stage | What | PR |
|------|------|-----|
| 1 | Skeleton — cmake, arg parser, no-op main | shipped |
| 2a | `getservercert` round-trip — HTTP plumbing, self-signed client cert, server cert persistence | shipped |
| 2b | Steps 3-6 — PIN crypto, AES-128-ECB challenges, RSA pairing-secret signing, HTTPS pairchallenge | shipped |
| 3a | `serverinfo` HTTPS check with paired mTLS — confirms pairing persisted server-side | shipped |
| 3b | `/launch` HTTPS — generates rikey/rikeyid, persists session-url for RTSP | shipped |
| 3c | RTSP `OPTIONS` round-trip — TCP plumbing, message framing, status parse | shipped |
| 3d | RTSP DESCRIBE + ANNOUNCE — `x-vessel-general.featureFlags=1` lands on wire | shipped |
| 3e | SETUP × 3 + PLAY — host's UDP control / audio / video listeners go live | shipped |
| 4 | ENet control channel + AES-GCM frame decrypt + `MIC_DEMAND_*` parser | **deferred — needs ENet linked from `host/third_party/apollo_upstream/third-party/moonlight-common-c/enet`. ~1000 lines including ENet handshake + AES-GCM via gcm_key from /launch + opcode dispatch.** |
| 5 | Send `MIC_AVAIL_READY` / `MIC_AVAIL_DEGRADED` / `MIC_AVAIL_NONE` from the CLI | after 4 |
| 6 | Wire it into Phase 2.4 validation: ChaCha20-Poly1305 + HKDF + key rotation | Phase 2.4 |

### Stage 4 path

After PLAY (Stage 3e) the host opens its ENet listener on `base + 10`. To consume `MIC_DEMAND_*` frames the client needs to:

1. Link the vendored ENet (`add_subdirectory(...)` against `host/third_party/apollo_upstream/third-party/moonlight-common-c/enet/`).
2. `enet_host_create` a client peer + `enet_host_connect` to `host:base+10`.
3. Receive `ENET_EVENT_TYPE_RECEIVE` packets — these are control-channel frames wrapped in `control_encrypted_t`.
4. AES-128-GCM decrypt with the `gcm_key` derived from \`rikey\` (persisted by `launch`), IV constructed per `host/src/stream.cpp` IDX_ENCRYPTED handler (deterministic IV scheme, big-endian seq + `'CC'`).
5. Read the inner opcode (16-bit little-endian). The Vessel range is `0x6010..0x6022` — print which one, plus payload bytes.
6. For `MIC_DEMAND_HEARTBEAT` (0x6012), the host expects no response. For `MIC_DEMAND_START` (0x6010), Stage 5 wires the optional `MIC_AVAIL_*` reply.

Pre-work inside Vessel that would make Stage 4 cheaper:
- Extract a `vessel-protocol` library out of `host/src/stream.cpp` containing the wire structs + opcodes + the encryption envelope. Both host and test client link against it. Bigger refactor though.

## Build

This builds independently of the host. Same MSYS2 UCRT64 toolchain.

```bash
cd tools/vessel-test-client
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
ninja -C build
```

Output: `build/vessel-test-client.exe`.

## Usage (current state — Stage 1)

```
vessel-test-client --help
```

Everything else prints a `not yet implemented` line. See the roadmap above for what's coming.

## Non-goals

- **Not a Moonlight replacement.** No video decode, no audio playback, no input forwarding. Just enough of the protocol to drive demand-bridge validation.
- **Not a load tester.** One connection at a time, no concurrency, no metrics.
- **Not a fuzzer.** The point is a *correct* counterparty for end-to-end testing, not stress / chaos.
- **Not part of the host distribution.** Lives at `tools/`, never bundled in the NSIS installer.
