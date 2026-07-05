# Vessel Wire Protocol

Source of truth for the Vessel wire format. Per `docs/CONVENTIONS.md`, any change to a
message, opcode, feature flag, or key-derivation contract updates this document in the same
PR as the code change.

Vessel inherits the GameStream/Sunshine/Apollo transport unchanged and adds a reserved
namespace of control opcodes plus two client-to-host media uplinks (microphone, camera). This
document specifies the Vessel additions and the envelope they ride in; it does not restate the
inherited GameStream video/audio framing except where a Vessel message interacts with it.

Status tags in this document:

- **LIVE** — implemented and on the wire today; byte layout verified against `host/src/stream.cpp`.
- **RESERVED** — opcode/flag allocated here to prevent collisions; wire format is fixed by the owning
  spec and lands in the referenced task. Do not reuse a RESERVED value for anything else.

---

## 1. Transport overview

Three UDP flows plus one TCP control association, all derived from a single base port
(`sunshine.conf` `port`, default **48989** — diverged from Apollo's 47989 for coexistence, per
`host/src/config.cpp`). Ports are `base + offset`:

| Offset | Flow | Direction | Notes |
|--------|------|-----------|-------|
| −5 | HTTPS config / pairing | bidirectional | `nvhttp` / `confighttp` |
| 0 | HTTP | bidirectional | |
| +9 | Video RTP | host → client | inherited |
| +10 | Control (ENet over UDP) | bidirectional | reliable+ordered; carries all Vessel control opcodes |
| +11 | Audio RTP | host → client | inherited; **also carries the Vessel mic uplink** (§6) |
| +12 | Camera uplink | client → host | **RESERVED** — Vessel camera media (§7) |
| +21 | RTSP | bidirectional | session setup, SDP feature-flag negotiation (§4) |

The control channel (offset +10) is ENet: reliable and ordered. It is the wrong transport for
live media (a lost packet head-of-line-blocks everything behind it, and retransmitted media is
stale on arrival), so the mic and camera media flows are unreliable UDP on their own offsets and
carry their own sequence/replay discipline (§5). Control opcodes — including the demand-bridge
signalling that drives those media flows — ride the reliable control channel.

---

## 2. Control frame envelope

Every control message is an inner frame optionally wrapped in an encryption envelope. On an
encrypted session (`controlProtocolType == 13`, negotiated at RTSP `SETUP`) the host **drops any
inner frame that arrives unencrypted** — see `control_server_t::call()` in `host/src/stream.cpp`.

### 2.1 Inner frame

```
control_header_v2 {
  u16 type            // opcode (little-endian on the wire)
  u16 payloadLength   // bytes of payload that follow this header
}
// payload (payloadLength bytes) follows
```

`type` is a **16-bit** value (the historical `docs/BUILD_PLAN.md` §9 sketch showing an 8-bit opcode
is wrong and is corrected there). The Vessel namespace is `0x6000–0x60FF` (§3).

### 2.2 Encryption envelope — AES-128-GCM (LIVE)

```
control_encrypted_t {
  u16 encryptedHeaderType   // 0x0001 = AES-128-GCM envelope
  u16 length                // sizeof(seq) + 16-byte tag + encrypted inner frame
  u32 seq                   // monotonic per session; also the GCM invocation field
}
// ciphertext + 16-byte Poly-less GCM tag follow
```

Nonce/IV (12 bytes, deterministic per NIST SP 800-38D §8.2.1):

```
iv[0..3]  = seq (little-endian)
iv[4..9]  = 0
iv[10]    = 'H'   // host-originated
iv[11]    = 'C'   // control stream
```

Each client pairs with a unique control key, so the fixed field (`'HC'`) need only separate
independent uses of that one key. `seq` is 32-bit: 2^32 control messages per session before the
IV would repeat. The inbound direction uses the same construction with the client as originator.

### 2.3 Encryption envelope — ChaCha20-Poly1305 (RESERVED — lands in task 2.4.3)

Vessel-range opcodes (`0x6000–0x60FF`) migrate to an AEAD envelope with a **per-purpose** key,
independent of the inherited control key, so a compromise of one purpose does not cross-contaminate
another. This is the "AEAD flip": the send path in `encode_control()` selects the ChaCha envelope
when the inner `type` is in the Vessel range and the session negotiated `VESSEL_FF_AUDIO_AEAD`.

```
encryptedHeaderType = 0x0002        // ChaCha20-Poly1305 envelope
```

Nonce (12 bytes): `seq (LE, 4)` ‖ `zeros (6)` ‖ fixed 2-byte direction tag —
`'H','V'` host→client, `'C','V'` client→host. The `0x0002` envelope carries its **own** `seq`
space and its **own** replay high-water mark, independent of the `0x0001` stream. Tag-verification
failure tears down the session, matching the AES path. The inbound gate in `call()` admits both
`0x0001` and `0x0002` outer types; a `0x0002` envelope whose inner opcode is outside `0x6000–0x60FF`
is rejected (envelope/purpose binding).

Per-purpose keys are derived at session allocation via HKDF-SHA256 (§8).

---

## 3. Opcode registry (`0x6000–0x60FF`)

The Vessel namespace sits clear of the inherited allocations: GameStream/NVIDIA `0x0001–0x0307`,
Apollo extensions `0x30xx`, Sunshine extensions `0x55xx`. Blocks are assigned by subsystem so the
three workstreams (audio, camera, client) never collide. **Allocate new opcodes here before merging
code that uses them.**

| Opcode | Name | Dir | Status | Owner |
|--------|------|-----|--------|-------|
| 0x6000 | MIC_DEMAND_TEST | h→c | deprecated (Phase 0 spike) | audio |
| 0x6010 | MIC_DEMAND_START | h→c | LIVE | audio |
| 0x6011 | MIC_DEMAND_STOP | h→c | LIVE | audio |
| 0x6012 | MIC_DEMAND_HEARTBEAT | h→c | LIVE | audio |
| 0x6020 | MIC_AVAIL_READY | c→h | LIVE | audio |
| 0x6021 | MIC_AVAIL_DEGRADED | c→h | LIVE | audio |
| 0x6022 | MIC_AVAIL_NONE | c→h | LIVE | audio |
| 0x6030 | CAM_DEMAND_START | h→c | RESERVED (Phase 6) | camera |
| 0x6031 | CAM_DEMAND_STOP | h→c | RESERVED (Phase 6) | camera |
| 0x6032 | CAM_DEMAND_HEARTBEAT | h→c | RESERVED (Phase 6) | camera |
| 0x6040 | CAM_AVAIL_READY | c→h | RESERVED (Phase 6) | camera |
| 0x6041 | CAM_AVAIL_DEGRADED | c→h | RESERVED (Phase 6) | camera |
| 0x6042 | CAM_AVAIL_NONE | c→h | RESERVED (Phase 6) | camera |
| 0x6043 | CAM_IDR_REQUEST | h→c | RESERVED (Phase 6) | camera |
| 0x6050 | KEY_ROTATE_NOTIFY | h→c | RESERVED (task 2.4.4) | audio |
| 0x6051 | KEY_ROTATE_ACK | c→h | RESERVED (task 2.4.4) | audio |
| 0x6060 | PEN_EVENT | c→h | RESERVED — unused; pen rides native `SS_PEN_PACKET` | client |
| 0x6061 | PENCIL_GESTURE | c→h | RESERVED (post-v1) | client |
| 0x6068 | DISPLAY_PROFILE | c→h | RESERVED (task 3.7.x) | client |

**Pen note.** The iPad Pencil path does **not** use a Vessel opcode. The host already consumes the
inherited `SS_PEN_PACKET` end-to-end (`host/src/input.cpp` `passthrough(PSS_PEN_PACKET)` →
`host/src/platform/windows/input.cpp` `pen_update()` → `CreateSyntheticPointerDevice(PT_PEN)`), so
the client transmits pen events via `LiSendPenEvent`. `0x6060` is held reserved so nothing else
claims it; the in-tree `Quill.swift` draft that invented `0x6030` for pen is retired (that value is
now CAM_DEMAND_START).

---

## 4. Capability negotiation

Vessel capabilities are advertised as a bitmask in an SDP attribute during the RTSP
`DESCRIBE`/`ANNOUNCE` exchange (`host/src/rtsp.cpp`):

```
a=x-vessel-general.featureFlags:<u32>
```

A capability is active for a session **only if both ends advertise the bit**. A legacy client
(no attribute, or bit clear) never receives the corresponding Vessel frames, preserving
compatibility with stock Moonlight/Artemis.

| Flag | Value | Status | Meaning |
|------|-------|--------|---------|
| VESSEL_FF_AUDIO_DEMAND | 0x0001 | LIVE | demand-bridge control frames (§3 mic block) |
| VESSEL_FF_AUDIO_BIDIRECTIONAL | 0x0002 | RESERVED (task 2.2.x) | mic uplink media (§6) |
| VESSEL_FF_AUDIO_AEAD | 0x0004 | RESERVED (task 2.4.3) | ChaCha20-Poly1305 envelope (§2.3) |
| VESSEL_FF_COLOR_PROFILE | 0x0010 | RESERVED (task 3.7.x) | DISPLAY_PROFILE (0x6068) |
| VESSEL_FF_KEY_ROTATION | 0x0020 | RESERVED (task 2.4.4) | 24 h key rotation (§8) |
| VESSEL_FF_CAMERA | 0x0040 | RESERVED (Phase 6) | camera demand + uplink |

`0x0008` (pencil ink) is intentionally unallocated: pen rides the inherited capability, not a
Vessel flag.

> Honesty note on the host-advertised mask. Until the task that honors a bit lands, the host must
> **not** advertise it. `VESSEL_FF_HOST_SUPPORTED` (in `host/src/stream.h`) is the advertised set and
> is kept equal to the set of *implemented* bits; task 2.4.0 tightens it to `0x0001` and each later
> task re-adds its bit in the same PR that implements it. A capability advertised but not honored is
> a wire bug.

---

## 5. Media uplink discipline (shared pattern)

The mic uplink (§6) and camera uplink (§7) are unreliable client→host UDP flows. They share one
discipline so the two implementations and their tests stay aligned:

- **Per-frame AEAD.** ChaCha20-Poly1305 with a per-purpose HKDF key (§8). One seal per media frame.
- **Monotonic sequence.** A per-flow `seq` builds the nonce and is the replay key.
- **Replay/stale rejection.** The receiver holds a high-water mark; any `seq ≤ HWM` is dropped
  before buffering. Because live media must never play stale, "reject replay" and "reject stale"
  are the same rule.
- **No plaintext mode.** AEAD is constitutive; a flow that cannot key is not brought up.
- **Endpoint learned from a ping.** The client sends the inherited `SS_PING` on the flow's port
  first, so the host learns the peer endpoint before media arrives (mirrors the inherited audio/video
  setup).

The mic uplink packs one Opus frame per datagram (small; no fragmentation). The camera uplink seals
one encoded video frame then fragments the sealed frame across datagrams; its per-frame plaintext
header is bound as AEAD associated data. Byte-level layouts are in §6 and §7.

---

## 6. Microphone uplink (RESERVED — lands in tasks 2.2.1 / 3.3.2)

Client→host Opus audio on the **audio RTP port (offset +11)**, distinguished from inherited audio
by a 4-byte magic checked before the ping/RTP branches. Gated on
`VESSEL_FF_AUDIO_BIDIRECTIONAL | VESSEL_FF_AUDIO_AEAD`.

```
mic_uplink_frame {
  u8   magic[4]   = "VUP1"     // checked before SS_PING / RTP dispatch
  u8   channel    = 0x01       // 0x01 = mic audio
  u8   codec      = 0x01       // 0x01 = Opus
  u16  payload_len             // ciphertext length (LE)
  u32  seq                     // monotonic per direction per key epoch (LE)
  u8   tag[16]                 // Poly1305
  u8   ciphertext[payload_len] // ChaCha20-Poly1305 over one Opus packet
}
```

Nonce = `seq (LE, 4)` ‖ `zeros (6)` ‖ `'C','M'`. Key = HKDF purpose `"vessel-mic-uplink-v1"` (§8).
Host injects decoded audio only while the demand bridge is ACTIVE (see `docs/AUDIO_DEMAND_SPEC.md`
§4); frames outside ACTIVE are dropped, and a sequence gap injects silence rather than stale audio.

---

## 7. Camera uplink (RESERVED — lands in Phase 6)

Client→host H.264 video on the **camera port (offset +12)**, established by a 4th RTSP `SETUP`
(`streamid=camera`). Gated on `VESSEL_FF_CAMERA`. One encoded access unit is sealed, then fragmented.
Full byte layout is owned by `docs/CAMERA_DEMAND_SPEC.md`; the summary:

- 16-byte packet header per datagram: magic, version, flags, `frame_seq (u32)`, `frag_index (u16)`,
  `frag_count (u16)`, `frag_len (u16)`.
- Fragment 0 carries a 32-byte plaintext frame header used as **AEAD associated data** (binds
  `frame_seq`, codec, dimensions, capture timestamp), followed by the 16-byte tag, then ciphertext.
- Nonce = `frame_seq (LE u64, 8)` ‖ `'C','A','M',0`. Key = HKDF purpose `"vessel-camera-uplink-v1"`.
- Reassembly is bounded (frames-in-flight, total bytes, age). Loss recovery is a host→client
  `CAM_IDR_REQUEST` (0x6043) forcing a keyframe; there is no FEC in v1.

---

## 8. Key derivation and rotation

All Vessel per-purpose keys derive from the existing per-session GCM key via HKDF-SHA256, with the
device UUID as salt and a purpose string as `info`, so each purpose is cryptographically separated:

```
key = HKDF-SHA256(ikm = session gcm_key,
                  salt = device_uuid,
                  info = "<purpose>"[ + "/epoch=<N>" ],
                  L = 32)
```

Purposes: `"vessel-demand-bridge-v1"` (control AEAD envelope), `"vessel-mic-uplink-v1"`,
`"vessel-camera-uplink-v1"`. Derivation lives in one function
(`crypto::derive_vessel_key(ikm, uuid, purpose, epoch)`, task 2.4.4) so host, client, and the
test client agree byte-for-byte; a pinned derivation vector is the cross-stack conformance test.

**Rotation (RESERVED — task 2.4.4).** Epoch 0 uses the bare purpose string (wire-compatible with the
pre-rotation AEAD flip); epoch N>0 appends `"/epoch=N"`. Epochs are **session-global**: one
`KEY_ROTATE_NOTIFY` (0x6050) re-derives every per-purpose key at once (demand, mic uplink, camera
uplink), the client replies `KEY_ROTATE_ACK` (0x6051), and the host accepts both old and new epoch
keys during a grace window before switching its send key. Nonce counters and replay high-water marks
reset on the new key. The host rotates on a 24 h cadence.

---

## 9. Change log

- Skeleton + opcode/flag registry established (task 7.7.1, gate G1). Envelope §2.2, MIC frames (§3
  mic block), and feature-flag negotiation (§4) verified LIVE against `host/src/stream.cpp`. AEAD
  envelope (§2.3), rotation (§8), and the two media uplinks (§6, §7) documented as RESERVED with their
  landing tasks; byte-level consolidation for those sections follows in their implementing PRs and the
  §7.7.2 consolidation pass.
