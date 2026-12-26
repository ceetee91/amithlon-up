#!/bin/sh
# Builds and runs the GL chain on this machine (tests/gl_stream/gl_stream.c):
# the GL client of warp3d.elf, the ring, render3d.c and glstream.c, with
# Mesa's surfaceless EGL.
set -eu
cd "$(dirname "$0")"
OUT=${1:-../../build/gl_stream}
mkdir -p "$OUT"
GL=../../amiga/gl
${CC:-cc} -DW3D_HOST -O1 -g -Wall -Wextra -Werror -Wno-unused-parameter -Wno-strict-prototypes \
    -I../../include -o "$OUT/gl_stream" gl_stream.c ../../amiga/warp3d/warp3d_native.c \
    $GL/gl_client.c $GL/gl_sizes.c $GL/gl_encode.auto.c $GL/agl_dispatch.auto.c $GL/es_dispatch.auto.c $GL/mgl_call.auto.c \
    ../../userspace/gl/render3d.c ../../userspace/gl/glstream.c ../../userspace/gl/gl_decode.auto.c \
    -lEGL -lGLESv2 -lm
exec env LIBGL_ALWAYS_SOFTWARE=${LIBGL_ALWAYS_SOFTWARE:-1} "$OUT/gl_stream" $GL/agl.lvo
