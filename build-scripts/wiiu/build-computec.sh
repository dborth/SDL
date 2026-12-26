#!/usr/bin/env bash
# Copyright (c) 2026 n3kosempai
# SPDX-License-Identifier: Zlib
#
# Builds computec, the compute shader compiler (GLSL 450 -> .gsh), against the libcafeglsl.a that build-cafeglsl-wiiu.sh makes.
# Needs g++ and zlib. Result: $CAFEGLSL_DIR/computec (default: ./workspace/cafeglsl-wiiu/computec).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
DIR="${CAFEGLSL_DIR:-$PWD/workspace/cafeglsl-wiiu}"
LIB="$DIR/repo/build-host/cafecompiler/libcafeglsl.a"
[ -f "$LIB" ] || { echo "missing $LIB: run build-cafeglsl-wiiu.sh first" >&2; exit 1; }
DIR="$(cd "$DIR" && pwd)"
g++ -std=c++17 -O2 -Wall -Wl,--gc-sections -I"$DIR/repo/cafecompiler" "$HERE/computec.cpp" "$LIB" \
    -lz -lpthread -lm -ldl -o "$DIR/computec"
echo "OK. Use it like this: $DIR/computec <in.comp> <out.gsh>"
