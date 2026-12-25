#!/bin/sh
# Builds the bridge test: bridge_test (68k, bebbo's m68k-amigaos-gcc) and
# bridge.elf (i386 relocatable object). Output in $1 (default ../../build/bridge).
set -eu
cd "$(dirname "$0")"
OUT=${1:-../../build/bridge}
M68K=${M68K_CC:-m68k-amigaos-gcc}
X86=${X86_CC:-i686-linux-gnu-gcc}
X86LD=${X86_LD:-i686-linux-gnu-ld}
mkdir -p "$OUT"
$M68K -noixemul -O2 -Wall -Werror -o "$OUT/bridge_test" bridge_test.c
# No PIC, no stack protector, no CET notes: the emulator's loader of 2001
# knows plain i386 relocations only (a GNU property note makes open_elf fail).
$X86 -m32 -O2 -Wall -Werror -fno-pic -fno-pie -fno-stack-protector -fcf-protection=none \
     -fno-asynchronous-unwind-tables -ffreestanding -c -o "$OUT/bridge.o" bridge.c
$X86LD -m elf_i386 -d -r -o "$OUT/bridge.elf" "$OUT/bridge.o"
${X86_OBJCOPY:-i686-linux-gnu-objcopy} --remove-section=.note.gnu.property --remove-section=.comment \
     --remove-section=.note.GNU-stack "$OUT/bridge.elf"
echo "built $OUT/bridge_test $OUT/bridge.elf"
