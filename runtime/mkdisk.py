#!/usr/bin/env python3
"""Create an empty Amiga hard disk image, or a FAT volume the Amiga mounts.

    python3 mkdisk.py work.hdf --size 1024 --name DH1
    python3 mkdisk.py big.hdf --size 16384 --parts DH2:2048,DH3:8192,DH4 --filesystem
    python3 mkdisk.py share.img --size 256 --exchange

The image carries an Amiga partition table (Rigid Disk Block) describing a
single partition that spans the disk, or the partitions of --parts. They
are not formatted: do that once from AmigaOS, for example in a Shell

    format drive DH1: name Work quick ffs intl

With --exchange the image is a FAT32 volume, formatted, which every other
system reads and writes, and which the emulator mounts by itself as PC0:
(fat_bridge() says how). mkusb.py puts one on the stick with it.

This script writes image files only. To put an image on a real disk or
partition is a "dd" by hand, with the care docs/REAL_HARDWARE.md asks for.

The two partition-table blocks are not built from scratch. They are taken
from the original Amithlon boot disk and only the geometry, the device name
and the checksums are changed, so every field this script does not
understand keeps a value that AmigaOS is known to accept.
"""
import argparse
import os
import struct
import subprocess
import sys

import safety

HERE = os.path.dirname(os.path.abspath(__file__))
BLOCK = 512
HEADS, SECTORS = 16, 63
NONE = 0xffffffff
MAX_MIB = 2 * 1024 * 1024   # 2 TiB: block numbers of 32 bits; see the note at the size check
FFS = 0x444f5303           # DOS\3: Fast File System, international
PFS3 = 0x50465303          # PFS\3, which pfs3aio answers to
PFS3_PROGRAM = os.path.join(HERE, 'extra', 'pfs3aio')      # getpfs3.py
PFS3_VERSION = 19 << 16 | 2
FAT95 = 0x46415401         # the file system type FAT95 answers to: "FAT", 1
# Where the Amiga's blocks lie in a FAT volume made by fat_volume(): the
# partition table must be among the first 16 blocks, and FAT32 keeps a copy
# of its first three blocks in blocks 6 to 8.
BRIDGE_RDSK, BRIDGE_PART, BRIDGE_FSHD = 3, 16, 17


def longs(block):
    return list(struct.unpack('>128I', block))


def sealed(values):
    """Returns the block with its checksum set: the first 64 longs sum to zero."""
    values[2] = 0
    values[2] = (-sum(values[:values[1]])) & 0xffffffff
    return struct.pack('>128I', *values)


def template_filesystem(path):
    """Returns the blocks that hold the template's stored filesystem, unchanged.

    They are a header (FSHD) at block 2 followed by the program itself in
    a chain of LSEG blocks. The blocks refer to each other by number, so
    they are only usable at the place they came from: block 2 onwards.
    """
    with open(path, 'rb') as f:
        rdsk = longs(f.read(BLOCK))
        last = rdsk[38]
        f.seek(2 * BLOCK)
        blocks = f.read((last - 1) * BLOCK)
    header = longs(blocks[:BLOCK])
    if rdsk[8] != 2 or header[0] != 0x46534844 or header[4] != NONE:
        sys.exit('template does not store exactly one filesystem at block 2')
    seen, block = 0, header[18]
    while block != NONE:
        if not 2 < block <= last:
            sys.exit('template filesystem is not stored in one piece after block 2')
        segment = longs(blocks[(block - 2) * BLOCK:(block - 1) * BLOCK])
        if segment[0] != 0x4c534547:
            sys.exit('template filesystem chain is damaged at block %d' % block)
        seen, block = seen + 1, segment[4]
    if seen != last - 2:
        sys.exit('template has other data between its filesystem blocks')
    return blocks


def stored_segments(code, first):
    """The blocks that store a program for the Amiga's boot code to load:
    a chain of LSEG blocks from block number `first` on."""
    code += b'\0' * (-len(code) % 4)
    pieces = [code[i:i + 492] for i in range(0, len(code), 492)]
    blocks = []
    for n, piece in enumerate(pieces):
        values = [0x4c534547, 5 + len(piece) // 4, 0, 7, NONE if n == len(pieces) - 1 else first + n + 1]
        values += struct.unpack('>%dI' % (len(piece) // 4), piece)
        blocks.append(sealed(values + [0] * (128 - len(values))))
    return blocks


def pfs3_filesystem(template, program):
    """The blocks that store pfs3aio in a partition table, from block 2 on,
    in the form of template_filesystem(): its header, then the program. The
    emulator loads it from there, as it does FFS and FAT95, and gives it
    every partition of its type."""
    if not os.path.exists(program):
        sys.exit('%s is missing: run getpfs3.py' % program)
    with open(template, 'rb') as f:
        f.seek(2 * BLOCK)
        header = longs(f.read(BLOCK))
    with open(program, 'rb') as f:
        code = f.read()
    if header[0] != 0x46534844:
        sys.exit('template does not store a filesystem at block 2')
    if code[:4] != bytes.fromhex('000003f3') or b'Professional-File-System-III 19.2 ' not in code:
        sys.exit('%s is not the pfs3aio that getpfs3.py fetches' % program)
    header[4] = NONE
    header[8], header[9] = PFS3, PFS3_VERSION
    header[10] = 0x190      # take from here: the stack size, the program, the global vector
    header[15] = 8192
    header[18], header[19] = 3, NONE
    text = b'pfs3aio'.ljust(84, b'\0')
    header[43:64] = struct.unpack('>21I', text)
    return b''.join([sealed(header)] + stored_segments(code, 3))


def fat_bridge(template, fat95, sectors, name='PC0'):
    """The blocks that make a FAT volume of `sectors` blocks a disk the
    emulator mounts by itself: {block number: block}, all of them inside
    the volume's reserved sectors, which fat_volume() makes large enough.

    To the emulator the volume is then an Amiga disk: an Amiga partition
    table (RDB) whose one partition is the whole volume, block 0 included,
    with the file system type of FAT95, and FAT95 itself stored in the
    table as that type's file system, the way AmigaOS 3.9's FastFileSystem
    is stored on the original's boot disk. The emulator loads it from there
    and mounts the partition under the name given. Nothing has to be
    installed on the Amiga, and for every other system the volume is the
    FAT volume it was: FAT keeps its reserved sectors, and nobody else
    looks into them.

    The partition's description is the one the emulator itself gives
    FAT95 for a DOS partition it mounts (check_mbr_part in the emulator),
    and so is the stack FAT95 is started with; with the 2400 bytes a
    handler gets by default FAT95 hangs the Workbench (ran).
    """
    with open(template, 'rb') as f:
        rdsk, part, header = longs(f.read(BLOCK)), longs(f.read(BLOCK)), longs(f.read(BLOCK))
    if rdsk[0] != 0x5244534b or part[0] != 0x50415254 or header[0] != 0x46534844:
        sys.exit('template is not an Amiga disk with a partition table and a stored filesystem')
    with open(fat95, 'rb') as f:
        code = f.read()
    if code[:4] != bytes.fromhex('000003f3') or b'fat95' not in code:
        sys.exit('%s is not the FAT95 file system' % fat95)
    segments = stored_segments(code, BRIDGE_FSHD + 1)
    last = BRIDGE_FSHD + len(segments)

    rdsk[7], rdsk[8] = BRIDGE_PART, BRIDGE_FSHD
    rdsk[16], rdsk[17], rdsk[18] = sectors, 1, 1    # one block a "cylinder"
    rdsk[20] = rdsk[24] = rdsk[25] = sectors
    rdsk[32], rdsk[33] = 0, last
    rdsk[34], rdsk[35] = 0, sectors - 1
    rdsk[36] = 1
    rdsk[38] = last

    part[4] = NONE
    part[5] = 0
    text = name.encode('ascii')
    part[9:17] = struct.unpack('>8I', (bytes([len(text)]) + text).ljust(32, b'\0'))
    # Table size, block size in longs, 0, surfaces, sectors a block, blocks
    # a track, reserved, 0, 0, first and last cylinder, buffers, 0, largest
    # transfer, address mask, boot priority, type, baud, control, 0. A
    # first cylinder of 0 has FAT95 look for the volume itself.
    part[32:52] = [19, 128, 0, 1, 1, 1, 2, 0, 0, 0, sectors - 1, 100, 0, 0x7fffffff, 0x7ffffffe,
                   0xffffff80, FAT95, 1200, 0, 0]

    header[4] = NONE
    header[8] = FAT95
    version = code.find(b'fat95 file system ')
    digits = code[version + 18:version + 26].split(b' ')[0].split(b'.') if version >= 0 else []
    header[9] = (int(digits[0]) << 16 | int(digits[1])) if len(digits) == 2 else 0
    header[10] = 0x190      # take from here: the stack size, the program, the global vector
    header[15] = 8192       # stack
    header[18] = BRIDGE_FSHD + 1
    header[19] = NONE       # global vector -1: not a BCPL program
    blocks = {BRIDGE_RDSK: sealed(rdsk), BRIDGE_PART: sealed(part), BRIDGE_FSHD: sealed(header)}
    blocks.update({BRIDGE_FSHD + 1 + n: block for n, block in enumerate(segments)})
    return blocks


def fat32_cluster(sectors):
    """Sectors a cluster for a FAT32 volume of this many sectors.

    FAT32 is only FAT32 with at least 65525 clusters, and firmware and
    Windows go by that count. mkfs.vfat picks the cluster size by the size
    of the file or device it is pointed at, not of the volume it is asked
    to make there: a 128 MiB volume inside an image of more than 260 MiB
    gets 4 kB clusters, too few of them, and UEFI firmware then does not
    start from it (ran: OVMF, "Not Found"). So the size is chosen here: the
    largest of 4 kB down to 512 bytes that leaves a margin.
    """
    cluster = 8
    while cluster > 1 and sectors // cluster < 70000:
        cluster //= 2
    return cluster


# The size of the FAT95 of the original CD (payload.sha256). A volume made
# without it (fat_volume, fat95=None) reserves the sectors this one takes,
# and /originals stores it there later, on the PC (userspace/originals.c).
FAT95_SIZE = 23400


def bridge_reserved(fat95_size):
    """The reserved sectors of a FAT volume with fat_bridge()'s blocks in them."""
    return (BRIDGE_FSHD + 1 + (fat95_size + 491) // 492 + 31) // 32 * 32


def bridge_digest(template, fat95, sectors):
    """The SHA-256 of fat_bridge()'s blocks, in the order of their numbers,
    as /originals computes it to check its own."""
    import hashlib
    blocks = fat_bridge(template, fat95, sectors)
    return hashlib.sha256(b''.join(blocks[n] for n in sorted(blocks))).hexdigest()


def fat_volume(image, offset, size, label, template, fat95):
    """Formats `size` bytes at `offset` of the image file as a FAT32 volume
    with the blocks of fat_bridge() in it. Needs mkfs.vfat (dosfstools).
    With fat95 None the volume reserves the room for them but has none:
    a prebuilt stick has nothing of the original, and /originals puts them
    in on the PC."""
    sectors = size // BLOCK
    if sectors < 66 * 1024 * 2:
        sys.exit('a FAT32 volume needs at least 66 MiB')
    safety.image(image)
    if fat95 is None:
        reserved = bridge_reserved(FAT95_SIZE)
    else:
        with open(fat95, 'rb') as f:
            reserved = bridge_reserved(len(f.read()))
    command = ['mkfs.vfat', '-F', '32', '-s', str(fat32_cluster(sectors - reserved)), '-R', str(reserved),
               '-n', label, '-S', '512']
    if offset:
        command += ['--offset', str(offset // BLOCK)]
    result = subprocess.run(command + [image, str(sectors // 2)], capture_output=True, text=True)
    if result.returncode:
        sys.exit('mkfs.vfat failed:\n%s%s' % (result.stdout, result.stderr))
    if fat95 is None:
        return
    blocks = fat_bridge(template, fat95, sectors)
    if max(blocks) >= reserved:
        sys.exit('the blocks for the Amiga do not fit in the reserved sectors')
    with open(image, 'r+b') as f:
        f.seek(offset + 14)
        if struct.unpack('<H', f.read(2))[0] != reserved:
            sys.exit('mkfs.vfat did not reserve the sectors asked for')
        for number, block in blocks.items():
            f.seek(offset + number * BLOCK)
            if f.read(BLOCK) != bytes(BLOCK):
                sys.exit('reserved sector %d of the FAT volume is in use' % number)
            f.seek(offset + number * BLOCK)
            f.write(block)


def set_boot_priority(path, priority):
    """Makes the first partition of an existing image bootable, or not (None).

    The image is not changed in place: a copy is made beside it (sparse, and
    without copying data at all where the host filesystem can share it), the
    one block is changed in the copy, and the copy replaces the original.
    """
    with open(path, 'rb') as f:
        rdsk = longs(f.read(BLOCK))
        if rdsk[0] != 0x5244534b or rdsk[7] == NONE:
            sys.exit('%s has no Amiga partition table' % path)
        f.seek(rdsk[7] * BLOCK)
        part = longs(f.read(BLOCK))
    if part[0] != 0x50415254:
        sys.exit('%s: partition block is damaged' % path)
    part[5] = part[5] & ~1 if priority is None else part[5] | 1
    part[32 + 15] = 0xffffff80 if priority is None else priority & 0xffffffff
    block = sealed(part)

    tmp = path + '.tmp'
    subprocess.check_call(['cp', '--reflink=auto', '--sparse=always', '--', path, tmp])
    with open(tmp, 'r+b') as f:
        f.seek(rdsk[7] * BLOCK)
        f.write(block)
        f.flush()
        os.fsync(f.fileno())
    if os.path.getsize(tmp) != os.path.getsize(path):
        sys.exit('%s: copy has the wrong size, original left alone' % tmp)
    os.replace(tmp, path)
    name = struct.pack('>8I', *part[9:17])
    print('%s: partition %s %s' % (path, name[1:1 + name[0]].decode('ascii'),
                                   'is not bootable' if priority is None
                                   else 'boots with priority %d' % priority))


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    p.add_argument('output')
    p.add_argument('--size', type=int, default=512, help='size in MiB (default 512)')
    p.add_argument('--name', default='DH1', help='AmigaDOS device name of the partition (default DH1)')
    p.add_argument('--parts', metavar='NAME:MIB,...',
                   help='several partitions in place of the one of --name: device name and size '
                        'in MiB of each, e.g. DH2:2048,DH3:8192,DH4; one without a size takes '
                        'what is left. --boot-priority applies to the first')
    p.add_argument('--exchange', action='store_true',
                   help='make a FAT32 volume for exchanging files instead: every system reads and '
                        'writes it, and the emulator mounts it by itself as PC0: (the file system '
                        'for that, FAT95 of the original CD, is stored in the volume\'s reserved '
                        'sectors). Needs mkfs.vfat')
    p.add_argument('--label', default='AMIGAXCHG', help='--exchange: the volume\'s name (default %(default)s)')
    p.add_argument('--fat95', default=os.path.join(HERE, 'payload', 'uaefiles', 'fat95'),
                   help='--exchange: the FAT95 file system to store (default: the one of the original CD)')
    p.add_argument('--template', default=os.path.join(HERE, 'payload', 'uaefiles', 'diskfile_haage'))
    p.add_argument('--boot-priority', type=int, metavar='N',
                   help='make the partition bootable with this priority (-127 to 127). The CD\'s '
                        'own Workbench has -2, so 0 wins over it. Default: not bootable')
    p.add_argument('--filesystem', action='store_true',
                   help='also copy the filesystem stored on the template disk (FastFileSystem 45.9 of '
                        'AmigaOS 3.9), so the partition does not depend on the older one in ROM')
    p.add_argument('--fs', choices=['ffs', 'pfs3'], default='ffs',
                   help='the file system of the partitions: ffs, Amiga\'s own (default), or pfs3, whose '
                        'program, pfs3aio, is then stored on the disk (getpfs3.py)')
    p.add_argument('--pfs3', default=PFS3_PROGRAM, metavar='FILE', help='pfs3aio (default %(default)s)')
    p.add_argument('--update', action='store_true',
                   help='change the boot priority of the first partition of an existing image, which '
                        'is what "Bootable" in HDToolBox does; nothing else is touched')
    a = p.parse_args()
    for path in (a.output, a.template, a.fat95):
        safety.image(path)

    if a.boot_priority is not None and not -127 <= a.boot_priority <= 127:
        sys.exit('boot priority must be between -127 and 127')
    if a.update:
        return set_boot_priority(a.output, a.boot_priority)
    if os.path.exists(a.output):
        sys.exit('%s exists; refusing to overwrite a disk image' % a.output)
    if a.exchange:
        tmp = a.output + '.tmp'
        with open(tmp, 'wb') as f:
            f.truncate(a.size * 1024 * 1024)
        fat_volume(tmp, 0, a.size * 1024 * 1024, a.label, a.template, a.fat95)
        os.replace(tmp, a.output)
        print('%s: %d MiB, a FAT32 volume named %s that the emulator mounts as PC0:' % (
            a.output, a.size, a.label))
        return
    if not 8 <= a.size <= MAX_MIB:
        sys.exit('size must be between 8 and %d MiB' % MAX_MIB)
    # Beyond 4 GiB a disk needs a file system that addresses it with 64
    # bits. The FastFileSystem 45.9 of AmigaOS 3.9 does (regress.py,
    # "bigdisk": 12 GiB). The one in the Kickstart ROM, 40.1, does not, and
    # does not notice: it formats and fills a partition beyond 4 GiB without
    # an error, and what it writes lands 4 GiB lower, in another partition
    # (ran). Which of the two a partition gets depends on the other disks:
    # the emulator uses the newest one it has loaded from any partition
    # table. So a disk this large carries 45.9 itself.
    if a.size > 4000 and not a.filesystem and a.fs == 'ffs':
        a.filesystem = True
        print('larger than 4000 MiB: the FastFileSystem 45.9 is stored on the disk (--filesystem), '
              'because the one in ROM overwrites data beyond 4 GiB')
    parts = []
    for item in (a.parts or a.name).split(','):
        name, _, mib = item.partition(':')
        if not 1 <= len(name) <= 30 or not name.isalnum():
            sys.exit('device name must be 1 to 30 letters and digits: %s' % name)
        if mib and not mib.isdigit():
            sys.exit('not a size in MiB: %s' % mib)
        parts.append([name, int(mib) if mib else None])
    if sum(1 for _, mib in parts if mib is None) > 1:
        sys.exit('only one partition can be given what is left')
    if len(set(name.upper() for name, _ in parts)) != len(parts):
        sys.exit('two partitions have the same name')

    with open(a.template, 'rb') as f:
        rdsk, part = longs(f.read(BLOCK)), longs(f.read(BLOCK))
    if rdsk[0] != 0x5244534b or part[0] != 0x50415254:
        sys.exit('template is not an Amiga disk with a partition table')
    filesystem = pfs3_filesystem(a.template, a.pfs3) if a.fs == 'pfs3' else \
        template_filesystem(a.template) if a.filesystem else b''

    cylinder_blocks = HEADS * SECTORS
    cylinders = a.size * 1024 * 1024 // BLOCK // cylinder_blocks
    first = 2  # cylinders 0 and 1 are reserved for the partition table

    rdsk[7] = 1            # partition list: block 1
    rdsk[8] = NONE         # no filesystem stored on this disk: use the one AmigaOS has
    rdsk[16], rdsk[17], rdsk[18] = cylinders, SECTORS, HEADS
    rdsk[20] = cylinders   # park cylinder
    rdsk[24] = rdsk[25] = cylinders
    rdsk[32], rdsk[33] = 0, first * cylinder_blocks - 1   # blocks for the table
    rdsk[34], rdsk[35] = first, cylinders - 1             # cylinders for partitions
    rdsk[36] = cylinder_blocks
    if filesystem:
        rdsk[8] = 2        # filesystem list: block 2, as on the template
    # The first partition block is block 1, as on the template; the others
    # follow the stored filesystem, which has to stay where it was.
    after = 2 + len(filesystem) // BLOCK
    places = [1] + [after + n for n in range(len(parts) - 1)]
    rdsk[38] = max(places[-1], after - 1)   # highest block the table uses
    if rdsk[38] > rdsk[33]:
        sys.exit('too many partitions for the blocks kept for the table')

    # Cylinders for each partition; the one without a size takes the rest.
    wanted = [None if mib is None else max(1, mib * 1024 * 1024 // BLOCK // cylinder_blocks)
              for _, mib in parts]
    rest = cylinders - first - sum(c for c in wanted if c is not None)
    if rest < (1 if None in wanted else 0):
        sys.exit('the partitions are larger than the disk')
    blocks, start, told = [], first, []
    for n, (name, _) in enumerate(parts):
        count = rest if wanted[n] is None else wanted[n]
        block = list(part)
        block[4] = places[n + 1] if n + 1 < len(parts) else NONE    # the next partition
        block[5] = 0           # flags: not bootable, mounted automatically
        text = name.encode('ascii')
        block[9:17] = struct.unpack('>8I', (bytes([len(text)]) + text).ljust(32, b'\0'))
        environment = 32       # long index where the filesystem's view of the partition starts
        block[environment + 3] = HEADS
        block[environment + 4] = 1             # one 512-byte sector per filesystem block
        block[environment + 5] = SECTORS
        block[environment + 9] = start
        block[environment + 10] = start + count - 1
        block[environment + 15] = 0xffffff80   # boot priority -128: never boot from it
        if a.boot_priority is not None and n == 0:
            block[5] = 1       # bootable
            block[environment + 15] = a.boot_priority & 0xffffffff
        block[environment + 16] = PFS3 if a.fs == 'pfs3' else FFS
        blocks.append((places[n], sealed(block)))
        told.append('%s cylinders %d-%d (%d MiB)' % (name, start, start + count - 1,
                                                     count * cylinder_blocks * BLOCK >> 20))
        start += count

    size = cylinders * cylinder_blocks * BLOCK
    tmp = a.output + '.tmp'
    with open(tmp, 'wb') as f:
        f.write(sealed(rdsk))
        f.seek(2 * BLOCK)
        f.write(filesystem)
        for place, block in blocks:
            f.seek(place * BLOCK)
            f.write(block)
        f.truncate(size)
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp, a.output)
    print('%s: %d MiB, partition %s%s%s' % (
        a.output, size >> 20, ', '.join(told),
        '' if a.boot_priority is None else ', boot priority %d' % a.boot_priority,
        ', with filesystem' if filesystem else ''))


if __name__ == '__main__':
    main()
