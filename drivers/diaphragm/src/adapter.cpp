/*
 * Vessel — productivity remote desktop
 * Copyright (C) 2026 Locke Werks
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, version 3.
 *
 * Distributed without warranty; see LICENSE for details.
 */

// Adapter common — wires up the wave + topology subdevices and registers
// the IOCTL handler for user-mode sample pushes.

#include "common.h"
#include "minwave.h"
#include "ipc.h"

extern "C" NTSTATUS CreateMiniportTopology(_Out_ PUNKNOWN *unknown,
                                             _In_ REFCLSID class_id,
                                             _In_opt_ PUNKNOWN outer,
                                             _In_ POOL_TYPE pool_type);

namespace {

  // Cleanup wrapper for PORTCLS subdevice install errors.
  NTSTATUS InstallWaveSubdevice(PDEVICE_OBJECT device_obj, PUNKNOWN port_unknown,
                                 PUNKNOWN miniport_unknown,
                                 PRESOURCELIST resource_list,
                                 const wchar_t *name) {
    PPORT port = nullptr;
    NTSTATUS st = port_unknown->QueryInterface(IID_IPort, (void **) &port);
    if (!NT_SUCCESS(st)) return st;

    PMINIPORT miniport = nullptr;
    st = miniport_unknown->QueryInterface(IID_IMiniport, (void **) &miniport);
    if (!NT_SUCCESS(st)) {
      port->Release();
      return st;
    }

    st = port->Init(device_obj, nullptr, miniport, miniport_unknown, resource_list);
    miniport->Release();
    if (!NT_SUCCESS(st)) {
      port->Release();
      return st;
    }

    UNICODE_STRING name_us;
    RtlInitUnicodeString(&name_us, name);
    st = PcRegisterSubdevice(device_obj, &name_us, port_unknown);
    port->Release();
    return st;
  }

}  // namespace

extern "C" NTSTATUS DiaphragmInstallSubdevices(PDEVICE_OBJECT device_obj,
                                                 PIRP /*irp*/,
                                                 PRESOURCELIST resource_list) {
  // Wave (capture) subdevice.
  PUNKNOWN wave_port = nullptr;
  NTSTATUS st = PcNewPort(&wave_port, CLSID_PortWaveCyclic);
  if (!NT_SUCCESS(st)) return st;

  PUNKNOWN wave_mini = nullptr;
  st = CreateMiniportWaveCyclic(&wave_mini, GUID_NULL, nullptr, NonPagedPoolNx);
  if (!NT_SUCCESS(st)) {
    wave_port->Release();
    return st;
  }

  st = InstallWaveSubdevice(device_obj, wave_port, wave_mini, resource_list, L"Wave");
  wave_mini->Release();
  wave_port->Release();
  if (!NT_SUCCESS(st)) return st;

  // Topology subdevice. Defines the audio routing graph the OS shows in
  // Sound Settings. CreateMiniportTopology lives in mintopo.cpp; for the
  // scaffold it returns a tiny one-node topology with KSNODETYPE_MICROPHONE.
  PUNKNOWN topo_port = nullptr;
  st = PcNewPort(&topo_port, CLSID_PortTopology);
  if (!NT_SUCCESS(st)) return st;

  PUNKNOWN topo_mini = nullptr;
  st = CreateMiniportTopology(&topo_mini, GUID_NULL, nullptr, NonPagedPoolNx);
  if (!NT_SUCCESS(st)) {
    topo_port->Release();
    return st;
  }

  st = InstallWaveSubdevice(device_obj, topo_port, topo_mini, resource_list, L"Topology");
  topo_mini->Release();
  topo_port->Release();
  return st;
}
