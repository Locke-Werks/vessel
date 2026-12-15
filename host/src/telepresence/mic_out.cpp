/**
 * @file src/telepresence/mic_out.cpp
 * @brief Forwarded microphone playout into a named WASAPI endpoint.
 */
#include "mic_out.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#include "av_sync.h"
#include "src/logging.h"

#ifdef _WIN32
  #include <opus/opus.h>
  // clang-format off
  #include <windows.h>
  #include <audioclient.h>
  #include <functiondiscoverykeys_devpkey.h>
  #include <mmdeviceapi.h>
  // clang-format on
#endif

using namespace std::literals;

namespace telepresence {
  bool device_name_matches(const std::string &friendly_name, const std::string &pattern) {
    if (pattern.empty()) {
      return false;
    }
    auto it = std::search(friendly_name.begin(), friendly_name.end(), pattern.begin(), pattern.end(), [](char a, char b) {
      return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
    });
    return it != friendly_name.end();
  }

  namespace {
    std::int64_t now_us() {
      return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    struct packet_t {
      std::uint64_t ts;
      std::vector<std::uint8_t> data;
    };

    // Packets later than this past their slot are dropped to catch up rather
    // than played late, which would put audio behind the picture for good.
    constexpr std::int64_t LATE_DROP_US = 60'000;
    // Keep at least this much queued in the device so it never underruns
    // while waiting for the next packet's slot.
    constexpr std::int64_t MIN_BUFFERED_US = 10'000;
    constexpr std::size_t MAX_QUEUED = 250;
  }  // namespace

  struct mic_out_t::impl_t {
    std::string pattern;
    std::mutex mtx;
    av_sync_t sync;
    std::deque<packet_t> queue;
    std::uint8_t codec = 0;
    std::uint32_t rate = 48000;
    std::uint16_t channels = 2;
    std::uint32_t config_gen = 0;
    std::atomic_bool running {true};
    std::thread thread;

    void run();
  };

  mic_out_t::mic_out_t(std::string device_pattern):
      impl(std::make_unique<impl_t>()) {
    impl->pattern = std::move(device_pattern);
    impl->thread = std::thread([i = impl.get()] {
      i->run();
    });
  }

  mic_out_t::~mic_out_t() {
    impl->running = false;
    if (impl->thread.joinable()) {
      impl->thread.join();
    }
  }

  void mic_out_t::on_audio_config(std::uint8_t codec, std::uint32_t sample_rate, std::uint16_t channels) {
    std::lock_guard lg(impl->mtx);
    if (codec == impl->codec && sample_rate == impl->rate && channels == impl->channels) {
      return;
    }
    impl->codec = codec;
    impl->rate = sample_rate;
    impl->channels = channels;
    ++impl->config_gen;
    impl->queue.clear();
    impl->sync.reset();
  }

  void mic_out_t::on_audio(const std::uint8_t *data, std::size_t len, std::uint64_t timestamp_us) {
    const auto now = now_us();
    std::lock_guard lg(impl->mtx);
    impl->sync.on_audio_arrival(timestamp_us, now);
    if (impl->queue.size() >= MAX_QUEUED) {
      impl->queue.pop_front();
    }
    impl->queue.push_back({timestamp_us, {data, data + len}});
  }

  void mic_out_t::on_video_presented(std::uint64_t timestamp_us) {
    const auto now = now_us();
    std::lock_guard lg(impl->mtx);
    impl->sync.on_video_presented(timestamp_us, now);
  }

#ifdef _WIN32
  namespace {
    template<class T>
    struct com_t {
      T *p = nullptr;

      ~com_t() {
        if (p) {
          p->Release();
        }
      }

      T **operator&() {
        return &p;
      }

      T *operator->() const {
        return p;
      }

      explicit operator bool() const {
        return p != nullptr;
      }
    };

    std::string narrow(const wchar_t *w) {
      int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
      std::string s(n > 0 ? n - 1 : 0, '\0');
      WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
      return s;
    }

    /// Active render endpoint whose friendly name matches, and that name.
    IMMDevice *find_render_device(const std::string &pattern, std::string &name_out) {
      com_t<IMMDeviceEnumerator> en;
      if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void **) &en))) {
        return nullptr;
      }
      com_t<IMMDeviceCollection> devs;
      if (FAILED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devs))) {
        return nullptr;
      }
      UINT count = 0;
      devs->GetCount(&count);
      for (UINT i = 0; i < count; ++i) {
        IMMDevice *dev = nullptr;
        if (FAILED(devs->Item(i, &dev))) {
          continue;
        }
        com_t<IPropertyStore> props;
        PROPVARIANT v;
        PropVariantInit(&v);
        std::string name;
        if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props)) && SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &v)) && v.vt == VT_LPWSTR) {
          name = narrow(v.pwszVal);
        }
        PropVariantClear(&v);
        if (device_name_matches(name, pattern)) {
          name_out = name;
          return dev;
        }
        dev->Release();
      }
      return nullptr;
    }

    struct output_t {
      com_t<IMMDevice> dev;
      com_t<IAudioClient> client;
      com_t<IAudioRenderClient> render;
      UINT32 buffer_frames = 0;
      std::uint32_t rate = 0;
      std::uint16_t channels = 0;

      std::int64_t buffered_us() {
        UINT32 pad = 0;
        if (FAILED(client->GetCurrentPadding(&pad))) {
          return 0;
        }
        return std::int64_t(pad) * 1'000'000 / rate;
      }

      /// Writes interleaved float frames; nullptr writes silence. Excess that
      /// does not fit in the device buffer is dropped.
      void write(const float *pcm, UINT32 frames) {
        UINT32 pad = 0;
        client->GetCurrentPadding(&pad);
        frames = std::min(frames, buffer_frames - pad);
        if (!frames) {
          return;
        }
        BYTE *buf = nullptr;
        if (FAILED(render->GetBuffer(frames, &buf))) {
          return;
        }
        if (pcm) {
          std::copy_n(pcm, std::size_t(frames) * channels, reinterpret_cast<float *>(buf));
          render->ReleaseBuffer(frames, 0);
        } else {
          render->ReleaseBuffer(frames, AUDCLNT_BUFFERFLAGS_SILENT);
        }
      }
    };

    bool open_output(output_t &out, IMMDevice *dev, std::uint32_t rate, std::uint16_t channels) {
      out.dev.p = dev;
      if (FAILED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void **) &out.client))) {
        return false;
      }
      WAVEFORMATEXTENSIBLE fmt {};
      fmt.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
      fmt.Format.nChannels = channels;
      fmt.Format.nSamplesPerSec = rate;
      fmt.Format.wBitsPerSample = 32;
      fmt.Format.nBlockAlign = channels * 4;
      fmt.Format.nAvgBytesPerSec = rate * fmt.Format.nBlockAlign;
      fmt.Format.cbSize = sizeof(fmt) - sizeof(WAVEFORMATEX);
      fmt.Samples.wValidBitsPerSample = 32;
      fmt.dwChannelMask = channels == 1 ? SPEAKER_FRONT_CENTER : (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT);
      fmt.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
      // The endpoint mixes at its own rate and layout; let the engine convert
      // so the client's 48 kHz mono or stereo opens on any device.
      const DWORD flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
      constexpr REFERENCE_TIME buffer_hns = 200 * 10'000;
      if (FAILED(out.client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, buffer_hns, 0, &fmt.Format, nullptr))) {
        return false;
      }
      if (FAILED(out.client->GetBufferSize(&out.buffer_frames)) ||
          FAILED(out.client->GetService(__uuidof(IAudioRenderClient), (void **) &out.render))) {
        return false;
      }
      out.rate = rate;
      out.channels = channels;
      return SUCCEEDED(out.client->Start());
    }
  }  // namespace

  void mic_out_t::impl_t::run() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
      return;
    }
    std::string name;
    IMMDevice *dev = find_render_device(pattern, name);
    if (!dev) {
      BOOST_LOG(warning) << "Camera forwarding: no audio output matching \""sv << pattern
                         << "\"; the forwarded microphone is discarded. Install VB-Audio Virtual Cable or set camera_mic_device."sv;
      // Keep draining so the queue does not sit at its cap for the session.
      while (running) {
        std::this_thread::sleep_for(100ms);
        std::lock_guard lg(mtx);
        queue.clear();
      }
      CoUninitialize();
      return;
    }

    {
      std::unique_ptr<output_t> out;
      OpusDecoder *dec = nullptr;
      std::uint32_t gen = ~0u;
      std::uint8_t cur_codec = 0;
      std::vector<float> pcm;
      std::int64_t last_log = 0;

      while (running) {
        std::this_thread::sleep_for(5ms);
        std::unique_lock lk(mtx);
        if (gen != config_gen) {
          gen = config_gen;
          cur_codec = codec;
          if (dec) {
            opus_decoder_destroy(dec);
            dec = nullptr;
          }
          int err = 0;
          if (cur_codec == 0) {
            dec = opus_decoder_create(static_cast<opus_int32>(rate), channels, &err);
          }
          auto o = std::make_unique<output_t>();
          dev->AddRef();
          if (!open_output(*o, dev, rate, channels) || (cur_codec == 0 && !dec)) {
            BOOST_LOG(error) << "Camera forwarding: could not open \""sv << name << "\" at "sv << rate << " Hz x"sv << channels;
            out.reset();
          } else {
            BOOST_LOG(info) << "Camera forwarding: microphone plays into \""sv << name << "\""sv;
            out = std::move(o);
          }
        }
        if (!out) {
          queue.clear();
          continue;
        }

        const auto now = now_us();
        bool wrote = false;
        while (!queue.empty()) {
          auto due = sync.due_at(queue.front().ts, now);
          if (!due) {
            break;
          }
          // A sample written now is heard after everything already queued.
          const auto heard = now + out->buffered_us();
          if (*due > heard + 5'000) {
            break;
          }
          auto p = std::move(queue.front());
          queue.pop_front();
          if (*due < heard - LATE_DROP_US) {
            continue;
          }
          int frames = 0;
          if (cur_codec == 0) {
            pcm.resize(5760 * out->channels);
            frames = opus_decode_float(dec, p.data.data(), static_cast<opus_int32>(p.data.size()), pcm.data(), 5760, 0);
          } else {
            frames = static_cast<int>(p.data.size() / (2 * out->channels));
            pcm.resize(std::size_t(frames) * out->channels);
            for (std::size_t i = 0; i < pcm.size(); ++i) {
              const auto s = static_cast<std::int16_t>(p.data[2 * i] | (p.data[2 * i + 1] << 8));
              pcm[i] = s / 32768.0f;
            }
          }
          if (frames > 0) {
            out->write(pcm.data(), static_cast<UINT32>(frames));
            wrote = true;
          }
        }
        if (!wrote && out->buffered_us() < MIN_BUFFERED_US) {
          out->write(nullptr, out->rate / 100);
        }
        if (now - last_log > 30'000'000) {
          last_log = now;
          BOOST_LOG(debug) << "Camera forwarding: mic delayed "sv << sync.audio_delay_us() / 1000 << " ms for lip sync"sv;
        }
      }
      if (dec) {
        opus_decoder_destroy(dec);
      }
      if (out) {
        out->client->Stop();
      }
    }
    dev->Release();
    CoUninitialize();
  }
#else
  void mic_out_t::impl_t::run() {
    while (running) {
      std::this_thread::sleep_for(100ms);
      std::lock_guard lg(mtx);
      queue.clear();
    }
  }
#endif
}  // namespace telepresence
