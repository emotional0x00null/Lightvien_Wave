#!/usr/bin/env python3
# Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved.
"""
tools/ico_to_header.py — assets/icons/<isim>.ico dosyalarini
build/gen/icon_<isim>.h C header'larina cevirir.

NEDEN SADECE PNG CIKARIYORUZ, TUM .ico FORMATINI PARSE ETMIYORUZ:
LightOS'un kendi PNG decoder'i (apps/png.h) zaten var ve kanitlanmis
calisiyor (System Information logosu icin kullaniliyor). .ico dosyalari bir
"ICONDIR" konteyneri icinde birden fazla boyut/formatta goruntu tasir -
kucuk boyutlar (16x16, 32x32 gibi) genelde eski ham BMP/DIB formatinda,
ama BUYUK boyutlar (genelde 256x256, cogu zaman 48x48+) Vista ve sonrasi
uyumlulugu icin dogrudan PNG olarak gomulur. Bu script ICONDIR'i ayristirip
PNG imzasiyla (89 50 4E 47 0D 0A 1A 0A) baslayan EN BUYUK girdiyi bulup
sadece o PNG baytlarini cikarir - boylece ayri bir BMP/DIB decoder yazmaya
gerek kalmiyor, var olan PNG altyapisi yeniden kullaniliyor.

Dosya yoksa (ya da icinde hic PNG-kodlu girdi yoksa) build'i KIRMAMAK icin
bos bir stub uretilir (ICON_<ISIM>_AVAILABLE 0) - apps tarafinda eski
piksel-sanati ikon çizimine geri donulur.
"""
import os, sys, struct, zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ICON_DIR = os.path.join(ROOT, "assets", "icons")
OUT_DIR = os.path.join(ROOT, "build", "gen")

ICON_NAMES = [
    "xaefgames", "clock", "paint", "lightsurf", "filemgr",
    "notepad", "sysinfo", "settings", "calendar", "luigibot",
]

PNG_SIG = bytes([137,80,78,71,13,10,26,10])
PNG_MAX_FILE = 49152  # apps/png.h: PNG_MAX_FILE siniriyla ayni (48 KB)

def encode_png(width, height, rgba_rows_topdown):
    """Basit, bagimsiz bir PNG encoder (dis kutuphane yok, sadece stdlib zlib).
    rgba_rows_topdown: her biri width*4 bayt (R,G,B,A) olan, YUKARIDAN
    AŞAĞIYA sıralı satır listesi."""
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xffffffff)
    sig = bytes([137,80,78,71,13,10,26,10])
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)  # color type 6 = RGBA
    raw = bytearray()
    for row in rgba_rows_topdown:
        raw.append(0)  # filter type 0 (None) — her satırın başına
        raw.extend(row)
    idat = zlib.compress(bytes(raw), 9)
    return sig + chunk(b"IHDR", ihdr) + chunk(b"IDAT", idat) + chunk(b"IEND", b"")

def decode_dib_entry(data, offset, size, exp_w, exp_h):
    """Klasik (PNG-olmayan) bir .ico girdisini -- BITMAPINFOHEADER + XOR
    piksel verisi + AND (1-bit şeffaflık) maskesi -- çözüp top-down RGBA
    satır listesi döner, olmazsa None. 32-bit (gerçek alfa kanallı) ve
    24-bit (AND maskesinden şeffaflık) girdileri destekler; 1/4/8-bit
    paletli eski girdiler bu v1 kapsamının dışında (nadir, modern ikon
    araçları neredeyse hiç üretmiyor)."""
    if offset+40 > len(data): return None
    (hdr_size, w, h2, planes, bitcount, compression, _size_img,
     _xppm, _yppm, _clr_used, _clr_imp) = struct.unpack_from("<IiiHHIIiiII", data, offset)
    if hdr_size < 40 or compression != 0:
        return None  # sıkıştırılmış/garip bir DIB — desteklenmiyor
    if bitcount not in (24, 32):
        return None  # paletli (1/4/8-bit) — v1 kapsamı dışında
    h = h2 // 2  # .ico DIB'inde biHeight, XOR+AND ikisinin TOPLAMI (bu yuzden 2'ye bolunur)
    if w <= 0 or h <= 0 or w != exp_w or h != exp_h:
        w, h = exp_w, exp_h  # ICONDIRENTRY'deki boyutlara güven, DIB başlığı bazen tutarsız olabiliyor
    pixel_off = offset + hdr_size
    bytes_per_px = bitcount // 8
    row_stride = ((w*bytes_per_px + 3) // 4) * 4  # 4 bayta hizalı satır
    xor_size = row_stride * h
    if pixel_off + xor_size > len(data): return None

    and_row_stride = ((w + 31)//32) * 4  # AND maskesi 1-bit/piksel, 4 bayta hizalı
    and_off = pixel_off + xor_size
    has_and = (and_off + and_row_stride*h) <= len(data)

    rows=[]
    for row in range(h):
        src_row = h-1-row  # BMP alttan-yukarı saklanır, top-down'a çeviriyoruz
        row_off = pixel_off + src_row*row_stride
        out_row = bytearray()
        for col in range(w):
            px_off = row_off + col*bytes_per_px
            b = data[px_off]; g = data[px_off+1]; r = data[px_off+2]
            if bytes_per_px==4:
                a = data[px_off+3]
                if a==0 and has_and:
                    # bazı 32-bit ikonlarda alfa kanalı hic kullanilmamis
                    # (hep 0) olabiliyor — byle durumda AND maskesine düş
                    and_byte_off = and_off + src_row*and_row_stride + col//8
                    bit = 7-(col%8)
                    transparent = (data[and_byte_off] >> bit) & 1
                    a = 0 if transparent else 255
            else:
                a = 255
                if has_and:
                    and_byte_off = and_off + src_row*and_row_stride + col//8
                    bit = 7-(col%8)
                    transparent = (data[and_byte_off] >> bit) & 1
                    if transparent: a = 0
            out_row += bytes([r,g,b,a])
        rows.append(bytes(out_row))
    return (w, h, rows)

def extract_best_png(ico_path):
    with open(ico_path, "rb") as f:
        data = f.read()
    if len(data) < 6:
        return None
    reserved, itype, count = struct.unpack_from("<HHH", data, 0)
    if reserved != 0 or itype != 1:
        print(f"  [uyari] {ico_path}: gecerli bir .ico ICONDIR basligi degil, atlaniyor")
        return None

    best_png = None   # (area, bytes) — gercek PNG-kodlu girdi varsa oncelik bunda
    best_dib = None    # (area, w, h, offset, size) — PNG yoksa en buyuk DIB girdisi
    for i in range(count):
        entry_off = 6 + i * 16
        if entry_off + 16 > len(data):
            break
        w, h, _colors, _res, _planes, _bitcount, size, offset = struct.unpack_from("<BBBBHHII", data, entry_off)
        if w == 0: w = 256
        if h == 0: h = 256
        if offset + size > len(data) or size < 8:
            continue
        area = w * h
        chunk = data[offset:offset+size]
        if chunk[:8] == PNG_SIG:
            if best_png is None or area > best_png[0]:
                best_png = (area, chunk)
            continue
        if best_dib is None or area > best_dib[0]:
            best_dib = (area, w, h, offset, size)

    if best_png is not None:
        return best_png[1]

    if best_dib is not None:
        _area, w, h, offset, size = best_dib
        decoded = decode_dib_entry(data, offset, size, w, h)
        if decoded is not None:
            dw, dh, rows = decoded
            return encode_png(dw, dh, rows)

    return None

def write_header(name, png_bytes):
    guard = f"ICON_{name.upper()}_H"
    out_path = os.path.join(OUT_DIR, f"icon_{name}.h")
    with open(out_path, "w") as f:
        f.write(f"/* OTOMATIK URETILDI - tools/ico_to_header.py */\n")
        f.write(f"#ifndef {guard}\n#define {guard}\n")
        if png_bytes is None:
            f.write(f"#define ICON_{name.upper()}_AVAILABLE 0\n")
            f.write(f"static const unsigned char icon_{name}_bytes[1] = {{0}};\n")
            f.write(f"static const unsigned int icon_{name}_len = 0;\n")
        else:
            if len(png_bytes) > PNG_MAX_FILE:
                print(f"  [HATA] {name}.ico icindeki PNG {len(png_bytes)} bayt, "
                      f"PNG_MAX_FILE ({PNG_MAX_FILE}) sinirini asiyor - atlaniyor")
                f.write(f"#define ICON_{name.upper()}_AVAILABLE 0\n")
                f.write(f"static const unsigned char icon_{name}_bytes[1] = {{0}};\n")
                f.write(f"static const unsigned int icon_{name}_len = 0;\n")
            else:
                f.write(f"#define ICON_{name.upper()}_AVAILABLE 1\n")
                f.write(f"static const unsigned int icon_{name}_len = {len(png_bytes)};\n")
                f.write(f"static const unsigned char icon_{name}_bytes[] = {{\n")
                for i in range(0, len(png_bytes), 20):
                    f.write(",".join(str(b) for b in png_bytes[i:i+20]) + ",\n")
                f.write("};\n")
        f.write("#endif\n")

def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    found, missing, no_png = 0, [], []
    for name in ICON_NAMES:
        ico_path = os.path.join(ICON_DIR, f"{name}.ico")
        if not os.path.isfile(ico_path):
            missing.append(name)
            write_header(name, None)
            continue
        png = extract_best_png(ico_path)
        if png is None:
            no_png.append(name)
            write_header(name, None)
            continue
        write_header(name, png)
        found += 1
        print(f"  [ico_to_header] {name}.ico -> {len(png)} bayt PNG gomuldu")
    if missing:
        print(f"  [ico_to_header] henuz yok (eski piksel ikon kullanilacak): {', '.join(missing)}")
    if no_png:
        print(f"  [ico_to_header] PNG-kodlu girdi bulunamadi (eski piksel ikon kullanilacak): {', '.join(no_png)}")
    print(f"  [ico_to_header] {found}/{len(ICON_NAMES)} ikon basariyla gomuldu")
    return 0

if __name__ == "__main__":
    sys.exit(main())
