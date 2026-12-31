#!/bin/sh
# Builds powerpc.library (68k, bebbo's m68k-amigaos-gcc), powerpc.elf (its
# native half: i386 relocatable object for the emulator's open_elf),
# amithlon-ppc (the daemon with the PPC CPU, x86-64, static) and the test
# warpos_test (68k, with its PPC half built by clang). Output in $1
# (default ../../build/ppc).
set -eu
cd "$(dirname "$0")"
OUT=${1:-../../build/ppc}
M68K=${M68K_CC:-m68k-amigaos-gcc}
X86=${X86_CC:-i686-linux-gnu-gcc}
X86LD=${X86_LD:-i686-linux-gnu-ld}
X86OBJCOPY=${X86_OBJCOPY:-i686-linux-gnu-objcopy}
HOST64=${PPC_CC:-x86_64-linux-gnu-gcc}
mkdir -p "$OUT"

$M68K -noixemul -nostartfiles -fno-common -O2 -m68020 -fno-toplevel-reorder -Wall -Wextra -Werror -Wno-unused-parameter \
      -o "$OUT/powerpc.library" powerpc_library.c -lgcc
$M68K -noixemul -nostartfiles -fno-common -O2 -m68020 -fno-toplevel-reorder -Wall -Wextra -Werror -Wno-unused-parameter \
      -o "$OUT/ppc.library" ppc_library.c -lgcc
$M68K -noixemul -O2 -m68020 -Wall -Werror -o "$OUT/runelf" runelf.c
python3 mkw3dppc.py --check
$M68K -noixemul -nostartfiles -fno-common -O2 -m68020 -fno-toplevel-reorder -Wall -Wextra -Werror -Wno-unused-parameter \
      -o "$OUT/Warp3DPPC.library" warp3dppc_library.c -lgcc
# Like warp3d.elf: plain i386 relocations only, for the loader of 2001.
$X86 -m32 -O2 -Wall -Wextra -Werror -fno-pic -fno-pie -fno-stack-protector -fcf-protection=none \
     -fno-asynchronous-unwind-tables -ffreestanding -fno-builtin -mregparm=3 \
     -c -o "$OUT/ppc_native.o" ppc_native.c
$X86LD -m elf_i386 -d -r -o "$OUT/powerpc.elf" "$OUT/ppc_native.o"
$X86OBJCOPY --remove-section=.note.gnu.property --remove-section=.comment --remove-section=.note.GNU-stack \
     "$OUT/powerpc.elf"
$HOST64 -static -std=gnu11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -o "$OUT/amithlon-ppc" \
     ../../userspace/ppc/ppc_daemon.c ../../userspace/ppc/ppc_warpos.c ../../userspace/ppc/ppc_powerup.c ../../userspace/ppc/ppc_w3dppc.c ../../userspace/ppc/ppc_cpu.c ../../userspace/ppc/ppc_jit.c -lpthread -lm
python3 ../../tests/ppc/make_code.py "$OUT"
$M68K -noixemul -O2 -m68020 -Wall -Werror -I"$OUT" -o "$OUT/warpos_test" ../../tests/ppc/warpos_test.c
# powerup_test's PPC half: a PowerUp ELF object, as ld -r makes them
${CLANG:-clang} --target=powerpc-unknown-linux-gnu -mcpu=604e -O2 -ffreestanding -fno-builtin -fno-pic \
     -fno-stack-protector -fcommon -Wall -Werror -c -o "$OUT/powerup_ppc.o" ../../tests/ppc/powerup_ppc.c
${LLD:-ld.lld} -r -o "$OUT/powerup_ppc.elf" "$OUT/powerup_ppc.o"
$M68K -noixemul -O2 -m68020 -m68881 -Wall -Werror -o "$OUT/powerup_test" ../../tests/ppc/powerup_test.c
$M68K -noixemul -O2 -m68020 -Wall -Werror -o "$OUT/w3dppc_open" ../../tests/ppc/w3dppc_open.c
$M68K -noixemul -O2 -m68020 -Wall -Werror -o "$OUT/wbrun" ../../tests/ppc/wbrun.c
$M68K -noixemul -O2 -m68020 -Wall -Werror -o "$OUT/rundone" ../../tests/ppc/rundone.c
$M68K -noixemul -O2 -m68020 -Wall -Werror -o "$OUT/openstar" ../../tests/ppc/openstar.c
$M68K -noixemul -O2 -m68020 -Wall -Werror -o "$OUT/bmtest" ../../tests/ppc/bmtest.c
$M68K -noixemul -O2 -m68020 -Wall -Werror -o "$OUT/open2" ../../tests/ppc/open2.c
echo "built $OUT/ppc.library $OUT/powerup_ppc.elf $OUT/powerup_test"
echo "built $OUT/powerpc.library $OUT/powerpc.elf $OUT/amithlon-ppc $OUT/warpos_test"
