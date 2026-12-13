#!/usr/bin/env python3
# Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved.
"""Generate the Lightvien boot spinner GIF (dotted comet)."""
from math import cos, pi, sin
from pathlib import Path

from PIL import Image, ImageDraw


ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "assets" / "lload.gif"
WIDTH, HEIGHT = 512, 160     # matches pack_uefi_splash.sh (1:1, no upscaling)
FRAMES = 36
DELAY_MS = 40
SS = 4                       # supersampling factor for smooth (anti-aliased) dots
DOTS = 12
RADIUS = 26
DOT_R = 6


def make_frame(frame_index: int) -> Image.Image:
    """Dotted comet spinner: a bright head with a fading tail of dots."""
    big = Image.new("RGB", (WIDTH * SS, HEIGHT * SS), (0, 0, 0))
    draw = ImageDraw.Draw(big)
    cx, cy = WIDTH * SS / 2, HEIGHT * SS / 2
    head = (frame_index / FRAMES) * DOTS * 2        # head advances 2 full turns per loop
    for k in range(DOTS):
        # distance behind the head (0 = head), measured in dots
        behind = (head - k) % DOTS
        a = (k / DOTS) * 2 * pi - pi / 2
        t = 1.0 - behind / DOTS
        level = t ** 2.2
        r = DOT_R * SS * (0.45 + 0.55 * level)
        x = cx + RADIUS * SS * cos(a)
        y = cy + RADIUS * SS * sin(a)
        col = (int(40 + 215 * level), int(60 + 190 * level), int(90 + 150 * level))
        draw.ellipse((x - r, y - r, x + r, y + r), fill=col)
    return big.resize((WIDTH, HEIGHT), Image.LANCZOS)


def main() -> None:
    OUT.parent.mkdir(parents=True, exist_ok=True)
    frames = [make_frame(i) for i in range(FRAMES)]
    frames[0].save(OUT, save_all=True, append_images=frames[1:], duration=DELAY_MS,
                   loop=0, optimize=False, disposal=2)
    print(f"Created {FRAMES}-frame dotted-comet GIF: {OUT}")


if __name__ == "__main__":
    main()
