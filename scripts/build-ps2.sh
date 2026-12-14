#!/bin/bash
# build-ps2.sh [dest-folder...] : build build/ps2/CF4.ELF with ps2dev and optionally copy it into ready CF4PS2 folders
#   bash scripts/build-ps2.sh /mnt/e/CF4PS2
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
[ -f /etc/profile.d/ps2dev.sh ] && source /etc/profile.d/ps2dev.sh
: "${PS2SDK:?ps2dev not found: install it and copy tools/ps2dev-env.sh to /etc/profile.d/ps2dev.sh}"
cd "$ROOT"
make ps2 2>&1 | grep -E 'error|warning: implicit' || true
[ -f build/ps2/CF4.ELF ] || { echo "build failed" >&2; exit 1; }
ls -l build/ps2/CF4.ELF
md5sum build/ps2/CF4.ELF
for d in "$@"; do mkdir -p "$d" && cp build/ps2/CF4.ELF "$d/CF4.ELF" && md5sum "$d/CF4.ELF"; done
