#!/bin/sh
# Builds Warp3D.library (68k, bebbo's m68k-amigaos-gcc), warp3d.elf (i386
# relocatable object for the emulator's open_elf) and the 68k test
# w3d_test. Output in $1 (default ../../build/warp3d).
set -eu
cd "$(dirname "$0")"
OUT=${1:-../../build/warp3d}
M68K=${M68K_CC:-m68k-amigaos-gcc}
X86=${X86_CC:-i686-linux-gnu-gcc}
X86LD=${X86_LD:-i686-linux-gnu-ld}
X86OBJCOPY=${X86_OBJCOPY:-i686-linux-gnu-objcopy}
mkdir -p "$OUT"

# The library: no startup code, functions in source order (start first).
# -fno-common, here and in amiga/gl and amiga/ppc: without it an uninitialised
# global is a common symbol, which the linker puts at the end of the DATA
# hunk, past its initialised bytes; LoadSeg clears a BSS hunk but not that
# part of a data hunk, so the global starts with whatever was in memory.
# AslBase did (2 or 0xffffffff): W3D_RequestMode then called asl.library
# through it and the emulator died (WarpTest, Engine, Wipeout 2097's setup).
$M68K -noixemul -nostartfiles -fno-common -O2 -m68020 -fno-toplevel-reorder -Wall -Wextra -Werror -Wno-unused-parameter \
      -o "$OUT/Warp3D.library" library.c -lgcc
# No PIC, no stack protector, no CET notes: the emulator's loader of 2001
# knows plain i386 relocations only.
X86FLAGS="-m32 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -fno-pic -fno-pie -fno-stack-protector \
     -fcf-protection=none -fno-asynchronous-unwind-tables -ffreestanding -fno-builtin -mregparm=3"
$X86 $X86FLAGS -c -o "$OUT/warp3d_native.o" warp3d_native.c
# the GL client (amiga/gl), which shares warp3d.elf's ring
GLOBJ=""
for f in gl_client gl_sizes gl_encode.auto agl_dispatch.auto es_dispatch.auto mgl_call.auto; do
    $X86 $X86FLAGS -c -o "$OUT/$f.o" ../gl/$f.c
    GLOBJ="$GLOBJ $OUT/$f.o"
done
$X86LD -m elf_i386 -d -r -T elf.ld -o "$OUT/warp3d.elf" "$OUT/warp3d_native.o" $GLOBJ
if nm -u "$OUT/warp3d.elf" | grep -v ' write_log$' | grep -q .; then
    echo "warp3d.elf needs what the emulator does not give:"; nm -u "$OUT/warp3d.elf"; exit 1
fi
$X86OBJCOPY --remove-section=.note.gnu.property --remove-section=.comment --remove-section=.note.GNU-stack \
     "$OUT/warp3d.elf"
$M68K -noixemul -O2 -m68020 -Wall -Werror -o "$OUT/w3d_test" ../../tests/warp3d/w3d_test.c -lm
$M68K -noixemul -O2 -m68020 -Wall -Werror -o "$OUT/reqmode_test" ../../tests/warp3d/reqmode_test.c
$M68K -noixemul -O2 -m68020 -Wall -Werror -o "$OUT/screen_test" ../../tests/warp3d/screen_test.c
$M68K -noixemul -O2 -m68020 -Wall -Werror -o "$OUT/screenwatch" ../../tests/warp3d/screenwatch.c
$M68K -noixemul -O2 -m68020 -Wall -Werror -o "$OUT/clut_test" ../../tests/warp3d/clut_test.c
$M68K -noixemul -O2 -m68020 -Wall -Werror -o "$OUT/presskey" ../../tests/warp3d/presskey.c
$M68K -noixemul -O2 -m68020 -Wall -Werror -o "$OUT/trapcatch" ../../tests/warp3d/trapcatch.c
$M68K -noixemul -O2 -m68020 -Wall -Werror -o "$OUT/carry_test" ../../tests/warp3d/carry_test.c
echo "built $OUT/Warp3D.library $OUT/warp3d.elf $OUT/w3d_test"
