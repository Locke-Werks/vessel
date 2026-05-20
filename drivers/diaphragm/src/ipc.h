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

// Shared-memory ring buffer. The user-mode host process maps the
// section returned by IOCTL_DIAPHRAGM_OPEN, writes PCM samples at
// shm->write_off, then issues IOCTL_DIAPHRAGM_ADVANCE with the byte
// count. The wave miniport's GetReadPacket drains from shm->read_off.
//
// All offsets are byte offsets into shm->ring (which has DIAPHRAGM_RING_BYTES
// capacity). They wrap by ANDing with (DIAPHRAGM_RING_BYTES - 1).
//
// Concurrency: write_off mutated only by user-mode under the IOCTL serialization
// the driver provides (one open instance at a time per session); read_off
// mutated only by the wave-cyclic position thread. Both use atomic 32-bit
// operations to avoid torn reads across the user / kernel boundary.

#pragma once

#include "common.h"

struct DIAPHRAGM_SHM {
  // Read by user-mode (mapped), only ever written by driver. Atomic 32-bit.
  ULONG read_off;
  ULONG _pad0[3];           // cache-line separation

  // Written by user-mode (mapped), read by driver. Atomic 32-bit.
  ULONG write_off;
  ULONG _pad1[3];

  UCHAR ring[DIAPHRAGM_RING_BYTES];
};

static_assert(sizeof(DIAPHRAGM_SHM) <= 0x20000,
              "DIAPHRAGM_SHM larger than 128 KB — bump section size in IOCTL");

namespace ipc {

  // Allocates the section, maps a kernel-mode pointer, and returns a HANDLE
  // ready to hand back to user-mode via the IOCTL output buffer. The HANDLE
  // is duplicated into the calling process so user-mode can MapViewOfFile it.
  NTSTATUS Open(_Out_ DIAPHRAGM_SHM **out_shm,
                 _Out_ HANDLE *out_user_handle);

  // Drains the ring (sets read_off = write_off), unmaps the kernel view,
  // closes the section. Called from IOCTL_DIAPHRAGM_CLOSE.
  void Close(_In_ DIAPHRAGM_SHM *shm);

  // Drain N bytes into `dst`, returning the actual amount drained (may be
  // less than N if the ring has less available). Updates read_off atomically.
  ULONG Drain(_Inout_ DIAPHRAGM_SHM *shm, _Out_writes_bytes_(n) PUCHAR dst, _In_ ULONG n);

}  // namespace ipc
