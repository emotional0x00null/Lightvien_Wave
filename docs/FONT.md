# Text rendering

All text is drawn from `font_aa.h`: **JetBrains Mono**, pre-rasterised at build time with anti-aliasing
(4-bit coverage) by `tools/gen_font.py`. The kernel has no TrueType engine and uses no floating point.

* Same **9-pixel character grid** as the old 8x8 font, so no layout had to change. It is still a monospace font.
* Scale 1 (14 px): ASCII, Latin-1, Latin Extended-A (all Turkish letters) and common symbols (`© ™ → ≤ ✓ ...`).
* Scale 2 and 3 (28 / 42 px, titles, login, BSOD): real glyphs for ASCII and the Turkish letters.
* Characters the font table does not have are drawn as a hollow box.
* User programs (`userland/liblightos/gfx.h`) use the same table.

Change the look: edit the size table in `tools/gen_font.py` or pass another monospace TTF
(`python3 tools/gen_font.py MyFont.ttf`; needs Pillow and fontTools), then rebuild.
The font is licensed under the SIL Open Font License 1.1, see `licenses/JetBrainsMono-OFL.txt`.
