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

// WaveCyclic miniport. Exposes one capture pin at 48 kHz / 16-bit / stereo.
// The IMiniportWaveCyclicStream sets the cyclic buffer up; our DPC
// periodically transfers ring-buffer bytes from ipc::shm into the
// audio subsystem's cyclic buffer.

#pragma once

#include "common.h"
#include "ipc.h"

class CMiniportWaveCyclic : public IMiniportWaveCyclic, public IPowerNotify {
public:
  CMiniportWaveCyclic() = default;
  ~CMiniportWaveCyclic() = default;

  // IUnknown
  STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&_refs); }
  STDMETHODIMP_(ULONG) Release() override {
    LONG r = InterlockedDecrement(&_refs);
    if (r == 0) delete this;
    return r;
  }
  STDMETHODIMP QueryInterface(REFIID iid, void **out) override;

  // IMiniport
  STDMETHODIMP GetDescription(_Out_ PPCFILTER_DESCRIPTOR *desc) override;
  STDMETHODIMP DataRangeIntersection(
    ULONG pin_id,
    PKSDATARANGE client_dr,
    PKSDATARANGE my_dr,
    ULONG out_size,
    PVOID out_data,
    PULONG out_data_actual) override;

  // IMiniportWaveCyclic
  STDMETHODIMP Init(
    PUNKNOWN unknown_adapter,
    PRESOURCELIST resource_list,
    PPORTWAVECYCLIC port) override;
  STDMETHODIMP NewStream(
    PMINIPORTWAVECYCLICSTREAM *stream,
    PUNKNOWN outer,
    POOL_TYPE pool_type,
    ULONG pin_id,
    BOOLEAN capture,
    PKSDATAFORMAT format,
    PDMA_CHANNEL *out_dma,
    PSERVICEGROUP *out_service_group) override;

  // IPowerNotify
  STDMETHODIMP_(void) PowerChangeNotify(POWER_STATE state) override { UNREFERENCED_PARAMETER(state); }

private:
  LONG _refs = 1;
  PPORTWAVECYCLIC _port = nullptr;
  DIAPHRAGM_SHM *_shm = nullptr;     // set by adapter via the IPC channel
};

// Factory invoked by PORTCLS during AddDevice → AdapterCommon::InstallSubdevice.
extern "C" NTSTATUS CreateMiniportWaveCyclic(
  _Out_ PUNKNOWN *unknown,
  _In_ REFCLSID class_id,
  _In_opt_ PUNKNOWN outer,
  _In_ POOL_TYPE pool_type);
