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

// Diaphragm common definitions — sample format, GUIDs, IOCTL codes.

#pragma once

extern "C" {
#include <ntddk.h>
#include <ks.h>
#include <ksmedia.h>
#include <portcls.h>
}

// Driver-wide pool tag for ExAllocatePoolWithTag — shows up in !pool.
#define DIAPHRAGM_POOL_TAG 'phaD'  // "Diap" reversed

// Single supported wave format: 48 kHz, 16-bit signed PCM, stereo.
// Matches what the host's Opus decoder emits at default settings.
constexpr ULONG DIAPHRAGM_SAMPLE_RATE_HZ   = 48000;
constexpr ULONG DIAPHRAGM_CHANNELS         = 2;
constexpr ULONG DIAPHRAGM_BITS_PER_SAMPLE  = 16;
constexpr ULONG DIAPHRAGM_BYTES_PER_FRAME  = DIAPHRAGM_CHANNELS * DIAPHRAGM_BITS_PER_SAMPLE / 8;
constexpr ULONG DIAPHRAGM_BYTES_PER_SECOND = DIAPHRAGM_SAMPLE_RATE_HZ * DIAPHRAGM_BYTES_PER_FRAME;

// Ring buffer the user-mode host fills. 200 ms of capacity at 48 kHz / 16-bit
// stereo = 38,400 bytes; round to power-of-two for index masking.
constexpr ULONG DIAPHRAGM_RING_BYTES = 65536;
static_assert((DIAPHRAGM_RING_BYTES & (DIAPHRAGM_RING_BYTES - 1)) == 0,
              "DIAPHRAGM_RING_BYTES must be a power of two");

// IOCTLs exposed to user mode via \\.\Diaphragm device interface.
// IOCTL_DIAPHRAGM_OPEN          opens the shared-memory ring; returns a HANDLE
//                               to a section the caller maps for zero-copy
//                               sample writes.
// IOCTL_DIAPHRAGM_ADVANCE       called by user-mode after writing N bytes; the
//                               driver advances its write index by N.
// IOCTL_DIAPHRAGM_CLOSE         drops the section reference, drains the ring.
#define IOCTL_DIAPHRAGM_OPEN     CTL_CODE(FILE_DEVICE_SOUND, 0x801, METHOD_BUFFERED, FILE_READ_DATA | FILE_WRITE_DATA)
#define IOCTL_DIAPHRAGM_ADVANCE  CTL_CODE(FILE_DEVICE_SOUND, 0x802, METHOD_BUFFERED, FILE_WRITE_DATA)
#define IOCTL_DIAPHRAGM_CLOSE    CTL_CODE(FILE_DEVICE_SOUND, 0x803, METHOD_BUFFERED, FILE_READ_DATA)

// GUIDs for the wave + topology subdevices in the adapter.
// {2B6BC1D0-7BD9-4D1A-9B6E-D14A6E5C5A6A}
DEFINE_GUIDSTRUCT("2B6BC1D0-7BD9-4D1A-9B6E-D14A6E5C5A6A", IID_IAdapterCommonDiaphragm);
#define IID_IAdapterCommonDiaphragm DEFINE_GUIDNAMED(IID_IAdapterCommonDiaphragm)
