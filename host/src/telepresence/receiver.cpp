/**
 * @file src/telepresence/receiver.cpp
 * @brief Camera forwarding receiver lifetime.
 */
#include "receiver.h"

#include <cstdio>
#include <mutex>

#include <openssl/bio.h>
#include <openssl/pem.h>
#include <openssl/sha.h>
#include <openssl/x509.h>

#include "src/config.h"
#include "src/file_handler.h"
#include "src/logging.h"
#include "src/network.h"
#include "src/vessel_flags.h"
#include "mic_out.h"

#ifdef VESSEL_TELEPRESENCE
  #include "tp_ffi.h"
#endif

using namespace std::literals;

namespace telepresence {
  bool built_in() {
#ifdef VESSEL_TELEPRESENCE
    return true;
#else
    return false;
#endif
  }

  int host_camera_flags(bool config_enabled, bool built) {
    // Advertising a capability the host cannot honor is a wire bug (see
    // vessel_flags.h), so both the build and the option gate the bit.
    return (config_enabled && built) ? stream::VESSEL_FF_CAMERA_FWD : 0;
  }

  bool should_start(int client_flags, int host_flags, bool config_enabled, bool built, bool have_client_cert) {
    if (!(client_flags & host_flags & stream::VESSEL_FF_CAMERA_FWD)) {
      return false;
    }
    // Without the paired certificate there is nothing to pin, and accepting
    // any certificate would let any LAN peer inject a webcam.
    return config_enabled && built && have_client_cert;
  }

  std::optional<std::string> cert_pin(const std::string &pem) {
    BIO *bio = BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size()));
    if (!bio) {
      return std::nullopt;
    }
    X509 *x = PEM_read_bio_X509(bio, nullptr, nullptr, nullptr);
    BIO_free(bio);
    if (!x) {
      return std::nullopt;
    }
    unsigned char *der = nullptr;
    int len = i2d_X509(x, &der);
    X509_free(x);
    if (len <= 0) {
      return std::nullopt;
    }
    unsigned char digest[SHA256_DIGEST_LENGTH];
    SHA256(der, static_cast<size_t>(len), digest);
    OPENSSL_free(der);

    std::string hex;
    hex.reserve(SHA256_DIGEST_LENGTH * 2);
    char buf[3];
    for (auto b : digest) {
      std::snprintf(buf, sizeof(buf), "%02x", b);
      hex += buf;
    }
    return hex;
  }

#ifdef VESSEL_TELEPRESENCE
  namespace {
    // One UDP port means one receiver for the whole host. The first session
    // that qualifies owns it; later sessions run without camera forwarding
    // until the owner ends.
    std::mutex mtx;
    tp_receiver *active = nullptr;
    // Outlives `active`: the receiver's callbacks point into it until
    // tp_receiver_stop returns.
    std::unique_ptr<mic_out_t> mic;
    std::uint32_t owner = 0;
  }  // namespace

  void on_session_start(std::uint32_t session_id, int client_flags, const std::string &client_cert_pem) {
    const bool enabled = config::stream.camera_forwarding;
    const int host_flags = stream::VESSEL_FF_HOST_SUPPORTED | host_camera_flags(enabled, true);
    if (!should_start(client_flags, host_flags, enabled, true, !client_cert_pem.empty())) {
      return;
    }
    auto pin = cert_pin(client_cert_pem);
    if (!pin) {
      BOOST_LOG(warning) << "Camera forwarding: client certificate unreadable, not starting receiver"sv;
      return;
    }

    std::lock_guard lg(mtx);
    if (active) {
      BOOST_LOG(info) << "Camera forwarding: receiver already owned by session "sv << owner;
      return;
    }
    auto cert = file_handler::read_file(config::nvhttp.cert.c_str());
    auto key = file_handler::read_file(config::nvhttp.pkey.c_str());
    tp_receiver_config cfg {};
    cfg.listen_port = net::map_port(CAMERA_PORT);
    cfg.peer_cert_sha256_hex = pin->c_str();
    cfg.local_cert_pem = cert.c_str();
    cfg.local_key_pem = key.c_str();
    cfg.name = config::nvhttp.sunshine_name.c_str();

    mic = std::make_unique<mic_out_t>(config::stream.camera_mic_device);
    cfg.user = mic.get();
    cfg.on_audio_config = [](void *u, uint8_t codec, uint32_t rate, uint16_t channels) {
      static_cast<mic_out_t *>(u)->on_audio_config(codec, rate, channels);
    };
    cfg.on_audio = [](void *u, const uint8_t *data, size_t len, uint64_t ts) {
      static_cast<mic_out_t *>(u)->on_audio(data, len, ts);
    };
    cfg.on_video_presented = [](void *u, uint64_t ts) {
      static_cast<mic_out_t *>(u)->on_video_presented(ts);
    };

    char err[TP_ERROR_LEN] {};
    active = tp_receiver_start(&cfg, err, sizeof(err));
    if (!active) {
      BOOST_LOG(error) << "Camera forwarding: receiver failed to start: "sv << err;
      mic.reset();
      return;
    }
    owner = session_id;
    BOOST_LOG(info) << "Camera forwarding: listening on UDP "sv << cfg.listen_port << " for session "sv << session_id;
  }

  void on_session_end(std::uint32_t session_id) {
    std::lock_guard lg(mtx);
    if (!active || owner != session_id) {
      return;
    }
    tp_receiver_stats st {};
    if (tp_receiver_status(active, &st) == 0 && st.last_error[0]) {
      BOOST_LOG(info) << "Camera forwarding: last receiver error: "sv << st.last_error;
    }
    tp_receiver_stop(active);
    active = nullptr;
    mic.reset();
    owner = 0;
    BOOST_LOG(info) << "Camera forwarding: receiver stopped"sv;
  }
#else
  void on_session_start(std::uint32_t, int, const std::string &) {}

  void on_session_end(std::uint32_t) {}
#endif
}  // namespace telepresence
