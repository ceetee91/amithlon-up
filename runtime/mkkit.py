#!/usr/bin/env python3
"""Build the stick kit: what may be given away, for others to make a stick.

    make kit                     # build/amithlon-kit-DATE.tar.gz
    python3 mkkit.py --check "../AmigaOS XL/AmigaOS XL.iso"

The kit holds this project's kernel, an initramfs without Amithlon's own
files (mkinitramfs.py --no-payload), the firmware files the drivers in it
may ask for, GRUB, systemd-boot and systemd-stub, the PFS3 file system, the
scripts that make a stick or an install CD (mkusb.py, mkiso.py, mkdisk.py, mkinitramfs.py, extract_payload.py and the kit's own
mkstick.py and README.txt, from kit/), the licences of all of that and
where its sources are. Whoever has the Amithlon CD runs mkstick.py with
its image; extract_payload.py takes the original files out of it, and
mkusb.py puts them behind the initramfs as a second archive.

Nothing of payload/ goes into the kit, and that is checked: every file of
the kit is compared with every file of payload/ before the archive is
written, and the initramfs must not contain the emulator's name.

With --check ISO the kit is unpacked into a new directory and a stick
image made from it with that CD image, as a tester would; the image's
initramfs, payload and all, is compared with build/initramfs.cpio.gz of
the same build (mkinitramfs.py, with the payload): same files, same
contents.
"""
import argparse
import datetime
import glob
import gzip
import hashlib
import os
import shutil
import subprocess
import sys
import tarfile

import getpfs3
import mkgrub
import mkusb

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SCRIPTS = ['mkusb.py', 'mkiso.py', 'mkgrub.py', 'safety.py', 'mkdisk.py', 'mkinitramfs.py', 'extract_payload.py', 'payload.sha256']
KIT_FILES = ['kit/mkstick.py', 'kit/README.txt']
LICENSES = '/usr/share/licenses'
GPL3 = ['/usr/share/licenses/spdx/GPL-3.0-or-later.txt', '/usr/share/licenses/common/GPL3/license.txt',
        '/usr/share/common-licenses/GPL-3']

SOURCES = '''Where the source of every part of this kit is
=============================================

This project: %(project)s
  The kernel modules (amithlon_*.ko), the programs in the initramfs (init,
  pciinit, soundinit, netinit, cdinit, coreinit, session, supervisor,
  cdbridge, hotkeys) and the scripts of this kit, all under runtime/, at
  revision %(revision)s. The kernel's and the modules' licence is the
  GNU GPL, version 2 (licenses/GPL-2.0).

Linux %(kernel)s, unchanged, built with runtime/kernel-build/amithlon.config
  of the project: https://cdn.kernel.org/pub/linux/kernel/v7.x/linux-%(kernel)s.tar.xz
  runtime/kernel-build/build.sh downloads, checks and builds it. The
  drivers in build/initramfs.cpio.gz are modules of that build. GPL-2.0.

wpa_supplicant and the libraries it is linked with, in the initramfs
  (wireless networks): the versions and download addresses are in
  runtime/wifi-build/build.sh, which builds it from them:
%(wifi)s
  wpa_supplicant: BSD-3-Clause. libnl: LGPL-2.1, linked statically; the
  build script and the sources above let you link it again with another
  libnl. musl: MIT. OpenSSL: Apache-2.0.

The wireless regulatory database (regulatory.db), in the initramfs:
  wireless-regdb, https://git.kernel.org/pub/scm/linux/kernel/git/wens/wireless-regdb.git
  (licenses/wireless-regdb).

firmware/: files of the linux-firmware collection,
  https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git
  Each file's licence is named in WHENCE (licenses/linux-firmware-whence)
  and given in licenses/linux-firmware-*. They are redistributed as they
  are, as those licences allow.

grub/: GNU GRUB %(grub)s, boot programs made by runtime/mkgrub.py of the
  project from its unchanged modules. GPL-3.0-or-later (licenses/GPL-3.0).
  Its source: https://ftp.gnu.org/gnu/grub/ , and the changes of the
  distribution it was taken from: %(grub_from)s

extra/pfs3aio: the PFS3 file system for the Amiga, version 3.1, unchanged,
  with source, from https://aminet.net/package/disk/misc/pfs3aio
  BSD licence with four clauses (licenses/pfs3aio).
  This product includes software developed by Michiel Pelt.

efi/: systemd-boot and systemd-stub of systemd %(systemd)s,
  https://github.com/systemd/systemd/releases/tag/v%(systemd)s
  LGPL-2.1-or-later (licenses/LGPL-2.1), unchanged.

Not in this kit, and never given away by this project: the Amithlon
emulator, its ROM files and the Amiga disk image of the CD (Haage &
Partner), and AmigaOS. They come from your own CD when you run mkstick.py.
'''


def say(text):
    print(text, flush=True)


def run(command, **options):
    result = subprocess.run(command, capture_output=True, text=True, **options)
    if result.returncode:
        sys.exit('%s failed:\n%s%s' % (' '.join(command), result.stdout, result.stderr))
    return result.stdout


def copy(source, target):
    os.makedirs(os.path.dirname(target), exist_ok=True)
    shutil.copy2(source, target)


def firmware(initrd, directory, target):
    """Copies the firmware files that mkusb.py would put on a stick made
    from this initramfs, as they are under the firmware directory: a file
    that is a link there is a link here too, to its file, which is copied
    as well. mkusb.py on the kit then finds and lays them out as it does
    from /usr/lib/firmware."""
    a = mkusb.parser().parse_args(['--initrd', initrd, '--firmware-dir', directory])
    count = 0
    for _, name in mkusb.firmware_wanted(a):
        for path in mkusb.firmware_found(directory, name):
            relative = os.path.relpath(path, directory)
            real = os.path.realpath(path)
            inside = os.path.relpath(real, os.path.realpath(directory))
            if inside.startswith('..'):
                sys.exit('%s points out of %s' % (path, directory))
            if not os.path.exists(os.path.join(target, inside)):
                copy(real, os.path.join(target, inside))
                count += 1
            if inside != relative and not os.path.lexists(os.path.join(target, relative)):
                link = os.path.join(target, relative)
                os.makedirs(os.path.dirname(link), exist_ok=True)
                os.symlink(os.path.relpath(os.path.join(target, inside), os.path.dirname(link)), link)
    return count


def check_clean(kit, payload):
    """No file of the kit is a file of payload/, and the initramfs has
    neither the emulator nor its boot disk in it."""
    forbidden = {}
    for path in glob.glob(os.path.join(payload, '**'), recursive=True):
        if os.path.isfile(path):
            with open(path, 'rb') as f:
                forbidden[hashlib.sha256(f.read()).hexdigest()] = os.path.relpath(path, payload)
    with open(os.path.join(HERE, 'payload.sha256')) as f:
        for line in f:
            digest, name = line.split()
            forbidden[digest] = name
    for path in glob.glob(os.path.join(kit, '**'), recursive=True):
        if os.path.isfile(path) and not os.path.islink(path):
            with open(path, 'rb') as f:
                digest = hashlib.sha256(f.read()).hexdigest()
            if digest in forbidden:
                sys.exit('%s is the original file %s: it must not be in the kit' % (path, forbidden[digest]))
    with open(os.path.join(kit, 'build', 'initramfs.cpio.gz'), 'rb') as f:
        names = cpio_files(f.read())
    for name in ('linuxrc', 'linuxrc.symbols', 'newdisk/uaefiles/diskfile_haage', 'newdisk/uaefiles/shape.rom'):
        if name in names:
            sys.exit('the kit\'s initramfs contains %s' % name)
    for name, data in names.items():
        if hashlib.sha256(data).hexdigest() in forbidden:
            sys.exit('the kit\'s initramfs contains the original file %s as %s'
                     % (forbidden[hashlib.sha256(data).hexdigest()], name))


def cpio_files(data):
    """name -> contents of the regular files of one or more gzip-compressed
    newc archives one after another, the later ones winning, as the kernel
    unpacks them."""
    files = {}
    while data:
        inflate = gzip.zlib.decompressobj(31)
        archive = inflate.decompress(data)
        data = inflate.unused_data.lstrip(b'\0')
        at = 0
        while True:
            fields = [int(archive[at + 6 + 8 * n:at + 14 + 8 * n], 16) for n in range(13)]
            mode, size, name_size = fields[1], fields[6], fields[11]
            name = archive[at + 110:at + 110 + name_size - 1].decode()
            at += 110 + name_size
            at += -at % 4
            if name == 'TRAILER!!!':
                break
            if mode & 0o170000 == 0o100000:
                files[name] = archive[at:at + size]
            at += size
            at += -at % 4
    return files


def check_kit(tarball, iso, reference, scratch):
    """Makes a stick from the kit as a tester would and compares its
    initramfs with `reference`."""
    tarball, iso, reference, scratch = (os.path.abspath(path) for path in (tarball, iso, reference, scratch))
    shutil.rmtree(scratch, ignore_errors=True)
    os.makedirs(scratch)
    with tarfile.open(tarball) as tar:
        tar.extractall(scratch, filter='data')
    kit = os.path.join(scratch, os.listdir(scratch)[0])
    image = os.path.join(scratch, 'stick.img')
    say('check: mkstick.py on the unpacked kit, with %s' % iso)
    output = run([sys.executable, os.path.join(kit, 'mkstick.py'), '--cd', iso, '-o', image,
                  '--work-size', '64', '--no-cd'], cwd=scratch)
    say('  ' + output.strip().replace('\n', '\n  '))
    efi = os.path.join(scratch, 'amithlon.efi')
    mkusb.extract(image, mkusb.ONE_FILE, efi)
    initrd = os.path.join(scratch, 'initrd')
    run(['objcopy', '-O', 'binary', '--only-section=.initrd', efi, initrd])
    with open(initrd, 'rb') as f:
        made = cpio_files(f.read())
    with open(reference, 'rb') as f:
        expected = cpio_files(f.read())
    if made != expected:
        differ = sorted(name for name in set(made) | set(expected) if made.get(name) != expected.get(name))
        sys.exit('check: the stick\'s initramfs differs from %s in %d files: %s'
                 % (reference, len(differ), ' '.join(differ[:20])))
    say('check: the stick made from the kit starts the same %d files as %s' % (len(made), reference))
    return image


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    p.add_argument('--build', default=os.path.join(HERE, 'build'))
    p.add_argument('--firmware', default='/usr/lib/firmware')
    p.add_argument('--grub-dir', help='as for mkusb.py')
    p.add_argument('--grub-version', help='the version of GRUB, for SOURCES.txt (default: what grub-mkimage says)')
    p.add_argument('--grub-from', default='the package grub of Arch Linux, '
                   'https://gitlab.archlinux.org/archlinux/packaging/packages/grub', help='and where it is from')
    p.add_argument('--gpl3', help='the text of the GNU GPL, version 3')
    p.add_argument('--project', default='https://github.com/m6502/amithlon', metavar='URL',
                   help='where the project is published, for SOURCES.txt')
    p.add_argument('--name', default='amithlon-kit-' + datetime.date.today().strftime('%Y%m%d'))
    p.add_argument('--check', metavar='ISO',
                   help='then make a stick image from the kit with this CD image, and compare')
    p.add_argument('--keep', action='store_true', help='keep the stick image of --check')
    a = p.parse_args()

    open_initrd = os.path.join(a.build, 'initramfs-open.cpio.gz')
    full_initrd = os.path.join(a.build, 'initramfs.cpio.gz')
    for path in [open_initrd, open_initrd + '.kernel'] + ([full_initrd] if a.check else []):
        if not os.path.exists(path):
            sys.exit('%s is missing: run "make kit"' % path)
    with open(open_initrd + '.kernel') as f:
        kernel = f.read().strip()
    with open(open_initrd + '.payload') as f:
        if f.read().strip() != 'none':
            sys.exit('%s was built with the payload' % open_initrd)
    if not os.path.exists(getpfs3.OUTPUT):
        sys.exit('extra/pfs3aio is missing: run getpfs3.py')
    gpl3 = a.gpl3 or next((path for path in GPL3 if os.path.exists(path)), None)
    if not gpl3:
        sys.exit('the kit needs the text of GRUB\'s licence: --gpl3 FILE')
    grub_version = a.grub_version or run([os.environ.get('GRUB_MKIMAGE', 'grub-mkimage'), '--version']).split()[-1]
    stub = next((path for path in mkusb.STUBS if os.path.exists(path)), None)
    loader = next((path for path in mkusb.LOADERS if os.path.exists(path)), None)
    if not stub or not loader:
        sys.exit('systemd-boot and systemd-stub are needed (%s, %s)' % (mkusb.LOADERS[0], mkusb.STUBS[0]))

    out = os.path.join(a.build, 'kit')
    shutil.rmtree(out, ignore_errors=True)
    kit = os.path.join(out, a.name)
    os.makedirs(kit)
    for name in SCRIPTS:
        copy(os.path.join(HERE, name), os.path.join(kit, name))
    for name in KIT_FILES:
        copy(os.path.join(HERE, name), os.path.join(kit, os.path.basename(name)))
    os.chmod(os.path.join(kit, 'mkstick.py'), 0o755)
    copy(open_initrd, os.path.join(kit, 'build', 'initramfs.cpio.gz'))
    for ending in ('.wifi', '.gpu', '.net', '.payload'):
        copy(open_initrd + ending, os.path.join(kit, 'build', 'initramfs.cpio.gz' + ending))
    copy(kernel, os.path.join(kit, 'build', 'bzImage'))
    with open(os.path.join(kit, 'build', 'initramfs.cpio.gz.kernel'), 'w') as f:
        f.write('bzImage\n')
    copy(loader, os.path.join(kit, 'efi', 'systemd-bootx64.efi'))
    copy(stub, os.path.join(kit, 'efi', 'linuxx64.efi.stub'))
    # GRUB, made here, so that whoever uses the kit needs none.
    mkgrub.build(os.path.join(kit, 'grub'), a.grub_dir or mkgrub.find_grub(), '')
    os.unlink(os.path.join(kit, 'grub', 'cd.cfg'))
    with open(getpfs3.OUTPUT, 'rb') as f:
        if hashlib.sha256(f.read()).hexdigest() != getpfs3.PROGRAM:
            sys.exit('extra/pfs3aio is not what getpfs3.py fetches')
    copy(getpfs3.OUTPUT, os.path.join(kit, 'extra', 'pfs3aio'))
    count = firmware(os.path.join(kit, 'build', 'initramfs.cpio.gz'), a.firmware, os.path.join(kit, 'firmware'))
    say('firmware: %d files from %s' % (count, a.firmware))

    licenses = os.path.join(kit, 'licenses')
    for directory in sorted(glob.glob(os.path.join(LICENSES, 'linux-firmware*')) +
                            [os.path.join(LICENSES, 'wireless-regdb')]):
        shutil.copytree(directory, os.path.join(licenses, os.path.basename(directory)), symlinks=False)
    copy(gpl3, os.path.join(licenses, 'GPL-3.0'))
    copy(os.path.join(HERE, 'kit', 'licenses', 'pfs3aio'), os.path.join(licenses, 'pfs3aio'))
    source = os.path.join(HERE, 'kernel-build', 'work')
    tree = sorted(glob.glob(os.path.join(source, 'linux-*')))
    if not tree:
        sys.exit('the kernel source is not in %s ("make kernel")' % source)
    for name in ('GPL-2.0', 'LGPL-2.1'):
        # The kernel's copy, without its header for SPDX tags.
        with open(os.path.join(tree[-1], 'LICENSES', 'preferred', name)) as f:
            text = f.read()
        with open(os.path.join(licenses, name), 'w') as f:
            f.write(text.split('License-Text:\n', 1)[1].lstrip('\n'))
    wifi = ''
    versions = os.path.join(HERE, 'wifi-build', 'work', 'out', 'VERSIONS')
    if os.path.exists(versions):
        with open(versions) as f:
            wifi = ''.join('    ' + line for line in f)
    revision = run(['git', '-C', ROOT, 'rev-parse', '--short', 'HEAD']).strip()
    if run(['git', '-C', ROOT, 'status', '--porcelain', '--untracked-files=no', 'runtime']).strip():
        revision += ' with changes not yet committed'
    with open(os.path.join(kit, 'SOURCES.txt'), 'w') as f:
        f.write(SOURCES % {'project': a.project or '(the address is given where you got this kit)', 'revision': revision, 'wifi': wifi.rstrip('\n'),
                           'kernel': os.path.basename(tree[-1]).removeprefix('linux-'),
                           'grub': grub_version, 'grub_from': a.grub_from,
                           'systemd': mkusb.systemd_version(stub)})

    check_clean(kit, os.path.join(HERE, 'payload'))
    tarball = os.path.join(a.build, a.name + '.tar.gz')
    with tarfile.open(tarball + '.tmp', 'w:gz', compresslevel=6) as tar:
        tar.add(kit, arcname=a.name)
    os.replace(tarball + '.tmp', tarball)
    say('%s: %d MB, nothing of Amithlon in it (checked against payload/ and payload.sha256)'
        % (tarball, os.path.getsize(tarball) // 1000000))

    if a.check:
        scratch = os.path.join(a.build, 'kit-check')
        image = check_kit(tarball, a.check, full_initrd, scratch)
        if a.keep:
            os.replace(image, os.path.join(a.build, 'kit-stick.img'))
            say('the stick image: %s' % os.path.join(a.build, 'kit-stick.img'))
        shutil.rmtree(scratch, ignore_errors=True)
    return 0


if __name__ == '__main__':
    sys.exit(main())
