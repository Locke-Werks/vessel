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

#include "minwave.h"

// ─── KS pin and node descriptors ─────────────────────────────────────────

// One capture pin, one bridge pin (mic source). Standard topology for a
// single-direction audio-class capture device.

constexpr ULONG kPinCapture = 0;
constexpr ULONG kPinBridge  = 1;

static const KSDATARANGE_AUDIO kCaptureRange = {
  {
    sizeof(KSDATARANGE_AUDIO),
    0,
    0,
    0,
    STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO),
    STATICGUIDOF(KSDATAFORMAT_SUBTYPE_PCM),
    STATICGUIDOF(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX)
  },
  DIAPHRAGM_CHANNELS,
  DIAPHRAGM_BITS_PER_SAMPLE,
  DIAPHRAGM_BITS_PER_SAMPLE,
  DIAPHRAGM_SAMPLE_RATE_HZ,
  DIAPHRAGM_SAMPLE_RATE_HZ
};
static const PKSDATARANGE kCaptureRanges[] = { (PKSDATARANGE) &kCaptureRange };

static const KSDATARANGE kBridgeRange = {
  sizeof(KSDATARANGE),
  0, 0, 0,
  STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO),
  STATICGUIDOF(KSDATAFORMAT_SUBTYPE_ANALOG),
  STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE)
};
static const PKSDATARANGE kBridgeRanges[] = { (PKSDATARANGE) &kBridgeRange };

static const PCPIN_DESCRIPTOR kPins[] = {
  // 0: capture pin, KSPIN_COMMUNICATION_SINK so the audio engine writes here
  { 1, 1, 0, NULL,
    { 0, NULL, 0, NULL, 1, (PKSDATARANGE *) &kCaptureRanges, KSPIN_DATAFLOW_OUT,
      KSPIN_COMMUNICATION_BOTH, &KSCATEGORY_AUDIO, &KSAUDFNAME_RECORDING_CONTROL, 0 }
  },
  // 1: bridge pin (mic), KSPIN_DATAFLOW_IN so it represents "incoming sound"
  { 0, 0, 0, NULL,
    { 0, NULL, 0, NULL, 1, (PKSDATARANGE *) &kBridgeRanges, KSPIN_DATAFLOW_IN,
      KSPIN_COMMUNICATION_NONE, &KSCATEGORY_AUDIO, &KSNODETYPE_MICROPHONE, 0 }
  }
};

static const PCCONNECTION_DESCRIPTOR kConnections[] = {
  { PCFILTER_NODE, kPinBridge,  PCFILTER_NODE, kPinCapture }
};

static const PCFILTER_DESCRIPTOR kFilterDesc = {
  0,                                          // version
  NULL,                                        // AutomationTable
  sizeof(PCPIN_DESCRIPTOR),
  SIZEOF_ARRAY(kPins),
  kPins,
  0, NULL,                                     // nodes
  SIZEOF_ARRAY(kConnections),
  kConnections,
  0, NULL                                       // categories
};

// ─── IUnknown ────────────────────────────────────────────────────────────

STDMETHODIMP CMiniportWaveCyclic::QueryInterface(REFIID iid, void **out) {
  if (!out) return E_POINTER;
  if (IsEqualGUIDAligned(iid, IID_IUnknown) ||
      IsEqualGUIDAligned(iid, IID_IMiniport) ||
      IsEqualGUIDAligned(iid, IID_IMiniportWaveCyclic)) {
    *out = static_cast<IMiniportWaveCyclic *>(this);
  } else if (IsEqualGUIDAligned(iid, IID_IPowerNotify)) {
    *out = static_cast<IPowerNotify *>(this);
  } else {
    *out = nullptr;
    return E_NOINTERFACE;
  }
  AddRef();
  return S_OK;
}

// ─── IMiniport ───────────────────────────────────────────────────────────

STDMETHODIMP CMiniportWaveCyclic::GetDescription(_Out_ PPCFILTER_DESCRIPTOR *desc) {
  if (!desc) return STATUS_INVALID_PARAMETER;
  *desc = const_cast<PCFILTER_DESCRIPTOR *>(&kFilterDesc);
  return STATUS_SUCCESS;
}

STDMETHODIMP CMiniportWaveCyclic::DataRangeIntersection(
  ULONG pin_id,
  PKSDATARANGE client_dr,
  PKSDATARANGE my_dr,
  ULONG out_size,
  PVOID out_data,
  PULONG out_data_actual) {
  // Delegate to the standard handler — both our pins use audio data ranges.
  UNREFERENCED_PARAMETER(pin_id);
  return KsHandleDataIntersection(client_dr, my_dr, out_size, out_data, out_data_actual);
}

// ─── IMiniportWaveCyclic ─────────────────────────────────────────────────

STDMETHODIMP CMiniportWaveCyclic::Init(
  PUNKNOWN unknown_adapter,
  PRESOURCELIST /*resource_list*/,
  PPORTWAVECYCLIC port) {
  PAGED_CODE();
  UNREFERENCED_PARAMETER(unknown_adapter);
  _port = port;
  if (_port) _port->AddRef();

  // Open the IPC ring on the kernel side so the wave stream can drain
  // from it. The user-mode HANDLE is delivered via IOCTL_DIAPHRAGM_OPEN
  // separately (see ipc.cpp); here we only need the kernel pointer to
  // the same shared memory.
  HANDLE unused {};
  NTSTATUS st = ipc::Open(&_shm, &unused);
  if (NT_SUCCESS(st) && unused) ZwClose(unused);
  return st;
}

// Stream impl — minimal. Real audio framework hooks (NewStream returning a
// IMiniportWaveCyclicStream that uses _shm) live here in a full build; this
// scaffold returns STATUS_NOT_IMPLEMENTED so the surface is clear without
// pretending to work. The follow-up wiring is small and well-bounded.
STDMETHODIMP CMiniportWaveCyclic::NewStream(
  PMINIPORTWAVECYCLICSTREAM * /*stream*/,
  PUNKNOWN /*outer*/,
  POOL_TYPE /*pool_type*/,
  ULONG /*pin_id*/,
  BOOLEAN /*capture*/,
  PKSDATAFORMAT /*format*/,
  PDMA_CHANNEL * /*out_dma*/,
  PSERVICEGROUP * /*out_service_group*/) {
  PAGED_CODE();
  // TODO: instantiate CMiniportWaveCyclicStream that:
  //   - allocates a DMA channel via PcNewDmaChannel
  //   - allocates a service group via PcNewServiceGroup
  //   - on each interval timer tick, calls ipc::Drain(_shm, dma_buffer, n)
  //     and zeros the rest of the buffer (silence on underrun)
  return STATUS_NOT_IMPLEMENTED;
}

// ─── Factory ─────────────────────────────────────────────────────────────

extern "C" NTSTATUS CreateMiniportWaveCyclic(
  _Out_ PUNKNOWN *unknown,
  _In_ REFCLSID class_id,
  _In_opt_ PUNKNOWN outer,
  _In_ POOL_TYPE pool_type) {
  UNREFERENCED_PARAMETER(class_id);
  UNREFERENCED_PARAMETER(outer);
  UNREFERENCED_PARAMETER(pool_type);
  if (!unknown) return STATUS_INVALID_PARAMETER;

  auto *miniport = new(NonPagedPoolNx, DIAPHRAGM_POOL_TAG) CMiniportWaveCyclic();
  if (!miniport) return STATUS_INSUFFICIENT_RESOURCES;

  *unknown = static_cast<IMiniportWaveCyclic *>(miniport);
  return STATUS_SUCCESS;
}
