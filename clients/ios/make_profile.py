#!/usr/bin/env python3
"""Create an App Store distribution provisioning profile for Vessel via the ASC API.

Registers the App ID (com.lockewerks.vessel) and creates/installs the
"Vessel App Store" IOS_APP_STORE profile tied to the distribution certificate.
Run once per machine before build.sh. Pure stdlib; ES256 JWT via openssl.
Adapted from the verified vessel-leaudio-spike/make_profile.py on the build box.
"""
import base64, json, subprocess, sys, time, urllib.request, urllib.error, urllib.parse, os

KEY_ID = "ASC_KEY_ID"
ISSUER = "ASC_ISSUER_ID"
P8 = os.path.expanduser("~/.appstoreconnect/private_keys/AuthKey_ASC_KEY_ID.p8")
BUNDLE = "com.lockewerks.vessel"
APP_NAME = "Vessel"
PROFILE_NAME = "Vessel App Store"
API = "https://api.appstoreconnect.apple.com"

def b64url(b):
    return base64.urlsafe_b64encode(b).rstrip(b"=").decode()

def der_to_raw(der):
    assert der[0] == 0x30
    idx = 2
    if der[1] & 0x80:
        idx = 2 + (der[1] & 0x7f)
    assert der[idx] == 0x02
    rlen = der[idx+1]; r = der[idx+2:idx+2+rlen]
    j = idx+2+rlen
    assert der[j] == 0x02
    slen = der[j+1]; s = der[j+2:j+2+slen]
    r = r.lstrip(b"\x00").rjust(32, b"\x00")
    s = s.lstrip(b"\x00").rjust(32, b"\x00")
    return r + s

def make_jwt():
    now = int(time.time())
    header = {"alg": "ES256", "kid": KEY_ID, "typ": "JWT"}
    payload = {"iss": ISSUER, "iat": now, "exp": now + 1140, "aud": "appstoreconnect-v1"}
    si = b64url(json.dumps(header, separators=(",", ":")).encode()) + "." + \
         b64url(json.dumps(payload, separators=(",", ":")).encode())
    der = subprocess.run(["openssl", "dgst", "-sha256", "-sign", P8],
                         input=si.encode(), capture_output=True, check=True).stdout
    return si + "." + b64url(der_to_raw(der))

JWT = make_jwt()

def call(method, path, body=None):
    url = API + path
    data = json.dumps(body).encode() if body is not None else None
    req = urllib.request.Request(url, data=data, method=method)
    req.add_header("Authorization", "Bearer " + JWT)
    req.add_header("Content-Type", "application/json")
    try:
        with urllib.request.urlopen(req) as r:
            return r.status, json.loads(r.read() or "{}")
    except urllib.error.HTTPError as e:
        return e.code, json.loads(e.read() or "{}")

st, _ = call("GET", "/v1/apps?limit=1")
print(f"[auth] GET /v1/apps -> {st}")
if st == 401:
    print("JWT auth failed (401)."); sys.exit(2)

st, j = call("GET", f"/v1/bundleIds?filter[identifier]={BUNDLE}&limit=1")
bid = None
if st == 200 and j.get("data"):
    bid = j["data"][0]["id"]
    print(f"[bundleId] exists: {bid}")
else:
    st, j = call("POST", "/v1/bundleIds", {"data": {"type": "bundleIds",
        "attributes": {"identifier": BUNDLE, "name": APP_NAME, "platform": "IOS"}}})
    print(f"[bundleId] create -> {st}")
    if st in (200, 201):
        bid = j["data"]["id"]; print(f"[bundleId] new: {bid}")
    else:
        print(json.dumps(j, indent=2)[:1500]); sys.exit(3)

st, j = call("GET", "/v1/certificates?limit=200")
cert_id = None
if st == 200:
    for c in j.get("data", []):
        a = c["attributes"]
        if a.get("certificateType") in ("DISTRIBUTION", "IOS_DISTRIBUTION"):
            cert_id = c["id"]
            print(f"[cert] using {a.get('certificateType')} '{a.get('displayName')}' id={cert_id}")
            break
if not cert_id:
    print("[cert] no distribution certificate found"); print(json.dumps(j, indent=2)[:1500]); sys.exit(4)

st, j = call("GET", f"/v1/profiles?filter[name]={urllib.parse.quote(PROFILE_NAME)}&limit=1")
prof = j["data"][0] if (st == 200 and j.get("data")) else None
if prof:
    print(f"[profile] exists: {prof['id']} (re-fetching content)")
    st, j = call("GET", f"/v1/profiles/{prof['id']}")
    prof = j["data"]
else:
    st, j = call("POST", "/v1/profiles", {"data": {"type": "profiles",
        "attributes": {"name": PROFILE_NAME, "profileType": "IOS_APP_STORE"},
        "relationships": {
            "bundleId": {"data": {"type": "bundleIds", "id": bid}},
            "certificates": {"data": [{"type": "certificates", "id": cert_id}]}}}})
    print(f"[profile] create -> {st}")
    if st not in (200, 201):
        print(json.dumps(j, indent=2)[:2000]); sys.exit(5)
    prof = j["data"]

uuid = prof["attributes"]["uuid"]
content = prof["attributes"]["profileContent"]
dest_dir = os.path.expanduser("~/Library/MobileDevice/Provisioning Profiles")
os.makedirs(dest_dir, exist_ok=True)
dest = os.path.join(dest_dir, uuid + ".mobileprovision")
with open(dest, "wb") as f:
    f.write(base64.b64decode(content))
print(f"[profile] name='{prof['attributes']['name']}' uuid={uuid}")
print(f"[profile] installed -> {dest}")
print("OK")
