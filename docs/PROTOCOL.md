# Vessel Wire Protocol

> Vessel's extensions to the Apollo/Moonlight session protocol. Upstream behavior is not restated; only what Vessel adds or changes.

**Status:** living document. Updated in the same PR as any wire-format change. The demand bridge is specified in `docs/AUDIO_DEMAND_SPEC.md`; this file indexes it rather than duplicating it.

---

## 1. Capability negotiation

During RTSP setup the host's DESCRIBE response carries:

```
a=x-vessel-general.featureFlags:<decimal mask>
```

and the client's ANNOUNCE carries the same attribute with its own mask. A capability is active for a session only if both masks have the bit. Clients that send nothing are treated as `0`. The host advertises only bits it honors on the wire (`host/src/vessel_flags.h`, enforced by `tests/unit/test_vessel_flags.cpp`).

## 2. Capability bits

| Bit | Name | Status | Spec |
|---|---|---|---|
| `0x0001` | `AUDIO_DEMAND` | advertised | `AUDIO_DEMAND_SPEC.md` |
| `0x0002` | `AUDIO_BIDIRECTIONAL` | defined, not advertised | `AUDIO_DEMAND_SPEC.md` |
| `0x0004` | `AUDIO_AEAD` | defined, not advertised | `AUDIO_DEMAND_SPEC.md` §9 |
| `0x0008` | `PENCIL_INK` | reserved | `BUILD_PLAN.md` |
| `0x0010` | `COLOR_PROFILE` | reserved | `BUILD_PLAN.md` |
| `0x0020` | `KEY_ROTATION` | defined, not advertised | `BUILD_PLAN.md` §5.4 |
| `0x0040` | `CAMERA_FWD` | advertised when built with `VESSEL_TELEPRESENCE` and `camera_forwarding` is on | §3 |

## 3. Camera forwarding side-channel (`CAMERA_FWD`)

The client's camera and microphone reach the host over the TelePresence protocol, not over the Moonlight planes. The client acts as a TelePresence Sender; the host acts as the Receiver and presents the stream as the "Vessel Camera" virtual webcam. TelePresence's own wire format is specified in `Locke-Werks/telepresence` `docs/protocol.md` (protocol version 1) and is used unchanged.

### 3.1 Port

When the host advertises `CAMERA_FWD` it also sends, in the same DESCRIBE response:

```
a=x-vessel-camera.port:<udp port>
```

The port is `base_port + 22` (`net::map_port(22)`), 48011 with the default base port 47989. It is QUIC over UDP. The client must not use TelePresence's default 47800 or mDNS discovery on this path; the host does not advertise over mDNS.

### 3.2 Lifetime

The host starts the listener after the session's RTSP ANNOUNCE succeeds, if both sides negotiated `CAMERA_FWD`, and stops it when that stream session is torn down. Only one session owns the listener at a time; a concurrent second session runs without camera forwarding.

### 3.3 Authentication

No TelePresence pairing runs. Both ends use the certificates they already exchanged during Vessel pairing:

- **Host certificate:** the host presents its Vessel certificate (`config::nvhttp.cert`/`pkey`) as its TelePresence identity. The client pins `SHA-256(DER(host certificate))`, the same certificate it pinned at Vessel pairing.
- **Client certificate:** the client presents its Vessel client certificate. The host computes the pin as `SHA-256(DER(client certificate))` from the PEM stored for that client in its paired-client list, hex encoded lowercase, and accepts no other certificate.
- The client opens the control stream with `AuthMessage::Pinned`. `PairStart` is always refused with close code `0x12` (not in pairing mode). A certificate that does not match the pin is refused with `0x10` (not paired).

### 3.4 Media and control

After `Hello`, the TelePresence control and datagram formats apply as specified upstream. The host sends `Stats` once a second.

Video: the host decodes the H.264 access units with the Windows Media Foundation H.264 decoder (software, low-latency mode) and publishes NV12 into the shared-memory section `Global\Vessel.Camera.Video.v1`, which the "Vessel Camera" (`drivers/vcam`) reads. The layout is the TelePresence tp-sink video region (`Locke-Werks/telepresence` `docs/sink-format.md`, vendored as `drivers/vcam/common/tp_sink.h`); only the name differs, so an installed TelePresence camera is never fed by the host and the two cameras coexist. The host attaches to that section only once the camera has created it, that is once some application has opened the camera. A resolution change in the stream changes the published format in place. The host sends `RequestKeyframe` when it starts without a keyframe, after a reported video loss, after a decode error and when its decode queue overflows, at most once per 500 ms; until the keyframe arrives it drops the stream rather than decode against a broken reference chain. When the session ends the host clears the section, so the camera shows no signal immediately.

Audio: the host decodes the client's microphone (Opus, or PCM s16 little-endian interleaved, per the `StreamConfig` audio entry; 48 kHz assumed until one arrives), delays it for lip sync (section 3.5) and renders it into a WASAPI output endpoint chosen by the `camera_mic_device` config option, a case-insensitive substring of the endpoint's friendly name. The default `CABLE Input` selects VB-Audio Virtual Cable's "CABLE Input (VB-Audio Virtual Cable)"; host applications then pick "CABLE Output" as their microphone. If no active endpoint matches, the host logs one warning naming the option and discards the audio; video is unaffected.

A named "Vessel Microphone" capture endpoint would need a kernel audio driver (`drivers/diaphragm` is the scaffold) built with the WDK and signed through the Windows Hardware Compatibility Program to load with Secure Boot on. User-mode audio cannot create a capture endpoint, which is why the host renders into an existing virtual cable instead.

### 3.5 Timestamps and lip sync

This is a requirement on senders; the datagram layout does not change.

The 8-byte `timestamp` in every media datagram header (upstream `docs/protocol.md`, "Media datagrams") MUST be the capture time of that frame or packet, in microseconds, read from **one monotonic clock shared by the video and audio streams** of the session. For an audio packet it is the capture time of its first sample. Any epoch is allowed and the two ends need not agree on it, but video and audio must not use separate epochs (for example two encoder pipelines that each start at zero). On Apple platforms, deriving both from the host clock (`CMClockGetHostTimeClock`, `mach_absolute_time`) through the capture buffers' presentation timestamps satisfies this; encoder output timestamps qualify as long as they pass the capture timestamps through unchanged.

The host keeps a playout clock. For each picture it hands to the camera it measures `dv = host_now - timestamp`, and for each audio packet on arrival `da = host_now - timestamp`. The unknown sender-to-host clock offset is identical in both and cancels. An audio packet with timestamp `ts` is played so it is heard at host time `ts + base`, where `base` follows a smoothed `dv` (audio lands beside the picture captured at the same instant) but never drops below the recent peak of `da` plus a 20 ms jitter margin, and adds at most 500 ms over that floor. `base` moves only when its target drifts by more than 15 ms. With no picture presented for 2 s, audio falls back to `da` peak plus margin. Audio more than 60 ms past its slot is dropped. Implementation: `host/src/telepresence/av_sync.cpp`, tests in `host/tests/unit/test_av_sync.cpp`.

A sender that stamps the two streams from different clocks gets audio offset from video by the difference, in either direction, and the host cannot detect it.

## 4. Per-session encoder overrides

A client can tune the host's encoder for one session before it connects, for viewers on weaker hardware or networks. Bitrate, resolution, framerate, codec, HDR, 4:4:4 and colorspace already travel in the standard launch and RTSP negotiation and are not repeated here. These parameters cover what has no wire path of its own.

### 4.1 Advertisement

`/serverinfo` carries `<VesselEncoderOptions>1</VesselEncoderOptions>` when the host accepts overrides. The element is omitted, not sent as `0`, when the host's `allow_client_encoder_overrides` option is off, and a stock Apollo or Sunshine host never sends it. A client shows its encoder UI only when the element is present with value `1`.

### 4.2 Parameters

Optional query parameters on `/launch` and `/resume`. Each one absent leaves the host's configured value in force; a present one replaces it for that session only. Names and enum words match case-insensitively, as with every other launch parameter.

| Parameter | Values | Meaning |
|---|---|---|
| `vs_rc` | `cbr`, `vbr` | Rate control. With `vbr` the session bitrate is a ceiling the encoder may undershoot. |
| `vs_preset` | `1`..`7` | Speed/quality preset, `1` fastest and lowest quality, `7` slowest and best. |
| `vs_gop` | `0`..`600` | Frames between IDR frames. `0` is infinite: IDR only when the client requests one. |
| `vs_twopass` | `off`, `quarter`, `full` | NVENC multipass resolution. |
| `vs_aq` | `0`, `1` | Spatial adaptive quantization. |
| `vs_vbv` | `50`..`400` | VBV buffer as a percent of one frame's average size (`bitrate / fps`). Lower means lower latency and larger quality swings. |
| `vs_slices` | `1`..`4` | Slices per frame. Replaces the RTSP `videoEncoderSlicesPerFrame` value. |
| `vs_minqp` | `0`..`51` | Minimum QP, H.264 and HEVC. `0` means unset and behaves as if absent. |

### 4.3 Validation

The host never trusts these values. A number outside its range is clamped to the nearest bound and logged at info. A value that does not parse (non-digits, a sign other than a leading `-`, whitespace, an unknown word, `vs_aq` other than `0` or `1`) drops that key alone, with a warning; the other keys still apply. When `allow_client_encoder_overrides` is off every `vs_*` key is ignored. Parsing: `host/src/video_encoder_overrides.cpp`, tests in `host/tests/unit/test_encoder_overrides.cpp`.

### 4.4 Encoder mapping

A key the active encoder cannot honor is ignored and logged once at info when the session starts. The host logs the effective settings at session start.

| Key | NVENC | Quick Sync | AMF | Software (libx264) |
|---|---|---|---|---|
| `vs_rc` | `NV_ENC_PARAMS_RC_CBR` / `_VBR`, max = average | peak above average selects VBR | `rc=cbr` / `vbr_latency` | ignored |
| `vs_preset` | `P1`..`P7` | `preset` 7 (veryfast)..1 (veryslow) | `quality` speed (1-2), balanced (3-5), quality (6-7) | ultrafast, superfast, veryfast, faster, fast, medium, slow |
| `vs_gop` | `gopLength` and `idrPeriod` | `gop_size` | `gop_size` | `gop_size` |
| `vs_twopass` | `multiPass` disabled / quarter / full resolution | ignored | ignored | ignored |
| `vs_aq` | `enableAQ` | ignored | `vbaq` (H.264, HEVC) | `aq-mode` 0/1 |
| `vs_vbv` | `vbvBufferSize` | `rc_buffer_size` | ignored | `rc_buffer_size` |
| `vs_slices` | `sliceModeData`; AV1 tile grid | `slices` unless single-slice only | `slices` | `slices`, raised to `min_threads` |
| `vs_minqp` | `minQP` intra and inter | `min_qp_i`, `min_qp_p` | `min_qp_i`, `min_qp_p` | `qmin` |

Software HEVC (libx265) honors only `vs_preset`, `vs_vbv` and `vs_slices`; software AV1 only `vs_vbv` and `vs_slices`. On Linux, VA-API honors `vs_rc`, `vs_gop`, `vs_vbv` and `vs_slices`, and VideoToolbox honors `vs_gop` and `vs_slices`.
