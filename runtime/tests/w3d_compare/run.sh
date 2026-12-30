#!/bin/sh
# Our Warp3D.library against the original 4.2 with its Permedia2 driver:
# the same calls into both, compared line by line (compare.c, machine.c).
# Needs no Amithlon, no AmigaOS and no graphics card, and takes seconds.
#
#   run.sh [Warp3D.library]     ours (default: ../../build/warp3d's) against
#                               original.txt, but for known-differences.txt
#   run.sh --record Warp3D.library W3D_Permedia2.library
#                               writes original.txt from the original files
#                               (Aminet: warp3d42a), after adding cases
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${W3D_COMPARE_OUT:-$HERE/../../build/w3d_compare}
CC=${CC:-cc}
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
M=$HERE/../ppc_host/musashi
[ -x "$OUT/m68kmake" ] || $CC -O2 -w -o "$OUT/m68kmake" "$M/m68kmake.c"
[ -f "$OUT/m68kops.c" ] || "$OUT/m68kmake" "$OUT" "$M/m68k_in.c" >/dev/null
MUSASHI="-DMUSASHI_CNF=\"my_conf.h\" -I$M -I$OUT"
for f in "$M/m68kcpu.c" "$M/m68kdasm.c" "$M/softfloat/softfloat.c" "$OUT/m68kops.c"; do
    o="$OUT/$(basename "$f" .c).o"
    [ "$o" -nt "$f" ] || $CC -O2 -w $MUSASHI -c "$f" -o "$o"
done
$CC -std=gnu11 -O1 -g -Wall -Wextra -Werror -Wno-strict-prototypes -DW3D_HOST $MUSASHI -o "$OUT/w3d_compare" \
    "$HERE/compare.c" "$HERE/machine.c" "$HERE/../../amiga/warp3d/warp3d_native.c" \
    "$OUT/m68kcpu.o" "$OUT/m68kdasm.o" "$OUT/m68kops.o" "$OUT/softfloat.o" -lm
if [ "${1:-}" = --record ]; then
    "$OUT/w3d_compare" original "$2" "$3" > "$OUT/original.txt"
    cp "$OUT/original.txt" "$HERE/original.txt"
    echo "recorded $(wc -l < "$HERE/original.txt") results"
    exit
fi
"$OUT/w3d_compare" ours "${1:-$HERE/../../build/warp3d/Warp3D.library}" > "$OUT/ours.txt"
exec python3 "$HERE/check.py" "$HERE/original.txt" "$HERE/known-differences.txt" "$OUT/ours.txt"
