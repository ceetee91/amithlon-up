#!/usr/bin/env python3
"""Fill payload/ with the original Amithlon files from the AmigaOS XL media.

The files live in the "big" initial RAM disk, bigird.gz: a gzip-compressed
ext2 image, which is isolinux/bigird.gz on the Amithlon CD and
AMITHLON/bigird.gz in AmithlonSys.rar. Either will do (--cd, --archive);
with neither named, the archive and then the CD image are looked for in
../AmigaOS XL/. Nothing is mounted and no root access is needed: bsdtar
reads the CD image or the archive and debugfs reads the RAM disk.

Every file is checked against payload.sha256, so what comes out is the
same, byte for byte, whichever copy it came from.

Some images of the CD are damaged: one bit of the compressed bigird.gz
is wrong, so the gzip file fails its own checksum, and unpacked it
clears one bit in each of 52 bytes of the Amiga boot disk
(diskfile_haage). What the bits were is known from that checksum and
from AmithlonSys.rar, and they are set again here (DAMAGE); the result
must then match payload.sha256 like any other copy.
"""
import argparse
import hashlib
import os
import subprocess
import sys
import tempfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
MEDIA = os.path.join(ROOT, 'AmigaOS XL')

# payload name -> path inside the RAM disk
FILES = {
    'linuxrc': '/linuxrc',
    'linuxrc.symbols': '/linuxrc.symbols',
    'direct_access': '/tmp/direct_access',
    'cmdline': '/tmp/cmdline',
}
for _name in ['shape.rom', '0xf00000.bin', '0xf10000.bin', '0xf11000.bin',
              '0xf12000.bin', '0xf13000.bin', 'uaehard.img', 'uaesana.img',
              'diskfile_haage', 'fat95', 'links']:
    FILES['uaefiles/' + _name] = '/newdisk/uaefiles/' + _name

# The damaged copy of the CD: payload file -> (offsets of the bytes whose
# bit 1 was lost, that bit). Nothing of the file but where it is damaged.
DAMAGE = {
    'uaefiles/diskfile_haage': ([
        8158280, 8158284, 8158288, 8158292, 8158296, 8158300, 8158616, 8158620, 8158624,
        8158628, 8158632, 8159196, 8159468, 8159472, 8159592, 8159704, 8159808, 8159812,
        8159816, 8159912, 8159916, 8160192, 8160280, 8160360, 8160444, 8160520, 8160600,
        8160672, 8160884, 8160952, 8161212, 8161396, 8161452, 8161568, 8161680, 8161788,
        8161792, 8161844, 8162000, 8162048, 8162100, 8162200, 8162344, 8162532, 8162928,
        8163012, 8163016, 8163136, 8163176, 8163216, 8163376, 8163532], 0x02),
}


def gunzip(data, what):
    """The RAM disk out of bigird.gz, and whether the gzip file's own
    checksum held. A copy whose checksum fails is returned all the same:
    the files in it are checked one by one afterwards."""
    if data[:3] != b'\x1f\x8b\x08':
        sys.exit('%s is not a gzip file' % what)
    flags, start = data[3], 10
    if flags & 4:
        start += 2 + int.from_bytes(data[start:start + 2], 'little')
    for bit in (8, 16):
        if flags & bit:
            start = data.index(b'\0', start) + 1
    if flags & 2:
        start += 2
    inflate = zlib.decompressobj(-15)
    image = inflate.decompress(data[start:])
    if not inflate.eof or len(inflate.unused_data) < 8:
        sys.exit('%s ends early: the CD image or the archive is incomplete' % what)
    stored = int.from_bytes(inflate.unused_data[:4], 'little')
    return image, zlib.crc32(image) == stored


def ram_disk(a):
    """The compressed RAM disk, from the archive or the CD image, and what
    it was taken from."""
    sources = []
    if a.cd:
        sources.append(('cd', a.cd))
    if a.archive:
        sources.append(('archive', a.archive))
    if not sources:
        for kind, path in (('archive', os.path.join(MEDIA, 'AmithlonSys.rar')),
                           ('cd', os.path.join(MEDIA, 'AmigaOS XL.iso'))):
            if os.path.exists(path):
                sources.append((kind, path))
                break
    if not sources:
        sys.exit('name the Amithlon CD image with --cd (or AmithlonSys.rar with --archive)')
    kind, path = sources[0]
    if not os.path.isfile(path):
        sys.exit('no such file: %s' % path)
    member = 'isolinux/bigird.gz' if kind == 'cd' else a.member
    found = subprocess.run(['bsdtar', '-xOf', path, member], capture_output=True)
    if found.returncode or not found.stdout:
        sys.exit('%s has no %s: is it the Amithlon CD (AmigaOS XL)?' % (path, member))
    return found.stdout, '%s in %s' % (member, path)


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    p.add_argument('--cd', metavar='ISO', help='an image of the Amithlon CD ("AmigaOS XL.iso")')
    p.add_argument('--archive', metavar='RAR', help='AmithlonSys.rar')
    p.add_argument('--member', default='AMITHLON/bigird.gz', help=argparse.SUPPRESS)
    p.add_argument('--out', default=os.path.join(HERE, 'payload'))
    a = p.parse_args()

    expected = {}
    with open(os.path.join(HERE, 'payload.sha256')) as f:
        for line in f:
            digest, name = line.split()
            expected[name] = digest
    if set(expected) != set(FILES):
        sys.exit('payload.sha256 and the file list in this script disagree')

    compressed, what = ram_disk(a)
    image, intact = gunzip(compressed, what)
    if not intact:
        print('%s fails its own checksum; trying the known repair' % what)

    found = {}
    with tempfile.TemporaryDirectory() as work:
        image_path = os.path.join(work, 'bigird')
        with open(image_path, 'wb') as f:
            f.write(image)
        for name, inside in sorted(FILES.items()):
            data = subprocess.run(['debugfs', '-R', 'cat ' + inside, image_path],
                                  capture_output=True, check=True).stdout
            if hashlib.sha256(data).hexdigest() != expected[name] and name in DAMAGE:
                offsets, bit = DAMAGE[name]
                repaired = bytearray(data)
                for offset in offsets:
                    if offset < len(repaired):
                        repaired[offset] |= bit
                if hashlib.sha256(repaired).hexdigest() == expected[name]:
                    print('%s: %d damaged bytes set right' % (name, len(offsets)))
                    data = bytes(repaired)
            if hashlib.sha256(data).hexdigest() != expected[name]:
                sys.exit('%s in %s is not the file this port was made for (payload.sha256): another '
                         'release of Amithlon, or a damaged copy' % (inside, what))
            found[name] = data
    for name, data in sorted(found.items()):
        target = os.path.join(a.out, name)
        os.makedirs(os.path.dirname(target), exist_ok=True)
        with open(target + '.tmp', 'wb') as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        os.replace(target + '.tmp', target)
    print('%d files from %s, all as payload.sha256 has them, written to %s' % (len(FILES), what, a.out))


if __name__ == '__main__':
    main()
