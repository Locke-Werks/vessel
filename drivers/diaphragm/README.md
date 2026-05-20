# Diaphragm — virtual microphone WDM driver

GPL-licensed Windows audio class driver that exposes a virtual capture endpoint. The Vessel host pipes mic samples received from the iOS / desktop client into this endpoint, and any Windows application that opens the default microphone hears those samples.

Released as a standalone artifact alongside Vessel host (BUILD_PLAN §16 Q3) — the driver is independently useful for any developer who wants a programmable virtual mic on Windows. Source lives in this monorepo so it can iterate alongside the host that drives it.

## Status

**Scaffolding.** This directory contains the Portcls/KS miniport skeleton, an INF for class=MEDIA installation, and a shared-memory IPC channel for the host process to push samples. None of it has been signed or tested on a Windows kernel yet — that needs:

- Windows Driver Kit (WDK) installed alongside Visual Studio.
- A test-signing-enabled Windows machine (or VM with secure boot off + `bcdedit /set testsigning on`).
- A CodeSigning certificate. Self-signed works for dev; production needs an EV cert + Windows Hardware Compatibility Program submission for the cross-signed driver to load on Secure Boot enabled systems.

## Architecture

```
┌─────────────────────────────────┐
│ Vessel host (user mode)         │
│                                 │
│   audio.cpp                     │
│     │ Opus-decoded PCM samples  │
│     ▼                           │
│   DiaphragmClient (ipc.cpp)     │
│     │ shared-memory ring buffer │
└─────┼───────────────────────────┘
      │ \\.\Diaphragm IOCTL_DIAPHRAGM_PUSH_SAMPLES
┌─────▼───────────────────────────┐
│ Diaphragm kernel driver          │
│                                 │
│   minwave.cpp                   │
│     │ KsCreateStream            │
│     ▼                           │
│   IMiniportWaveCyclicStream     │
│     │ GetReadPacket             │
│     ▼                           │
│   Windows audio subsystem       │
│     │ default capture endpoint  │
│     ▼                           │
│   Any app that opens the mic    │
└─────────────────────────────────┘
```

## Files

| Path | Purpose |
|------|---------|
| `src/driver.cpp` | DriverEntry, AddDevice — entry from PORTCLS |
| `src/adapter.cpp` | Adapter common — subdevice registration |
| `src/minwave.{cpp,h}` | WaveCyclic miniport — capture stream impl |
| `src/mintopo.{cpp,h}` | Topology miniport — audio routing graph |
| `src/ipc.{cpp,h}` | Shared-memory ring buffer for user-mode pushes |
| `src/common.h` | KS pin formats, sample rates, GUIDs |
| `diaphragm.inf` | INF installer manifest (Class=MEDIA) |

## Build

```cmd
:: From a Visual Studio Developer Command Prompt with WDK installed
msbuild diaphragm.vcxproj /p:Configuration=Release /p:Platform=x64
```

Output: `diaphragm.sys` + `diaphragm.cat` + `diaphragm.inf`.

## Install (developer mode)

1. Boot Windows with `bcdedit /set testsigning on` + reboot.
2. From elevated PowerShell:
   ```powershell
   pnputil /add-driver diaphragm.inf /install
   ```
3. Verify in Device Manager → Sound, video and game controllers → "Diaphragm Virtual Microphone (Vessel)".
4. In Sound Settings, the new device appears as a capture option.

## Threat model

The driver runs in kernel mode and is a footgun. Mitigations:

- **No raw input to kernel without authentication.** The IPC channel requires the caller to be SYSTEM or the user account that registered with the driver at install time (per-device security descriptor in the INF).
- **No buffer-driven code paths.** Sample data is treated as opaque PCM; we never parse format headers from user mode.
- **Smallest reasonable surface.** WaveCyclic with one capture stream, no playback, no property-set extensions beyond what the audio subsystem requires.

## License

GPLv3, same as Vessel.
