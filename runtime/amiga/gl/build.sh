#!/bin/sh
# Builds agl.library, ogles2.library, ogles3.library and minigl.library (68k, bebbo's m68k-amigaos-gcc). Its GL entries reach
# warp3d.elf's GL client (built by ../warp3d/build.sh) through Amithlon's
# Warp3D.library. glgen.py made the *.auto.* files; run it again when
# agl.lvo or the list of functions changes. Output in $1 (default
# ../../build/agl).
set -eu
cd "$(dirname "$0")"
OUT=${1:-../../build/agl}
M68K=${M68K_CC:-m68k-amigaos-gcc}
mkdir -p "$OUT"
# no startup code; functions in source order (start first), the stubs after
$M68K -noixemul -nostartfiles -fno-common -O2 -m68020 -m68881 -fno-toplevel-reorder -Wall -Wextra -Werror \
      -Wno-unused-parameter -o "$OUT/agl.library" agl_library.c agl_stubs.auto.s -lgcc
echo "built $OUT/agl.library"
$M68K -noixemul -O2 -m68020 -m68881 -Wall -Werror -o "$OUT/agl_test" ../../tests/gl/agl_test.c -lm
echo "built $OUT/agl_test"
for v in 2 3; do
    $M68K -noixemul -nostartfiles -fno-common -O2 -m68020 -m68881 -fno-toplevel-reorder -Wall -Wextra -Werror \
          -Wno-unused-parameter -DES_VERSION=$v -o "$OUT/ogles$v.library" ogles_library.c es_stubs.auto.s -lgcc
    echo "built $OUT/ogles$v.library"
done
$M68K -noixemul -O2 -m68020 -m68881 -Wall -Werror -o "$OUT/es_test" ../../tests/gl/es_test.c -lm
echo "built $OUT/es_test"
$M68K -noixemul -nostartfiles -fno-common -O2 -m68020 -m68881 -fno-toplevel-reorder -Wall -Wextra -Werror \
      -Wno-unused-parameter -o "$OUT/minigl.library" minigl_library.c mgl_stubs.auto.s -lgcc
echo "built $OUT/minigl.library"
$M68K -noixemul -O2 -m68020 -Wall -Werror -o "$OUT/blit_test" ../../tests/gl/blit_test.c
echo "built $OUT/blit_test"
