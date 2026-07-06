#!/usr/bin/env python3
"""Generate the 1024x1024 Vessel app icon (RGB, no alpha), pure stdlib.

Specter Point mark: near-black field with a centered sharp red square. App Store
icons must not carry an alpha channel (PNG color type 2). This is a placeholder
brand mark; the finished icon derives from docs/design/assets in a later pass.
"""
import zlib, struct, os

W = H = 1024
SQ = 440                      # centered square side
M = (W - SQ) // 2             # 292 px margin each side
bg = bytes((8, 8, 8))         # near-black surface
fg = bytes((255, 0, 0))       # Specter Point red (#FF0000)

bg_row = b"\x00" + bg * W
mid_row = b"\x00" + bg * M + fg * SQ + bg * M
raw = bg_row * M + mid_row * SQ + bg_row * M

def chunk(typ, data):
    return struct.pack(">I", len(data)) + typ + data + struct.pack(">I", zlib.crc32(typ + data) & 0xffffffff)

png = b"\x89PNG\r\n\x1a\n"
png += chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0))
png += chunk(b"IDAT", zlib.compress(raw, 9))
png += chunk(b"IEND", b"")

out = os.path.join(os.path.dirname(__file__), "Vessel/Assets.xcassets/AppIcon.appiconset/icon-1024.png")
os.makedirs(os.path.dirname(out), exist_ok=True)
with open(out, "wb") as f:
    f.write(png)
print("icon written:", out, len(png), "bytes")
