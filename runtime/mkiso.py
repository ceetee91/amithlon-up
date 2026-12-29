#!/usr/bin/env python3
"""Make the install medium: one image for a CD or DVD and for a USB stick.

    python3 mkiso.py --iso "AmigaOS XL.iso"             # build/amithlon-install.iso
    python3 mkiso.py --iso "AmigaOS XL.iso" --no-setup

It is the AmigaOS XL CD, with all its files under their names, and beside
them

    PCBOOT/          what a PC starts: GRUB's menu, Linux, the firmware of
                     network cards and graphics chips, and what the
                     installer puts on a disk (mkusb.py, medium_files())
    AmithlonSetup/   the files of the setup CD (mksetupcd.py), for
                     "execute CD0:AmithlonSetup/install"

A PC with a BIOS or with UEFI starts it, from a disc or, written to a stick
as it is, from USB. The menu offers the installer (userspace/installer.c),
which needs nothing but this medium, and Amithlon without installing. Since
it is the AmigaOS CD it is also what the Amiga has as CD0:, from the disc,
from the stick, and later from the copy the installer makes on the disk.

The CD's own way to start (ISOLINUX, with the kernel of 2001) is not in the
new image's boot record; its files are still there.

The image has the files of your AmigaOS XL CD in it: it is for you alone.

Options that are not listed below are those of mkusb.py, for example
--timezone, --options, --amdgpu-firmware none. Needs xorriso, mtools and
dosfstools, and GRUB's modules (mkgrub.py). It writes an image file, and
opens no device.
"""
import argparse
import os
import secrets
import shutil
import subprocess
import sys

import mkgrub
import mkusb
import safety

HERE = os.path.dirname(os.path.abspath(__file__))
TOP = mkgrub.CD_TOP.strip('/')
SETUP = 'AmithlonSetup'
CD_BYTES = 737280000        # a disc of 80 minutes, "700 MB"


def xorriso(arguments, quiet=True):
    result = subprocess.run([os.environ.get('XORRISO', 'xorriso')] + arguments, capture_output=True,
                            encoding='latin-1')
    if result.returncode:
        sys.exit('xorriso failed:\n%s' % result.stderr[-3000:])
    return result.stdout


def efi_volume(programs, path):
    """The small FAT volume that UEFI finds on the medium, with GRUB."""
    program = os.path.join(programs, 'cdx64.efi')
    kib = (os.path.getsize(program) // 1024 + 400) // 32 * 32 + 32
    with open(path, 'wb') as f:
        f.truncate(kib * 1024)
    mkusb.run(['mkfs.vfat', '-n', 'AMITHLONEFI', path])
    for command in (['mmd', '-i', path, '::EFI', '::EFI/BOOT'],
                    ['mcopy', '-i', path, program, '::EFI/BOOT/BOOTX64.EFI']):
        mkusb.run(command)


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n\n')[0], add_help=False)
    p.add_argument('--no-setup', action='store_true', help='leave AmithlonSetup out')
    p.add_argument('--update', help='the Amithlon 1.31 update archive, for AmithlonSetup (mksetupcd.py --update)')
    p.add_argument('--ahi', help='as for mksetupcd.py --ahi')
    own, rest = p.parse_known_args()
    if '-h' in rest or '--help' in rest:
        print(__doc__)
        p.print_help()
        return 0
    a = mkusb.parser().parse_args(rest)
    if a.output == mkusb.parser().get_default('output'):
        a.output = os.path.join(HERE, 'build', 'amithlon-install.iso')
    if not a.iso:
        sys.exit('--iso: name the image of your AmigaOS XL CD')
    if a.boot_loader != 'grub' or a.image:
        sys.exit('--boot-loader systemd and --image are for a stick (mkusb.py)')
    for path in (a.output, a.output + '.tmp', a.iso, a.disk):
        if path:
            safety.image(path)
    if not os.path.isfile(a.iso):
        sys.exit('no such CD image: %s' % a.iso)
    if not a.kernel:
        with open(a.initrd + '.kernel') as f:
            a.kernel = os.path.join(os.path.dirname(os.path.abspath(a.initrd)), f.read().strip())
    if a.entry == 'amithlon' and '--entry' not in ' '.join(rest):
        a.entry = 'install'
        if '--timeout' not in ' '.join(rest):
            a.timeout = 10
    source, a.iso = a.iso, None
    a.exchange_size, a.work_size, a.install_medium = 0, 0, True
    ident = secrets.token_hex(6)
    scratch = a.output + '.parts'
    shutil.rmtree(scratch, ignore_errors=True)
    os.makedirs(scratch)

    files = mkusb.medium_files(a, scratch)
    tree = os.path.join(scratch, TOP)
    for path, name in files:
        # Links where the file system can: some of these are large.
        target = os.path.join(tree, name)
        os.makedirs(os.path.dirname(target), exist_ok=True)
        try:
            os.link(os.path.realpath(path), target)
        except OSError:
            shutil.copyfile(path, target)
    os.unlink(os.path.join(tree, 'EFI', 'BOOT', 'BOOTX64.EFI'))         # that is a disk's; it is in amithlon/install
    os.removedirs(os.path.join(tree, 'EFI', 'BOOT'))
    with open(os.path.join(tree, 'amithlon', 'media-' + ident), 'w') as f:
        f.write('The boot menu and Linux know this medium by the name of this file.\n')
    with open(os.path.join(tree, 'amithlon', 'grub', 'medium.cfg'), 'w') as f:
        f.write("set top='%s'\nset medium='iso:%s'\n" % (mkgrub.CD_TOP, ident))
    programs = mkgrub.build(os.path.join(scratch, 'cdgrub'), a.grub_dir, ident)
    shutil.copyfile(os.path.join(programs, 'cdboot.img'), os.path.join(tree, 'cdboot.img'))
    efi = os.path.join(scratch, 'efi.img')
    efi_volume(programs, efi)

    maps = ['-map', tree, '/' + TOP]
    if not own.no_setup:
        drawer = os.path.join(scratch, SETUP)
        command = [sys.executable, os.path.join(HERE, 'mksetupcd.py'), '--iso', source, '--drawer', drawer,
                   '--work', os.path.join(scratch, 'setupcd')]
        for name in ('update', 'ahi'):
            if getattr(own, name):
                command += ['--' + name, getattr(own, name)]
        if subprocess.run(command).returncode:
            sys.exit('the files of the setup CD could not be made (see above): name the update archive with '
                     '--update, or leave them out with --no-setup')
        maps += ['-map', drawer, '/' + SETUP]

    tmp = a.output + '.tmp'
    if os.path.exists(tmp):
        os.unlink(tmp)
    # The modes: the CD file system of AmigaOS 3.9 makes the Amiga's
    # protection bits of them (mksetupcd.py says what 0644 does).
    changes = ['-chown_r', '0', '/' + TOP, '--', '-chgrp_r', '0', '/' + TOP, '--',
               '-chmod_r', 'a+rX,a-w', '/' + TOP, '--']
    if not own.no_setup:
        changes += ['-chown_r', '0', '/' + SETUP, '--', '-chgrp_r', '0', '/' + SETUP, '--',
                    '-chmod_r', '0555', '/' + SETUP, '--']
    xorriso(['-abort_on', 'FAILURE', '-return_with', 'FAILURE', '32',
             '-indev', source, '-outdev', tmp, '-joliet', 'on', '-boot_image', 'any', 'discard'] + maps + changes +
            ['-boot_image', 'grub', 'bin_path=/%s/cdboot.img' % TOP,
             '-boot_image', 'any', 'cat_path=/%s/boot.cat' % TOP,
             '-boot_image', 'any', 'boot_info_table=on', '-boot_image', 'grub', 'grub2_boot_info=on',
             '-boot_image', 'any', 'platform_id=0x00', '-boot_image', 'any', 'emul_type=no_emulation',
             '-boot_image', 'any', 'load_size=2048',
             '-boot_image', 'grub', 'grub2_mbr=' + os.path.join(programs, 'cdhybrid.img'),
             '-append_partition', '2', '0xef', efi, '-boot_image', 'any', 'next',
             '-boot_image', 'any', 'efi_path=--interval:appended_partition_2:all::',
             '-boot_image', 'any', 'platform_id=0xef', '-boot_image', 'any', 'emul_type=no_emulation',
             '-commit', '-end'])
    os.replace(tmp, a.output)
    shutil.rmtree(scratch, ignore_errors=True)
    size = os.path.getsize(a.output)
    print('%s: %d MB; %s' % (a.output, size // 1000000, 'it fits a CD of 700 MB' if size <= CD_BYTES else
                             'too large for a CD, it needs a DVD or a USB stick (--amdgpu-firmware none and '
                             '--nvidia-firmware none make it smaller)'))
    print('It has the files of your AmigaOS XL CD in it: do not give it to anyone. Nothing was written to any '
          'device; docs/HARDDISK_INSTALL.md says how to put it on a disc or a stick.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
