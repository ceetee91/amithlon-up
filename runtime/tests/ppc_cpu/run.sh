#!/bin/sh
# Tests the PPC CPU (userspace/ppc/ppc_cpu.c) against qemu-powerpc: the
# programs in programs/ and random instruction tests run on both, and the
# outputs must be the same. For the build VM (clang with the PowerPC target,
# ld.lld, qemu-user). Output in $1 (default ../../build/ppc_cpu).
#     SEEDS="1 2 3" COUNT=3000 run.sh
set -eu
cd "$(dirname "$0")"
OUT=${1:-../../build/ppc_cpu}
SEEDS=${SEEDS:-1 2 3 4}
COUNT=${COUNT:-3000}
mkdir -p "$OUT"
PPC_CC="clang --target=powerpc-unknown-linux-gnu -mcpu=604e -O2 -ffreestanding -fno-builtin -nostdlib -fno-pic \
        -fno-stack-protector -ffp-contract=fast -Wall -Werror -Wno-unused-function"
LINK="ld.lld -m elf32ppc -static -e _start -Ttext=0x01000000"
# JIT=1 runs ppc_run with its JIT (x86-64 only: with HOST=x86_64 here).
[ "${JIT:-}" = 1 ] && export PPC_JIT=1
# HOST=x86_64 builds ppc_run for x86-64 (as amithlon-ppc is) and runs it
# with qemu-x86_64; otherwise it is built for the machine running this.
if [ "${HOST:-}" = x86_64 ]; then
    x86_64-linux-gnu-gcc -static -O2 -Wall -Wextra -Werror -o "$OUT/ppc_run.bin" ppc_run.c ../../userspace/ppc/ppc_cpu.c ../../userspace/ppc/ppc_jit.c -lm
    printf '#!/bin/sh\nexec qemu-x86_64 "$(dirname "$0")/ppc_run.bin" "$@"\n' > "$OUT/ppc_run"
    chmod +x "$OUT/ppc_run"
else
    cc -O2 -Wall -Wextra -Werror -o "$OUT/ppc_run" ppc_run.c ../../userspace/ppc/ppc_cpu.c ../../userspace/ppc/ppc_jit.c -lm
fi
$PPC_CC -c -o "$OUT/start.o" programs/start.S
failed=0
for p in integers floats control selfmod; do
    $PPC_CC -c -o "$OUT/$p.o" programs/$p.c
    extra=
    if [ $p = selfmod ]; then
        # it writes code into a section that is writable and executable
        $PPC_CC -c -o "$OUT/selfmod_code.o" programs/selfmod_code.S
        extra="$OUT/selfmod_code.o"
    fi
    $LINK -o "$OUT/$p.elf" "$OUT/start.o" "$OUT/$p.o" $extra
    set +e
    qemu-powerpc -cpu 604e "$OUT/$p.elf" > "$OUT/$p.qemu"; q=$?
    "$OUT/ppc_run" "$OUT/$p.elf" --stats > "$OUT/$p.ours"; o=$?
    set -e
    if [ $q = $o ] && cmp -s "$OUT/$p.qemu" "$OUT/$p.ours"; then
        echo "ppc_cpu: $p: same ($(wc -c < "$OUT/$p.ours") bytes, exit $o)"
    else
        echo "ppc_cpu: $p: DIFFERENT (exit qemu $q, ours $o)"; diff "$OUT/$p.qemu" "$OUT/$p.ours" | head -10
        failed=1
    fi
done
for seed in $SEEDS; do
    python3 random_test.py generate "$seed" "$COUNT" "$OUT/random$seed.S" "$OUT/random$seed.list"
    $PPC_CC -c -o "$OUT/random$seed.o" "$OUT/random$seed.S"
    $LINK -o "$OUT/random$seed.elf" "$OUT/start.o" "$OUT/random$seed.o"
    qemu-powerpc -cpu 604e "$OUT/random$seed.elf" > "$OUT/random$seed.qemu"
    "$OUT/ppc_run" "$OUT/random$seed.elf" > "$OUT/random$seed.ours" || true
    echo "ppc_cpu: random seed $seed:"
    python3 random_test.py compare "$OUT/random$seed.list" "$OUT/random$seed.qemu" "$OUT/random$seed.ours" || failed=1
done
[ $failed = 0 ] && echo "ppc_cpu: PASS" || { echo "ppc_cpu: FAIL"; exit 1; }
