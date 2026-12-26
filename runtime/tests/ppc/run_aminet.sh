#!/bin/sh
# SPDX-License-Identifier: MIT
# Runs PPC programs from Aminet (WarpOS and PowerUp) in the VM, after our
# own PPC tests, with the JIT on:
#
#     sh tests/ppc/run_aminet.sh wos|pup|pup2 OUT [SECONDS]
#
# wos: the WarpOS programs; pup and pup2: the PowerUp ones (the boot disk
# has 823 KiB free, not enough for all of them).
# build/aminet-test holds the programs (not in the repository: downloaded
# from Aminet) and their inputs: sample.wav, runs.txt, words.txt,
# small.lha, siod.scm (SIOD runs it at start). The order puts quick command-line tools first, benchmarks
# next and the demo last, as a program that hangs stops the ones after it.
set -e
cd "$(dirname "$0")/../.."
SET=${1:?usage: run_aminet.sh wos|pup OUT [SECONDS]}
OUT=${2:?usage: run_aminet.sh wos|pup OUT [SECONDS]}
SECONDS_=${3:-1200}
P=build/ppc
A=build/aminet-test
files=""
if [ "$SET" = wos ]; then
    names="AFinchWOS AFlopsWOS bzip2 crc2 PPCUnArj mpencode MKD_ProGearSpec.wosexe sample.wav words.txt"
    files="--file $A/dbplayer.library:LIBS/dbplayer.library --file $P/warpos_test"
    set -- --run "warpos_test 100000" \
        --run "crc2 words.txt" \
        --run "Copy words.txt RAM:" --run "bzip2 -k RAM:words.txt" --run "List RAM:words.txt.bz2" \
        --run "bzip2 -t RAM:words.txt.bz2" --run "bzip2 -c words.txt >RAM:c.bz2" --run "List RAM:c.bz2" \
        --run "PPCUnArj" \
        --run "mpencode sample.wav t:sample2.mp2" --run "List t:sample2.mp2" \
        --run "AFinchWOS" --run "AFlopsWOS" \
        --run "Run >NIL: MKD_ProGearSpec.wosexe" --run "Wait 120"
elif [ "$SET" = pup ]; then
    names="dhryPPC lha arc.elf runs.txt words.txt small.lha"
    files="--file $P/powerup_test --file $P/powerup_ppc.elf --file $P/runelf"
    set -- --run powerup_test \
        --run "runelf lha v small.lha" \
        --run "runelf arc.elf a t:w.arc words.txt" --run "runelf arc.elf l t:w.arc" \
        --run "runelf <runs.txt dhryPPC"
else
    names="siod.elf musicin.elf siod.scm sample.wav"
    files="--file $P/runelf"
    set -- --run "runelf siod.elf" \
        --run "runelf musicin.elf sample.wav t:sample.mp2" --run "List t:sample.mp2"
fi
for n in $names; do
    files="$files --file $A/$n"
done
# shellcheck disable=SC2086
python3 tests/amiga_run.py --out "$OUT" \
    --file $P/powerpc.library:LIBS/powerpc.library --file $P/powerpc.elf:LIBS/powerpc.elf \
    --file $P/ppc.library:LIBS/ppc.library --file $P/Warp3DPPC.library:LIBS/Warp3DPPC.library \
    --file build/warp3d/Warp3D.library:LIBS/Warp3D.library --file build/warp3d/warp3d.elf:LIBS/warp3d.elf \
    $files "$@" \
    --seconds "$SECONDS_" \
    -- --accel tcg --memory 1536 ${TRACE:+--append=amithlon.ppc_trace} --qemu=-vga --qemu=none --qemu=-device --qemu=virtio-vga \
    --shots "$((SECONDS_ - 100)),$((SECONDS_ - 50)),$((SECONDS_ - 5))"
