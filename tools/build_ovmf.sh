#!/usr/bin/env bash
# Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved.
set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
EDK2_DIR="${1:-${EDK2_DIR:-}}"
if [[ -z "$EDK2_DIR" || ! -f "$EDK2_DIR/edksetup.sh" ]]; then
    echo "Usage: EDK2_DIR=/path/to/edk2 $0 [edk2-dir]" >&2
    exit 2
fi
EDK2_DIR="$(cd "$EDK2_DIR" && pwd)"
export EDK_TOOLS_PATH="${EDK_TOOLS_PATH:-$EDK2_DIR/BaseTools}"
TOOLCHAIN_TAG="${EDK2_TOOLCHAIN_TAG:-GCC}"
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
build -p OvmfPkg/OvmfPkgX64.dsc -a X64 -t "$TOOLCHAIN_TAG" -b RELEASE

CODE="$(find "$EDK2_DIR/Build" -type f -path '*/FV/OVMF_CODE.fd' -print -quit)"
VARS="$(find "$EDK2_DIR/Build" -type f -path '*/FV/OVMF_VARS.fd' -print -quit)"
if [[ -z "$CODE" || -z "$VARS" ]]; then
    echo "OVMF build finished but CODE/VARS firmware files were not found." >&2
    exit 1
fi
mkdir -p "$PROJECT_DIR/build/uefi/ovmf"
cp "$CODE" "$PROJECT_DIR/build/uefi/ovmf/OVMF_CODE.fd"
cp "$VARS" "$PROJECT_DIR/build/uefi/ovmf/OVMF_VARS.fd"
echo "OVMF EDK II firmware: $PROJECT_DIR/build/uefi/ovmf"
