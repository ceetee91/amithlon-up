#!/usr/bin/env python3
"""Builds the Amiberry stick: the same kernel, start-up programs and drivers
as Amithlon's, with Amiberry (a current UAE) in place of Amithlon's
emulator. README.md says what it is and what it is not yet.

  1. the sources: SDL3 and Amiberry at the releases below, into
     build/amiberry/src, both patched (PATCHES);
  2. in a container of generic x86-64 packages (build.sh):
     SDL3, Amiberry, the launcher, and the collection of all they load,
     build/amiberry/uaeroot.cpio.gz;
  3. build/amiberry/initramfs.cpio.gz: Amithlon's build/initramfs.cpio.gz
     (make initramfs) with that after it, and the lists beside it, the
     graphics firmware with the Intel GPU's own (GuC, HuC), which Mesa
     needs to draw on it;
  4. build/amiberry/os39-uae.hdf: a copy of an AmigaOS 3.9 disk set up for
     Amithlon (mkos39.py), changed for UAE (uae_disk below);
  5. with --stick, the image of the stick, by mkusb.py.

Needs podman, git, and amitools' xdftool (pip install amitools), which
--xdftool names if it is not on the PATH."""
import argparse, glob, os, shutil, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
RUNTIME = os.path.dirname(HERE)
sys.path.insert(0, RUNTIME)
import mkinitramfs  # noqa: E402

SOURCES = [('sdl3', 'https://github.com/libsdl-org/SDL.git', 'release-3.4.18'),
           ('amiberry', 'https://github.com/BlitterStudio/amiberry.git', 'v8.4.2')]
# AHI's "Paula:14 bit stereo++" (AHIDB_AudioID in Devs/AudioModes/PAULA).
PAULA_MODE = 0x00020001
# SDL3: without udev, SDL's evdev code does not start, and KMSDRM then crashes
# setting its VT callbacks. Amiberry: on Linux its bsdsocket.library copied a
# host's address into Amiga memory it had never allocated, so no name was
# ever found.
PATCHES = [('sdl3', 'sdl3-kmsdrm-without-udev.patch'), ('amiberry', 'amiberry-bsdsocket-hostent.patch')]
IMAGE = 'docker.io/library/archlinux:latest'
STAGED = ['build.sh', 'collect.py', 'launcher.c', 'segv.c', 'amiberry.args', 'asound.conf']


def run(argv, **kw):
    print('mkamiberry: ' + ' '.join(argv))
    subprocess.run(argv, check=True, **kw)


def sources(work):
    for name, url, tag in SOURCES:
        tree = os.path.join(work, 'src', name)
        if not os.path.isdir(tree):
            run(['git', 'clone', '--quiet', '--depth', '1', '--branch', tag, url, tree])
        described = subprocess.run(['git', '-C', tree, 'describe', '--tags'], capture_output=True,
                                   text=True).stdout.strip()
        if described != tag:
            sys.exit('%s is at %s, not %s: remove it and start again' % (tree, described or '?', tag))
    for name, patch in PATCHES:
        tree, patch = os.path.join(work, 'src', name), os.path.join(HERE, patch)
        if subprocess.run(['git', '-C', tree, 'apply', '--check', '--reverse', patch],
                          capture_output=True).returncode:
            run(['git', '-C', tree, 'apply', patch])


def container_build(a, work):
    staged = os.path.join(work, 'in')
    os.makedirs(staged, exist_ok=True)
    for name in STAGED:
        shutil.copy2(os.path.join(HERE, name), staged)
    shutil.copy2(os.path.join(RUNTIME, 'mkinitramfs.py'), staged)
    shutil.copy2(a.kick, os.path.join(staged, 'shape.rom'))
    shutil.copy2(a.evdev, os.path.join(staged, 'evdev.ko'))
    run(['podman', 'run', '--rm', '-v', '%s:/w:Z' % work] + (['-e', 'GDB=1'] if a.gdb else []) +
        [IMAGE, 'bash', '/w/in/build.sh'])


def initramfs(a, work):
    """Amithlon's initramfs with the Amiberry root after it: the kernel
    unpacks both, the second over the first, so /supervisor is the
    launcher. The lists mkusb.py reads go beside it, the graphics one with
    every firmware file i915.ko names (mkinitramfs.py takes only the
    display's)."""
    out = os.path.join(work, 'initramfs.cpio.gz')
    with open(out + '.tmp', 'wb') as f:
        for part in (a.initrd, os.path.join(work, 'uaeroot.cpio.gz')):
            with open(part, 'rb') as g:
                shutil.copyfileobj(g, f)
    os.replace(out + '.tmp', out)
    for side in glob.glob(a.initrd + '.*'):
        ending = side[len(a.initrd):]
        with open(side) as f:
            text = f.read()
        if ending == '.gpu':
            named = mkinitramfs.module_facts(mkinitramfs.Modules(a.kmods).read('i915'))[1]
            listed = set(line.split()[2] for line in text.splitlines() if line.startswith('firmware i915 '))
            engines = [name for name in named if name not in listed]
            text += '# the GPU\'s own firmware (GuC, HuC, GSC), for Mesa: mkamiberry.py\n'
            text += ''.join('firmware i915 %s\n' % name for name in engines)
            print('mkamiberry: %d more firmware names of i915 for the stick' % len(engines))
        with open(out + ending + '.tmp', 'w') as f:
            f.write(text)
        os.replace(out + ending + '.tmp', out + ending)
    return out


def uae_disk(a, work):
    """A copy of the AmigaOS disk, changed for UAE:
    - Amithlon's own things, which would look for Amithlon's emulator, go to
      Storage/Amithlon: the CD drives (Devs/DOSDrivers/AMIthlon/CD0, CD1),
      the AXL server (WBStartup), the network script (S/Start-Network),
      the screen driver powerfb (Devs/Monitors) and the AHI drivers
      amithlon.audio and axl.audio with their modes;
    - UAE's screen driver, uaegfx, in its place: the same Picasso96 monitor
      file under its name, and its icon with BoardType=uaegfx;
    - the screen mode 0x50071100 (uaegfx's 1024x768, 16 bits) in the
      Workbench's preferences, which name one of powerfb's;
    - AHI through Paula: paula.audio of AHI 5, from the CD (Amithlon's
      own AHI driver needs Amithlon's emulator, and the CD's toccata.audio
      needs MacroSystem's toccata.library), and every unit of the AHI
      preferences set to "Paula:14 bit stereo++". ahi.device is AmigaOS
      3.9's own again (5.19, the setup's ahi.device.orig): the setup's 6.7
      looks for Amithlon's ELF drivers, and the Amiga crashes (#80000003)
      the first time it plays."""
    out = os.path.join(work, 'os39-uae.hdf')
    shutil.copyfile(a.disk, out + '.tmp')
    temp = os.path.join(work, 'disk')
    shutil.rmtree(temp, ignore_errors=True)
    os.makedirs(temp)

    def ami(*command):
        subprocess.run([a.xdftool, out + '.tmp', 'open', 'part=DH0', '+'] + list(command), check=True,
                       stdout=subprocess.DEVNULL)

    ami('makedir', 'Storage/Amithlon')
    for path in ('Devs/DOSDrivers/AMIthlon/CD0', 'Devs/DOSDrivers/AMIthlon/CD0.info',
                 'Devs/DOSDrivers/AMIthlon/CD1', 'Devs/DOSDrivers/AMIthlon/CD1.info',
                 'WBStartup/AXLServer', 'WBStartup/AXLServer.info', 'S/Start-Network',
                 'Devs/Monitors/powerfb', 'Devs/Monitors/powerfb.info',
                 'Devs/AHI/amithlon.audio', 'Devs/AHI/amithlon.elf', 'Devs/AHI/axl.audio',
                 'Devs/AudioModes/amithlon', 'Devs/AudioModes/AXL'):
        local = os.path.join(temp, os.path.basename(path))
        ami('read', path, local)
        ami('write', local, 'Storage/Amithlon/' + os.path.basename(path))
        ami('delete', path)

    icon = bytearray(open(os.path.join(temp, 'powerfb.info'), 'rb').read())
    old, new = b'BoardType=powerfb\0', b'BoardType=uaegfx\0'
    assert icon.count(old) == 1, 'powerfb.info has no BoardType=powerfb'
    i = icon.index(old)
    assert int.from_bytes(icon[i - 4:i], 'big') == len(old)
    icon[i - 4:i + len(old)] = len(new).to_bytes(4, 'big') + new
    with open(os.path.join(temp, 'uaegfx.info'), 'wb') as f:
        f.write(icon)
    ami('write', os.path.join(temp, 'powerfb'), 'Devs/Monitors/uaegfx')
    ami('write', os.path.join(temp, 'uaegfx.info'), 'Devs/Monitors/uaegfx.info')

    prefs = os.path.join(temp, 'screenmode.prefs')
    ami('read', 'Prefs/Env-Archive/Sys/screenmode.prefs', prefs)
    data = bytearray(open(prefs, 'rb').read())
    # FORM PREF, PRHD, then SCRM: 16 bytes reserved, the display ID, width,
    # height, depth, control.
    at = data.index(b'SCRM') + 8 + 16
    data[at:at + 4] = (0x50071100).to_bytes(4, 'big')
    data[at + 8:at + 10] = (16).to_bytes(2, 'big')
    with open(prefs, 'wb') as f:
        f.write(data)
    ami('delete', 'Prefs/Env-Archive/Sys/screenmode.prefs')
    ami('write', prefs, 'Prefs/Env-Archive/Sys/screenmode.prefs')

    member = 'Contribution/AmigaOS 3.9/AHI5/User/Devs/AHI/paula.audio'
    subprocess.run(['bsdtar', '-xf', a.cd, '-C', temp, member], check=True)
    ami('write', os.path.join(temp, member), 'Devs/AHI/paula.audio')
    for path, local in (('Devs/ahi.device', 'ahi.device.amithlon'), ('Devs/ahi.device.orig', 'ahi.device.39')):
        ami('read', path, os.path.join(temp, local))
        ami('delete', path)
    ami('write', os.path.join(temp, 'ahi.device.amithlon'), 'Storage/Amithlon/ahi.device')
    ami('write', os.path.join(temp, 'ahi.device.39'), 'Devs/ahi.device')
    prefs = os.path.join(temp, 'ahi.prefs')
    ami('read', 'Prefs/Env-Archive/Sys/ahi.prefs', prefs)
    data = bytearray(open(prefs, 'rb').read())
    # FORM PREF of chunks; in each AHIU (struct AHIUnitPrefs) the mode is
    # the long at offset 4.
    at, units = 12, 0
    while at + 8 <= len(data):
        size = int.from_bytes(data[at + 4:at + 8], 'big')
        if data[at:at + 4] == b'AHIU':
            data[at + 12:at + 16] = PAULA_MODE.to_bytes(4, 'big')
            units += 1
        at += 8 + size + (size & 1)
    assert units, 'ahi.prefs has no units'
    with open(prefs, 'wb') as f:
        f.write(data)
    ami('delete', 'Prefs/Env-Archive/Sys/ahi.prefs')
    ami('write', prefs, 'Prefs/Env-Archive/Sys/ahi.prefs')
    os.replace(out + '.tmp', out)
    shutil.rmtree(temp)
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--disk', default=os.path.join(RUNTIME, 'disk', 'os39-ready.hdf'),
                   help='the AmigaOS 3.9 disk set up for Amithlon (default %(default)s); not changed')
    p.add_argument('--initrd', default=os.path.join(RUNTIME, 'build', 'initramfs.cpio.gz'),
                   help="Amithlon's initramfs, from make initramfs (default %(default)s)")
    p.add_argument('--kick', default=os.path.join(RUNTIME, 'payload', 'uaefiles', 'shape.rom'),
                   help="the Kickstart ROM: Amithlon's, from the CD (default %(default)s)")
    p.add_argument('--cd', default=os.path.join(os.path.dirname(RUNTIME), 'AmigaOS XL', 'AmigaOS XL.iso'),
                   help="the image of Amithlon's CD, for AHI's Paula driver (default %(default)s)")
    p.add_argument('--kmods', default=os.path.join(RUNTIME, 'kernel-build', 'work', 'out'),
                   help="the kernel's build tree, for evdev.ko and i915.ko (default %(default)s)")
    p.add_argument('--xdftool', default=shutil.which('xdftool') or 'xdftool')
    p.add_argument('--no-build', action='store_true',
                   help='use the uaeroot.cpio.gz of an earlier run: only the initramfs, disk and stick')
    p.add_argument('--gdb', action='store_true', help='run Amiberry under gdb on the stick (60 MB more)')
    p.add_argument('--stick', action='store_true', help='also make the stick image, with mkusb.py')
    p.add_argument('-o', '--output', default=os.path.join(RUNTIME, 'build', 'amiberry-usb.img'),
                   help='the stick image (default %(default)s)')
    p.add_argument('mkusb', nargs='*', help='more options for mkusb.py, after --')
    a = p.parse_args()
    a.evdev = os.path.join(a.kmods, 'drivers', 'input', 'evdev.ko')
    for path in (a.disk, a.initrd, a.kick, a.evdev, a.cd):
        if not os.path.isfile(path):
            sys.exit('mkamiberry: %s is missing' % path)

    work = os.path.join(RUNTIME, 'build', 'amiberry')
    os.makedirs(work, exist_ok=True)
    if not a.no_build:
        sources(work)
        container_build(a, work)
    initrd = initramfs(a, work)
    disk = uae_disk(a, work)
    print('mkamiberry: %s\nmkamiberry: %s' % (initrd, disk))
    if a.stick:
        run([sys.executable, os.path.join(RUNTIME, 'mkusb.py'), '-o', a.output, '--initrd', initrd,
             '--disk', disk] + a.mkusb)


if __name__ == '__main__':
    main()
