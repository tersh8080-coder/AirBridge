#!/usr/bin/env python3
"""Generate crisp AirBridge icons for Windows (.ico) and Android (ic_launcher.png)."""

from pathlib import Path
from PIL import Image, ImageDraw


def make_icon(size: int = 512) -> Image.Image:
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)

    pad = int(size * 0.06)
    rad = int(size * 0.22)
    draw.rounded_rectangle(
        [pad, pad, size - pad, size - pad],
        radius=rad,
        fill=(14, 21, 38, 255),
        outline=(56, 189, 248, 255),
        width=max(2, size // 48),
    )

    c_pad = int(size * 0.16)
    draw.ellipse(
        [c_pad, c_pad, size - c_pad, size - c_pad],
        fill=(22, 34, 62, 255),
        outline=(59, 130, 246, 120),
        width=max(1, size // 64),
    )

    lw = max(3, size // 32)
    mon_l = int(size * 0.21)
    mon_t = int(size * 0.31)
    mon_r = int(size * 0.52)
    mon_b = int(size * 0.56)
    draw.rounded_rectangle(
        [mon_l, mon_t, mon_r, mon_b],
        radius=max(4, size // 48),
        fill=(30, 64, 175, 255),
        outline=(96, 165, 250, 255),
        width=lw,
    )
    stand_x = (mon_l + mon_r) // 2
    draw.line([stand_x, mon_b, stand_x, int(size * 0.63)], fill=(96, 165, 250, 255), width=lw)
    draw.line([int(size * 0.29), int(size * 0.63), int(size * 0.44), int(size * 0.63)], fill=(96, 165, 250, 255), width=lw)

    ph_l = int(size * 0.56)
    ph_t = int(size * 0.34)
    ph_r = int(size * 0.78)
    ph_b = int(size * 0.71)
    draw.rounded_rectangle(
        [ph_l, ph_t, ph_r, ph_b],
        radius=max(6, size // 36),
        fill=(15, 23, 42, 255),
        outline=(52, 211, 153, 255),
        width=lw,
    )
    scr_pad = max(3, size // 52)
    draw.rounded_rectangle(
        [ph_l + scr_pad, ph_t + scr_pad * 2, ph_r - scr_pad, ph_b - scr_pad * 2],
        radius=max(3, size // 64),
        fill=(16, 185, 129, 75),
    )

    for idx, r_off in enumerate((0.06, 0.11)):
        cx = int(size * 0.53)
        cy = int(size * 0.27)
        rx = int(size * r_off)
        draw.arc(
            [cx - rx, cy - rx, cx + rx, cy + rx],
            start=215,
            end=325,
            fill=(56, 189, 248, 255) if idx == 0 else (52, 211, 153, 255),
            width=max(2, size // 36),
        )

    return img


def main() -> None:
    root = Path(__file__).resolve().parent
    base = make_icon(512)
    ico_out = root / "airbridge.ico"
    base.save(
        ico_out,
        format="ICO",
        sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)],
    )
    apk_icon = root.parent / "android" / "res" / "drawable" / "ic_launcher.png"
    apk_icon.parent.mkdir(parents=True, exist_ok=True)
    base.resize((192, 192), Image.Resampling.LANCZOS).save(apk_icon, format="PNG")
    print("Generated:", ico_out, "and", apk_icon)


if __name__ == "__main__":
    main()
