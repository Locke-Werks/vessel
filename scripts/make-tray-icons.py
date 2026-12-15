"""Derive the tray status icons from assets/vessel.png.

Writes multi-resolution .ico files (Windows, macOS) and 256px .png files (the
Linux icon theme) into host/src_assets/common/assets/icons/, which the install
rules copy to <prefix>/assets/icons/. The tray loads them from there rather than
from the web bundle, so a stale or unbuilt web UI cannot cost the tray its icon.

  vessel.ico          idle, the source art unchanged
  vessel-playing.ico  streaming: brighter with a red glow behind the ship
  vessel-pausing.ico  paused: dimmed and partly transparent
  vessel-locked.ico   PIN pending: desaturated with a padlock badge

Run from the repository root: python scripts/make-tray-icons.py
"""

import os
from pathlib import Path

from PIL import Image, ImageDraw, ImageEnhance, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "assets" / "vessel.png"
OUT = ROOT / "host" / "src_assets" / "common" / "assets" / "icons"
SIZES = [16, 24, 32, 48, 64, 128, 256]
BASE = 512


def playing(img: Image.Image) -> Image.Image:
    bright = ImageEnhance.Brightness(img).enhance(1.35)
    alpha = img.getchannel("A")
    glow_alpha = alpha.filter(ImageFilter.MaxFilter(15)).filter(ImageFilter.GaussianBlur(18))
    glow = Image.new("RGBA", img.size, (255, 40, 50, 0))
    glow.putalpha(glow_alpha.point(lambda a: int(a * 0.85)))
    return Image.alpha_composite(glow, bright)


def pausing(img: Image.Image) -> Image.Image:
    dim = ImageEnhance.Brightness(img).enhance(0.5)
    dim = ImageEnhance.Color(dim).enhance(0.6)
    dim.putalpha(img.getchannel("A").point(lambda a: int(a * 0.7)))
    return dim


def locked(img: Image.Image) -> Image.Image:
    grey = ImageEnhance.Color(img).enhance(0.15)
    grey = ImageEnhance.Brightness(grey).enhance(0.8)
    # Badge sized to stay legible once the icon is downscaled to 16px.
    s = BASE
    badge = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(badge)
    bx0, by0, bx1, by1 = int(s * 0.50), int(s * 0.60), int(s * 0.96), int(s * 0.96)
    sw = int(s * 0.055)
    sx0, sx1 = bx0 + int(s * 0.07), bx1 - int(s * 0.07)
    sy0 = by0 - int(s * 0.20)
    d.rounded_rectangle([bx0 - sw, sy0 - sw, bx1 + sw, by1 + sw], radius=int(s * 0.06), fill=(0, 0, 0, 200))
    d.arc([sx0, sy0, sx1, by0 + int(s * 0.12)], 180, 360, fill=(255, 255, 255, 255), width=sw)
    d.line([sx0 + sw // 2, by0 - int(s * 0.04), sx0 + sw // 2, by0 + 2], fill=(255, 255, 255, 255), width=sw)
    d.line([sx1 - sw // 2, by0 - int(s * 0.04), sx1 - sw // 2, by0 + 2], fill=(255, 255, 255, 255), width=sw)
    d.rectangle([bx0, by0, bx1, by1], fill=(255, 255, 255, 255))
    kx = (bx0 + bx1) // 2
    d.ellipse([kx - int(s * 0.04), by0 + int(s * 0.10), kx + int(s * 0.04), by0 + int(s * 0.18)], fill=(214, 38, 42, 255))
    return Image.alpha_composite(grey, badge)


def save_ico(img: Image.Image, name: str) -> None:
    img.save(OUT / name, format="ICO", sizes=[(n, n) for n in SIZES])
    img.resize((256, 256), Image.LANCZOS).save(OUT / name.replace(".ico", ".png"))


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    src = Image.open(SRC).convert("RGBA").resize((BASE, BASE), Image.LANCZOS)
    save_ico(src, "vessel.ico")
    save_ico(playing(src), "vessel-playing.ico")
    save_ico(pausing(src), "vessel-pausing.ico")
    save_ico(locked(src), "vessel-locked.ico")
    # Contact sheet for eyeballing the variants; not shipped.
    sheet = Image.new("RGBA", (4 * 64 + 4 * 32, 64), (30, 30, 30, 255))
    for i, f in enumerate(["vessel.ico", "vessel-playing.ico", "vessel-pausing.ico", "vessel-locked.ico"]):
        ico = Image.open(OUT / f)
        ico.size = (64, 64)
        sheet.alpha_composite(ico.convert("RGBA"), (i * 64, 0))
        ico = Image.open(OUT / f)
        ico.size = (16, 16)
        sheet.alpha_composite(ico.convert("RGBA").resize((32, 32), Image.NEAREST), (256 + i * 32, 16))
    if os.environ.get("TRAY_ICON_SHEET"):
        sheet.save(os.environ["TRAY_ICON_SHEET"])


if __name__ == "__main__":
    main()
