#!/usr/bin/env python3
# Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved.
"""
tools/png_to_header.py — assets/fsilogo.png dosyasini build/gen/fsilogo_png.h
C header'ina (ham PNG baytlarindan olusan bir dizi) cevirir.

Dosya henuz yoksa (kullanici "assets klasorune sonra koyacagim" dedigi icin)
build'i KIRMAMAK icin BOS bir header uretir: FSILOGO_PNG_AVAILABLE 0.
apps/sysinfo.cpp bu makroya bakip, logo yoksa yer tutucu bir kutu cizer; PNG
eklenip bu script tekrar calistirildiginda (build.sh her calistirmada otomatik
cagirir) FSILOGO_PNG_AVAILABLE 1 olur ve gercek logo decode edilip cizilir.

apps/png.h'nin decode fonksiyonu (png_decode) PNG_MAX_FILE boyutunu asan
dosyalari reddeder - bu script de ayni sinira (48 KB, PNG_MAX_FILE ile ayni)
karsi kontrol eder ki calisma zamaninda degil, build zamaninda hata versin.
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "assets", "fsilogo.png")
OUT_DIR = os.path.join(ROOT, "build", "gen")
OUT = os.path.join(OUT_DIR, "fsilogo_png.h")

PNG_MAX_FILE = 49152  # apps/png.h: static const uint32_t PNG_MAX_FILE = 49152; (48 KB) - degisirse burayi da guncelle

def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    if not os.path.isfile(SRC):
        with open(OUT, "w") as f:
            f.write(
                "/* OTOMATIK URETILDI - tools/png_to_header.py */\n"
                "#ifndef FSILOGO_PNG_H\n#define FSILOGO_PNG_H\n"
                "#define FSILOGO_PNG_AVAILABLE 0\n"
                "static const unsigned char fsilogo_png_bytes[1] = {0};\n"
                "static const unsigned int fsilogo_png_len = 0;\n"
                "#endif\n"
            )
        print("[png_to_header] assets/fsilogo.png yok - bos stub uretildi (bu normal, build durmaz).")
        return 0

    data = open(SRC, "rb").read()
    if len(data) > PNG_MAX_FILE:
        print(f"[png_to_header] HATA: fsilogo.png {len(data)} bayt, "
              f"PNG_MAX_FILE ({PNG_MAX_FILE}) sinirini asiyor.", file=sys.stderr)
        return 1
    if data[:8] != bytes([137, 80, 78, 71, 13, 10, 26, 10]):
        print("[png_to_header] HATA: fsilogo.png gecerli bir PNG imzasiyla baslamiyor.", file=sys.stderr)
        return 1

    with open(OUT, "w") as f:
        f.write(
            "/* OTOMATIK URETILDI - tools/png_to_header.py */\n"
            "#ifndef FSILOGO_PNG_H\n#define FSILOGO_PNG_H\n"
            "#define FSILOGO_PNG_AVAILABLE 1\n"
        )
        f.write(f"static const unsigned int fsilogo_png_len = {len(data)};\n")
        f.write("static const unsigned char fsilogo_png_bytes[] = {\n")
        for i in range(0, len(data), 20):
            chunk = data[i:i+20]
            f.write(",".join(str(b) for b in chunk) + ",\n")
        f.write("};\n#endif\n")
    print(f"[png_to_header] fsilogo.png ({len(data)} bayt) -> {OUT}")
    return 0

if __name__ == "__main__":
    sys.exit(main())
