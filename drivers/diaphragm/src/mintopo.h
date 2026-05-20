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

// Topology miniport — defines the audio routing graph the OS exposes
// in Sound Settings. Single KSNODETYPE_MICROPHONE source, single bridge
// pin to the wave subdevice. Matches what a USB headset looks like to
// Windows.

#pragma once

#include "common.h"

class CMiniportTopology : public IMiniportTopology {
public:
  CMiniportTopology() = default;
  ~CMiniportTopology() = default;

  STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&_refs); }
  STDMETHODIMP_(ULONG) Release() override {
    LONG r = InterlockedDecrement(&_refs);
    if (r == 0) delete this;
    return r;
  }
  STDMETHODIMP QueryInterface(REFIID iid, void **out) override;

  STDMETHODIMP GetDescription(_Out_ PPCFILTER_DESCRIPTOR *desc) override;
  STDMETHODIMP DataRangeIntersection(
    ULONG pin_id,
    PKSDATARANGE client_dr,
    PKSDATARANGE my_dr,
    ULONG out_size,
    PVOID out_data,
    PULONG out_data_actual) override;
  STDMETHODIMP Init(PUNKNOWN unknown_adapter,
                     PRESOURCELIST resource_list,
                     PPORTTOPOLOGY port) override;

private:
  LONG _refs = 1;
  PPORTTOPOLOGY _port = nullptr;
};
