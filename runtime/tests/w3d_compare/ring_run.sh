#!/bin/sh
# What warp3d_native.c writes into the ring, for a long fixed sequence of calls
# (ring_test.c).
#
#   ring_run.sh               the return values and what is drawn with which
#                             state, against ring-expected.txt; needs no Mesa
#   ring_run.sh OTHER.c [WARP3D_NATIVE.c]
#                             the same of two versions of warp3d_native.c (the
#                             second: the tree's), and also the pictures, drawn by
#                             our renderer with Mesa; says how many commands and
#                             round trips each took and whether the ring is the
#                             same byte for byte. OTHER.c from git, for example:
#                                 git show main:runtime/amiga/warp3d/warp3d_native.c
#   ring_run.sh --record      writes ring-expected.txt, after changing the test
#
# With I386=1 the code is built as warp3d.elf's is (its own memcpy, the FPU) and
# runs under qemu-i386, without pictures: i686-linux-gnu-gcc and GNU sed.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${W3D_COMPARE_OUT:-$HERE/../../build/w3d_compare}/ring
CC=${CC:-cc}
OURS=$HERE/../../amiga/warp3d/warp3d_native.c
FLAGS="-std=gnu11 -O2 -g -Wall -Wextra -Werror -Wno-unused-parameter -Wno-strict-prototypes -Wno-cast-function-type
       -DW3D_HOST -I$HERE/../../amiga/warp3d"
GL=$HERE/../../userspace/gl
SEEDS="1 2 3 4"
STEPS=${STEPS:-20000}
mkdir -p "$OUT"

# $1 name, $2 warp3d_native.c, $3 "pictures" or nothing; each run into $OUT/$1-SEED-WHEN
build_and_run() {
    # a copy, so that another version finds the headers of this tree
    mkdir -p "$OUT/amiga/warp3d"
    cp "$2" "$OUT/amiga/warp3d/$1.c"
    sed -i.orig "s,\"../../include/,\"$HERE/../../include/," "$OUT/amiga/warp3d/$1.c"
    run=
    if [ -n "${I386:-}" ]; then
        run=qemu-i386
        # W3D_HOST for the doorbell and the addresses, but not for memcpy and memset
        sed -i '0,/^#ifndef W3D_HOST$/s//#if 1/' "$OUT/amiga/warp3d/$1.c"
        i686-linux-gnu-gcc -m32 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -fno-pic -fno-pie -fno-stack-protector \
            -ffreestanding -fno-builtin -DW3D_HOST -I"$HERE/../../amiga/warp3d" -c -o "$OUT/$1.o" "$OUT/amiga/warp3d/$1.c"
        i686-linux-gnu-objcopy --redefine-sym memcpy=our_memcpy --redefine-sym memset=our_memset "$OUT/$1.o"
        i686-linux-gnu-gcc $FLAGS -static -no-pie -o "$OUT/$1" "$HERE/ring_test.c" "$OUT/$1.o" -lm
    elif [ "${3:-}" = pictures ]; then
        $CC $FLAGS -DRENDER -o "$OUT/$1" "$HERE/ring_test.c" "$OUT/amiga/warp3d/$1.c" "$GL/render3d.c" "$GL/glstream.c" \
            "$GL/gl_decode.auto.c" -lEGL -lGLESv2 -lm
    else
        $CC $FLAGS -o "$OUT/$1" "$HERE/ring_test.c" "$OUT/amiga/warp3d/$1.c" -lm
    fi
    for seed in $SEEDS; do
        for when in "" late; do
            d=$OUT/$1-$seed-${when:-once}
            mkdir -p "$d"
            LIBGL_ALWAYS_SOFTWARE=${LIBGL_ALWAYS_SOFTWARE:-1} $run "$OUT/$1" "$d" "$seed" "$STEPS" $when > "$d/counts"
        done
    done
}

sums() {
    for seed in $SEEDS; do
        for when in once late; do
            echo "$seed $when $(cksum < "$OUT/$1-$seed-$when/results") $(cksum < "$OUT/$1-$seed-$when/effective")"
        done
    done
}

if [ $# = 0 ] || [ "$1" = --record ]; then
    build_and_run alone "$OURS"
    sums alone > "$OUT/sums"
    if [ $# != 0 ]; then
        cp "$OUT/sums" "$HERE/ring-expected.txt"
        echo "recorded"
        exit
    fi
    if cmp -s "$OUT/sums" "$HERE/ring-expected.txt"; then
        echo "ring_test: ok"
        exit
    fi
    diff "$HERE/ring-expected.txt" "$OUT/sums" || true
    echo "ring_test: FAIL: other results than ring-expected.txt; compare with the version before (see above)"
    exit 1
fi

how=pictures
[ -z "${I386:-}" ] || how=
build_and_run before "$1" $how
build_and_run after "${2:-$OURS}" $how
failed=0
for seed in $SEEDS; do
    for when in once late; do
        a=$OUT/before-$seed-$when b=$OUT/after-$seed-$when
        for f in results pictures effective; do
            cmp "$a/$f" "$b/$f" || failed=1
        done
        ring=same
        cmp -s "$a/ring.bin" "$b/ring.bin" || ring=differs
        echo "seed $seed, $when: ring $ring"
        echo "  before: $(cat "$a/counts")"
        echo "  after:  $(cat "$b/counts")"
    done
done
[ $failed = 0 ] && echo "ring_test: ok" || echo "ring_test: FAIL"
exit $failed
