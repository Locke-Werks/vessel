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

The client's camera and microphone reach the host over the TelePresence protocol, not over the Moonlight planes. The client acts as a TelePresence Sender; the host acts as the Receiver and presents the stream as the "TelePresence Camera" virtual webcam. TelePresence's own wire format is specified in `Locke-Werks/telepresence` `docs/protocol.md` (protocol version 1) and is used unchanged.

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

Video: the host decodes the H.264 access units with the Windows Media Foundation H.264 decoder (software, low-latency mode) and publishes NV12 through the TelePresence shared-memory sink (`Global\TelePresence.Sink.Video.v1`, format in `Locke-Werks/telepresence` `docs/sink-format.md`), which the "TelePresence Camera" reads. The host attaches to that section only once the camera has created it, that is once some application has opened the camera. A resolution change in the stream changes the published format in place. The host sends `RequestKeyframe` when it starts without a keyframe, after a reported video loss, after a decode error and when its decode queue overflows, at most once per 500 ms; until the keyframe arrives it drops the stream rather than decode against a broken reference chain. When the session ends the host clears the section, so the camera shows no signal immediately.

Audio: the client's microphone (Opus) is received and counted in the bitrate but is not decoded or routed to any audio device in the current host build.
