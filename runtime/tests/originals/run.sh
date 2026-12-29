#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# Tests userspace/originals/{sha256,inflate,ext2}.h on the host.
#
#   run.sh SCRATCH [ISO [IMAGES]]
#
# SCRATCH: an empty directory for the programs and generated files.
# ISO: the Amithlon CD ("AmigaOS XL.iso"); its isolinux/bigird.gz is unpacked
#      and the files of the original read from it and checked against
#      payload.sha256. Nothing taken from it is kept outside SCRATCH.
# IMAGES: a directory with the images made by mkimages.sh and its output
#      as expected.txt.
#
# Needs clang (or CC), python3, shasum, bsdtar.
set -u
here=$(cd "$(dirname "$0")" && pwd)
runtime=$(cd "$here/../.." && pwd)
scratch=${1:?usage: run.sh SCRATCH [ISO [IMAGES]]}
iso=${2:-}
images=${3:-}
cc=${CC:-clang}
failures=0
mkdir -p "$scratch"
fail() { echo "FAIL: $*"; failures=$((failures + 1)); }

echo "== each header on its own, freestanding"
for h in sha256 inflate ext2; do
    echo "#include \"$runtime/userspace/originals/$h.h\"" > "$scratch/only_$h.c"
    $cc -std=gnu11 -ffreestanding -fno-builtin -O2 -Wall -Wextra -Wconversion -Wshadow \
        -Wstrict-prototypes -Werror -fsyntax-only "$scratch/only_$h.c" || fail "$h.h does not compile alone"
done

echo "== build"
for t in sha256 inflate ext2; do
    $cc -std=gnu11 -O2 -Wall -Wextra -Wconversion -Wshadow -Werror -o "$scratch/test_$t" "$here/test_$t.c" ||
        fail "build test_$t"
    $cc -std=gnu11 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$scratch/test_${t}_asan" "$here/test_$t.c" || fail "build test_${t}_asan"
done

echo "== sha256"
gen="$scratch/gen"
mkdir -p "$gen"
python3 -I - "$gen" <<'PY'
import os, sys, random, gzip, zlib
out = sys.argv[1]
r = random.Random(1)
for n in (0, 1, 3, 55, 56, 57, 63, 64, 65, 119, 120, 127, 128, 129, 1000, 1 << 20):
    open(os.path.join(out, 'len%d' % n), 'wb').write(bytes(r.getrandbits(8) for _ in range(n)))
open(os.path.join(out, 'random'), 'wb').write(os.urandom(3 << 20))
open(os.path.join(out, 'repeat'), 'wb').write(b'a' * (5 << 20) + b'abcdefgh' * 100000)
text = b''.join(b'line %d of some text that repeats with %x\n' % (i, i * 7919 % 1000) for i in range(300000))
open(os.path.join(out, 'text'), 'wb').write(text)
mixed = bytearray()
for i in range(200):
    mixed += os.urandom(r.randrange(1, 5000)) if i % 2 else bytes([r.randrange(4)]) * r.randrange(1, 70000)
open(os.path.join(out, 'mixed'), 'wb').write(mixed)
# 1-byte and 2-symbol inputs give the smallest, one-code Huffman tables
open(os.path.join(out, 'one'), 'wb').write(b'z')
open(os.path.join(out, 'two'), 'wb').write(b'ab' * 40000)
PY
"$scratch/test_sha256" "$gen"/* > "$scratch/sha.mine" || fail "test_sha256"
(cd / && shasum -a 256 "$gen"/*) > "$scratch/sha.shasum"
cmp -s "$scratch/sha.mine" "$scratch/sha.shasum" && echo "ok: $(wc -l < "$scratch/sha.mine") files agree with shasum" ||
    fail "sha256 differs from shasum"
[ "$("$scratch/test_sha256" -s abc)" = ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad ] ||
    fail "sha256 of abc"

echo "== inflate on generated files"
gz="$scratch/gz"
mkdir -p "$gz"
for f in "$gen"/*; do
    b=$(basename "$f")
    gzip -1 -c "$f" > "$gz/$b.gzip1.gz"
    gzip -9 -n -c "$f" > "$gz/$b.gzip9.gz"
done
python3 -I - "$gen" "$gz" <<'PY'
import os, sys, gzip, zlib
gen, gz = sys.argv[1], sys.argv[2]
for name in os.listdir(gen):
    data = open(os.path.join(gen, name), 'rb').read()
    for level in (0, 1, 6, 9):
        # python's gzip writes FNAME when given a file name; mtime fixed
        with open(os.path.join(gz, '%s.py%d.gz' % (name, level)), 'wb') as f:
            with gzip.GzipFile(filename=name, mode='wb', fileobj=f, compresslevel=level, mtime=1) as g:
                g.write(data)
    for strategy in (zlib.Z_FIXED, zlib.Z_HUFFMAN_ONLY, zlib.Z_RLE):
        c = zlib.compressobj(9, zlib.DEFLATED, 31, 9, strategy)
        open(os.path.join(gz, '%s.s%d.gz' % (name, strategy)), 'wb').write(c.compress(data) + c.flush())
# every optional header field: FEXTRA, FNAME, FCOMMENT, FHCRC
data = open(os.path.join(gen, 'text'), 'rb').read()
body = zlib.compressobj(6, zlib.DEFLATED, -15)
body = body.compress(data) + body.flush()
header = b'\x1f\x8b\x08' + bytes([2 | 4 | 8 | 16]) + b'\x01\0\0\0\0\x03' + b'\x05\0EXTRA' + b'name\0' + b'comment\0'
header += (zlib.crc32(header) & 0xffff).to_bytes(2, 'little')
trailer = zlib.crc32(data).to_bytes(4, 'little') + len(data).to_bytes(4, 'little')
open(os.path.join(gz, 'text.allflags.gz'), 'wb').write(header + body + trailer)
# the same with a wrong CRC, which must still unpack
open(os.path.join(gz, 'text.badcrc.gz'), 'wb').write(header + body + bytes([trailer[0] ^ 1]) + trailer[1:])
# the reference unpacking of each, by zlib (crc checked except for badcrc)
for name in os.listdir(gz):
    if name.endswith('.gz'):
        raw = open(os.path.join(gz, name), 'rb').read()
        if 'badcrc' in name:
            d = zlib.decompressobj(-15)
            out = d.decompress(body)
        else:
            out = gzip.decompress(raw)
        open(os.path.join(gz, name[:-3] + '.ref'), 'wb').write(out)
PY
count=0
for f in "$gz"/*.gz; do
    line=$("$scratch/test_inflate" "$f" "${f%.gz}.ref") || { fail "$line"; continue; }
    count=$((count + 1))
    case "$f" in
        *badcrc*) [[ $line == *"DOES NOT MATCH"* ]] || fail "bad crc not seen: $line" ;;
        *) [[ $line == *"crc matches"* ]] || fail "crc: $line" ;;
    esac
done
echo "ok: $count gzip files unpack as zlib does"
[ "$("$scratch/test_inflate" -crc "$gen/text")" = "$(python3 -I -c 'import sys,zlib; print("%08x" % zlib.crc32(open(sys.argv[1],"rb").read()))' "$gen/text")" ] ||
    fail "crc32 differs from zlib"
for f in "$gen/text" "$gen/random" "$gen/repeat"; do
    cat "$f" "$f" "$f" "$f" "$f" "$f" "$f" "$f" > "$scratch/big"
    gzip -6 -c "$scratch/big" > "$scratch/big.gz"
    "$scratch/test_inflate" "$scratch/big.gz" "$scratch/big" | sed "s|$scratch/big.gz|8x $(basename "$f")|"
done

echo "== inflate, damaged input (sanitizers)"
"$scratch/test_inflate_asan" -fuzz "$gz/mixed.py6.gz" 3000 || fail "fuzz mixed"
"$scratch/test_inflate_asan" -fuzz "$gz/text.gzip9.gz" 300 || fail "fuzz text"
"$scratch/test_inflate_asan" -fuzz "$gz/two.s2.gz" 2000 || fail "fuzz two"
echo "== inflate against zlib on damaged and random input"
python3 -I "$here/differential.py" "$scratch/test_inflate" "$gz/mixed.gzip9.gz" 3000 "$scratch" || fail "differential mixed"
python3 -I "$here/differential.py" "$scratch/test_inflate" "$gz/two.s2.gz" 1000 "$scratch" || fail "differential two"
python3 -I "$here/differential.py" "$scratch/test_inflate" "$gz/text.s4.gz" 1000 "$scratch" || fail "differential text"

if [ -n "$iso" ]; then
    echo "== bigird.gz from the CD"
    bsdtar -xOf "$iso" isolinux/bigird.gz > "$scratch/bigird.gz" || fail "bsdtar"
    python3 -I - "$scratch/bigird.gz" "$scratch/bigird" <<'PY'
import sys, zlib
raw = open(sys.argv[1], 'rb').read()
d = zlib.decompressobj(-15)
at = 10
if raw[3] & 4: at += 2 + raw[at] + 256 * raw[at + 1]
for flag in (8, 16):
    if raw[3] & flag: at = raw.index(b'\0', at) + 1
if raw[3] & 2: at += 2
out = d.decompress(raw[at:])
crc = int.from_bytes(d.unused_data[:4], 'little')
print('zlib: %d bytes, trailer crc %08x, crc of data %08x: %s' % (len(out), crc, zlib.crc32(out),
      'matches' if crc == zlib.crc32(out) else 'does not match'))
open(sys.argv[2], 'wb').write(out)
PY
    "$scratch/test_inflate" "$scratch/bigird.gz" "$scratch/bigird" || fail "bigird.gz"
    "$scratch/test_inflate_asan" -fuzz "$scratch/bigird.gz" 40 || fail "fuzz bigird.gz"

    echo "== the files of the original, from bigird"
    paths="/linuxrc /linuxrc.symbols /tmp/direct_access /tmp/cmdline"
    for f in shape.rom 0xf00000.bin 0xf10000.bin 0xf11000.bin 0xf12000.bin 0xf13000.bin uaehard.img \
             uaesana.img diskfile_haage fat95 links; do
        paths="$paths /newdisk/uaefiles/$f"
    done
    "$scratch/test_ext2" "$scratch/bigird" $paths | while read -r digest length path; do
        name=${path#/newdisk/}; name=${name#/tmp/}; name=${name#/}
        expected=$(awk -v n="$name" '$2 == n { print $1 }' "$runtime/payload.sha256")
        if [ "$digest" = "$expected" ]; then
            echo "ok: $name ($length bytes) matches payload.sha256"
        elif [ "$name" = uaefiles/diskfile_haage ]; then
            echo "note: $name ($length bytes) does not match payload.sha256 (the known damage of this copy)"
        else
            echo "FAIL: $name: $digest $length"
        fi
    done | tee "$scratch/payload.txt"
    grep -q FAIL "$scratch/payload.txt" && fail "payload files"
    "$scratch/test_ext2_asan" -fuzz "$scratch/bigird" 3000 $paths || fail "fuzz bigird"
fi

if [ -n "$images" ]; then
    echo "== ext2 images made by mke2fs, against debugfs"
    count=0
    while read -r image digest path; do
        line=$("$scratch/test_ext2" "$images/$image" "$path")
        case "$image:$path" in
            *_ext4:*) [[ $line == "error -4 "* ]] || fail "$image $path: ext4 not refused: $line" ;;
            *:/link | *:/a/b | *:/a/hello/x) [[ $line == "error -3 "* ]] || fail "$image $path: $line" ;;
            *:/nonexistent) [[ $line == "error -2 "* ]] || fail "$image $path: $line" ;;
            *://a//b/c/small) [[ $line == "$(grep "^$image [0-9a-f]* /a/b/c/small$" "$images/expected.txt" |
                                              cut -d' ' -f2) "* ]] || fail "$image $path: $line" ;;
            *) [[ $line == "$digest "* ]] || fail "$image $path: $line, debugfs $digest" ;;
        esac
        count=$((count + 1))
    done < "$images/expected.txt"
    echo "ok: $count lookups"
    "$scratch/test_ext2_asan" -fuzz "$images/img1k_r0" 1000 /a/b/c/small /a/double /many/file_with_a_long_name_number_400 /sparse_hole_end || fail "fuzz img1k_r0"
    "$scratch/test_ext2_asan" -fuzz "$images/img4k" 1000 /a/b/c/small /a/double /many/file_with_a_long_name_number_400 /sparse_hole_end || fail "fuzz img4k"
fi

echo
[ $failures = 0 ] && echo "all passed" || echo "$failures FAILED"
[ $failures = 0 ]
