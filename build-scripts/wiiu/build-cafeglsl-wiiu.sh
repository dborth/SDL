#!/usr/bin/env bash
# Copyright (c) 2026 n3kosempai
# SPDX-License-Identifier: Zlib
#
# Builds the 'wiiu' branch of CafeGLSL (lousyphreak/CafeGLSL), needed by `wiiu-shaderc --storage`: the official rc1 release
# does not accept storage buffers. The commit is pinned (the one tested on a console).
# Without flex/bison/meson>=1.4, it builds inside an Ubuntu 24.04 container with podman or docker (the system is not touched).
# The sources go to $CAFEGLSL_DIR (default: ./workspace/cafeglsl-wiiu); the result is
# $CAFEGLSL_DIR/repo/build-host/cafecompiler/glslcompiler
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
COMMIT="dcb241d15940a0a5019db89c26edde2cb71ac577"
DIR="${CAFEGLSL_DIR:-$PWD/workspace/cafeglsl-wiiu}"
mkdir -p "$DIR"
DIR="$(cd "$DIR" && pwd)"
# Only the pinned commit is downloaded: it is a Mesa fork, and its whole history is very large.
if ! git -C "$DIR/repo" cat-file -e "$COMMIT^{commit}" 2>/dev/null; then
  git init -q "$DIR/repo"
  git -C "$DIR/repo" fetch --progress --depth 1 https://github.com/lousyphreak/CafeGLSL.git "$COMMIT"
fi
git -C "$DIR/repo" checkout -q -f "$COMMIT"   # -f: drops a previously applied patch
# Our changes: the hidden uniform block out of binding 0, and more image formats for imageStore.
git -C "$DIR/repo" apply "$HERE/cafeglsl-wiiu.patch"

MESON_ARGS=(-Db_sanitize=none -Dtools=glsl -Dvulkan-drivers= -Dgallium-drivers=r600 -Db_lundef=false -Dglx=disabled -Degl=disabled -Dplatforms= -Dllvm=disabled --buildtype=release)
if command -v flex >/dev/null && command -v bison >/dev/null && command -v meson >/dev/null && command -v ninja >/dev/null; then
  cd "$DIR/repo"; rm -rf build-host
  meson setup build-host "${MESON_ARGS[@]}"
  ninja -C build-host cafecompiler/libcafeglsl.a cafecompiler/glslcompiler
else
  ENGINE="$(command -v podman || command -v docker || true)"
  [ -n "$ENGINE" ] || { echo "need flex, bison, meson>=1.4 and ninja, or podman/docker" >&2; exit 1; }
  "$ENGINE" run --rm -v "$DIR:/work" docker.io/library/ubuntu:24.04 bash -c '
    set -e; export DEBIAN_FRONTEND=noninteractive
    apt-get update -qq
    apt-get install -y -qq --no-install-recommends build-essential ca-certificates git pkg-config ninja-build python3-pip python3-setuptools python3-mako python3-yaml python3-packaging bison flex zlib1g-dev libexpat1-dev
    pip3 install -q --break-system-packages "meson>=1.4"
    cd /work/repo && rm -rf build-host
    meson setup build-host '"${MESON_ARGS[*]}"'
    ninja -j8 -C build-host cafecompiler/libcafeglsl.a cafecompiler/glslcompiler'
fi
echo
echo "OK. Use it like this:"
echo "  export GLSLCOMPILER=$DIR/repo/build-host/cafecompiler/glslcompiler"
echo "  $HERE/wiiu-shaderc --storage -vs <vert> -fs <frag> -o <out.gsh>"
