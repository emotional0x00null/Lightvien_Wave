#!/usr/bin/env bash
# Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved.
set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
# shellcheck disable=SC1091
source "$(dirname "${BASH_SOURCE[0]}")/find_edk2.sh"
OUTPUT="${2:-$PROJECT_DIR/build/uefi/LightOSLoader.efi}"

if ! EDK2_DIR="$(lightos_find_edk2 "${1:-}")"; then
    lightos_find_edk2 "${1:-}" >/dev/null || true      # refill the "tried" list (the call above ran in a subshell)
    echo "ERROR: could not find an EDK II checkout (a folder containing edksetup.sh)." >&2
    echo "Looked in:" >&2
    for d in "${LIGHTOS_EDK2_TRIED[@]}"; do echo "    $d" >&2; done
    echo >&2
    echo "Fix (pick one):" >&2
    echo "    EDK2_DIR=/path/to/edk2 bash tools/build_edk2_loader.sh" >&2
    echo "    bash tools/build_edk2_loader.sh /path/to/edk2" >&2
    echo "    put EDK2_DIR=/path/to/edk2 in $PROJECT_DIR/.lightos.env" >&2
    echo "    git clone https://github.com/tianocore/edk2.git ~/src/edk2 && git -C ~/src/edk2 submodule update --init" >&2
    exit 2
fi
echo "[EDK2] using $EDK2_DIR"
EDK2_DIR="$(cd "$EDK2_DIR" && pwd)"
mkdir -p "$(dirname "$OUTPUT")"
# Resolve a relative output path before changing into the EDK II tree below.
OUTPUT="$(cd "$(dirname "$OUTPUT")" && pwd)/$(basename "$OUTPUT")"

export EDK_TOOLS_PATH="${EDK_TOOLS_PATH:-$EDK2_DIR/BaseTools}"
# Current EDK II removed the deprecated GCC5 tag. Override with
# EDK2_TOOLCHAIN_TAG=GCC5 only when building against an older checkout.
TOOLCHAIN_TAG="${EDK2_TOOLCHAIN_TAG:-GCC}"
# edksetup.sh may reference PYTHON_COMMAND before assigning it. This script
# uses `set -u`, so provide the interpreter explicitly for EDK II setup.
PYTHON_COMMAND="${PYTHON_COMMAND:-}"
if [[ -z "$PYTHON_COMMAND" ]]; then
    PYTHON_COMMAND="$(command -v python3 || true)"
fi
if [[ -z "$PYTHON_COMMAND" ]]; then
    PYTHON_COMMAND="$(command -v python || true)"
fi
if [[ -z "$PYTHON_COMMAND" ]]; then
    echo "Python 3 is required to initialize EDK II BaseTools." >&2
    exit 1
fi
export PYTHON_COMMAND
make -C "$EDK2_DIR/BaseTools"
cd "$EDK2_DIR"
# shellcheck disable=SC1091
set +u
source ./edksetup.sh BaseTools
set -u
export PACKAGES_PATH="$PROJECT_DIR/uefi:$EDK2_DIR${PACKAGES_PATH:+:$PACKAGES_PATH}"

build -p "$PROJECT_DIR/uefi/LightOSPkg/LightOSPkg.dsc" \
      -a X64 -t "$TOOLCHAIN_TAG" -b RELEASE

BUILT="$(find "$EDK2_DIR/Build/LightOSPkg" -type f -path '*/X64/LightOSLoader.efi' -print -quit 2>/dev/null || true)"
if [[ -z "$BUILT" ]]; then
    echo "EDK2 build completed but LightOSLoader.efi was not found." >&2
    exit 1
fi
cp "$BUILT" "$OUTPUT"
echo "EDK2 UEFI loader: $OUTPUT"
