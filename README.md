# Vessel

**Productivity Remote Desktop. Audio That Listens.**

Self-hosted streaming for the way you actually work. Sub-frame latency, hardware-accelerated. The audio stack flips your client to a comms profile when the host opens a microphone, and back to high fidelity when it closes. Pair once. No cloud.

---

## What this is

Vessel is a self-hosted remote desktop platform for productivity workloads. It inherits the streaming pipeline that the Sunshine and Apollo lineage proved out for gaming — sub-frame latency, hardware-accelerated HEVC and AV1, HDR, high refresh rates, virtual displays — and rebuilds the input, audio, and peripheral layer around the assumption that the user is working, not gaming.

## What's different

**Audio is the headline.** Bidirectional, AEAD-encrypted, with a demand bridge. When a host application opens the microphone, the client device is signaled to switch its audio routing to a comms-capable profile, and back to high-fidelity playback when the demand ends. On iOS that means AirPods flip from A2DP to HFP automatically when Teams or Zoom or a phone call wants the mic, and back to A2DP when it stops. iOS already knows the dance — Vessel is the wire that tells it when. No other remote desktop protocol carries this signal.

**Inputs rebuilt for productivity.** Native iPad client around trackpad, hardware keyboard with Cmd↔Ctrl remap, Apple Pencil → Wintab and Windows Ink passthrough, color profile awareness. No on-screen gamepads. No gyro mouse. No touch controllers. No Steam shortcuts. No app launcher.

**Self-hosted only.** No telemetry. No cloud orchestration. No accounts. No subscriptions. Pair once, run forever.

## What this is not

Not a game streamer. Not a cloud product. Not an enterprise SaaS rebrand.

The defining feature — demand-aware bidirectional audio — does not exist in any other remote desktop protocol. That is the wedge. Everything else is the table stakes that come with inheriting a proven streaming pipeline.

## Lineage

Vessel forks Apollo, which forks Sunshine. Same GPLv3 lineage, end to end.

| Layer | Inherited | Rebuilt or new |
|-------|-----------|----------------|
| Video pipeline, encoder, capture | Apollo / Sunshine | — |
| SudoVDA virtual display | Apollo (consumed unmodified) | — |
| Pairing protocol | Sunshine | Hardened with AEAD, per-client keys, 24h key rotation |
| Audio capture and playback | Apollo | Bidirectional plus demand bridge |
| Virtual microphone driver | — | New: Diaphragm WDM driver |
| Input — keyboard, mouse | Apollo | Trackpad cursor mode, Cmd↔Ctrl remap |
| Input — gamepad, gyro, touch | Apollo | Stripped |
| Input — pen and pencil | — | New: Quill, Pencil → Wintab/Windows Ink |
| iOS client | `moonlight-stream/moonlight-ios` | Productivity-coded fork |
| Desktop client | `moonlight-stream/moonlight-qt` | Productivity-coded fork |

## Status

Pre-release. Solo developer. Repo is private through Phase 1, 2, 3 and flips public at first external binary distribution — App Store submission for iOS, first external installer drop for Windows.

## License

GNU General Public License v3.0. Same lineage as Sunshine and Moonlight. See `LICENSE`.

## Acknowledgments

Vessel exists because of the work done on Sunshine (LizardByte) and Apollo (ClassicOldSong). The streaming pipeline is theirs. Every productivity feature in Vessel is built on top of that foundation.
