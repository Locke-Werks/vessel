// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

// Larynx — host-side WASAPI demand monitor implementation.
//
// Translation of the Phase 0.5 spike (spike/mic_watcher/mic_watcher.cpp)
// into a host-integrated component. The detection logic is the same:
//   IMMDeviceEnumerator -> default capture endpoint
//   -> IAudioSessionManager2 -> IAudioSessionNotification (new sessions)
//   -> IAudioSessionEvents (state transitions per session)
//
// The spike printed to stdout. This file fires a callback into the host's
// control-channel layer (wired in subsequent PRs).

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#include <unordered_map>

#include <boost/log/trivial.hpp>
#define BOOST_LOG(severity) BOOST_LOG_TRIVIAL(severity)

#include "demand_monitor.h"

namespace audio {

  namespace {

    /**
     * Convert a wide-char string to UTF-8 lowercased basename for process
     * name comparison. Returns empty string on failure.
     */
    std::string narrow_basename_lower(const wchar_t *full_path) {
      if (!full_path) return {};

      std::wstring w(full_path);
      auto slash = w.find_last_of(L"\\/");
      if (slash != std::wstring::npos) {
        w = w.substr(slash + 1);
      }
      std::transform(w.begin(), w.end(), w.begin(),
                     [](wchar_t c) { return static_cast<wchar_t>(std::tolower(c)); });

      int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
      if (len <= 1) return {};
      std::string s(static_cast<std::size_t>(len - 1), '\0');
      WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), len, nullptr, nullptr);
      return s;
    }

    std::string process_name_for_pid(DWORD pid) {
      if (pid == 0) return "system";
      HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
      if (!h) return {};
      wchar_t buf[MAX_PATH] = {0};
      DWORD n = MAX_PATH;
      std::string out;
      if (QueryFullProcessImageNameW(h, 0, buf, &n)) {
        out = narrow_basename_lower(buf);
      }
      CloseHandle(h);
      return out;
    }

  }  // namespace

  // ─── pImpl ──────────────────────────────────────────────────────────────

  struct demand_monitor_t::impl {
    impl() = default;
    ~impl() {
      stop();
    }

    impl(const impl &) = delete;
    impl &operator=(const impl &) = delete;

    [[nodiscard]] bool start(demand_callback_t callback) {
      if (_running.exchange(true)) {
        BOOST_LOG(warning) << "Larynx::start called while already running";
        return false;
      }

      _callback = std::move(callback);
      _last_published = demand_state_e::idle;
      _shutdown_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
      if (!_shutdown_event) {
        _running = false;
        BOOST_LOG(error) << "Larynx: failed to create shutdown event";
        return false;
      }

      _ready_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
      _start_ok.store(false);
      _thread = std::thread([this]() { thread_body(); });

      // Wait for the apartment thread to finish init or fail.
      WaitForSingleObject(_ready_event, 5000);
      CloseHandle(_ready_event);
      _ready_event = nullptr;

      if (!_start_ok.load()) {
        // Init failed; tear down the thread we just spawned.
        SetEvent(_shutdown_event);
        if (_thread.joinable()) _thread.join();
        CloseHandle(_shutdown_event);
        _shutdown_event = nullptr;
        _running = false;
        return false;
      }

      BOOST_LOG(info) << "Larynx started; watching default capture endpoint";
      return true;
    }

    void stop() {
      if (!_running.exchange(false)) return;

      if (_shutdown_event) SetEvent(_shutdown_event);
      if (_thread.joinable()) _thread.join();
      if (_shutdown_event) {
        CloseHandle(_shutdown_event);
        _shutdown_event = nullptr;
      }

      BOOST_LOG(info) << "Larynx stopped";
    }

    /**
     * Re-evaluate aggregate state from the current session map and emit a
     * callback if it transitioned. Called under _sessions_mutex.
     */
    void publish_if_changed_locked() {
      const bool any_active = std::any_of(
        _sessions.begin(), _sessions.end(),
        [](const auto &kv) { return kv.second.is_active; });

      const auto next = any_active
        ? demand_state_e::anticipating
        : demand_state_e::idle;

      if (next == _last_published) return;
      _last_published = next;

      // Snapshot for the callback (release lock before calling user code).
      std::vector<demand_session_t> snapshot;
      snapshot.reserve(_sessions.size());
      for (const auto &[pid, sess] : _sessions) {
        snapshot.push_back(sess);
      }

      if (_callback) {
        try {
          _callback(next, snapshot);
        } catch (const std::exception &e) {
          BOOST_LOG(warning) << "Larynx: callback threw: " << e.what();
        } catch (...) {
          BOOST_LOG(warning) << "Larynx: callback threw unknown exception";
        }
      }
    }

   private:
    void thread_body();
    void register_existing_sessions(IAudioSessionManager2 *mgr);
    void register_session(IAudioSessionControl *sc);

    std::atomic<bool> _running {false};
    std::atomic<bool> _start_ok {false};
    std::thread _thread;
    HANDLE _shutdown_event {nullptr};
    HANDLE _ready_event {nullptr};

    demand_callback_t _callback;
    demand_state_e _last_published {demand_state_e::idle};

    // Session map keyed by PID. Mutated only from the apartment thread, but
    // the publish path can read; small mutex covers it.
    std::mutex _sessions_mutex;
    std::unordered_map<std::uint32_t, demand_session_t> _sessions;

    // Holds COM-registered notification objects so they outlive the thread
    // body and are released cleanly at shutdown. Vector of IUnknown* so
    // we can store both IAudioSessionNotification and per-session
    // IAudioSessionEvents impls uniformly.
    std::vector<IUnknown *> _registered;

    // Owning references to the manager and session enumerator so events
    // keep firing for the monitor's lifetime.
    IAudioSessionManager2 *_mgr {nullptr};

    // Friends — internal callback objects access the impl directly.
    friend class new_session_listener;
    friend class session_state_listener;
  };

  // ─── COM callback objects ───────────────────────────────────────────────

  /**
   * Per-session listener. One instance per discovered session. Pushes
   * state changes back into the monitor's session map.
   */
  class session_state_listener: public IAudioSessionEvents {
  public:
    session_state_listener(demand_monitor_t::impl *parent,
                           IAudioSessionControl2 *ctrl,
                           DWORD pid,
                           std::string process_name)
      : _parent(parent), _ctrl(ctrl), _pid(pid), _name(std::move(process_name)) {
      _ctrl->AddRef();
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override {
      if (!ppv) return E_POINTER;
      if (riid == __uuidof(IUnknown) || riid == __uuidof(IAudioSessionEvents)) {
        *ppv = static_cast<IAudioSessionEvents *>(this);
        AddRef();
        return S_OK;
      }
      *ppv = nullptr;
      return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return _refs.fetch_add(1) + 1; }
    ULONG STDMETHODCALLTYPE Release() override {
      ULONG r = _refs.fetch_sub(1) - 1;
      if (r == 0) {
        if (_ctrl) _ctrl->Release();
        delete this;
      }
      return r;
    }

    HRESULT STDMETHODCALLTYPE OnStateChanged(AudioSessionState s) override {
      const bool active = (s == AudioSessionStateActive);
      {
        std::lock_guard<std::mutex> lock(_parent->_sessions_mutex);
        auto it = _parent->_sessions.find(_pid);
        if (it == _parent->_sessions.end()) return S_OK;
        if (it->second.is_active == active) return S_OK;
        it->second.is_active = active;
        _parent->publish_if_changed_locked();
      }
      return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnSessionDisconnected(AudioSessionDisconnectReason) override {
      std::lock_guard<std::mutex> lock(_parent->_sessions_mutex);
      _parent->_sessions.erase(_pid);
      _parent->publish_if_changed_locked();
      return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnDisplayNameChanged(LPCWSTR, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnIconPathChanged(LPCWSTR, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnSimpleVolumeChanged(float, BOOL, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnChannelVolumeChanged(DWORD, float *, DWORD, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnGroupingParamChanged(LPCGUID, LPCGUID) override { return S_OK; }

  private:
    demand_monitor_t::impl *_parent;
    IAudioSessionControl2 *_ctrl;
    DWORD _pid;
    std::string _name;
    std::atomic<ULONG> _refs {1};
  };

  /**
   * New-session listener. One instance per monitor lifetime. When WASAPI
   * sees a new session on the watched endpoint, this fires; the monitor
   * adds it to the map and registers a per-session listener.
   */
  class new_session_listener: public IAudioSessionNotification {
  public:
    explicit new_session_listener(demand_monitor_t::impl *parent)
      : _parent(parent) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override {
      if (!ppv) return E_POINTER;
      if (riid == __uuidof(IUnknown) || riid == __uuidof(IAudioSessionNotification)) {
        *ppv = static_cast<IAudioSessionNotification *>(this);
        AddRef();
        return S_OK;
      }
      *ppv = nullptr;
      return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return _refs.fetch_add(1) + 1; }
    ULONG STDMETHODCALLTYPE Release() override {
      ULONG r = _refs.fetch_sub(1) - 1;
      if (r == 0) delete this;
      return r;
    }

    HRESULT STDMETHODCALLTYPE OnSessionCreated(IAudioSessionControl *sc) override {
      if (!sc) return S_OK;
      _parent->register_session(sc);
      return S_OK;
    }

  private:
    demand_monitor_t::impl *_parent;
    std::atomic<ULONG> _refs {1};
  };

  // ─── impl methods that need callback types defined ──────────────────────

  void demand_monitor_t::impl::register_session(IAudioSessionControl *sc) {
    IAudioSessionControl2 *sc2 = nullptr;
    if (FAILED(sc->QueryInterface(__uuidof(IAudioSessionControl2),
                                  reinterpret_cast<void **>(&sc2)))) {
      return;
    }

    DWORD pid = 0;
    sc2->GetProcessId(&pid);
    AudioSessionState st = AudioSessionStateInactive;
    sc2->GetState(&st);

    auto name = process_name_for_pid(pid);

    {
      std::lock_guard<std::mutex> lock(_sessions_mutex);
      demand_session_t sess {
        .pid = static_cast<std::uint32_t>(pid),
        .process_name = name,
        .is_active = (st == AudioSessionStateActive),
      };
      _sessions[sess.pid] = sess;

      auto *ev = new session_state_listener(this, sc2, pid, std::move(name));
      sc2->RegisterAudioSessionNotification(ev);
      _registered.push_back(static_cast<IUnknown *>(ev));

      publish_if_changed_locked();
    }

    sc2->Release();
  }

  void demand_monitor_t::impl::register_existing_sessions(IAudioSessionManager2 *mgr) {
    IAudioSessionEnumerator *sessions = nullptr;
    if (FAILED(mgr->GetSessionEnumerator(&sessions))) return;

    int count = 0;
    sessions->GetCount(&count);
    for (int i = 0; i < count; ++i) {
      IAudioSessionControl *sc = nullptr;
      if (SUCCEEDED(sessions->GetSession(i, &sc))) {
        register_session(sc);
        sc->Release();
      }
    }
    sessions->Release();
  }

  void demand_monitor_t::impl::thread_body() {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(hr)) {
      BOOST_LOG(error) << "Larynx: CoInitializeEx failed 0x" << std::hex << hr;
      SetEvent(_ready_event);
      return;
    }

    IMMDeviceEnumerator *enumerator = nullptr;
    hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                          __uuidof(IMMDeviceEnumerator),
                          reinterpret_cast<void **>(&enumerator));
    if (FAILED(hr)) {
      BOOST_LOG(error) << "Larynx: MMDeviceEnumerator init failed 0x" << std::hex << hr;
      CoUninitialize();
      SetEvent(_ready_event);
      return;
    }

    IMMDevice *device = nullptr;
    hr = enumerator->GetDefaultAudioEndpoint(eCapture, eMultimedia, &device);
    if (FAILED(hr)) {
      BOOST_LOG(error) << "Larynx: no default capture endpoint 0x" << std::hex << hr;
      enumerator->Release();
      CoUninitialize();
      SetEvent(_ready_event);
      return;
    }

    hr = device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr,
                          reinterpret_cast<void **>(&_mgr));
    if (FAILED(hr)) {
      BOOST_LOG(error) << "Larynx: IAudioSessionManager2 activation failed 0x" << std::hex << hr;
      device->Release();
      enumerator->Release();
      CoUninitialize();
      SetEvent(_ready_event);
      return;
    }

    register_existing_sessions(_mgr);

    auto *new_listener = new new_session_listener(this);
    _mgr->RegisterSessionNotification(new_listener);
    _registered.push_back(static_cast<IUnknown *>(new_listener));

    _start_ok.store(true);
    SetEvent(_ready_event);

    // STA pump. COM marshals events back here.
    while (WaitForSingleObject(_shutdown_event, 0) != WAIT_OBJECT_0) {
      MSG msg;
      while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
      }
      Sleep(20);
    }

    // Teardown.
    _mgr->UnregisterSessionNotification(new_listener);
    for (auto *u : _registered) {
      if (u) u->Release();
    }
    _registered.clear();

    _mgr->Release();
    _mgr = nullptr;
    device->Release();
    enumerator->Release();
    CoUninitialize();
  }

  // ─── public class — thin pImpl forwarder ────────────────────────────────

  demand_monitor_t::demand_monitor_t() : _impl(std::make_unique<impl>()) {}
  demand_monitor_t::~demand_monitor_t() = default;

  bool demand_monitor_t::start(demand_callback_t callback) {
    return _impl->start(std::move(callback));
  }

  void demand_monitor_t::stop() {
    _impl->stop();
  }

}  // namespace audio
