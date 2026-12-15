//! The sender against a real tp-proto receiver on loopback, authenticated the
//! way the Vessel host does it: pinned certificates, no pairing code.

use std::sync::Arc;
use std::time::Duration;

use tp_proto::{ControlMessage, Endpoint, EndpointConfig, Fingerprint, Identity, MediaEvent, PeerStore};
use vessel_camera::{STATE_CONNECTED, STATE_FAILED, Sender, stream_config};

struct Only(Fingerprint);
impl PeerStore for Only {
    fn is_pinned(&self, fp: &Fingerprint) -> bool {
        *fp == self.0
    }
    fn pin(&self, _: Fingerprint, _: &str) {}
}

fn wait_for(sender: &Sender, state: u8) {
    for _ in 0..200 {
        if sender.state() == state {
            return;
        }
        std::thread::sleep(Duration::from_millis(25));
    }
    panic!("sender stuck in state {} ({})", sender.state(), sender.last_error());
}

#[test]
fn frames_and_audio_arrive_with_their_timestamps() {
    let client = Identity::generate().unwrap();
    let host = Identity::generate().unwrap();
    let client_fp = client.fingerprint();
    let host_fp = host.fingerprint();

    let rt = tokio::runtime::Runtime::new().unwrap();
    let receiver = rt.block_on(async {
        Endpoint::receiver(EndpointConfig::new(host, "host", Arc::new(Only(client_fp))), "127.0.0.1:0".parse().unwrap())
    })
    .unwrap();
    let addr = receiver.local_addr().unwrap();

    let accept = rt.spawn(async move {
        let session = receiver.accept().await.unwrap();
        let config = session.recv_control().await.unwrap();
        session.send_control(&ControlMessage::RequestKeyframe).await.unwrap();
        let mut events = Vec::new();
        while events.len() < 4 {
            let ev = tokio::time::timeout(Duration::from_secs(5), session.recv_media()).await.unwrap().unwrap();
            events.push(ev);
        }
        (config, events, session, receiver)
    });

    let sender = Sender::start(addr, client, host_fp, "mac".into()).unwrap();
    sender.set_config(stream_config(1280, 720, 30, 48_000, 1));
    wait_for(&sender, STATE_CONNECTED);

    // A keyframe larger than one datagram, so fragmentation is exercised.
    let key: Vec<u8> = [0, 0, 0, 1, 0x67].iter().copied().chain((0..6000).map(|i| i as u8)).collect();
    assert!(sender.send_video(&key, 1_000_000, true));
    assert!(sender.send_audio(&[1, 2, 3], 1_000_000));
    assert!(sender.send_video(&[0, 0, 0, 1, 0x41, 9], 1_033_333, false));
    assert!(sender.send_audio(&[4, 5, 6], 1_010_000));

    let (config, events, session, _receiver) = rt.block_on(accept).unwrap();
    assert_eq!(config, Some(stream_config(1280, 720, 30, 48_000, 1)));

    let video: Vec<_> = events
        .iter()
        .filter_map(|e| if let MediaEvent::Video(f) = e { Some((f.timestamp_us, f.keyframe, f.data.len())) } else { None })
        .collect();
    let audio: Vec<_> = events
        .iter()
        .filter_map(|e| if let MediaEvent::Audio(f) = e { Some((f.timestamp_us, f.data.to_vec())) } else { None })
        .collect();
    assert_eq!(video, vec![(1_000_000, true, key.len()), (1_033_333, false, 6)]);
    assert_eq!(audio, vec![(1_000_000, vec![1, 2, 3]), (1_010_000, vec![4, 5, 6])]);

    for _ in 0..100 {
        if sender.take_keyframe_request() {
            break;
        }
        std::thread::sleep(Duration::from_millis(20));
    }
    drop(session);
    sender.stop();
}

/// Vessel identities are RSA-2048 certificates from OpenSSL, not the ECDSA
/// ones rcgen makes, so check that rustls accepts them on both ends. Skipped
/// when no `openssl` binary is on PATH.
fn openssl_rsa_identity(dir: &std::path::Path, tag: &str) -> Option<Identity> {
    let key = dir.join(format!("{tag}.key"));
    let cert = dir.join(format!("{tag}.crt"));
    let ok = std::process::Command::new("openssl")
        .args(["req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1", "-subj", "/CN=NVIDIA GameStream Client"])
        .arg("-keyout")
        .arg(&key)
        .arg("-out")
        .arg(&cert)
        .output()
        .ok()?
        .status
        .success();
    if !ok {
        return None;
    }
    let mut pem = std::fs::read(&cert).ok()?;
    pem.extend(std::fs::read(&key).ok()?);
    Some(Identity::from_pem(&pem).unwrap())
}

#[test]
fn rsa_identities_from_vessel_pairing_connect() {
    let dir = std::env::temp_dir().join(format!("vcam-rsa-{}", std::process::id()));
    std::fs::create_dir_all(&dir).unwrap();
    let (Some(client), Some(host)) = (openssl_rsa_identity(&dir, "client"), openssl_rsa_identity(&dir, "host")) else {
        eprintln!("openssl not available, skipping");
        return;
    };
    let _ = std::fs::remove_dir_all(&dir);
    let client_fp = client.fingerprint();
    let host_fp = host.fingerprint();
    let rt = tokio::runtime::Runtime::new().unwrap();
    let receiver = rt
        .block_on(async {
            Endpoint::receiver(EndpointConfig::new(host, "host", Arc::new(Only(client_fp))), "127.0.0.1:0".parse().unwrap())
        })
        .unwrap();
    let addr = receiver.local_addr().unwrap();
    let accept = rt.spawn(async move { receiver.accept().await.map(|s| (s, receiver)) });
    let sender = Sender::start(addr, client, host_fp, "mac".into()).unwrap();
    wait_for(&sender, STATE_CONNECTED);
    assert!(rt.block_on(accept).unwrap().is_ok());
    sender.stop();
}

#[test]
fn wrong_host_certificate_is_refused() {
    let client = Identity::generate().unwrap();
    let host = Identity::generate().unwrap();
    let client_fp = client.fingerprint();
    let rt = tokio::runtime::Runtime::new().unwrap();
    let receiver = rt
        .block_on(async {
            Endpoint::receiver(EndpointConfig::new(host, "host", Arc::new(Only(client_fp))), "127.0.0.1:0".parse().unwrap())
        })
        .unwrap();
    let addr = receiver.local_addr().unwrap();
    let r = Arc::new(receiver);
    let r2 = r.clone();
    rt.spawn(async move { while r2.accept().await.is_ok() {} });

    let sender = Sender::start(addr, client, Fingerprint([7; 32]), "mac".into()).unwrap();
    wait_for(&sender, STATE_FAILED);
    assert!(!sender.send_video(&[0, 0, 0, 1], 0, true));
    sender.stop();
}
