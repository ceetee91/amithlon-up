#!/usr/bin/env python3
"""Build the image of an Amithlon USB stick from this kit and your own CD.

    python3 mkstick.py --cd "AmigaOS XL.iso"
    python3 mkstick.py --cd "AmigaOS XL.iso" -o amithlon.img --wifi-ssid Home --wifi-password secret

The kit has everything that may be given away: the Linux kernel, the
programs and drivers that run Amithlon's emulator on it, and the firmware
of network cards and graphics chips. It has nothing of Amithlon itself.
That comes from your Amithlon CD ("AmigaOS XL"), as an image file (.iso):
the emulator, its ROM and the small Workbench it starts are taken out of
it (extract_payload.py), checked against payload.sha256, and joined to
the rest on the stick. The CD image itself goes on the stick too, as the
Amiga's CD-ROM drive (--no-cd leaves it off). AmithlonSys.rar does as
well as the CD image (--archive).

The result is an image file; nothing is written to any device. README.txt
says how to put it on a stick. Every option of mkusb.py can be added
(python3 mkusb.py --help lists them).
"""
import argparse
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))

# program -> what provides it on most distributions
TOOLS = [('bsdtar', 'libarchive (bsdtar)'), ('debugfs', 'e2fsprogs'), ('sfdisk', 'util-linux'),
         ('mkfs.vfat', 'dosfstools'), ('mcopy', 'mtools'), ('mmd', 'mtools'),
         ('objcopy', 'binutils'), ('objdump', 'binutils')]


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n\n')[0],
                                epilog='Any other option is passed to mkusb.py.')
    p.add_argument('--cd', metavar='ISO', help='an image of your Amithlon CD ("AmigaOS XL.iso")')
    p.add_argument('--archive', metavar='RAR', help='AmithlonSys.rar, instead of the CD image')
    p.add_argument('--no-cd', action='store_true', help='leave the CD image off the stick')
    p.add_argument('-o', '--output', default=os.path.join(HERE, 'amithlon-usb.img'))
    a, rest = p.parse_known_args()
    if not a.cd and not a.archive:
        p.error('name your Amithlon CD image with --cd')

    missing = [(program, package) for program, package in TOOLS if not shutil.which(program)]
    if missing:
        sys.exit('missing programs: %s. Install them from your distribution\'s packages: %s'
                 % (', '.join(program for program, _ in missing),
                    ', '.join(sorted({package for _, package in missing}))))

    payload = os.path.join(HERE, 'payload')
    command = [sys.executable, os.path.join(HERE, 'extract_payload.py'), '--out', payload]
    command += ['--cd', a.cd] if a.cd else ['--archive', a.archive]
    if subprocess.call(command):
        return 1

    sys.path.insert(0, HERE)
    import mkusb
    build = os.path.join(HERE, 'build')
    sys.argv = ['mkusb.py', '-o', a.output, '--initrd', os.path.join(build, 'initramfs.cpio.gz'),
                '--payload', payload, '--firmware-dir', os.path.join(HERE, 'firmware'),
                '--loader', os.path.join(HERE, 'efi', 'systemd-bootx64.efi'),
                '--stub', os.path.join(HERE, 'efi', 'linuxx64.efi.stub')]
    if a.cd and not a.no_cd:
        sys.argv += ['--iso', a.cd]
    sys.argv += rest
    return mkusb.main()


if __name__ == '__main__':
    sys.exit(main())
