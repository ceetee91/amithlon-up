#!/usr/bin/env python3
"""Build the setup CD: everything the Amiga side needs, installed in one go.

    python3 mksetupcd.py                     # writes build/setup.iso
    python3 boot.py --iso build/setup.iso
    (in an Amiga Shell)   execute CD0:install
    (then restart with the normal CD:  python3 boot.py --net --sound sdl)

The script on the CD, amiga/install, says what goes where; it works on the
CD's small Workbench, where the work disk (DH1:) must have been formatted as
volume "Work" before, and on an installed AmigaOS 3.9 (mkos39.py runs it
there by itself). In short:

  emulator patches   nine of the twelve patch objects of the Amithlon 1.31
                     update, and the update's AmithlonSetup, which loads
                     them as the first command of the startup-sequence
  sound              Amithlon's Linux-backed AHI driver, AHI preferences
                     that select it, the AUDIO: handler, a test tone, and,
                     if the archive is there, a newer ahi.device (--ahi)
  Paula's sound      C:Paula, which gives programs that know only the
                     Amiga's own sound chip their sound through AHI: the
                     CD's "baer" (baer_fix.py) with a new x86 half
                     (amiga/puh_x86.c)
  network            Amithlon's generic network driver, and Genesis (the
                     TCP/IP stack of AmigaOS 3.9) with two start scripts,
                     which take the address from the Linux side at every
                     start (DHCP, or the kernel command line)
  switching off      the update's "reboot" command, as C:AmithlonC/reboot:
                     with the argument "powerdown" it switches the PC off,
                     without it the PC is restarted. C:PowerOff and
                     C:RestartPC are scripts that run it with the stack
                     it asks for; S:Shell-Startup gets "Stack 20000"
                     when it sets none, so it also works as it is typed
  exchanging files   C:PCGet, C:PCPut and C:PCDir, which copy files from
                     and to the directory amithlon/shared of the USB stick
                     (amiga/pcfile.s), and their x86 half, pcfile.elf
                     (amiga/pcfile_x86.c)
  CD-ROM drives      CD1:, mounted at every start, for a second drive
                     (cdrom.device unit 1, /dev/sgb on the Linux side);
                     the system has only CD0:. The mount files of CD2: and
                     CD3: are on the CD, in Storage/DOSDrivers
  measuring speed    C:Speed (amiga/speed.s), which measures the CPU,
                     the FPU, memory and, given a directory, the disk
  PlayCD             on AmigaOS 3.9, its icon with the tool type
                     DOSDEV=CD0 switched on (it is there, in
                     parentheses), without which PlayCD finds no drive

Everything but the scripts, settings and programs in amiga/ and the two
files this script generates comes from the original media; none of it is
stored in git. Needs bsdtar (for .lha and .iso) and xorriso, and 7z for
--ahi; for the three PC commands vasmm68k_mot and a gcc that compiles for
i386 (-m32; no 32-bit C library is needed; X86_CC names it if the host's gcc
is not for x86, and X86_LD its ld), for Speed vasmm68k_mot.
Without them the CD is made without those commands, and says so.
"""
import argparse
import math
import os
import re
import shutil
import struct
import subprocess
import sys

import ahi_driver_fix
import baer_fix

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
AMIGA = os.path.join(HERE, 'amiga')

# The patches that are loaded at every start. docs/SETUP_AND_PATCHES.md has
# the evidence for each verdict.
PATCHES = [
    'patch1_p4.o',            # JIT: interpret ADDX, SUBX and the bit instructions if BSF
                              # changes more than the zero flag. Needed on any modern CPU.
    'patch1_shifting.o',      # JIT: do not compile shifts whose count and data register
                              # are the same (LSR D0,D0); they gave wrong results.
    'patch2_vec.o',           # the handler that emulates faulting memory accesses of
                              # compiled code misjudged the length of some instructions
    'patch1_fpp.o',           # FPU emulation, interpreter: several inaccuracies
    'patch4_compemu_fpp.o',   # FPU emulation, JIT: FMOVEM, rounding, comparisons
    'patch1_timer.o',         # re-enabling interrupts touched four table entries that
                              # have no interrupt device behind them
    'patch1_setconfig.o',     # setconfig/getconfig leaked a file descriptor per call
    'patch1_right_ctrl.o',    # right Ctrl never sent its release: Ctrl stayed down
    'patch3_mouse.o',         # Caps Lock did nothing; mouse wheel as cursor keys
]
# Deliberately left out:
#   patch1_msdos.o    rewrites the disk device's 68k image for FAT partitions; there are none
#   patch1_zip.o      kills and restarts the emulator's disk threads to treat ZIP drives as
#                     floppies; "the things it does are *not* nice" (its own readme)
#   patch1_parport.o  maps the Amiga parallel port onto PC I/O port 0x378

UPDATE = 'InstallData/'
FROM_UPDATE = {     # path on the CD -> path inside the update's InstallData.lha
    'C/AmithlonSetup': 'c/AmithlonC/AmithlonSetup',
    'C/xcat': 'c/AmithlonC/xcat',
    'C/xcat.elf': 'c/AmithlonC/xcat.elf',
    # "reboot powerdown" switches the PC off from the Amiga, "reboot"
    # restarts it (userspace/supervisor/power.h).
    'C/reboot': 'c/AmithlonC/reboot',
    'C/reboot.elf': 'c/AmithlonC/reboot.elf',
    'Devs/AHI/amithlon.audio': 'Devs/AHI/amithlon.audio',
    'Devs/AHI/amithlon.elf': 'Devs/AHI/amithlon.elf',
    'Devs/AudioModes/amithlon': 'Devs/AudioModes/amithlon',
    'Devs/Networks/amithlon1_net.device': 'Devs/networks/amithlon1_net.device',
    'Devs/Networks/amithlon1_net.elf': 'Devs/networks/amithlon1_net.elf',
}
FROM_UPDATE.update({'Patches/' + name: 's/amithlon_patches/' + name for name in PATCHES})
FROM_CD = {         # path on the CD -> path inside the AmigaOS XL CD
    'L/AHI-Handler': 'Contribution/AmigaOS 3.9/AHI5/User/L/AHI-Handler',
    'Devs/DOSDrivers/AUDIO': 'Contribution/AmigaOS 3.9/AHI5/User/Devs/DOSDrivers/AUDIO',
    'C/baer': 'AMIthlon/Extras/puhderbaer/baer',
}
FROM_AMIGA = {      # path on the CD -> file in amiga/
    'install': 'install',
    'S/Start-Network': 'Start-Network',
    'S/Configure-Network': 'Configure-Network',
    # The reboot command with the stack it asks for, under names of their own.
    'C/PowerOff': 'PowerOff',
    'C/RestartPC': 'RestartPC',
    'C/Paula': 'Paula',
    'C/Paula-Start': 'Paula-Start',
    'AmiTCP/db/interfaces': 'interfaces',
    'AmiTCP/db/resolv.conf': 'resolv.conf',
}
GENESIS = 'Internet/Genesis/'   # inside OS-Version3.9/OS3.9-Install.lha on the CD

# ahi.device 6.7, of AHI release 6.0, inside the "BoingBag 3&4" update of
# AmigaOS 3.9. The ahi.device 5.17 of the CD's Workbench (a beta, like the
# 5.19 of the CD's own update) leaves out the first sample frame of every
# buffer that follows another one, which is how AUDIO: and players hand
# over their sound: a tick 5 times a second in a steady tone. 6.7 does not.
# Measured both ways, docs/SOUND.md. bsdtar cannot read this archive.
AHI_ARCHIVE = 'BoingBags3&4.lha'
AHI_MEMBER = 'BoingBag3.9-3&4/Files1/Devs/ahi.device'
AHI_VERSION = b'$VER: ahi.device 6.7 '

AMITHLON_MODE = 0x001C0001      # "Amithlon-1:16 bit stereo++" in DEVS:AudioModes/amithlon
FREQUENCY = 44100

# The mount file of CD0: on the CD's Workbench (Devs/DOSDrivers/CD0, the
# CacheCDFS entry of 1993), with the unit as a parameter and without its
# comments. The emulator's cdrom.device numbers the CD-ROM drives from 0, in
# the order of /dev/sga, /dev/sgb and so on (docs/ARCHITECTURE.md 2.9).
# AmigaOS 3.9 brings the same for units 1 to 3 in
# SYS:Storage/DOSDrivers/AMIthlon/; the CD's Workbench has only CD0.
CD_MOUNT = '''FileSystem     = L:CacheCDFS
Device         = "cdrom.device"
Unit           = %d
Flags          = 0
BlocksPerTrack = 351000
BlockSize      = 2048
Mask           = 0x7ffffffe
MaxTransfer    = 0x1000000
Reserved       = 0
Interleave     = 0
LowCyl         = 0
HighCyl        = 0
Surfaces       = 1
Buffers        = 50
BufMemType     = 513
GlobVec        = -1
Mount          = 1
Priority       = 10
DosType        = 0x43443031
StackSize      = 3000
Control        = "MD=0 LC=1 DC=8 L LV AL LFC=1 S NC"
'''


# PlayCD's icon, as AmigaOS 3.9 installs it in SYS:Utilities, inside
# OS3.9-Install.lha. Its tool types show what PlayCD takes, each switched
# off by parentheses, and without one PlayCD finds no drive here: it says
# so in a requester and does nothing. (It finds drives of scsi.device;
# Amithlon's is cdrom.device.)
PLAYCD_ICON = 'Workbench3.9/Utilities/PlayCD.info'


def playcd_icon(icon):
    """PlayCD.info with its tool type "(DOSDEV=CD0)" switched on.

    A tool type is stored as its length, the NUL included, as a 32-bit
    big-endian number, then the text and the NUL; nothing in the file
    points past it, so it can be made shorter in place."""
    off, on = b'(DOSDEV=CD0)\0', b'DOSDEV=CD0\0'
    old, new = struct.pack('>I', len(off)) + off, struct.pack('>I', len(on)) + on
    if icon.count(old) != 1:
        raise SystemExit('%s: the tool type (DOSDEV=CD0) was not found once, but %d times'
                         % (PLAYCD_ICON, icon.count(old)))
    return icon.replace(old, new)


def cd_mount(unit):
    """The DOSDrivers file that mounts cdrom.device unit `unit` as CDn:."""
    return (CD_MOUNT % unit).encode('ascii')


def chunk(name, data):
    return name + struct.pack('>I', len(data)) + data + b'\0' * (len(data) & 1)


def ahi_prefs():
    """ENV:Sys/ahi.prefs as the AHI prefs program writes it.

    The global settings are the ones of the file on the CD's Workbench; the
    unit records (the low-level "music" unit 255 and device units 0 to 3)
    differ from it in the audio mode and in the number of channels.

    The channels are how many sounds a unit can play at once, and AHI
    lowers the level of every sound accordingly so that all of them
    together cannot overflow. Measured with a stereo file played to
    AUDIO: (docs/SOUND.md): with the CD's 4 channels it comes out at 1/8
    of its level, 13 of the card's 16 bits; with 2 at 1/4, with 1 at 1/2.
    Two leaves room for a second sound next to a player. (ahi.device 6.7
    plays it at 1/2 with 2 channels.)
    """
    globals_ = bytes.fromhex('0000000000000000' '0000e666' '0000000000000000')
    body = b'PREF' + chunk(b'PRHD', bytes(6)) + chunk(b'AHIG', globals_)
    for unit, channels in [(255, 0), (0, 2), (1, 2), (2, 2), (3, 2)]:
        # unit, pad, channels, mode, frequency, monitor volume, input gain,
        # output volume (16.16 fixed point), input, output
        body += chunk(b'AHIU', struct.pack('>BBHIIIIIII', unit, 0, channels, AMITHLON_MODE,
                                           FREQUENCY, 0, 0x10000, 0x10000, 0, 0))
    return b'FORM' + struct.pack('>I', len(body)) + body


def extended(value):
    """An integer as the 80-bit IEEE number AIFF stores the sample rate in."""
    exponent = value.bit_length() - 1
    return struct.pack('>HQ', 16383 + exponent, value << (63 - exponent))


def tone(seconds=3, left=440, right=880):
    """A 16-bit stereo AIFF: a different sine on each side, so a recording
    shows that both channels arrive and are not swapped or mixed."""
    frames = seconds * FREQUENCY
    samples = bytearray()
    for n in range(frames):
        # 20 ms fade in and out, to avoid clicks.
        gain = 0.5 * min(1.0, n / 882, (frames - 1 - n) / 882)
        samples += struct.pack('>hh',
                               int(32767 * gain * math.sin(2 * math.pi * left * n / FREQUENCY)),
                               int(32767 * gain * math.sin(2 * math.pi * right * n / FREQUENCY)))
    body = (b'AIFF' + chunk(b'COMM', struct.pack('>hIh', 2, frames, 16) + extended(FREQUENCY)) +
            chunk(b'SSND', bytes(8) + bytes(samples)))
    return b'FORM' + struct.pack('>I', len(body)) + body


def extract(archive, member):
    """One member of an archive (ISO or LhA), as bytes."""
    data = subprocess.run(['bsdtar', '-xOf', archive, member], stdout=subprocess.PIPE).stdout
    if not data:
        sys.exit('%s: member not found: %s' % (archive, member))
    return data


def newer_ahi(archive):
    """ahi.device 6.7 from the BoingBag archive, or None with the reason."""
    if archive == 'none':
        return None, 'not asked for'
    if not os.path.exists(archive):
        return None, 'no %s' % archive
    if not shutil.which('7z'):
        return None, '7z is not installed'
    data = subprocess.run(['7z', 'x', '-so', archive, AHI_MEMBER], stdout=subprocess.PIPE,
                          stderr=subprocess.DEVNULL).stdout
    if AHI_VERSION not in data:
        return None, 'no ahi.device 6.7 in %s' % archive
    return data, ''


# How the x86 half of an Amiga program is compiled: for the processor the
# emulator was built for, with nothing of the host's C library.
X86_FLAGS = ['-m32', '-march=i586', '-mno-sse', '-mno-mmx', '-std=gnu11', '-O2', '-ffreestanding',
             '-nostdinc', '-fno-pic', '-fno-pie', '-fno-stack-protector',
             '-fno-asynchronous-unwind-tables', '-Wa,-mx86-used-note=no', '-Wall', '-Wextra', '-Werror']


def pc_commands(work):
    """PCGet, PCPut and PCDir and their x86 half, built from amiga/pcfile.s
    and amiga/pcfile_x86.c: {path on the CD: content}, or None with the
    reason."""
    if not shutil.which('vasmm68k_mot'):
        return None, 'vasmm68k_mot is not installed'
    built = {}
    for mode, name in enumerate(('PCGet', 'PCPut', 'PCDir')):
        path = os.path.join(work, name)
        result = subprocess.run(['vasmm68k_mot', '-quiet', '-Fhunkexe', '-nosym', '-DMODE=%d' % mode,
                                 '-o', path, os.path.join(AMIGA, 'pcfile.s')], capture_output=True, text=True)
        if result.returncode:
            sys.exit('amiga/pcfile.s could not be assembled:\n' + result.stdout + result.stderr)
        with open(path, 'rb') as f:
            built['C/' + name] = f.read()
    code, half = os.path.join(work, 'pcfile.o'), os.path.join(work, 'pcfile.elf')
    # X86_CC: a gcc for x86 where the host's is not (the build VM: x86_64-linux-gnu-gcc).
    result = subprocess.run([os.environ.get('X86_CC', 'gcc')] + X86_FLAGS + ['-c', os.path.join(AMIGA, 'pcfile_x86.c'), '-o', code],
                            capture_output=True, text=True)
    if result.returncode:
        return None, 'gcc -m32 could not compile amiga/pcfile_x86.c: ' + result.stderr.strip()[-300:]
    subprocess.run([os.environ.get('X86_LD', 'ld'), '-m', 'elf_i386', '-d', '-r', '-o', half, code], check=True)
    with open(half, 'rb') as f:
        built['C/pcfile.elf'] = f.read()
    return built, ''


def puh(work):
    """puh.elf, the x86 half of baer, built from amiga/puh_x86.c, or None with the reason."""
    code, half = os.path.join(work, 'puh.o'), os.path.join(work, 'puh.elf')
    result = subprocess.run([os.environ.get('X86_CC', 'gcc')] + X86_FLAGS + ['-fno-strict-aliasing', '-c',
                             os.path.join(AMIGA, 'puh_x86.c'), '-o', code], capture_output=True, text=True)
    if result.returncode:
        return None, 'gcc -m32 could not compile amiga/puh_x86.c: ' + result.stderr.strip()[-300:]
    subprocess.run([os.environ.get('X86_LD', 'ld'), '-m', 'elf_i386', '-d', '-r', '-T',
                    os.path.join(AMIGA, 'warp3d', 'elf.ld'), '-o', half, code], check=True)
    with open(half, 'rb') as f:
        return f.read(), ''


def speed_command(work):
    """C:Speed, built from amiga/speed.s, or None with the reason."""
    if not shutil.which('vasmm68k_mot'):
        return None, 'vasmm68k_mot is not installed'
    path = os.path.join(work, 'Speed')
    result = subprocess.run(['vasmm68k_mot', '-quiet', '-m68040', '-Fhunkexe', '-nosym', '-o', path,
                             os.path.join(AMIGA, 'speed.s')], capture_output=True, text=True)
    if result.returncode:
        sys.exit('amiga/speed.s could not be assembled:\n' + result.stdout + result.stderr)
    with open(path, 'rb') as f:
        return f.read(), ''


# This project's 3D and PowerPC libraries (readme_ppc.md), where their build
# scripts put them: path on the CD -> file under build/. The setup installs
# them on an installed AmigaOS 3.9 only; the CD's small Workbench has no room.
FROM_BUILD = {
    'Libs/Warp3D.library': 'warp3d/Warp3D.library',
    'Libs/warp3d.elf': 'warp3d/warp3d.elf',
    'Libs/agl.library': 'agl/agl.library',
    'Libs/minigl.library': 'agl/minigl.library',
    'Libs/ogles2.library': 'agl/ogles2.library',
    'Libs/ogles3.library': 'agl/ogles3.library',
    'Libs/powerpc.library': 'ppc/powerpc.library',
    'Libs/powerpc.elf': 'ppc/powerpc.elf',
    'Libs/ppc.library': 'ppc/ppc.library',
    'Libs/Warp3DPPC.library': 'ppc/Warp3DPPC.library',
    'C/runelf': 'ppc/runelf',
}


def built_libraries(build):
    """{path on the CD: content} of FROM_BUILD, all or none, or None with the reason."""
    missing = [source for source in FROM_BUILD.values() if not os.path.isfile(os.path.join(build, source))]
    if missing:
        return None, 'not built: %s (amiga/*/build.sh)' % ', '.join(missing)
    built = {}
    for name, source in FROM_BUILD.items():
        with open(os.path.join(build, source), 'rb') as f:
            built[name] = f.read()
    return built, ''


# The volume and drawer the setup has on a prebuilt stick: PC0:, the exchange
# partition, which every system can write, so that /originals can put the
# files there that it makes on the PC from the CD and the update.
RECIPE_DRAWER = 'PC0:AmithlonSetup/'
RECIPE_LITERAL_MOST = 256       # bytes of this project's own in the edits of one file


def edit_script(original, result):
    """How `result` is made from `original`: "OFFSET:DELETE:HEX" items
    separated by commas, in ascending order of OFFSET in the original, each
    deleting DELETE bytes there and putting the bytes of HEX in their place.
    HEX holds only bytes that the result does not take from the original,
    which here are this project's own: the fixes of ahi_driver_fix.py and
    PlayCD's tool type."""
    import difflib
    matcher = difflib.SequenceMatcher(None, original, result, autojunk=False)
    items, literal = [], 0
    for tag, i1, i2, j1, j2 in matcher.get_opcodes():
        if tag == 'equal':
            continue
        items.append('%d:%d:%s' % (i1, i2 - i1, result[j1:j2].hex()))
        literal += j2 - j1
    if literal > RECIPE_LITERAL_MOST:
        sys.exit('the edits would carry %d bytes, more than the fixes have: a poor match' % literal)
    return ','.join(items) or '-'


def write_recipe(a, tree, unpacked, inner):
    """The setup's parts for a prebuilt stick, in the directory a.recipe:

        files/       this project's files of the setup, with the scripts
                     naming them as PC0:AmithlonSetup/NAME
        setup.list   for every other file: where in the user's CD or update
                     it is, how long it is and its SHA-256 when made, and the
                     edits that make it from the original, one line each,
                     fields separated by tabs (userspace/originals.c reads it)

    Nothing of the CD or the update is in either: the recipe names their
    members and gives their digests, and the edits hold only bytes of this
    project (edit_script)."""
    import hashlib
    out = os.path.join(a.recipe, 'files')
    shutil.rmtree(a.recipe, ignore_errors=True)
    os.makedirs(out)
    lines = [
        '# The setup files that /originals makes from the user\'s CD and update (mksetupcd.py --recipe).',
        '# source NAME FROM MEMBER: an archive inside another source ("cd" and "update" are the files)',
        '# file SOURCE MEMBER NAME SIZE SHA256 EDITS: a member, edited, as PC0:AmithlonSetup/NAME',
        'source\tinstalldata\tupdate\tAmithlonUpdate/InstallData.lha',
        'source\tos39\tcd\tOS-Version3.9/OS3.9-Install.lha',
    ]
    taken = set()

    def entry(source, member, name, original):
        with open(os.path.join(tree, name), 'rb') as f:
            data = f.read()
        if not member.isascii() or not name.isascii() or '\t' in member + name:
            sys.exit('%s: a name the recipe cannot hold' % member)
        lines.append('\t'.join(['file', source, member, name, str(len(data)), hashlib.sha256(data).hexdigest(),
                                '-' if data == original else edit_script(original, data)]))
        taken.add(name)

    for name, member in FROM_UPDATE.items():
        entry('installdata', UPDATE + member, name, extract(inner, UPDATE + member))
    for name, member in FROM_CD.items():
        entry('cd', member, name, extract(a.iso, member))
    project = set(FROM_AMIGA)
    genesis = os.path.join(unpacked, GENESIS, 'Genesis')
    for directory, _, names in sorted(os.walk(genesis)):
        for file_name in sorted(names):
            relative = os.path.relpath(os.path.join(directory, file_name), genesis).replace(os.sep, '/')
            if 'AmiTCP/' + relative in project:
                continue
            with open(os.path.join(directory, file_name), 'rb') as f:
                entry('os39', GENESIS + 'Genesis/' + relative, 'AmiTCP/' + relative, f.read())
    with open(os.path.join(unpacked, GENESIS, 'Libs', 'genesiskey.library'), 'rb') as f:
        entry('os39', GENESIS + 'Libs/genesiskey.library', 'AmiTCP/libs/genesiskey.library', f.read())
    with open(os.path.join(unpacked, PLAYCD_ICON), 'rb') as f:
        entry('os39', PLAYCD_ICON, 'Icons/PlayCD.info', f.read())
    if os.path.exists(os.path.join(tree, 'Update', 'ahi.device')):
        sys.exit('--ahi: a prebuilt stick has no ahi.device of the BoingBag (give --ahi none)')

    for directory, _, names in os.walk(tree):
        for file_name in names:
            path = os.path.join(directory, file_name)
            name = os.path.relpath(path, tree).replace(os.sep, '/')
            if name in taken:
                continue
            with open(path, 'rb') as f:
                data = f.read()
            if name in ('install', 'S/Start-Network', 'S/Configure-Network'):
                data = re.sub(rb'CD0:(?=[A-Za-z])', RECIPE_DRAWER.encode('ascii'), data)
            store(os.path.join(out, name), data)
    with open(os.path.join(a.recipe, 'setup.list'), 'w', encoding='ascii') as f:
        f.write('\n'.join(lines) + '\n')
    print('%s: %d files of this project, %d to be made from the CD and the update' % (
        a.recipe, sum(len(n) for _, _, n in os.walk(out)), len(taken)))


def store(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data)


def main():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument('--iso', default=os.path.join(ROOT, 'AmigaOS XL', 'AmigaOS XL.iso'),
                   help='the AmigaOS XL CD')
    p.add_argument('--update',
                   default=os.path.join(ROOT, 'AmigaOS XL', 'Update', 'AmithlonUpdate131.lha'),
                   help='the Amithlon 1.31 update archive')
    p.add_argument('--ahi', help='the BoingBag 3&4 update of AmigaOS 3.9, for its ahi.device 6.7 '
                   '(default: %s next to the Amithlon update); "none" leaves the '
                   "Workbench's ahi.device 5.17 in place" % AHI_ARCHIVE)
    p.add_argument('--work', default=os.path.join(HERE, 'build', 'setupcd'),
                   help='scratch directory; deleted and rebuilt')
    p.add_argument('-o', '--output', default=os.path.join(HERE, 'build', 'setup.iso'))
    p.add_argument('--drawer', metavar='DIRECTORY',
                   help='make no CD but this directory with its files, for a CD that has them in a drawer of '
                        'the directory\'s name (mkiso.py)')
    p.add_argument('--build', default=os.path.join(HERE, 'build'),
                   help='where amiga/*/build.sh put the 3D and PowerPC libraries (FROM_BUILD)')
    p.add_argument('--recipe', metavar='DIRECTORY',
                   help='make no CD but the parts of the setup for a prebuilt stick (mkusb.py --prebuilt): '
                        'this project\'s files, and the recipe by which /originals makes the rest from the '
                        'CD and the update on the PC (write_recipe)')
    a = p.parse_args()

    tree = os.path.join(a.work, 'tree')
    shutil.rmtree(a.work, ignore_errors=True)
    os.makedirs(tree)

    # The update archive carries its files in a second archive inside it.
    inner = os.path.join(a.work, 'InstallData.lha')
    store(inner, extract(a.update, 'AmithlonUpdate/InstallData.lha'))
    for name, member in FROM_UPDATE.items():
        data = extract(inner, UPDATE + member)
        if name == 'Devs/AHI/amithlon.elf':
            data, reason = ahi_driver_fix.patch(data)   # restarts while playing; the stop at AHI_FreeAudio
            if reason:
                print('amithlon.elf: %s' % reason)
        elif name == 'Devs/AHI/amithlon.audio':
            data, reason = ahi_driver_fix.patch_audio(data)    # a start while playing
            if reason:
                print('amithlon.audio: %s' % reason)
        store(os.path.join(tree, name), data)
    for name, member in FROM_CD.items():
        data = extract(a.iso, member)
        if name == 'C/baer':
            data, reason = baer_fix.patch(data)     # all four channels on the right
            if reason:
                sys.exit('baer: %s' % reason)
        store(os.path.join(tree, name), data)

    # Genesis sits in the AmigaOS 3.9 installation archive on the CD.
    os39 = os.path.join(a.work, 'OS3.9-Install.lha')
    store(os39, extract(a.iso, 'OS-Version3.9/OS3.9-Install.lha'))
    unpacked = os.path.join(a.work, 'os39')
    os.makedirs(unpacked)
    # Without the charset option bsdtar stops at the first Latin-1 file name.
    subprocess.check_call(['bsdtar', '--options', 'hdrcharset=ISO-8859-1', '-xf', os39,
                           '-C', unpacked, GENESIS + '*', PLAYCD_ICON])
    amitcp = os.path.join(tree, 'AmiTCP')
    shutil.copytree(os.path.join(unpacked, GENESIS, 'Genesis'), amitcp)
    # The AmiTCP kernel wants this library; the installer put it in LIBS:.
    shutil.copy(os.path.join(unpacked, GENESIS, 'Libs', 'genesiskey.library'),
                os.path.join(amitcp, 'libs'))
    with open(os.path.join(unpacked, PLAYCD_ICON), 'rb') as f:
        store(os.path.join(tree, 'Icons', 'PlayCD.info'), playcd_icon(f.read()))

    for name, source in FROM_AMIGA.items():
        with open(os.path.join(AMIGA, source), 'rb') as f:
            store(os.path.join(tree, name), f.read())
    # CD1: for the second CD-ROM drive, mounted at every start; CD2: and
    # CD3: for a third and fourth, to be mounted by hand when wanted.
    store(os.path.join(tree, 'Devs', 'DOSDrivers', 'CD1'), cd_mount(1))
    for unit in (2, 3):
        store(os.path.join(tree, 'Storage', 'DOSDrivers', 'CD%d' % unit), cd_mount(unit))
    store(os.path.join(tree, 'Prefs', 'ahi.prefs'), ahi_prefs())
    device, reason = newer_ahi(a.ahi or os.path.join(os.path.dirname(a.update), AHI_ARCHIVE))
    if device:
        store(os.path.join(tree, 'Update', 'ahi.device'), device)
    print('ahi.device: %s' % ('6.7 will be installed' if device else
                              'stays 5.17, which drops a sample at every buffer (%s)' % reason))
    store(os.path.join(tree, 'tone.aiff'), tone())
    commands, reason = pc_commands(a.work)
    for name, data in (commands or {}).items():
        store(os.path.join(tree, name), data)
    print('PCGet, PCPut, PCDir: %s' % ('on the CD' if commands else 'not on the CD (%s)' % reason))
    half, reason = puh(a.work)
    if half:
        store(os.path.join(tree, 'C', 'puh.elf'), half)
    print("Paula's sound: %s" % ('on the CD' if half else 'not on the CD (%s)' % reason))
    speed, reason = speed_command(a.work)
    if speed:
        store(os.path.join(tree, 'C', 'Speed'), speed)
    print('Speed: %s' % ('on the CD' if speed else 'not on the CD (%s)' % reason))
    libraries, reason = built_libraries(a.build)
    for name, data in (libraries or {}).items():
        store(os.path.join(tree, name), data)
    print('3D and PowerPC libraries: %s' % ('on the CD' if libraries else 'not on the CD (%s)' % reason))

    if a.recipe:
        write_recipe(a, tree, unpacked, inner)
        shutil.rmtree(a.work)
        return

    if a.drawer:
        # The scripts name their files as CD0:NAME.
        name = os.path.basename(a.drawer)
        for script in ('install', 'S/Start-Network', 'S/Configure-Network'):
            path = os.path.join(tree, script)
            with open(path, encoding='latin-1', newline='') as f:
                text = f.read()
            with open(path, 'w', encoding='latin-1', newline='') as f:
                f.write(re.sub(r'CD0:(?=[A-Za-z])', 'CD0:%s/' % name, text))
        shutil.rmtree(a.drawer, ignore_errors=True)
        shutil.move(tree, a.drawer)
        shutil.rmtree(a.work)
        print('%s: the files of the setup CD' % a.drawer)
        return

    # Rock Ridge plus untranslated ISO names: the Amiga CD filesystem then
    # shows the long, mixed-case names as they are. The file mode matters:
    # the CD filesystem of AmigaOS 3.9 turns it into Amiga protection bits,
    # Copy keeps those, and a program copied from a CD of files with mode
    # 0644 is "not executable". That stopped the startup-sequence at
    # AmithlonSetup. (The CD's small Workbench ignores the mode.)
    tmp = a.output + '.tmp'
    if os.path.exists(tmp):
        os.unlink(tmp)
    subprocess.check_call([os.environ.get('XORRISO', 'xorriso'), '-as', 'mkisofs', '-quiet', '-R', '-U', '-V', 'AmithlonSetup',
                           '-file-mode', '0755', '-dir-mode', '0755', '-o', tmp, tree])
    os.replace(tmp, a.output)
    shutil.rmtree(a.work)
    print('%s: %d bytes' % (a.output, os.path.getsize(a.output)))


if __name__ == '__main__':
    main()
