#!/usr/bin/env python3
"""Make the GRUB boot programs of the stick, the CD and the installed disk.

    python3 mkgrub.py -o build/grub
    python3 mkgrub.py -o build/grub --grub-dir ~/tools/usr/lib/grub

GRUB is what starts Amithlon on every PC: on a BIOS PC, which has no other
way here, and on one with UEFI. This script writes files; it never installs
anything, and grub-install, which writes to disks, is not used:

    boot.img      block 0 of a disk for BIOS PCs: 440 bytes of code, which
                  loads core.img from block CORE_SECTOR on
    core.img      GRUB itself for that, with its own list of blocks filled
                  in, so that it has to lie at CORE_SECTOR and nowhere else
    cdboot.img    GRUB for a BIOS PC that starts from the CD (El Torito)
    cdhybrid.img  block 0 of the CD image for a BIOS PC that starts it from
                  a USB stick (xorriso fills in where cdboot.img is)
    bootx64.efi   GRUB for UEFI, from a disk
    cdx64.efi     the same from the CD image

A disk's GRUB finds its files on the first partition of the disk it was
started from. The CD's looks for the medium that has the file
/PCBOOT/amithlon/media-ID, because a BIOS or UEFI firmware names a CD, and the same
image on a stick, in too many ways.

Needs grub-mkimage and GRUB's modules for i386-pc and x86_64-efi (packages
grub-pc-bin and grub-efi-amd64-bin on Debian, grub on Arch). They may be of
another architecture than the host, and may be unpacked somewhere:
--grub-dir.
"""
import argparse
import os
import shutil
import struct
import subprocess
import sys

BLOCK = 512
CORE_SECTOR = 34            # right behind the GPT; mkusb.py puts the BIOS boot partition there
CORE_BLOCKS = 2048 - CORE_SECTOR
PREFIX = '/amithlon/grub'   # where grub.cfg is, on every medium
CD_TOP = '/PCBOOT'          # on the CD, all of that is in here: the AmigaOS XL CD has a drawer AMIthlon
GRUB_DIRS = ['/usr/lib/grub', '/usr/share/grub', '/usr/lib/grub2']
MODULES = ['part_gpt', 'part_msdos', 'fat', 'iso9660', 'normal', 'configfile', 'search', 'search_fs_file',
           'linux', 'video', 'gfxterm', 'test', 'true', 'echo', 'ls', 'cat', 'sleep', 'reboot', 'halt', 'minicmd',
           'all_video', 'chain', 'help', 'regexp', 'read', 'keystatus',
           'eval']
BIOS_MODULES = ['biosdisk', 'vbe', 'vga', 'video_bochs', 'video_cirrus']
EFI_MODULES = ['efi_gop', 'efi_uga', 'efifwsetup']


def find_grub(wanted=None):
    wanted = wanted or os.environ.get('GRUB_DIR')
    for path in [wanted] if wanted else GRUB_DIRS:
        if all(os.path.exists(os.path.join(path, target, 'normal.mod')) for target in ('i386-pc', 'x86_64-efi')):
            return path
    sys.exit('GRUB\'s modules for i386-pc and x86_64-efi were not found in %s; install them (Debian: '
             'grub-pc-bin and grub-efi-amd64-bin) or name their directory with --grub-dir'
             % (wanted or ', '.join(GRUB_DIRS)))


def mkimage(grub, target, output, extra, prefix, config=None):
    directory = os.path.join(grub, target)
    modules = [m for m in MODULES + extra if os.path.exists(os.path.join(directory, m + '.mod'))]
    command = [os.environ.get('GRUB_MKIMAGE', 'grub-mkimage'), '-d', directory, '-O', target + (
        '-eltorito' if output.endswith('cdboot.img') else ''), '-p', prefix, '-o', output]
    if config:
        command += ['-c', config]
    result = subprocess.run(command + modules, capture_output=True, text=True)
    if result.returncode:
        sys.exit('grub-mkimage failed:\n%s%s' % (result.stdout, result.stderr))


def bios_disk(grub, output):
    """boot.img and core.img with the block numbers in them that
    grub-bios-setup would write (util/setup.c in GRUB's source)."""
    core = os.path.join(output, 'core.img')
    mkimage(grub, 'i386-pc', core, BIOS_MODULES, '(,gpt1)' + PREFIX)
    with open(core, 'rb') as f:
        data = bytearray(f.read())
    data += bytes(-len(data) % BLOCK)
    blocks = len(data) // BLOCK
    if blocks > CORE_BLOCKS:
        sys.exit('GRUB for BIOS has %d blocks; there is room for %d' % (blocks, CORE_BLOCKS))
    # The last entry of its first block's list: from where, how many, to which segment.
    data[BLOCK - 12:BLOCK] = struct.pack('<QHH', CORE_SECTOR + 1, blocks - 1, 0x820)
    with open(core, 'wb') as f:
        f.write(data)
    with open(os.path.join(grub, 'i386-pc', 'boot.img'), 'rb') as f:
        boot = bytearray(f.read(BLOCK))
    if len(boot) != BLOCK or boot[0x66:0x68] not in (b'\xeb\x05', b'\x90\x90'):
        sys.exit('boot.img of this GRUB is not laid out as expected')
    struct.pack_into('<Q', boot, 0x5c, CORE_SECTOR)
    boot[0x66:0x68] = b'\x90\x90'       # for BIOSes that name the wrong drive, as grub-bios-setup does for a disk
    with open(os.path.join(output, 'boot.img'), 'wb') as f:
        f.write(boot[:440])


PREBUILT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'grub')     # in a kit (mkkit.py)
IMAGES = ['boot.img', 'core.img', 'bootx64.efi', 'cdboot.img', 'cdx64.efi', 'cdhybrid.img']


def build(output, grub=None, media_id=None):
    """The boot programs, in the directory `output`; with a media_id also
    the CD's. A media_id of '' makes the CD's programs look for any install
    CD, for a kit, whose user need not have GRUB."""
    os.makedirs(output, exist_ok=True)
    if not grub and not os.environ.get('GRUB_DIR') and all(
            os.path.exists(os.path.join(PREBUILT, name)) for name in IMAGES):
        for name in IMAGES:
            shutil.copyfile(os.path.join(PREBUILT, name), os.path.join(output, name))
        return output
    grub = find_grub(grub)
    bios_disk(grub, output)
    mkimage(grub, 'x86_64-efi', os.path.join(output, 'bootx64.efi'), EFI_MODULES, '(,gpt1)' + PREFIX)
    if media_id is not None:
        config = os.path.join(output, 'cd.cfg')
        with open(config, 'w') as f:
            f.write('search --no-floppy --set=root --file %s/amithlon/%s\n'
                    'set prefix=($root)%s\nconfigfile $prefix/grub.cfg\n' % (
                        CD_TOP, 'media-' + media_id if media_id else 'grub/medium.cfg', CD_TOP + PREFIX))
        mkimage(grub, 'i386-pc', os.path.join(output, 'cdboot.img'), BIOS_MODULES, PREFIX, config)
        mkimage(grub, 'x86_64-efi', os.path.join(output, 'cdx64.efi'), EFI_MODULES, PREFIX, config)
        with open(os.path.join(grub, 'i386-pc', 'boot_hybrid.img'), 'rb') as f, \
                open(os.path.join(output, 'cdhybrid.img'), 'wb') as g:
            g.write(f.read())
    return output


GRUB_CFG = """# The boot menu, made by mkgrub.py. It is the same file on every medium; what
# differs is in medium.cfg beside it. Do not change it: your own settings go
# into amithlon/boot.cfg, which is read here.
set medium='%(medium)s'
set disks='%(disks)s'
set extra=''
set installed=no
set top=''
set menu_timeout=%(timeout)d
set menu_entry=%(entry)s
set screen_mode=''
set kernel_options=''
if [ -f $prefix/medium.cfg ]; then source $prefix/medium.cfg; fi
if [ -n "$disks" ]; then set extra="amithlon.disk=$disks $extra"; fi
if [ -f $top/amithlon/boot.cfg ]; then source $top/amithlon/boot.cfg; fi
# A file written on Windows has a carriage return at the end of each line.
for name in menu_timeout menu_entry screen_mode kernel_options; do
    eval "set value=\\"\\$$name\\""
    if regexp --set=1:value "^(.*)[[:cntrl:]]+\\$" "$value"; then eval "set $name=\\"\\$value\\""; fi
done
set default="$menu_entry"
set timeout="$menu_timeout"
if [ "$grub_platform" = pc ]; then
    # Linux gets the picture as GRUB leaves it: 32 bits a pixel, in the
    # resolution the monitor asks for, or the one of boot.cfg.
    set screen_line=''
    if [ -n "$screen_mode" ]; then
        set gfxpayload="${screen_mode}x32,auto,1024x768x32,800x600x32"
    else
        set gfxpayload="auto,1024x768x32,800x600x32"
    fi
else
    set gfxpayload=keep
    if [ -n "$screen_mode" ]; then set screen_line="video=efifb:$screen_mode"; else set screen_line=''; fi
fi
"""

GRUB_ENTRY = """menuentry %(title)s --id %(id)s {
%(before)s    echo 'Loading Linux ...'
    linux $top/amithlon/vmlinuz %(options)s
    echo 'Loading the start image ...'
    initrd $top/amithlon/initramfs.cpio.gz
}
"""

BOOT_CFG = """# How Amithlon starts from this disk. The boot menu reads this file, on a PC
# with a BIOS as with UEFI. Change it with any editor, or with the entry
# "Settings" in the boot menu. Take the # away in front of a line to use it.
# If this file has a mistake in it, the menu starts as if it were not there,
# and its entry "careful" never uses it.

# Seconds the menu waits before Amithlon starts by itself; -1 waits for ever.
#menu_timeout=3

# What starts by itself: amithlon, live, verbose, nogpu, careful, ...
#menu_entry=amithlon

# The screen's resolution, if the one it comes up with is wrong.
#screen_mode=1280x1024

# Options for Linux itself, between the quotes. (Those that begin with
# amithlon. can go into options.txt beside this file.)
#kernel_options="processor.max_cstate=9 loglevel=7"
"""


def quoted(options):
    """Kernel options for a line of grub.cfg: each word in quotes, but for
    those with one of the menu's own variables."""
    return ' '.join(word if '$' in word else "'%s'" % word.replace("'", "'\\\\''") for word in options.split())


def menu(entries, medium, disks, timeout=3, default='amithlon', chain=None):
    """grub.cfg. `entries` is a list of (id, title, options, own settings
    too?, condition or None); `chain` names an EFI program to offer as well."""
    text = GRUB_CFG % {'medium': medium, 'disks': disks, 'timeout': timeout, 'entry': default}
    for ident, title, options, settings, condition in entries:
        # Of an option given twice the last one counts, so the disk's own
        # ($extra) come before those of the entry.
        line = ('$extra ' if settings else '') + quoted(options) + (
            ' $screen_line $kernel_options' if settings else '')
        entry = GRUB_ENTRY % {
            'title': "'%s'" % title.replace("'", "'\\''"), 'id': ident, 'options': line,
            'before': '' if settings else '    if [ "$grub_platform" = pc ]; then set gfxpayload=1024x768x32,800x600x32; fi\n'}
        text += '\n' + ('if %s; then\n%sfi\n' % (condition, entry) if condition else entry)
    if chain:
        text += ('\nif [ "$grub_platform" = efi -a -f %s ]; then\nmenuentry \'Amithlon, by the other boot program '
                 '(systemd-boot\'\\\'\'s, if none of these starts)\' --id other {\n    chainloader %s\n}\nfi\n' % (chain, chain))
    return text


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    p.add_argument('-o', '--output', default=os.path.join('build', 'grub'), help='directory (default %(default)s)')
    p.add_argument('--grub-dir', help='the directory with GRUB\'s i386-pc and x86_64-efi')
    p.add_argument('--media-id', help='also make the CD\'s programs, for a medium with this ID')
    a = p.parse_args()
    build(a.output, a.grub_dir, a.media_id)
    for name in sorted(os.listdir(a.output)):
        print('%8d  %s' % (os.path.getsize(os.path.join(a.output, name)), os.path.join(a.output, name)))


if __name__ == '__main__':
    main()
