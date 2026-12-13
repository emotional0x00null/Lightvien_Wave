#!/usr/bin/env bash
# Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ASSET_DIR="${1:-$ROOT/assets}"
OUT="${2:-$ROOT/build/uefi/splash.bin}"
GIF="$ASSET_DIR/lload.gif"
PNG="$ASSET_DIR/lloadp.png"
if [[ ! -f "$GIF" || ! -f "$PNG" ]]; then
  echo "UEFI splash assets missing; expected assets/lload.gif and assets/lloadp.png" >&2
  exit 2
fi
command -v ffmpeg >/dev/null || { echo "ffmpeg is required to pack UEFI splash images" >&2; exit 1; }
command -v python3 >/dev/null || { echo "python3 is required to pack UEFI splash images" >&2; exit 1; }
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

# The EDK II application uses GOP only. Convert the source GIF and PNG into
# bounded RGB frames at build time; retain the source artwork in assets/.
ffmpeg -v error -i "$PNG" -frames:v 1 \
  -vf "scale=320:320:force_original_aspect_ratio=decrease,pad=320:320:(ow-iw)/2:(oh-ih)/2:color=black" \
  -f rawvideo -pix_fmt rgb24 "$TMP/logo.rgb"
ffmpeg -v error -i "$GIF" -vf "fps=10,scale=512:160:force_original_aspect_ratio=decrease,pad=512:160:(ow-iw)/2:(oh-ih)/2:color=black" \
  -frames:v 120 -f rawvideo -pix_fmt rgb24 "$TMP/frames.rgb"
mkdir -p "$(dirname "$OUT")"
python3 - "$TMP/logo.rgb" "$TMP/frames.rgb" "$OUT" <<'PY'
import pathlib, struct, sys
logo_path, frames_path, output_path = map(pathlib.Path, sys.argv[1:])
logo = logo_path.read_bytes()
frames = frames_path.read_bytes()
logo_w = logo_h = 320
anim_w, anim_h, delay_ms = 512, 160, 100
frame_size = anim_w * anim_h * 3
if len(logo) != logo_w * logo_h * 3:
    raise SystemExit("Unexpected PNG conversion size")
if not frames or len(frames) % frame_size:
    raise SystemExit("Unexpected GIF conversion size")
count = len(frames) // frame_size
if count > 120:
    raise SystemExit("GIF exceeds the 120-frame UEFI splash limit")
header = struct.pack("<7I", 0x3150534C, logo_w, logo_h, anim_w, anim_h, count, delay_ms)
output_path.write_bytes(header + logo + frames)
print(f"Packed {count} animation frames and centered PNG: {output_path}")
PY
