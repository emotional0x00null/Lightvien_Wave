#!/usr/bin/env bash
# Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved.
set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
IMAGE="${1:-$PROJECT_DIR/lightos.img}"

pick_file() {
    for f in "$@"; do [[ -s "$f" ]] && { printf '%s\n' "$f"; return 0; }; done
    return 1
}

if [[ -z "${OVMF_CODE:-}" ]]; then
    OVMF_CODE="$(pick_file /usr/share/OVMF/OVMF_CODE_4M.fd \
        /usr/share/OVMF/OVMF_CODE.fd /usr/share/edk2/ovmf/OVMF_CODE.fd \
        /usr/share/qemu/OVMF_CODE.fd)" || {
        echo "OVMF EDK2 firmware not found. Install ovmf or set OVMF_CODE." >&2
        exit 1
    }
fi
if [[ -z "${OVMF_VARS:-}" ]]; then
    if [[ "$OVMF_CODE" == *4M* ]]; then
        OVMF_VARS="$(pick_file /usr/share/OVMF/OVMF_VARS_4M.fd \
            /usr/share/OVMF/OVMF_VARS_4M.ms.fd)" || true
    else
        OVMF_VARS="$(pick_file /usr/share/OVMF/OVMF_VARS.fd \
            /usr/share/edk2/ovmf/OVMF_VARS.fd /usr/share/qemu/OVMF_VARS.fd)" || true
    fi
fi
if [[ -z "${OVMF_VARS:-}" || ! -s "$OVMF_VARS" ]]; then
    echo "Matching OVMF variable store not found. Set OVMF_VARS explicitly." >&2
    exit 1
fi
command -v qemu-system-x86_64 >/dev/null || {
    echo "qemu-system-x86_64 is required." >&2; exit 1;
}
[[ -s "$IMAGE" ]] || { echo "LightOS image not found: $IMAGE" >&2; exit 1; }

VARS_COPY="$(mktemp "${TMPDIR:-/tmp}/lightos-ovmf-vars.XXXXXX")"
cp "$OVMF_VARS" "$VARS_COPY"
cleanup() { rm -f "$VARS_COPY"; }
trap cleanup EXIT

qemu-system-x86_64 \
    -machine pc,accel=kvm:tcg -cpu max -m 128M \
    -drive if=pflash,format=raw,readonly=on,file="$OVMF_CODE" \
    -drive if=pflash,format=raw,file="$VARS_COPY" \
    -drive file="$IMAGE",format=raw,if=ide -boot c \
    -device VGA -device e1000,netdev=n0 -netdev user,id=n0 \
    -serial stdio -monitor none
