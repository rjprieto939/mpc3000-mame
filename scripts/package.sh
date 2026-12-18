#!/usr/bin/env bash
# Arma la carpeta lista para usar (sin ROMs).
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=${1:-MPC3000-MAME}
rm -rf "$OUT"; mkdir -p "$OUT/hash"
EXE=mame/mpc3000.exe; [ -f "$EXE" ] || EXE=mame/mpc3000
cp "$EXE" "$OUT/"
cp -r mame/plugins "$OUT/"
cp mame/hash/mpc3000_flop.xml mame/hash/s1000_flop.xml "$OUT/hash/" 2>/dev/null || true
cp -r dist/. "$OUT/"
cp docs/GUIA.md "$OUT/GUIA.md"
cp mame/COPYING "$OUT/LICENCIA-MAME.txt"
mkdir -p "$OUT/nvram" "$OUT/cfg" "$OUT/discos"
ls -la "$OUT"
