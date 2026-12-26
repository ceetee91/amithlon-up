#!/bin/sh
# Builds ppc_host (the PPC daemon's code with Musashi as the 68k) for this
# machine, in $1 (default ../../build/ppc_host). CC chooses the compiler.
set -eu
cd "$(dirname "$0")"
OUT=${1:-../../build/ppc_host}
CC=${CC:-cc}
mkdir -p "$OUT"
# Musashi: its opcode tables first
[ -x "$OUT/m68kmake" ] || $CC -O2 -o "$OUT/m68kmake" musashi/m68kmake.c
[ -f "$OUT/m68kops.c" ] || "$OUT/m68kmake" "$OUT" musashi/m68k_in.c >/dev/null
MUSASHI="-DMUSASHI_CNF=\"my_conf.h\" -Imusashi -I$OUT"
for f in musashi/m68kcpu.c musashi/m68kdasm.c musashi/softfloat/softfloat.c "$OUT/m68kops.c"; do
    o="$OUT/$(basename "$f" .c).o"
    [ "$o" -nt "$f" ] || $CC -O2 -w $MUSASHI -c "$f" -o "$o"
done
P=../../userspace/ppc
$CC -std=gnu11 -O2 -g -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Werror -DPPC_HOST $MUSASHI -pthread -o "$OUT/ppc_host" \
    host_cpu.c host_exec.c host_dos.c host_main.c fd_tables.c \
    $P/ppc_daemon.c $P/ppc_warpos.c $P/ppc_powerup.c $P/ppc_w3dppc.c $P/ppc_cpu.c $P/ppc_jit.c \
    "$OUT/m68kcpu.o" "$OUT/m68kdasm.o" "$OUT/softfloat.o" "$OUT/m68kops.o" -lm
echo "built $OUT/ppc_host"
