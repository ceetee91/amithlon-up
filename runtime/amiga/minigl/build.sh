#!/bin/sh
# Builds libmgl.a (MiniGL for 68k programs, on Warp3D) and the test
# mgl_test with bebbo's m68k-amigaos-gcc. Output in $1 (default
# ../../build/minigl): libmgl.a, include/mgl/gl.h, mgl_test.
set -eu
cd "$(dirname "$0")"
OUT=${1:-../../build/minigl}
M68K=${M68K_CC:-m68k-amigaos-gcc}
AR=${M68K_AR:-m68k-amigaos-ar}
mkdir -p "$OUT/include/mgl"
FLAGS="-noixemul -O2 -m68020 -m68881 -fomit-frame-pointer -Wall -Wextra -Werror -Wno-unused-parameter"
$M68K $FLAGS -c -o "$OUT/minigl.o" minigl.c
rm -f "$OUT/libmgl.a"
$AR rcs "$OUT/libmgl.a" "$OUT/minigl.o"
cp include/mgl/gl.h "$OUT/include/mgl/"
$M68K $FLAGS -Iinclude -o "$OUT/mgl_test" ../../tests/minigl/mgl_test.c -L"$OUT" -lmgl -lm
echo "built $OUT/libmgl.a $OUT/mgl_test"
