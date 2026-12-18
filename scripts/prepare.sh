#!/usr/bin/env bash
# Baja el codigo oficial de MAME en el commit fijado y copia encima los arreglos de overlay/.
set -euo pipefail
cd "$(dirname "$0")/.."
COMMIT=$(tr -d '[:space:]' < MAME_COMMIT)
if [ ! -d mame/.git ]; then
  git init -q mame
  git -C mame remote add origin https://github.com/mamedev/mame.git
fi
git -C mame fetch -q --depth 1 origin "$COMMIT"
git -C mame checkout -q -f FETCH_HEAD
cp -r overlay/. mame/
echo "MAME $COMMIT preparado con los arreglos de overlay/"
git -C mame status --short
