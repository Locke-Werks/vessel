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

#include "src/logging.h"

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

    [[nodiscard]] bool start(demand_callback_t callback,
                              demand_monitor_config_t config) {
      if (_running.exchange(true)) {
        BOOST_LOG(warning) << "Larynx::start called while already running";
        return false;
      }

      _callback = std::move(callback);
      _config = std::move(config);
      // Normalize filter list to lowercase; users may write "Teams.exe".
      for (auto &name : _config.filter) {
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      }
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
     * Demand debounce window from spec §4. A session must hold WASAPI
     * Active continuously for this long before it counts toward the
     * aggregate demand state. Probing apps that open and close capture
     * inside this window are silently filtered.
     */
    static constexpr auto DEBOUNCE_WINDOW = std::chrono::milliseconds(50);

    /**
     * Promote a single session from pending → debounced-active. Caller
     * holds _sessions_mutex. Increments the debounced count and fires
     * the callback with the appropriate reason code (spec §3.1):
     * 0x01 if this is the first active session, 0x02 if it joins others.
     */
    void promote_pending_locked(std::uint32_t pid) {
      auto it = _sessions.find(pid);
      if (it == _sessions.end()) return;
      if (it->second.is_active) return;  // already promoted
      it->second.is_active = true;

      const std::uint32_t prev = _active_count_debounced;
      ++_active_count_debounced;

      const std::uint8_t reason = (prev == 0)
        ? DEMAND_REASON_COLD_START
        : DEMAND_REASON_ADDITIVE;

      _last_published = demand_state_e::anticipating;
      publish_locked(demand_state_e::anticipating, reason);
    }

    /**
     * Account for a session leaving debounced-active state (Inactive,
     * Disconnected, or removed). Caller holds _sessions_mutex. If it
     * was the last active session, fire idle/STOP. Otherwise stay
     * silent — closing one process while others still capture is not
     * a wire event per spec §3.1 (no MIC_DEMAND_STOP_ADDITIVE exists).
     */
    void deactivate_locked(std::uint32_t pid) {
      auto it = _sessions.find(pid);
      if (it == _sessions.end()) return;
      if (!it->second.is_active) return;
      it->second.is_active = false;

      if (_active_count_debounced == 0) return;  // defensive
      --_active_count_debounced;
      if (_active_count_debounced > 0) return;

      _last_published = demand_state_e::idle;
      publish_locked(demand_state_e::idle, 0x00);
    }

    /**
     * Walk pending sessions, promote any that have held Active for the
     * full debounce window. Called from the STA pump every iteration
     * (~20 ms cadence). Caller holds _sessions_mutex.
     *
     * Latency harness: logs (now - pending_at) per promotion. That value is
     * "WASAPI event → Larynx callback fires" — DEBOUNCE_WINDOW (50 ms) + tick
     * polling lag (0–20 ms). Spec §7 budget for the host portion is < 100 ms;
     * grep `Larynx-detect-lat=` to aggregate samples.
     */
    void tick_debounce_locked() {
      if (_pending_active.empty()) return;
      const auto now = std::chrono::steady_clock::now();
      for (auto it = _pending_active.begin(); it != _pending_active.end(); ) {
        if (now - it->second >= DEBOUNCE_WINDOW) {
          const auto pid = it->first;
          const auto detect_lat_ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(now - it->second).count();
          it = _pending_active.erase(it);
          BOOST_LOG(info) << "Larynx-detect-lat=" << detect_lat_ms
                          << "ms pid=" << pid
                          << " (debounce=" << DEBOUNCE_WINDOW.count() << "ms + tick)";
          promote_pending_locked(pid);
        } else {
          ++it;
        }
      }
    }

    /**
     * Snapshot the current sessions and fire the user callback. Caller
     * holds _sessions_mutex. The callback runs under lock — keep it
     * short and non-blocking; see header docstring.
     */
    void publish_locked(demand_state_e state, std::uint8_t reason) {
      std::vector<demand_session_t> snapshot;
      snapshot.reserve(_sessions.size());
      for (const auto &[pid, sess] : _sessions) {
        snapshot.push_back(sess);
      }
      if (!_callback) return;
      try {
        _callback(state, reason, snapshot);
      } catch (const std::exception &e) {
        BOOST_LOG(warning) << "Larynx: callback threw: " << e.what();
      } catch (...) {
        BOOST_LOG(warning) << "Larynx: callback threw unknown exception";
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
    demand_monitor_config_t _config;
    demand_state_e _last_published {demand_state_e::idle};

    // Session map keyed by PID. demand_session_t::is_active here means
    // "debounced-active" (held WASAPI Active for >= DEBOUNCE_WINDOW).
    // Mutated only from the apartment thread but readable from the publish
    // path under the mutex.
    std::mutex _sessions_mutex;
    std::unordered_map<std::uint32_t, demand_session_t> _sessions;

    // Per-PID timestamps of the moment a session last entered WASAPI Active
    // and is awaiting promotion to debounced-active. Erased on
    // promotion/deactivation. Iterated each pump tick.
    std::unordered_map<std::uint32_t, std::chrono::steady_clock::time_point>
      _pending_active;

    // Count of currently debounced-active sessions. Cached so the publish
    // path doesn't re-scan the map on every transition. Always equals the
    // number of _sessions entries with is_active == true.
    std::uint32_t _active_count_debounced {0};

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
      const bool wasapi_active = (s == AudioSessionStateActive);
      std::lock_guard<std::mutex> lock(_parent->_sessions_mutex);
      auto it = _parent->_sessions.find(_pid);
      if (it == _parent->_sessions.end()) return S_OK;

      if (wasapi_active) {
        // Already promoted or already pending — no-op.
        if (it->second.is_active) return S_OK;
        if (_parent->_pending_active.count(_pid)) return S_OK;
        // Start the debounce window. Promotion happens in the pump tick.
        _parent->_pending_active[_pid] = std::chrono::steady_clock::now();
      } else {
        // Inactive. Cancel any pending promotion and deactivate if the
        // session had previously been promoted.
        _parent->_pending_active.erase(_pid);
        _parent->deactivate_locked(_pid);
      }
      return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnSessionDisconnected(AudioSessionDisconnectReason) override {
      std::lock_guard<std::mutex> lock(_parent->_sessions_mutex);
      _parent->_pending_active.erase(_pid);
      _parent->deactivate_locked(_pid);
      _parent->_sessions.erase(_pid);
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

    // Apply the configured filter. Filtered-out sessions are dropped on
    // the floor — no listener is registered, no entry in _sessions. They
    // therefore can't trigger demand and don't appear in callback snapshots.
    // Spec: docs/AUDIO_DEMAND_SPEC.md §8.1.
    using filter_mode_e = demand_monitor_config_t::filter_mode_e;
    if (_config.filter_mode != filter_mode_e::none) {
      const bool present = std::find(_config.filter.begin(),
                                      _config.filter.end(),
                                      name) != _config.filter.end();
      const bool blocked = (_config.filter_mode == filter_mode_e::whitelist && !present)
                          || (_config.filter_mode == filter_mode_e::blacklist && present);
      if (blocked) {
        sc2->Release();
        return;
      }
    }

    {
      std::lock_guard<std::mutex> lock(_sessions_mutex);
      // is_active starts false and only becomes true after the pump
      // promotes the session past the debounce window. If WASAPI reports
      // the session as already Active, seed the pending map so the next
      // tick promotes it.
      demand_session_t sess {
        .pid = static_cast<std::uint32_t>(pid),
        .process_name = name,
        .is_active = false,
      };
      _sessions[sess.pid] = sess;
      if (st == AudioSessionStateActive) {
        _pending_active[sess.pid] = std::chrono::steady_clock::now();
      }

      auto *ev = new session_state_listener(this, sc2, pid, std::move(name));
      sc2->RegisterAudioSessionNotification(ev);
      _registered.push_back(static_cast<IUnknown *>(ev));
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

    // STA pump. COM marshals events back here. Each iteration we also
    // service the debounce timer; 20 ms cadence is fine inside a 50 ms
    // window (worst-case promotion lag is one tick = ~20 ms).
    while (WaitForSingleObject(_shutdown_event, 0) != WAIT_OBJECT_0) {
      MSG msg;
      while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
      }
      {
        std::lock_guard<std::mutex> lock(_sessions_mutex);
        tick_debounce_locked();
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

  bool demand_monitor_t::start(demand_callback_t callback,
                                demand_monitor_config_t config) {
    return _impl->start(std::move(callback), std::move(config));
  }

  void demand_monitor_t::stop() {
    _impl->stop();
  }

}  // namespace audio
