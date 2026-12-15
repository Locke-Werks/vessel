# Security — Threat Model and Mitigations

> What Vessel protects, who it protects against, what it doesn't try to protect against, and the cryptographic primitives in use.

**Status:** living document. Updated in the same PR as any cryptographic, authentication, or wire-format change. Cross-references `docs/AUDIO_DEMAND_SPEC.md` §9, `BUILD_PLAN.md` §5.4, and inline crypto code in `host/src/crypto.{h,cpp}` + `host/src/stream.cpp`.

---

## 1. Assets

What's worth protecting, in rough order of value to an attacker:

1. **The host machine itself.** Vessel grants a paired client extensive control of the host: keyboard, mouse, screen, audio, file transfer, command execution. A compromised pairing means the host is compromised.
2. **The pairing secret.** Per-client. Derived during the pairing handshake from a 4-digit PIN + ephemeral key exchange. Stored on disk on both ends. Every per-session key is derived from this; if it leaks, all past and future sessions for that client are recoverable.
3. **Per-session derived keys.** Currently used for AES-GCM on the control channel and AES-GCM on audio (host→client speaker plane). Phase 2.4 adds ChaCha20-Poly1305 for the demand bridge and (eventually) the bidirectional audio plane.
4. **Live stream content.** Display frames, mic audio (when bidirectional audio lands), keystrokes, clipboard, file transfer payloads. Encrypted in transit.
5. **Demand-bridge metadata.** The fact that a host process opened or closed the default capture endpoint. Encrypted on the wire (frame payload), but timing of frames is observable to a passive network observer. See §5.

## 2. Adversaries

| | Capability | Notes |
|---|---|---|
| Passive LAN observer | Sniff packets, no modify | Most common scenario — coffee-shop WiFi, untrusted hotel network |
| Active LAN attacker | Sniff + inject + replay | Same threat model, with capability to attempt MITM during pairing |
| Same-network user | Can attempt to pair | Prevented by needing the PIN, which is shown only on the host display |
| Compromised paired client | Full key material for that client | **By design has full host control.** Out of scope to defend against — pairing implies trust |
| WAN attacker | Sniff + inject across the public internet | Subset of "active LAN attacker" with higher latency. Treated identically. Encryption mode `mandatory` for WAN is recommended in `host/src/config.h` |
| Compromised host | Full key material, full network access | **Out of scope.** If the host is compromised, the client is the victim, not the attacker target |

## 3. Threats and mitigations

### 3.1 Eavesdropping on traffic

**Threat:** Passive observer captures the screen, audio, keystrokes, clipboard, or demand-bridge metadata.

**Mitigation today:**
- AES-128-GCM on every encrypted control frame (`SS_ENC_CONTROL_V2`).
- AES-128-GCM on audio frames when the client opts in (`SS_ENC_AUDIO`).
- AES-128-GCM on video frames when both sides advertise support and encryption mode permits (`SS_ENC_VIDEO`).
- Per-client session keys derived from the pairing secret. Compromise of one client's key does not compromise other clients on the same host.
- WAN encryption mode `mandatory` available in config; refuses clients that won't encrypt video.

**Phase 2.4 hardening:**
- ChaCha20-Poly1305 for demand-bridge frames specifically — gated on `CAP_AUDIO_AEAD` capability, additive to existing AES-GCM transport. Defense-in-depth and constant-time on hardware without AES acceleration.
- HKDF-derived per-purpose keys: separate keys for the demand bridge, the bidirectional audio plane, and any future channel, all derived via `crypto::hkdf_sha256` with a per-purpose `info` string. Compromise of one purpose's key does not leak others. Exact salt and `info` strings are pinned in code at the time the wire integration lands; they are part of the wire-protocol contract from that point on.
- 24-hour key rotation via control-channel signaling (`CAP_KEY_ROTATION`).

### 3.2 Replay attacks

**Threat:** Attacker captures a legitimate frame and replays it later to trigger a side effect (`MIC_DEMAND_START` from a recorded session, an input event, etc.).

**Mitigation:**
- Every encrypted control frame carries a 32-bit `seq` field (`control_encrypted_t::seq`) used as the AES-GCM IV. Apollo always increments it monotonically per send.
- The host tracks `last_incoming_seq` per session and drops any frame whose `seq` is at or below the high-water mark (PR #29). ENet provides reliable + ordered delivery so a non-monotonic `seq` from a legitimate peer never happens — anything dropped here is a replay or a bug.
- Sequence-number wraparound: the IV is constructed deterministically from `seq` + `'HC'` / `'CC'` fixed bytes (see `stream.cpp` `encode_control` / IDX_ENCRYPTED handler). 2³² messages per direction per key before wraparound. With 24-hour key rotation, wraparound at typical traffic rates is unreachable.

### 3.3 Pairing-time MITM

**Threat:** Active attacker on the network during pairing intercepts the PIN exchange.

**Mitigation:**
- Pairing PIN is shown on the host display, typed into the client. The host display channel is a side channel the attacker presumably cannot observe (if they can, they have direct host access already).
- PIN exchange is short-lived and one-shot.
- Out-of-band PIN delivery (host display) makes online PIN brute force ineffective — the host expects the matching PIN-derived key on the next pairing attempt and rejects anything else.

**Residual risk:** an attacker who can both observe the host screen and the network simultaneously (rare, but possible with screen-share malware) can complete an MITM pairing.

### 3.4 Impersonation by an unpaired client

**Threat:** An attacker on the network attempts to send commands as a paired client without having paired.

**Mitigation:**
- All sessions require a valid pairing secret. Every encrypted frame's tag binds the per-client key into the authentication. An unpaired attacker cannot produce a valid tag; tag failure terminates the session.

### 3.5 Compromised client

**Threat:** A previously legitimate paired client has been compromised (stolen device, malware on the client) and is now acting on behalf of an attacker.

**Mitigation:** Per `docs/AUDIO_DEMAND_SPEC.md` §10, this is **out of scope**. A paired client by design has the keys to act on the host. The user-facing remediation is to remove the device from the host's paired-clients list — see the WebUI's device management surface.

### 3.6 Demand-bridge timing side channel

**Threat:** Even with AEAD-encrypted payload, a passive observer of encrypted-frame *timing* can infer "the user just opened the mic on the host" because `MIC_DEMAND_START` is the only frame Vessel emits at that moment.

**Mitigation today:** None. The frame is encrypted; only its size and timing are observable.

**Considered and not implemented:**
- Constant-cadence dummy frames to mask timing. Would consume bandwidth and add latency for marginal gain — the same observer can already infer call activity from RTP audio bitrate changes once bidirectional audio lands.
- Cover traffic for `MIC_DEMAND_START` specifically. Adds spec complexity for the same marginal gain.

This is documented as an **accepted residual risk**, not a mitigation gap.

### 3.7 Forward secrecy

**Threat:** Attacker captures encrypted traffic now, compromises the pairing secret later, decrypts the captured traffic.

**Mitigation today:** None. Per-session keys are derived deterministically from the pairing secret, so a leaked pairing secret recovers all past sessions.

**Status:** **accepted residual risk** for the current build plan. Forward secrecy via per-session ephemeral key exchange is not in `BUILD_PLAN.md` §5.4; the 24-hour key rotation that *is* planned reduces the window per key but does not give true FS. Adding ephemeral DH at pairing time is a candidate for a post-v1.0 hardening pass; tracked as an open question for the next time the threat model is revised.

### 3.8 Camera forwarding side-channel

**Change:** a client that negotiates `VESSEL_FF_CAMERA_FWD` (`docs/PROTOCOL.md` §2) sends its camera and microphone to the host over TelePresence's QUIC transport. Standalone TelePresence authenticates a new peer with a six-digit SPAKE2 pairing bound to both certificate fingerprints. On the Vessel path that step is dropped: the host never opens a TelePresence pairing code, so every `PairStart` is refused, and the receiver accepts only a sender whose TLS certificate hashes to the SHA-256 pin of the certificate that client registered during Vessel pairing.

**Trust rides Vessel pairing.** Whoever holds the private key of a paired Vessel client certificate can also feed the host's virtual webcam during that client's session. That is no new capability: the same party already controls the host's input (§3.5). No new long-lived secret is introduced and nothing is persisted on the TelePresence side; the pin exists only for the life of the stream session.

**Threat:** a LAN attacker injects video or audio into the host's virtual camera.

**Mitigation:**
- The receiver is started only for a session whose client negotiated the bit, only with `camera_forwarding` on, and only when the session maps to a paired certificate. It is stopped when that session ends.
- TLS 1.3 handshake proves possession of the private key for the presented certificate; the pin check runs before any media is accepted.
- tp-proto refuses peers outside loopback, RFC 1918, link-local and ULA ranges.
- One receiver at a time. A second concurrent session does not get camera forwarding, so one client cannot replace another's pin mid-session.

**Residual risk:**
- The listener is bound on all interfaces for the length of the owning session, so a LAN peer can complete a QUIC handshake and be refused at the pin check. This exposes tp-proto's handshake code to unauthenticated input, the same exposure standalone TelePresence has.
- Media on this path uses QUIC's TLS 1.3 keys, not keys derived from the Vessel pairing secret. Its confidentiality depends on the certificate private keys, not on the Vessel PIN exchange. TLS 1.3 gives it forward secrecy that the Vessel planes lack (§3.7).
- A Vessel client certificate generated by a weak or shared implementation weakens this path in the same way it weakens the rest of the session.

**Host-side sinks.** Video goes to `Global\Vessel.Camera.Video.v1`, created by the Vessel Camera inside FrameServer with the tp-sink security descriptor (`D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GA;;;OW)(A;;GRGW;;;LS)(A;;GR;;;AU)`): other interactive users can read frames but cannot write them. The camera has its own CLSID and section name, so it shares no state with an installed TelePresence camera. The forwarded microphone is rendered into an ordinary output endpoint (default VB-Audio "CABLE Input"), so **any process on the host that opens the matching "CABLE Output" capture endpoint hears the client's microphone**, as with any virtual cable, and any process that also plays into "CABLE Input" mixes into what host applications hear as the microphone. VB-Cable has no per-user access control. This is a deliberate trade for not shipping a kernel driver; a dedicated signed capture driver would narrow it to the endpoint's own ACLs. The `camera_mic_device` value selects an endpoint by name substring; an administrator who sets it to a real speaker plays the remote microphone aloud.

### 3.9 Local admin token

**Change:** the admin panel (`admin/`) authenticates to the config API (`host/src/confighttp.cpp`, port base+1) with a bearer token instead of the web UI username and password. At every start the host generates 32 random bytes, writes them hex-encoded to `%ProgramData%\Vessel\admin.token` (`host/src/admin_token.cpp`), and accepts `Authorization: Bearer <token>` in place of a session cookie.

**Threat:** a party other than the person at the console administers the host: changes its config, unpairs or pairs clients, reads logs.

**Mitigation:**
- The file is created with a protected DACL already in place: SYSTEM and Administrators full control, the interactive console user read, nothing inherited. There is no moment in which the inherited ProgramData ACL lets other local users read it. When nobody is logged in only SYSTEM and Administrators can read it; a watcher re-applies the DACL within 5 s when the console user changes (login, fast user switch).
- The token is accepted only from loopback peers (127.0.0.0/8, `::1`, IPv4-mapped loopback). A remote request carrying a valid token is treated as unauthenticated. Remote use and the browser UI keep the existing password login.
- The comparison is constant-time over equal-length strings.
- A new token on every host start; a leaked token dies with the host process.
- If the file cannot be written, token auth is off entirely. Loopback alone never authenticates.

**Residual risk:**
- Any process running as the console user can read the token and fully administer the host, including pairing a new client. This is accepted for a single-owner desktop: such a process can already drive that user's desktop and read the same session the host streams. Other local, non-administrator users cannot read the file.
- Local administrators can read it, as they could read the credentials file and the host's private keys already.
- A malicious local process could bind the config port first while the host is down; the panel refuses it unless it presents the host's pinned certificate, so the token is never sent to it.

## 4. Cryptographic primitives in use

| Primitive | Library | Where | Status |
|---|---|---|---|
| AES-128-GCM | OpenSSL `EVP_aes_128_gcm()` | `crypto::cipher::gcm_t` — control / audio / video frame encryption | Inherited from Apollo; will stay in use for non-Vessel-aware clients |
| AES-128-CBC | OpenSSL `EVP_aes_128_cbc()` | `crypto::cipher::cbc_t` — pairing handshake legacy fallback | Inherited from Apollo |
| AES-128-ECB | OpenSSL `EVP_aes_128_ecb()` | `crypto::cipher::ecb_t` — Gen 7 NVIDIA legacy | Inherited from Apollo |
| ChaCha20-Poly1305 | OpenSSL `EVP_chacha20_poly1305()` | `crypto::cipher::chacha20poly1305_t` — Phase 2.4 demand-bridge frames, Phase 2.2 bidirectional audio plane | Primitive landed in PR #28; wire integration pending |
| HKDF-SHA256 | OpenSSL `EVP_KDF` API | `crypto::hkdf_sha256` — per-purpose key derivation | Primitive landed in PR #28; pairing-time integration pending |
| SHA-256 | OpenSSL `EVP_sha256()` | `crypto::hash` — pairing PIN hashing, derivation salts | Inherited from Apollo |
| RSA-2048 + X.509 | OpenSSL | TLS for HTTP/RTSP control, certificate-based client identity | Inherited from Apollo |

### 4.1 Why ChaCha20-Poly1305 over additional AES-GCM

- **Constant-time without AES instructions.** Some clients (older ARM, embedded targets) lack hardware AES. ChaCha20 is constant-time everywhere.
- **Nonce-misuse degradation profile.** GCM authentication breaks down rapidly under nonce reuse. ChaCha20-Poly1305 degrades less catastrophically. With monotonic nonce + 24h rotation, neither should reuse nonces, but defense in depth.
- **Smaller code surface in critical path.** Vessel's protocol divergence is centered on the demand bridge; using a distinct cipher for the divergent frames makes the security boundary visually explicit in code review.

## 5. What a passive network observer learns

Even with full encryption in place, the following are observable to anyone watching the wire:

- That a Vessel session exists (RTSP and ENet handshake fingerprints).
- The IP address and port of both ends.
- Which Vessel features are negotiated, from the size of the SDP/RTSP exchange.
- Encrypted-frame counts, sizes, and inter-frame timing per direction. These leak: presence of a session, rough activity (idle vs active), demand-bridge transitions (small, distinctive frames), audio call activity (RTP audio bitrate changes once bidirectional audio lands).

These leaks are accepted by design. Hiding them would require constant-cadence cover traffic, which Vessel does not do.

## 6. What it would take to defeat the current design

In rough order of attacker effort required:

1. **Compromise the host or a paired client.** Easiest. Vessel does not protect against this.
2. **Steal the pairing secret from disk.** Vessel does not encrypt the pairing secret at rest beyond OS-level disk encryption. A user with local file access on either end can recover keys.
3. **MITM during pairing.** Requires simultaneous control of the network *and* the host display. Rare in practice.
4. **Cryptographic break of AES-GCM or ChaCha20-Poly1305.** No public attack at the time of writing. Treated as the security floor.

## 7. Reporting issues

Cryptographic flaws or authentication bypasses: file privately. Vessel does not publish a `security@` address yet — see `BUILD_PLAN.md` §16 for the unresolved disclosure-policy question.

Non-cryptographic issues (functional bugs in the bridge, latency regressions, etc.) follow normal issue-tracker channels.

---

**Last updated:** in PR landing this file.
