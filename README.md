# Vessel

**Remote desktop, self-hosted. Yes, another fork.**

A remote desktop you host on your own Windows box and use from your iPad, Mac, or Linux machine. Forked from Apollo, which forked Sunshine, which forked NVIDIA's GameStream — a thing NVIDIA killed because too many people liked it. The streaming pipeline is theirs and it's good. We took it and threw out everything that assumed you were here to play Cyberpunk.

---

## What's in it

- **iPad as a real workstation.** Trackpad cursor, hardware keyboard with Cmd↔Ctrl remap, Apple Pencil that draws into Photoshop and signs PDFs in Adobe like a proper Wacom. The "Pro" sticker finally earns itself.
- **Audio that doesn't fight you.** When something on the host opens the microphone — Teams, Zoom, a phone call routed through the box — your AirPods quietly switch to phone-call mode. When it ends, they go back to music. You'd think this would be standard. It isn't.
- **Desktop fidelity.** HEVC and AV1, HDR, 120Hz where the client supports it, color profiles that travel with the session. If you do design work, your reds stay red.
- **Self-hosted, full stop.** Your machine, your network, your rules. The only thing leaving your house is the encrypted stream to your own devices.

## What's not in it

- No telemetry. No "anonymized usage analytics." No opt-in checkbox we pretend gives you a choice.
- No cloud. No Vessel-operated server. No outage page on a domain that doesn't exist.
- No accounts. No subscription tiers. No "upgrade to Pro" wall halfway through your workday.
- No gamepad emulation. No rumble. No on-screen joystick. No Steam shortcuts. If you wanted a game streamer, plenty of those exist — you're in the wrong place.

## Lineage

Same GPLv3, end to end. The streaming pipeline is Apollo's, which is Sunshine's. Every productivity feature sits on top of theirs.

| Layer | Source |
|-------|--------|
| Streaming pipeline (capture, encode, transport) | Apollo / Sunshine |
| Virtual display (SudoVDA) | Apollo, untouched |
| Pairing | Sunshine, hardened with per-client keys and rotation |
| Audio | Rebuilt — bidirectional, encrypted, comms-aware |
| Virtual microphone driver | New: Diaphragm |
| Keyboard, mouse, trackpad | Apollo, with sane modifier remapping |
| Gamepad, gyro, touch controller | Apollo, removed |
| Pen and pencil | New: Pencil → Wintab and Windows Ink |
| iOS client | Forked from `moonlight-stream/moonlight-ios` |
| Desktop client | Forked from `moonlight-stream/moonlight-qt` |

## Status

Pre-release. Solo developer. Repo is private until the day someone other than the developer can install it. That day will come. Watch this space — well, not literally, you can't, it's private.

## Acknowledgments

Sunshine (LizardByte) is the reason any of this works. Apollo (ClassicOldSong) is the reason it works *well*. The encryption work in Vessel is theirs to take upstream if they want it.

## License

GNU General Public License v3.0. See `LICENSE`.
