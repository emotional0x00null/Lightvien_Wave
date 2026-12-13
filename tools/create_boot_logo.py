#!/usr/bin/env python3
# Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved.
"""Generate the Lightvien boot logo (assets/lloadp.png): glowing wordmark on black."""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter, ImageFont, ImageChops

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "assets" / "lloadp.png"
W, H = 960, 600
FONT = "/usr/share/fonts/truetype/google-fonts/Poppins-Light.ttf"
FONT_SMALL = "/usr/share/fonts/truetype/google-fonts/Poppins-Regular.ttf"


def spaced(draw, xy, text, font, fill, tracking):
    x, y = xy
    for ch in text:
        draw.text((x, y), ch, font=font, fill=fill)
        x += draw.textlength(ch, font=font) + tracking


def width(draw, text, font, tracking):
    return sum(draw.textlength(c, font=font) + tracking for c in text) - tracking


def main():
    img = Image.new("RGB", (W, H), (0, 0, 0))
    # soft spotlight cone from the top, fading to pure black at every edge so the
    # logo blends into the black UEFI background (no visible rectangle).
    beam = Image.new("L", (W, H), 0)
    bd = ImageDraw.Draw(beam)
    bd.polygon([(W * 0.44, 0), (W * 0.56, 0), (W * 0.78, H * 0.62), (W * 0.22, H * 0.62)], fill=70)
    beam = beam.filter(ImageFilter.GaussianBlur(60))
    img = Image.composite(Image.new("RGB", (W, H), (150, 175, 215)), img, beam)

    big = ImageFont.truetype(FONT, 150)
    small = ImageFont.truetype(FONT_SMALL, 28)
    d = ImageDraw.Draw(img)
    tw = width(d, "Lightvien", big, 6)
    tx, ty = (W - tw) / 2, H * 0.30

    glow = Image.new("RGB", (W, H), (0, 0, 0))
    gd = ImageDraw.Draw(glow)
    spaced(gd, (tx, ty), "Lightvien", big, (255, 214, 140), 6)
    g1 = glow.filter(ImageFilter.GaussianBlur(26))
    g2 = glow.filter(ImageFilter.GaussianBlur(9))
    img = ImageChops.add(img, g1)
    img = ImageChops.add(img, g2)
    d = ImageDraw.Draw(img)
    spaced(d, (tx, ty), "Lightvien", big, (255, 250, 238), 6)

    sub = "W A V E"
    sw = width(d, sub, small, 4)
    spaced(d, ((W - sw) / 2, ty + 222), sub, small, (170, 190, 215), 4)

    # vignette to pure black
    vig = Image.new("L", (W, H), 0)
    ImageDraw.Draw(vig).ellipse((W * 0.06, H * 0.04, W * 0.94, H * 0.96), fill=255)
    vig = vig.filter(ImageFilter.GaussianBlur(90))
    img = ImageChops.multiply(img, Image.merge("RGB", (vig, vig, vig)))
    img.save(OUT)
    print("Created", OUT, img.size)


if __name__ == "__main__":
    main()
