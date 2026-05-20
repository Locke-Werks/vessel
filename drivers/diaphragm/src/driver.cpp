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

// Diaphragm — DriverEntry. Delegates to PORTCLS for the audio-class
// boilerplate (AddDevice, PnP / power IRP routing) and registers our
// adapter init hook.

#include "common.h"

extern "C" NTSTATUS AddDevice(_In_ PDRIVER_OBJECT DriverObject,
                               _In_ PDEVICE_OBJECT PhysicalDeviceObject);

extern "C" DRIVER_INITIALIZE DriverEntry;

extern "C" NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject,
                                 _In_ PUNICODE_STRING RegistryPath) {
  PAGED_CODE();
  // PcInitializeAdapterDriver wires DriverObject->MajorFunction[*] for
  // IRP_MJ_PNP / POWER / DEVICE_CONTROL / SYSTEM_CONTROL plus the
  // standard PORTCLS unload handler. Our AddDevice is invoked once per
  // installed Diaphragm adapter (the INF only ever installs one).
  return PcInitializeAdapterDriver(DriverObject, RegistryPath, AddDevice);
}

extern "C" NTSTATUS AddDevice(_In_ PDRIVER_OBJECT DriverObject,
                               _In_ PDEVICE_OBJECT PhysicalDeviceObject) {
  PAGED_CODE();
  // PcAddAdapterDevice creates the FDO. We request 1 max subdevice
  // (wave) plus 1 for topology — PORTCLS handles the rest.
  return PcAddAdapterDevice(
    DriverObject,
    PhysicalDeviceObject,
    PcDispatchIrp,
    2,                      // max number of subdevices
    PORTCLS_AUDIO_EXTENSION_VERSION_CURRENT);
}
