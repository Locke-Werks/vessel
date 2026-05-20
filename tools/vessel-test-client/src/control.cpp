// Vessel — productivity remote desktop
// Copyright (C) 2026 Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.

#include "control.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include <openssl/evp.h>

extern "C" {
#include <enet/enet.h>
}

#include "crypto.h"

namespace vtc::control {

  namespace {

    constexpr std::uint16_t CONTROL_PORT_OFFSET = 10;

    // Mirrors host/src/stream.cpp packetTypes IDX_ENCRYPTED. Wire byte
    // order is little-endian.
    constexpr std::uint16_t WIRE_IDX_ENCRYPTED = 0x0001;

    // Vessel demand-bridge opcodes per docs/AUDIO_DEMAND_SPEC.md §3.
    constexpr std::uint16_t OP_MIC_DEMAND_START     = 0x6010;
    constexpr std::uint16_t OP_MIC_DEMAND_STOP      = 0x6011;
    constexpr std::uint16_t OP_MIC_DEMAND_HEARTBEAT = 0x6012;
    constexpr std::uint16_t OP_MIC_AVAIL_READY      = 0x6020;
    constexpr std::uint16_t OP_MIC_AVAIL_DEGRADED   = 0x6021;
    constexpr std::uint16_t OP_MIC_AVAIL_NONE       = 0x6022;

    // control_encrypted_t header on the wire (matches stream.cpp).
    #pragma pack(push, 1)
    struct encrypted_header_t {
      std::uint16_t encrypted_type;  // LE 0x0001
      std::uint16_t length;          // sizeof(seq) + 16 byte tag + plaintext
      std::uint32_t seq;
      // followed by: tag[16] then ciphertext
    };
    #pragma pack(pop)

    /**
     * Build the deterministic 12-byte IV the host uses for AES-128-GCM
     * on its outgoing control frames (host/src/stream.cpp encode_control).
     *
     *   iv[0..3]  = seq (LE)
     *   iv[4..9]  = 0
     *   iv[10]    = 'H' (host originated)
     *   iv[11]    = 'C' (control stream)
     */
    std::vector<std::uint8_t> iv_for_host_seq(std::uint32_t seq) {
      std::vector<std::uint8_t> iv(12, 0);
      iv[0] = static_cast<std::uint8_t>(seq & 0xff);
      iv[1] = static_cast<std::uint8_t>((seq >> 8) & 0xff);
      iv[2] = static_cast<std::uint8_t>((seq >> 16) & 0xff);
      iv[3] = static_cast<std::uint8_t>((seq >> 24) & 0xff);
      iv[10] = 'H';
      iv[11] = 'C';
      return iv;
    }

    /// Same as iv_for_host_seq but with 'CC' — for our outgoing frames.
    std::vector<std::uint8_t> iv_for_client_seq(std::uint32_t seq) {
      std::vector<std::uint8_t> iv(12, 0);
      iv[0] = static_cast<std::uint8_t>(seq & 0xff);
      iv[1] = static_cast<std::uint8_t>((seq >> 8) & 0xff);
      iv[2] = static_cast<std::uint8_t>((seq >> 16) & 0xff);
      iv[3] = static_cast<std::uint8_t>((seq >> 24) & 0xff);
      iv[10] = 'C';
      iv[11] = 'C';
      return iv;
    }

    /**
     * AES-128-GCM decrypt. Input layout: tag(16) || ciphertext.
     * Returns plaintext or empty on tag-mismatch / OpenSSL failure.
     */
    std::vector<std::uint8_t> gcm_decrypt(const std::vector<std::uint8_t> &key,
                                           const std::vector<std::uint8_t> &iv,
                                           const std::uint8_t *tag_then_cipher,
                                           std::size_t total_len) {
      if (total_len < 16) return {};
      const std::uint8_t *tag = tag_then_cipher;
      const std::uint8_t *cipher = tag_then_cipher + 16;
      std::size_t cipher_len = total_len - 16;

      EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
      if (!ctx) return {};

      std::vector<std::uint8_t> plain(cipher_len);
      int outlen = 0, finlen = 0;
      bool ok =
        EVP_DecryptInit_ex(ctx, EVP_aes_128_gcm(), nullptr, nullptr, nullptr) == 1 &&
        EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, (int) iv.size(), nullptr) == 1 &&
        EVP_DecryptInit_ex(ctx, nullptr, nullptr, key.data(), iv.data()) == 1 &&
        EVP_DecryptUpdate(ctx, plain.data(), &outlen, cipher, (int) cipher_len) == 1 &&
        EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, 16, const_cast<std::uint8_t *>(tag)) == 1 &&
        EVP_DecryptFinal_ex(ctx, plain.data() + outlen, &finlen) == 1;
      EVP_CIPHER_CTX_free(ctx);
      if (!ok) return {};
      plain.resize(outlen + finlen);
      return plain;
    }

    /**
     * AES-128-GCM encrypt. Output layout: tag(16) || ciphertext.
     * Returns combined buffer.
     */
    std::vector<std::uint8_t> gcm_encrypt(const std::vector<std::uint8_t> &key,
                                           const std::vector<std::uint8_t> &iv,
                                           const std::uint8_t *plain,
                                           std::size_t plain_len) {
      EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
      if (!ctx) return {};

      std::vector<std::uint8_t> out(16 + plain_len);
      std::uint8_t *tag = out.data();
      std::uint8_t *cipher = out.data() + 16;
      int outlen = 0, finlen = 0;
      bool ok =
        EVP_EncryptInit_ex(ctx, EVP_aes_128_gcm(), nullptr, nullptr, nullptr) == 1 &&
        EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, (int) iv.size(), nullptr) == 1 &&
        EVP_EncryptInit_ex(ctx, nullptr, nullptr, key.data(), iv.data()) == 1 &&
        EVP_EncryptUpdate(ctx, cipher, &outlen, plain, (int) plain_len) == 1 &&
        EVP_EncryptFinal_ex(ctx, cipher + outlen, &finlen) == 1 &&
        EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, 16, tag) == 1;
      EVP_CIPHER_CTX_free(ctx);
      if (!ok) return {};
      out.resize(16 + outlen + finlen);
      return out;
    }

    const char *opcode_name(std::uint16_t op) {
      switch (op) {
        case OP_MIC_DEMAND_START:     return "MIC_DEMAND_START";
        case OP_MIC_DEMAND_STOP:      return "MIC_DEMAND_STOP";
        case OP_MIC_DEMAND_HEARTBEAT: return "MIC_DEMAND_HEARTBEAT";
        case OP_MIC_AVAIL_READY:      return "MIC_AVAIL_READY";
        case OP_MIC_AVAIL_DEGRADED:   return "MIC_AVAIL_DEGRADED";
        case OP_MIC_AVAIL_NONE:       return "MIC_AVAIL_NONE";
        default:                      return "(other)";
      }
    }

    /**
     * Parse one decrypted control frame and print demand-bridge
     * opcode details (MIC_DEMAND_START, _STOP, _HEARTBEAT, MIC_AVAIL_*).
     * Other opcodes get a one-line summary. Plaintext layout per
     * stream.cpp:
     *   u16 opcode_le | u16 payload_length | payload bytes...
     */
    void dispatch_plaintext(const std::vector<std::uint8_t> &plain, std::uint32_t seq) {
      if (plain.size() < 4) {
        std::printf("  [seq=%u short plaintext (%zu bytes)]\n", seq, plain.size());
        return;
      }
      std::uint16_t op = static_cast<std::uint16_t>(plain[0]) |
                          (static_cast<std::uint16_t>(plain[1]) << 8);
      std::uint16_t payload_len = static_cast<std::uint16_t>(plain[2]) |
                                   (static_cast<std::uint16_t>(plain[3]) << 8);

      const std::uint8_t *p = plain.data() + 4;
      std::size_t avail = plain.size() - 4;
      if (avail > payload_len) avail = payload_len;

      std::printf("  [seq=%u] 0x%04x %-22s payload=%zu",
                  seq, op, opcode_name(op), avail);

      // Decode the demand-bridge payloads we care about.
      if (op == OP_MIC_DEMAND_START && avail >= 2) {
        std::printf("  reason_code=0x%02x  proc_count=%u", p[0], p[1]);
      } else if (op == OP_MIC_DEMAND_HEARTBEAT && avail >= 4) {
        std::uint32_t active_ms =
          static_cast<std::uint32_t>(p[0]) |
          (static_cast<std::uint32_t>(p[1]) << 8) |
          (static_cast<std::uint32_t>(p[2]) << 16) |
          (static_cast<std::uint32_t>(p[3]) << 24);
        std::printf("  active_for_ms=%u", active_ms);
      }
      std::printf("\n");
    }

  }  // namespace

  const char *describe(result_e r) {
    switch (r) {
      case result_e::ok: return "ok";
      case result_e::not_paired: return "no paired creds in state-dir (run `pair` first)";
      case result_e::no_session: return "no rikey in state-dir (run `launch` first)";
      case result_e::transport_error: return "transport error";
      case result_e::protocol_error: return "protocol error";
      case result_e::handshake_timeout: return "ENet handshake timed out";
    }
    return "unknown";
  }

  result_e listen(const config_t &cfg) {
    auto rikey_hex = state::read(cfg.state, "rikey");
    if (rikey_hex.empty()) return result_e::no_session;
    auto rikey = crypto::hex_decode(rikey_hex);
    if (rikey.size() != 16) {
      std::fprintf(stderr, "control: rikey size %zu (expected 16)\n", rikey.size());
      return result_e::no_session;
    }

    const std::uint16_t control_port =
      static_cast<std::uint16_t>(cfg.port + CONTROL_PORT_OFFSET);

    if (enet_initialize() != 0) {
      std::fprintf(stderr, "control: enet_initialize failed\n");
      return result_e::transport_error;
    }

    ENetAddress addr {};
    enet_address_set_host(&addr, cfg.host.c_str());
    enet_address_set_port(&addr, control_port);

    // Client: AF_INET, 1 outgoing connection, 1 channel (control), no
    // bandwidth caps. Apollo's ENet fork added the leading addressFamily
    // parameter; mainstream ENet drops it.
    ENetHost *host = enet_host_create(AF_INET, nullptr, 1, 1, 0, 0);
    if (!host) {
      enet_deinitialize();
      std::fprintf(stderr, "control: enet_host_create failed\n");
      return result_e::transport_error;
    }

    std::printf("→ ENet connect %s:%u  (control channel = base+%u)\n",
                cfg.host.c_str(), control_port, CONTROL_PORT_OFFSET);

    ENetPeer *peer = enet_host_connect(host, &addr, 1, 0);
    if (!peer) {
      enet_host_destroy(host);
      enet_deinitialize();
      std::fprintf(stderr, "control: enet_host_connect failed\n");
      return result_e::transport_error;
    }

    // Wait for ENET_EVENT_TYPE_CONNECT.
    ENetEvent ev {};
    bool connected = false;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
      int rc = enet_host_service(host, &ev, 100);
      if (rc < 0) break;
      if (rc > 0 && ev.type == ENET_EVENT_TYPE_CONNECT) {
        connected = true;
        break;
      }
    }
    if (!connected) {
      enet_peer_reset(peer);
      enet_host_destroy(host);
      enet_deinitialize();
      return result_e::handshake_timeout;
    }
    std::printf("  ENet connected. Listening for control frames…\n");
    if (!cfg.respond_with.empty()) {
      std::printf("  (will send MIC_AVAIL_%s after first MIC_DEMAND_START)\n",
                  cfg.respond_with.c_str());
    }

    std::uint32_t client_seq = 0;
    bool sent_response = false;

    auto stop_at = (cfg.run_seconds > 0)
      ? std::chrono::steady_clock::now() + std::chrono::seconds(cfg.run_seconds)
      : std::chrono::steady_clock::time_point::max();

    while (std::chrono::steady_clock::now() < stop_at) {
      int rc = enet_host_service(host, &ev, 100);
      if (rc < 0) break;
      if (rc == 0) continue;

      switch (ev.type) {
        case ENET_EVENT_TYPE_RECEIVE: {
          // Wire layout: u16 type | u16 length | u32 seq | tag[16] | cipher[]
          if (ev.packet->dataLength >= sizeof(encrypted_header_t)) {
            auto *h = reinterpret_cast<encrypted_header_t *>(ev.packet->data);
            if (h->encrypted_type == WIRE_IDX_ENCRYPTED) {
              std::uint32_t seq = h->seq;
              std::size_t tagged_len = ev.packet->dataLength - sizeof(encrypted_header_t) +
                                        sizeof(std::uint32_t);  // length covers seq
              // Above: server's `length` field counts seq + tag + ciphertext.
              // payload after the header is tag+ciphertext only.
              std::size_t real_len = ev.packet->dataLength - sizeof(encrypted_header_t);
              (void) tagged_len;

              auto iv = iv_for_host_seq(seq);
              auto plain = gcm_decrypt(rikey, iv,
                                        ev.packet->data + sizeof(encrypted_header_t),
                                        real_len);
              if (plain.empty()) {
                std::printf("  [seq=%u DECRYPT FAILED]\n", seq);
              } else {
                dispatch_plaintext(plain, seq);

                // Stage 5 response: on first MIC_DEMAND_START, fire a
                // MIC_AVAIL_<respond_with>.
                if (!sent_response && !cfg.respond_with.empty() &&
                    plain.size() >= 2 &&
                    static_cast<std::uint16_t>(plain[0] | (plain[1] << 8))
                      == OP_MIC_DEMAND_START) {

                  std::uint16_t resp_op = OP_MIC_AVAIL_READY;
                  if (cfg.respond_with == "degraded") resp_op = OP_MIC_AVAIL_DEGRADED;
                  else if (cfg.respond_with == "none") resp_op = OP_MIC_AVAIL_NONE;

                  std::vector<std::uint8_t> resp_plain;
                  resp_plain.push_back(static_cast<std::uint8_t>(resp_op & 0xff));
                  resp_plain.push_back(static_cast<std::uint8_t>((resp_op >> 8) & 0xff));
                  // payload length depends on op
                  std::uint16_t plen = (resp_op == OP_MIC_AVAIL_READY) ? 0 : 1;
                  resp_plain.push_back(static_cast<std::uint8_t>(plen & 0xff));
                  resp_plain.push_back(static_cast<std::uint8_t>((plen >> 8) & 0xff));
                  if (plen == 1) resp_plain.push_back(cfg.respond_reason);

                  auto resp_seq = ++client_seq;
                  auto resp_iv = iv_for_client_seq(resp_seq);
                  auto sealed = gcm_encrypt(rikey, resp_iv, resp_plain.data(),
                                              resp_plain.size());
                  if (!sealed.empty()) {
                    std::vector<std::uint8_t> wire(sizeof(encrypted_header_t) + sealed.size());
                    auto *wh = reinterpret_cast<encrypted_header_t *>(wire.data());
                    wh->encrypted_type = WIRE_IDX_ENCRYPTED;
                    wh->length = static_cast<std::uint16_t>(sizeof(std::uint32_t) + sealed.size());
                    wh->seq = resp_seq;
                    std::memcpy(wire.data() + sizeof(encrypted_header_t),
                                sealed.data(), sealed.size());

                    ENetPacket *out = enet_packet_create(
                      wire.data(), wire.size(),
                      ENET_PACKET_FLAG_RELIABLE);
                    enet_peer_send(peer, 0, out);
                    enet_host_flush(host);
                    std::printf("  → sent MIC_AVAIL_%s (seq=%u)\n",
                                cfg.respond_with.c_str(), resp_seq);
                    sent_response = true;
                  }
                }
              }
            } else {
              std::printf("  [non-encrypted control packet type=0x%04x, %zu bytes]\n",
                          h->encrypted_type, (std::size_t) ev.packet->dataLength);
            }
          }
          enet_packet_destroy(ev.packet);
          break;
        }
        case ENET_EVENT_TYPE_DISCONNECT:
          std::printf("  ENet peer disconnected.\n");
          stop_at = std::chrono::steady_clock::now();
          break;
        default:
          break;
      }
    }

    enet_peer_disconnect_now(peer, 0);
    enet_host_destroy(host);
    enet_deinitialize();
    return result_e::ok;
  }

}  // namespace vtc::control
