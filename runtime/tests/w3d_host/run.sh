#!/bin/sh
# Builds and runs the Warp3D chain on this machine (tests/w3d_host/w3d_host.c):
# the native client and the renderer, with Mesa's surfaceless EGL.
set -eu
cd "$(dirname "$0")"
OUT=${1:-../../build/w3d_host}
mkdir -p "$OUT"
${CC:-cc} -DW3D_HOST -O1 -g -Wall -Wextra -Werror -Wno-unused-parameter -Wno-strict-prototypes \
    -o "$OUT/w3d_host" w3d_host.c ../../amiga/warp3d/warp3d_native.c ../../userspace/gl/render3d.c \
    ../../userspace/gl/glstream.c ../../userspace/gl/gl_decode.auto.c \
    -lEGL -lGLESv2 -lm
exec env LIBGL_ALWAYS_SOFTWARE=${LIBGL_ALWAYS_SOFTWARE:-1} "$OUT/w3d_host"
