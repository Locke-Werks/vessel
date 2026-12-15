# Vessel Camera

Media Foundation virtual camera that shows the camera a Vessel client forwards
(`docs/PROTOCOL.md` section 3). Ported from the TelePresence project's
`drivers/windows/vcam`, with its own CLSID `{116AF21C-3DF1-4DE5-9A8C-5A28427B1353}`
and section `Global\Vessel.Camera.Video.v1`, so it coexists with an installed
TelePresence camera. Needs Windows 11 (`MFCreateVirtualCamera`). User mode only,
no driver signing.

Built with MSVC. The host build drives it (`host/cmake/targets/vessel_camera.cmake`,
option `VESSEL_CAMERA_DRIVER`) and `cmake --install` puts `vessel-camera.dll` and
`vessel-camera-register.exe` in `drivers/vcam` under the install prefix. Standalone:

```
cmake -S drivers/vcam -B build-vcam -G "Visual Studio 17 2022" -A x64
cmake --build build-vcam --config Release
```

Register from an elevated prompt, with the DLL in a directory LocalService can
read (Program Files, not a user profile):

```
vessel-camera-register.exe            # registers the DLL beside it
vessel-camera-register.exe --remove
```
