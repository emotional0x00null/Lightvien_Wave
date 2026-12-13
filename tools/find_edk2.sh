#!/usr/bin/env bash
# Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved.
# Source this file:   source tools/find_edk2.sh
#   lightos_find_edk2 [explicit-dir]   prints the EDK II checkout and returns 0, or returns 1.
#
# Search order (first directory that contains edksetup.sh wins):
#   1. the argument            2. $EDK2_DIR            3. EDK2_DIR=... in <project>/.lightos.env
#   4. ~/src/edk2   ~/edk2   ~/Projects/edk2   /opt/edk2   /usr/src/edk2
LIGHTOS_EDK2_TRIED=()
lightos_find_edk2() {
    local root cand c envval
    root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
    cand=("${1:-}" "${EDK2_DIR:-}")
    if [[ -f "$root/.lightos.env" ]]; then
        envval="$(grep -E '^[[:space:]]*EDK2_DIR=' "$root/.lightos.env" | tail -1 | cut -d= -f2- | tr -d "\"'\r")"
        cand+=("$envval")
    fi
    cand+=("$HOME/src/edk2" "$HOME/edk2" "$HOME/Projects/edk2" "/opt/edk2" "/usr/src/edk2")
    LIGHTOS_EDK2_TRIED=()
    for c in "${cand[@]}"; do
        [[ -n "$c" ]] || continue
        c="${c/#\~/$HOME}"                                  # expand a leading ~
        LIGHTOS_EDK2_TRIED+=("$c")
        if [[ -f "$c/edksetup.sh" ]]; then ( cd "$c" && pwd ); return 0; fi
    done
    return 1
}
