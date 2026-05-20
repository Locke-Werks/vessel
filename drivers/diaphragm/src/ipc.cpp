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

#include "ipc.h"

namespace ipc {

  NTSTATUS Open(_Out_ DIAPHRAGM_SHM **out_shm,
                 _Out_ HANDLE *out_user_handle) {
    PAGED_CODE();
    *out_shm = nullptr;
    *out_user_handle = nullptr;

    // Create a nonpaged-pool-backed section the size of DIAPHRAGM_SHM.
    // We need NX-disabled (audio data is data, not code) and visible to
    // the calling user-mode process.
    LARGE_INTEGER size {};
    size.QuadPart = sizeof(DIAPHRAGM_SHM);

    OBJECT_ATTRIBUTES oa;
    InitializeObjectAttributes(&oa, nullptr, OBJ_KERNEL_HANDLE, nullptr, nullptr);

    HANDLE section_handle = nullptr;
    NTSTATUS st = ZwCreateSection(&section_handle,
                                    SECTION_ALL_ACCESS,
                                    &oa,
                                    &size,
                                    PAGE_READWRITE,
                                    SEC_COMMIT,
                                    nullptr);
    if (!NT_SUCCESS(st)) return st;

    // Map a kernel view so the wave miniport can drain. Cleaned up in Close().
    PVOID kview = nullptr;
    SIZE_T view_size = sizeof(DIAPHRAGM_SHM);
    st = ZwMapViewOfSection(section_handle,
                              ZwCurrentProcess(),
                              &kview,
                              0,
                              0,
                              nullptr,
                              &view_size,
                              ViewShare,
                              0,
                              PAGE_READWRITE);
    if (!NT_SUCCESS(st)) {
      ZwClose(section_handle);
      return st;
    }

    RtlZeroMemory(kview, sizeof(DIAPHRAGM_SHM));
    *out_shm = static_cast<DIAPHRAGM_SHM *>(kview);

    // Duplicate the section handle into the user process so it can map.
    // The IO Manager invokes us in the context of the calling thread,
    // so the user mode process is ZwCurrentProcess()'s peer here only
    // when the IOCTL is METHOD_BUFFERED — caller validates.
    HANDLE user_handle = nullptr;
    st = ZwDuplicateObject(ZwCurrentProcess(),
                             section_handle,
                             ZwCurrentProcess(),
                             &user_handle,
                             SECTION_MAP_READ | SECTION_MAP_WRITE,
                             OBJ_INHERIT,
                             DUPLICATE_SAME_ACCESS);
    ZwClose(section_handle);
    if (!NT_SUCCESS(st)) {
      ZwUnmapViewOfSection(ZwCurrentProcess(), kview);
      *out_shm = nullptr;
      return st;
    }
    *out_user_handle = user_handle;
    return STATUS_SUCCESS;
  }

  void Close(_In_ DIAPHRAGM_SHM *shm) {
    if (!shm) return;
    // Atomically drain to write_off so the wave miniport stops pulling
    // stale samples on the way out.
    InterlockedExchange(reinterpret_cast<LONG *>(&shm->read_off),
                         static_cast<LONG>(shm->write_off));
    ZwUnmapViewOfSection(ZwCurrentProcess(), shm);
  }

  ULONG Drain(_Inout_ DIAPHRAGM_SHM *shm, _Out_writes_bytes_(n) PUCHAR dst, _In_ ULONG n) {
    if (!shm || !dst || n == 0) return 0;

    constexpr ULONG mask = DIAPHRAGM_RING_BYTES - 1;
    ULONG ro = shm->read_off & mask;
    ULONG wo = shm->write_off & mask;

    // Available bytes (wo - ro modulo DIAPHRAGM_RING_BYTES).
    ULONG avail = (wo - ro) & mask;
    if (avail == 0) {
      // Underrun — return silence (caller zeros dst). We don't fill;
      // the wave miniport's GetReadPacket fills with silence on short reads.
      return 0;
    }
    if (n > avail) n = avail;

    // Copy in up to two segments to handle the wraparound.
    if (ro + n <= DIAPHRAGM_RING_BYTES) {
      RtlCopyMemory(dst, &shm->ring[ro], n);
    } else {
      ULONG first = DIAPHRAGM_RING_BYTES - ro;
      RtlCopyMemory(dst, &shm->ring[ro], first);
      RtlCopyMemory(dst + first, &shm->ring[0], n - first);
    }

    InterlockedExchange(reinterpret_cast<LONG *>(&shm->read_off),
                         static_cast<LONG>((ro + n) & mask));
    return n;
  }

}  // namespace ipc
