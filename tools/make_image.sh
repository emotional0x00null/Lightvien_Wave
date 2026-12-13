#!/usr/bin/env bash
# Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved.
# Same as `bash build.sh`; the optional argument is the image name:  tools/make_image.sh [my.img]
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
LIGHTOS_IMAGE="${1:-${LIGHTOS_IMAGE:-lightos.img}}" exec bash ./build.sh
