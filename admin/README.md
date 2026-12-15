# Vessel Admin

Qt 6 Quick desktop control panel for the Vessel host. Intended to replace the
WebUI in `host/src_assets/common/assets/web`; the WebUI stays until this
reaches parity.

## Build

MSYS2 UCRT64, Qt 6.5 or newer (`qt6-base`, `qt6-declarative`).

```
cmake -S admin -B admin/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build admin/build
admin\run-admin.cmd
```

## Deploy

`scripts/deploy-admin.ps1` builds Release and assembles `admin/build/deploy`:
the exe, `windeployqt` output, the MSYS2 DLLs Qt links against, and a
`qt.conf` that points Qt at the local `qml/` tree. The host's Windows install
rules copy that directory to `<prefix>/admin`, where the tray's "Open Vessel"
launches it as the console user. Build it before `cmake --install` of the host.

## Host connection

| Setting | Env var | QSettings key | Default |
| --- | --- | --- | --- |
| API base URL | `VESSEL_ADMIN_URL` | `host/url` | `https://localhost:47990` |
| Pinned certificate | `VESSEL_ADMIN_CERT` | `host/cert` | `%ProgramFiles%/Vessel/config/credentials/cacert.pem` |
| Admin token file | `VESSEL_ADMIN_TOKEN_FILE` | | `%ProgramData%/Vessel/admin.token` |

The host certificate is self-signed. It is accepted only when the peer
certificate is identical to the pinned file; with no readable pin every TLS
connection fails. Authentication is the local admin token the host writes at
every start (`host/src/admin_token.cpp`), sent as `Authorization: Bearer`. The
host accepts it from loopback only and the file is readable only by SYSTEM,
Administrators and the console user, so there is no sign-in screen; see
`docs/SECURITY.md` 3.9. The host honours the same `VESSEL_ADMIN_TOKEN_FILE`
override.

`VESSEL_ADMIN_SNAPSHOT=<file.png>` saves a frame of the window after 3 s, for
layout checks.

## Transport

`src/HostTransport.h` is the seam. `HttpsTransport` talks to the existing
config API in `host/src/confighttp.cpp`. A named-pipe JSON-RPC backend is
planned to replace it: implement `HostTransport::request`, mapping the API
paths HostClient uses to RPC methods, and swap the instance in `main.cpp`.
Neither `HostClient` nor the QML depends on HTTP.

## Endpoints used

`/api/config` (GET, POST), `/api/clients/list`,
`/api/clients/unpair`, `/api/clients/unpair-all`, `/api/clients/disconnect`,
`/api/pin`, `/api/apps`, `/api/apps/launch`, `/api/apps/close`,
`/api/restart`, `/api/logs`.

Not yet used: `/api/login`, `/api/otp`, `/api/clients/update`, `/api/password`, `/api/quit`,
`/api/configLocale`, `/api/reset-display-device-persistence`,
`/api/covers/upload`, app create/edit/delete.
