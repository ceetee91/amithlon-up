#!/bin/bash
# Does a prebuilt stick (make prebuilt) hold anything of the originals?
#
#     tests/originals/prebuilt.sh IMAGE ISO UPDATE [SCRATCH]
#
# Unpacks the stick's two FAT partitions and its initramfs, makes the setup
# the old way (mksetupcd.py --drawer) for what would be taken from the CD and
# the update, and looks with leakscan for any run of 4 KB or more of the CD
# image, the update, the payload (payload/) or those setup files in any file
# of the stick, and in the image as a whole. Our own setup files (in the
# recipe's files/) are left out of the sources. Needs mtools, cpio and a C
# compiler; run it where the payload is (the build VM). Exit 0: nothing.
set -euo pipefail
IMAGE=$(realpath "$1"); ISO=$(realpath "$2"); UPDATE=$(realpath "$3")
HERE=$(cd "$(dirname "$0")/../.." && pwd)
S=${4:-$(mktemp -d)}
mkdir -p "$S/medium" "$S/exchange" "$S/initrd"
cc -O2 -o "$S/leakscan" "$HERE/tests/originals/leakscan.c"
offset() { python3 - "$IMAGE" "$1" <<'P'
import struct, sys
with open(sys.argv[1], 'rb') as f:
    f.seek(512); h = f.read(92)
    first, size = struct.unpack_from('<Q', h, 72)[0], struct.unpack_from('<I', h, 84)[0]
    f.seek(first * 512 + (int(sys.argv[2]) - 1) * size + 32)
    print(struct.unpack('<Q', f.read(8))[0] * 512)
P
}
mcopy -s -n -i "$IMAGE@@$(offset 1)" '::*' "$S/medium/"
mcopy -s -n -i "$IMAGE@@$(offset 2)" '::*' "$S/exchange/" 2>/dev/null || true
for initrd in "$S"/medium/amithlon/initramfs*.cpio.gz; do
    (cd "$S/initrd" && gzip -dc "$initrd" | cpio -id --quiet 2>/dev/null || true)
done
python3 "$HERE/mksetupcd.py" --ahi none --iso "$ISO" --update "$UPDATE" --work "$S/work" --drawer "$S/drawer" >/dev/null
(cd "$S/medium/amithlon/setup/files" && find . -type f) | while read -r f; do rm -f "$S/drawer/$f"; done
find "$S/drawer" "$HERE/payload" -type f -size +0 -print0 > "$S/sources"
printf '%s\0%s\0' "$ISO" "$UPDATE" >> "$S/sources"
find "$S/medium" "$S/exchange" "$S/initrd" -type f -size +0 -print0 > "$S/images"
printf '%s\0' "$IMAGE" >> "$S/images"
status=0
xargs -0 -a <(cat "$S/images"; printf -- '--\0'; cat "$S/sources") "$S/leakscan" --min 4096 --report 50 \
    | grep -v ': 0 runs from the sources$' || status=$?
# grep found lines (status 0) means runs were reported
if [ $status -eq 0 ]; then echo "prebuilt.sh: pieces of the originals found"; exit 1; fi
echo "prebuilt.sh: no run of 4 KB or more of the originals in $IMAGE"
