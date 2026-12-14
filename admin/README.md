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

## Host connection

| Setting | Env var | QSettings key | Default |
| --- | --- | --- | --- |
| API base URL | `VESSEL_ADMIN_URL` | `host/url` | `https://localhost:47990` |
| Pinned certificate | `VESSEL_ADMIN_CERT` | `host/cert` | `%ProgramFiles%/Apollo/config/credentials/cacert.pem` |

The host certificate is self-signed. It is accepted only when the peer
certificate is identical to the pinned file; with no readable pin every TLS
connection fails. Authentication uses the WebUI credentials (`/api/login`
session cookie).

`VESSEL_ADMIN_SNAPSHOT=<file.png>` saves a frame of the window after 3 s, for
layout checks.

## Transport

`src/HostTransport.h` is the seam. `HttpsTransport` talks to the existing
config API in `host/src/confighttp.cpp`. A named-pipe JSON-RPC backend is
planned to replace it: implement `HostTransport::request`, mapping the API
paths HostClient uses to RPC methods, and swap the instance in `main.cpp`.
Neither `HostClient` nor the QML depends on HTTP.

## Endpoints used

`/api/login`, `/api/config` (GET, POST), `/api/clients/list`,
`/api/clients/unpair`, `/api/clients/unpair-all`, `/api/clients/disconnect`,
`/api/pin`, `/api/apps`, `/api/apps/launch`, `/api/apps/close`,
`/api/restart`, `/api/logs`.

Not yet used: `/api/otp`, `/api/clients/update`, `/api/password`, `/api/quit`,
`/api/configLocale`, `/api/reset-display-device-persistence`,
`/api/covers/upload`, app create/edit/delete.
