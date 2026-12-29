#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# Makes small ext2 (and one ext4) images in /tmp/origtest for test_ext2, on a
# Linux machine with mke2fs and debugfs (the build VM), and prints for each
# image and path the sha256 of the file as debugfs reads it ("IMAGE DIGEST
# PATH"): run.sh compares test_ext2 with these. Run as
#   ssh.sh "bash -s" < mkimages.sh > DIR/expected.txt
# then copy /tmp/origtest/img* into DIR.
set -e
mkdir -p /tmp/origtest && cd /tmp/origtest
rm -rf src img*; mkdir -p src/a/b/c src/many
head -c 5000 /dev/urandom > src/a/b/c/small
head -c 300000 /dev/urandom > src/single_1k     # direct + single indirect (1 KB blocks)
head -c 9000000 /dev/urandom > src/a/double     # double indirect at 1 KB
: > src/empty
printf 'hello' > src/a/hello
ln -s a/hello src/link
for i in $(seq 1 400); do printf "$i" > "src/many/file_with_a_long_name_number_$i"; done
# sparse: data at the start, in the middle and beyond the triple indirect start for 1K and 2K
python3 - <<'PY'
import os
with open('src/sparse_triple','wb') as f:
    for off in (0, 5*1024*1024, 70*1024*1024, 600*1024*1024 + 123):
        f.seek(off); f.write(os.urandom(3000))
with open('src/sparse_hole_end','wb') as f:
    f.write(b'x'*10); f.truncate(100000)
PY
mk() { /sbin/mke2fs -q -F "$@"; }
mk -t ext2 -b 1024 -d src img1k_r1 64M
mk -t ext2 -E revision=0 -b 1024 -d src img1k_r0 64M
mk -t ext2 -b 2048 -d src img2k 64M
mk -t ext2 -b 4096 -d src img4k 64M
mk -t ext4 -b 4096 -d src img4k_ext4 64M
P="/a/b/c/small /single_1k /a/double /empty /a/hello /link /many/file_with_a_long_name_number_1 /many/file_with_a_long_name_number_400 /sparse_triple /sparse_hole_end //a//b/c/small /a/b /nonexistent /a/hello/x"
for i in img1k_r1 img1k_r0 img2k img4k img4k_ext4; do
  for p in $P; do
    echo "$i $(/sbin/debugfs -R "cat $p" $i 2>/dev/null | sha256sum | cut -c1-64) $p"
  done
done
