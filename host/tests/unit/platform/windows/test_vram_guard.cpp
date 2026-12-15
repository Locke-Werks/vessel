/**
 * @file tests/unit/platform/windows/test_vram_guard.cpp
 * @brief Test the video memory reservation state machine in src/platform/windows/vram_guard.h.
 */
#ifdef _WIN32
  #include "../../../tests_common.h"

  #include <src/platform/windows/vram_guard.h>

namespace {

  /**
   * Fake adapter: reports whatever local usage the test sets and records every reservation.
   * Only the IDXGIAdapter3 members vram_guard calls do anything.
   */
  class fake_adapter_t: public IDXGIAdapter3 {
  public:
    UINT64 usage = 0;
    UINT64 available = 0;
    std::vector<UINT64> reservations;
    ULONG refs = 1;

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **out) override {
      if (riid == __uuidof(IDXGIAdapter3) || riid == __uuidof(IDXGIAdapter) || riid == __uuidof(IUnknown)) {
        *out = static_cast<IDXGIAdapter3 *>(this);
        AddRef();
        return S_OK;
      }
      *out = nullptr;
      return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override {
      return ++refs;
    }

    ULONG STDMETHODCALLTYPE Release() override {
      return --refs;
    }

    // IDXGIObject
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID, UINT, const void *) override {
      return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID, const IUnknown *) override {
      return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID, UINT *, void *) override {
      return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE GetParent(REFIID, void **) override {
      return E_NOTIMPL;
    }

    // IDXGIAdapter
    HRESULT STDMETHODCALLTYPE EnumOutputs(UINT, IDXGIOutput **) override {
      return DXGI_ERROR_NOT_FOUND;
    }

    HRESULT STDMETHODCALLTYPE GetDesc(DXGI_ADAPTER_DESC *) override {
      return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE CheckInterfaceSupport(REFGUID, LARGE_INTEGER *) override {
      return E_NOTIMPL;
    }

    // IDXGIAdapter1, IDXGIAdapter2
    HRESULT STDMETHODCALLTYPE GetDesc1(DXGI_ADAPTER_DESC1 *) override {
      return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE GetDesc2(DXGI_ADAPTER_DESC2 *) override {
      return E_NOTIMPL;
    }

    // IDXGIAdapter3
    HRESULT STDMETHODCALLTYPE RegisterHardwareContentProtectionTeardownStatusEvent(HANDLE, DWORD *) override {
      return E_NOTIMPL;
    }

    void STDMETHODCALLTYPE UnregisterHardwareContentProtectionTeardownStatus(DWORD) override {}

    HRESULT STDMETHODCALLTYPE QueryVideoMemoryInfo(UINT, DXGI_MEMORY_SEGMENT_GROUP group, DXGI_QUERY_VIDEO_MEMORY_INFO *info) override {
      *info = {};
      if (group == DXGI_MEMORY_SEGMENT_GROUP_LOCAL) {
        info->Budget = available * 2;
        info->CurrentUsage = usage;
        info->AvailableForReservation = available;
        info->CurrentReservation = reservations.empty() ? 0 : reservations.back();
      }
      return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetVideoMemoryReservation(UINT, DXGI_MEMORY_SEGMENT_GROUP, UINT64 bytes) override {
      reservations.push_back(bytes);
      return S_OK;
    }

    HRESULT STDMETHODCALLTYPE RegisterVideoMemoryBudgetChangeNotificationEvent(HANDLE, DWORD *) override {
      return E_NOTIMPL;
    }

    void STDMETHODCALLTYPE UnregisterVideoMemoryBudgetChangeNotification(DWORD) override {}
  };

  constexpr UINT64 mib = 1024 * 1024;

  struct VramGuardTest: testing::Test {
    fake_adapter_t adapter;
    bool saved_protect = config::video.nv.vram_protect;

    void SetUp() override {
      config::video.nv.vram_protect = true;
      adapter.available = 8000 * mib;
    }

    void TearDown() override {
      config::video.nv.vram_protect = saved_protect;
    }
  };

}  // namespace

TEST_F(VramGuardTest, ReservesUsagePlusTenPercent) {
  vram_guard::session_t session;
  session.attach(&adapter);
  adapter.usage = 1000 * mib;
  vram_guard::refresh("test");
  ASSERT_EQ(adapter.reservations.size(), 1u);
  EXPECT_EQ(adapter.reservations.back(), 1100 * mib);
}

TEST_F(VramGuardTest, ReservationIsCappedAtAvailable) {
  vram_guard::session_t session;
  session.attach(&adapter);
  adapter.usage = 7900 * mib;
  vram_guard::refresh("test");
  ASSERT_EQ(adapter.reservations.size(), 1u);
  EXPECT_EQ(adapter.reservations.back(), 8000 * mib);
}

TEST_F(VramGuardTest, SmallGrowthDoesNotReReserve) {
  vram_guard::session_t session;
  session.attach(&adapter);
  adapter.usage = 1000 * mib;
  vram_guard::refresh("test");
  adapter.usage = 1040 * mib;  // target 1144 MiB, within 5% of 1100 MiB
  vram_guard::refresh("test");
  EXPECT_EQ(adapter.reservations.size(), 1u);
  adapter.usage = 1100 * mib;  // target 1210 MiB, past 5%
  vram_guard::refresh("test");
  ASSERT_EQ(adapter.reservations.size(), 2u);
  EXPECT_EQ(adapter.reservations.back(), 1210 * mib);
}

TEST_F(VramGuardTest, NeverShrinksWhilePagedOut) {
  vram_guard::session_t session;
  session.attach(&adapter);
  adapter.usage = 1000 * mib;
  vram_guard::refresh("test");
  adapter.usage = 15 * mib;  // what paging looks like from inside the process
  vram_guard::refresh("test");
  EXPECT_EQ(adapter.reservations.size(), 1u);
}

TEST_F(VramGuardTest, ReleasedOnlyWhenLastSessionEnds) {
  {
    vram_guard::session_t first;
    first.attach(&adapter);
    adapter.usage = 1000 * mib;
    vram_guard::refresh("test");
    {
      vram_guard::session_t second;
      second.attach(&adapter);
    }
    EXPECT_EQ(adapter.reservations.size(), 1u);
  }
  ASSERT_EQ(adapter.reservations.size(), 2u);
  EXPECT_EQ(adapter.reservations.back(), 0u);
  EXPECT_EQ(adapter.refs, 1u);  // the guard dropped its reference
}

TEST_F(VramGuardTest, DisabledDoesNothing) {
  config::video.nv.vram_protect = false;
  vram_guard::session_t session;
  session.attach(&adapter);
  adapter.usage = 1000 * mib;
  vram_guard::refresh("test");
  EXPECT_TRUE(adapter.reservations.empty());
  EXPECT_EQ(adapter.refs, 1u);
}

TEST_F(VramGuardTest, NoReservationWithoutSession) {
  adapter.usage = 1000 * mib;
  vram_guard::refresh("test");
  EXPECT_TRUE(adapter.reservations.empty());
}
#endif
