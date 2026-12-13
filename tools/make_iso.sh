#!/usr/bin/env bash
# Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved.
# Build a bootable ISO (GRUB, BIOS + UEFI) from the build/ output.
#   LIGHTOS_STOP_BEFORE_IMAGE=1 bash build.sh && bash tools/make_iso.sh [LightOS.iso]
# Needs: grub-mkrescue, xorriso, mtools. No root required.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
OUT="${1:-LightOS.iso}"
[[ -f build/kernel/kernel.bin ]] || { echo "build/kernel/kernel.bin missing: run  LIGHTOS_STOP_BEFORE_IMAGE=1 bash build.sh  first" >&2; exit 1; }
ROOT="$(mktemp -d)"; trap 'rm -rf "$ROOT"' EXIT
mkdir -p "$ROOT/boot/grub" "$ROOT/system/apps"
cp build/kernel/kernel.bin "$ROOT/boot/kernel.bin"
cp build/userland/*.elf "$ROOT/system/apps/"
cp grub.cfg "$ROOT/boot/grub/grub.cfg"
grub-mkrescue -o "$OUT" "$ROOT" 2>/dev/null
echo "ISO ready: $OUT"
