#!/usr/bin/env bash
# usage: deps.sh SRC_DIR preset1.glslp ... -> liste des fichiers nécessaires (relatifs)
set -euo pipefail
SRC="$1"; shift
declare -A seen
walk() {
    local f; f="$(realpath -m --relative-to="$SRC" "$SRC/$1")"
    [[ -n "${seen[$f]:-}" ]] && return; seen[$f]=1
    [[ -f "$SRC/$f" ]] || return 0
    echo "$f"
    [[ "$f" == *.glslp ]] || return 0
    local dir; dir="$(dirname "$f")"
    while IFS= read -r v; do walk "$dir/$v"; done < <(
        sed -n -E 's/^[[:space:]]*#reference[[:space:]]+"?([^"]+)"?.*/\1/p; s/^[[:space:]]*[A-Za-z0-9_]+[[:space:]]*=[[:space:]]*"?([^"]+\.(glslp|glsl|png|jpg|jpeg|bmp|tga))"?[[:space:]]*$/\1/ip' "$SRC/$f" | tr -d '\r')
}
for p in "$@"; do walk "$p"; done
