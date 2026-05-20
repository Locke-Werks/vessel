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

#include "mintopo.h"

constexpr ULONG kTopoPinMic    = 0;
constexpr ULONG kTopoPinBridge = 1;

static const KSDATARANGE kRange = {
  sizeof(KSDATARANGE), 0, 0, 0,
  STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO),
  STATICGUIDOF(KSDATAFORMAT_SUBTYPE_ANALOG),
  STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE)
};
static const PKSDATARANGE kRanges[] = { (PKSDATARANGE) &kRange };

static const PCPIN_DESCRIPTOR kPins[] = {
  // 0: physical microphone source (visible in Sound Settings)
  { 0, 0, 0, NULL,
    { 0, NULL, 0, NULL, 1, (PKSDATARANGE *) &kRanges, KSPIN_DATAFLOW_IN,
      KSPIN_COMMUNICATION_NONE, &KSCATEGORY_AUDIO, &KSNODETYPE_MICROPHONE, 0 }
  },
  // 1: bridge to wave subdevice
  { 0, 0, 0, NULL,
    { 0, NULL, 0, NULL, 1, (PKSDATARANGE *) &kRanges, KSPIN_DATAFLOW_OUT,
      KSPIN_COMMUNICATION_NONE, &KSCATEGORY_AUDIO, NULL, 0 }
  }
};

static const PCCONNECTION_DESCRIPTOR kConnections[] = {
  { PCFILTER_NODE, kTopoPinMic, PCFILTER_NODE, kTopoPinBridge }
};

static const PCFILTER_DESCRIPTOR kFilterDesc = {
  0, NULL,
  sizeof(PCPIN_DESCRIPTOR), SIZEOF_ARRAY(kPins), kPins,
  0, NULL,
  SIZEOF_ARRAY(kConnections), kConnections,
  0, NULL
};

STDMETHODIMP CMiniportTopology::QueryInterface(REFIID iid, void **out) {
  if (!out) return E_POINTER;
  if (IsEqualGUIDAligned(iid, IID_IUnknown) ||
      IsEqualGUIDAligned(iid, IID_IMiniport) ||
      IsEqualGUIDAligned(iid, IID_IMiniportTopology)) {
    *out = static_cast<IMiniportTopology *>(this);
    AddRef();
    return S_OK;
  }
  *out = nullptr;
  return E_NOINTERFACE;
}

STDMETHODIMP CMiniportTopology::GetDescription(_Out_ PPCFILTER_DESCRIPTOR *desc) {
  *desc = const_cast<PCFILTER_DESCRIPTOR *>(&kFilterDesc);
  return STATUS_SUCCESS;
}

STDMETHODIMP CMiniportTopology::DataRangeIntersection(
  ULONG pin_id, PKSDATARANGE client_dr, PKSDATARANGE my_dr,
  ULONG out_size, PVOID out_data, PULONG out_data_actual) {
  UNREFERENCED_PARAMETER(pin_id);
  return KsHandleDataIntersection(client_dr, my_dr, out_size, out_data, out_data_actual);
}

STDMETHODIMP CMiniportTopology::Init(PUNKNOWN /*unk*/,
                                       PRESOURCELIST /*rl*/,
                                       PPORTTOPOLOGY port) {
  PAGED_CODE();
  _port = port;
  if (_port) _port->AddRef();
  return STATUS_SUCCESS;
}

extern "C" NTSTATUS CreateMiniportTopology(_Out_ PUNKNOWN *unknown,
                                             _In_ REFCLSID /*class_id*/,
                                             _In_opt_ PUNKNOWN /*outer*/,
                                             _In_ POOL_TYPE /*pool_type*/) {
  if (!unknown) return STATUS_INVALID_PARAMETER;
  auto *m = new(NonPagedPoolNx, DIAPHRAGM_POOL_TAG) CMiniportTopology();
  if (!m) return STATUS_INSUFFICIENT_RESOURCES;
  *unknown = static_cast<IMiniportTopology *>(m);
  return STATUS_SUCCESS;
}
