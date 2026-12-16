<div align="center">

<img src="assets/vessel.png" width="96" alt="Vessel">

# Vessel

**Remote desktop, self-hosted. Yes, another fork.**

[![license](https://img.shields.io/badge/license-GPLv3-d6262a?style=flat-square)](LICENSE)
[![platform](https://img.shields.io/badge/platform-Windows%2011%20host%20%7C%20macOS%20%2F%20iPadOS%20client-d6262a?style=flat-square)](#requirements)

</div>

---

A remote desktop you host on your own Windows box and use from your Mac or iPad. Forked from Apollo, which forked Sunshine, which reimplemented NVIDIA's GameStream, a thing NVIDIA killed because too many people liked it. The streaming pipeline is theirs and it is good. We kept it and threw out everything that assumed you were here to play Cyberpunk.

## What's in it

- **A host that survives your GPU.** NVENC stays up when something else eats the VRAM. Stock builds time out, rebuild the encoder forty times and freeze until restart; Vessel reserves what the encoder needs and recovers immediately.
- **Native Mac client.** SwiftUI, VideoToolbox HEVC 4:4:4 10-bit HDR, proper Cmd/Ctrl mapping, pointer lock. No ported game-streamer UI with a desktop sticker on it.
  Mac client shortcuts: [clients/apple/SHORTCUTS.md](clients/apple/SHORTCUTS.md).
- **Your camera on the host.** The client's camera shows up on the Windows box as a webcam, so Zoom on the host sees you. It rides the pairing you already did; no second PIN.
- **Audio that doesn't fall apart when you talk.** The host asks for the mic only when an app wants it, and the client keeps high-quality Bluetooth audio where the OS allows it.
- **A real admin panel.** Qt 6 desktop app for pairing, sessions, displays and settings, instead of a web page on localhost.
- **LAN pairing without the ceremony.** Name your trusted subnets and devices on them pair on first contact. Everything else still needs a PIN.
- **Self-hosted, full stop.** Your machine, your network. The only thing leaving your house is the encrypted stream to your own devices.

## What's not in it

- No telemetry. No "anonymized usage analytics." No opt-in checkbox we pretend gives you a choice.
- No cloud, no Vessel-operated server, no accounts, no subscription.
- No gamepad emulation, no rumble, no on-screen joystick, no Steam shortcuts. Plenty of game streamers exist; this is not one.

## Requirements

| Side | Needs |
|------|-------|
| Host | Windows 11, NVIDIA GPU with NVENC (AMD and Intel encode paths come from upstream and are untested here) |
| Client | macOS 15 or later. iPadOS client in progress |

## Layout

| Path | What |
|------|------|
| `host/` | The streaming host (C++20, MSYS2 UCRT64, CMake) |
| `admin/` | Qt 6 admin panel |
| `clients/apple/` | SwiftUI clients and the shared protocol core |
| `drivers/` | Virtual display and microphone drivers |
| `scripts/` | Guarded deploy script that rolls back to the previous build on its own |

## Lineage

Same GPLv3, end to end.

| Layer | Source |
|-------|--------|
| Capture, encode, transport | Apollo / Sunshine, plus the VRAM guard |
| Virtual display (SudoVDA) | Apollo, untouched |
| Wire protocol core on clients | moonlight-common-c, protocol only |
| Camera forwarding | TelePresence |
| Clients, admin panel, audio demand | New |

## Status

Pre-release. Runs daily on one developer's machine, which is a sample size of one. No installer yet: build it and use `scripts/Start-VesselSwap.ps1 -StageDir <build>`, which rolls back to the previous build on its own if the new one does not come up.

## Acknowledgments

Sunshine (LizardByte) is the reason any of this works. Apollo (ClassicOldSong) is the reason it works well.

## License

GNU General Public License v3.0. See [LICENSE](LICENSE).
