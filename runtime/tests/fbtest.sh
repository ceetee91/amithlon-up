#!/bin/sh
# Runs tests/amithlon_fb_test.c as /init of a small initramfs with the guest
# kernel and build/amithlon_fb.ko, in QEMU (KVM if there is one). Prints the
# test's lines; exits 0 if every check passed.
#   CC32: a compiler for 32-bit x86 with a static C library (default: gcc -m32,
#         or i686-linux-gnu-gcc when that exists).
set -eu
cd "$(dirname "$0")/.."
KERNEL=$(cat build/kernel)
CC32=${CC32:-$(command -v i686-linux-gnu-gcc >/dev/null && echo i686-linux-gnu-gcc || echo "gcc -m32")}
WORK=build/fbtest
rm -rf $WORK && mkdir -p $WORK/root/proc $WORK/root/sys $WORK/root/dev
$CC32 -static -O2 -Wall -Wextra -Werror -Iinclude -o $WORK/root/init tests/amithlon_fb_test.c
cp build/amithlon_fb.ko $WORK/root/
(cd $WORK/root && find . | cpio -o -H newc --quiet) | gzip -1 > $WORK/initramfs.cpio.gz
ACCEL=tcg; [ -w /dev/kvm ] && ACCEL=kvm
timeout 600 qemu-system-x86_64 -accel $ACCEL -m 512 -nographic -no-reboot \
  -kernel "$KERNEL" -initrd $WORK/initramfs.cpio.gz \
  -append "console=ttyS0 panic=-1 quiet" > $WORK/console.log 2>&1 || true
grep -E "fbtest|amithlon_fb|BUG|Oops|WARNING" $WORK/console.log || tail -30 $WORK/console.log
grep -q "fbtest: 0 of" $WORK/console.log
