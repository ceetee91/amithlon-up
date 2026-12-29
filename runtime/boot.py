#!/usr/bin/env python3
"""Boot Amithlon on a modern Linux kernel inside QEMU.

By default a window opens and the machine runs until you close it. With
--shots the machine runs headless, saves screenshots at the given seconds
after power-on and then stops; this is the smoke test.

The Amiga boots from disk/os39.hdf, the AmigaOS 3.9 that mkos39.py
installs, if that file exists, and otherwise from disk/boot.hdf, the small
Workbench of the CD. --live asks for the small Workbench, --disk for any
other image.

There are two virtual machines. --machine pc, the default, is QEMU's plain
PC, which is handed the kernel directly. --machine hw stands in for a real
current PC: it has UEFI firmware and starts from the image of a USB stick
that mkusb.py builds, the way a real machine would; docs/REAL_HARDWARE.md.
"""
import argparse
import fcntl
import gzip
import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import time

import mkdisk
import mkinitramfs
import mkusb
import safety

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

# UEFI firmware for --machine hw: the OVMF build of the edk2 project, as
# distributions package it. The first file is the firmware itself, the
# second the template of its settings memory.
OVMF = [('/usr/share/edk2/x64/OVMF_CODE.4m.fd', '/usr/share/edk2/x64/OVMF_VARS.4m.fd'),
        ('/usr/share/edk2-ovmf/x64/OVMF_CODE.4m.fd', '/usr/share/edk2-ovmf/x64/OVMF_VARS.4m.fd'),
        ('/usr/share/OVMF/OVMF_CODE_4M.fd', '/usr/share/OVMF/OVMF_VARS_4M.fd'),
        ('/usr/share/OVMF/OVMF_CODE.fd', '/usr/share/OVMF/OVMF_VARS.fd'),
        ('/usr/share/edk2/ovmf/OVMF_CODE.fd', '/usr/share/edk2/ovmf/OVMF_VARS.fd')]

# The memmap reservations keep Linux out of the physical ranges that the
# emulator maps through /dev/mem at fixed addresses: Amiga chip memory, the
# shared configuration page, "slow" memory, the ROM area and, at 256 MiB,
# the 64 MiB pool that becomes Amiga fast memory. docs/ARCHITECTURE.md
# explains each one. "crusoe" is an option of the emulator itself: it makes
# the emulator wait for the first timer signals of its start in a loop, where
# it would otherwise wait in a way that misses a signal that is already there
# (EMULATOR_IDLE in mkusb.py has the whole story).
# The four ranges from 1 MiB up must agree with include/memory_map.h.
# loglevel=4 keeps the kernel's own boot messages out of the serial log, so
# that it shows what the init stages and the emulator did; warnings and
# errors still appear. For everything, add --append loglevel=7.
APPEND = ' '.join([
    'console=ttyS0 rdinit=/init nokaslr panic=-1 loglevel=4',
    'memmap=512K$0', 'memmap=4K$0x81000', 'memmap=64K$0x90000',
    'memmap=11200K$1M', 'memmap=1536K$0xc00000', 'memmap=1M$0xf00000',
    'memmap=64M$256M',
    'console_level=4 ' + mkusb.EMULATOR_IDLE,
])

# Keyboard and mouse, three ways (docs/INPUT.md):
#   ps2         the emulator drives the PS/2 controller itself, as on the
#               original; Linux is told to leave the controller's two ports
#               alone.
#   bridge      Linux drives the devices, here a USB keyboard and a USB
#               mouse, and amithlon_ps2 presents them to the emulator as a
#               PS/2 controller.
#   bridge-ps2  the same, with the machine's own PS/2 keyboard and mouse:
#               Linux's drivers have the real controller and the emulator
#               talks to the one amithlon_ps2 plays. This is a laptop with
#               its internal keyboard. No USB devices, so that what is
#               typed (drive.py) can only arrive through the PS/2 keyboard.
# "amithlon.input=" is given in every case because on the hw machine these
# options follow the stick's own, which say "bridge"; the last one counts.
# psmouse.proto=imps is on the stick's line too (mkusb.py): a PS/2 touchpad
# is to behave as the mouse it also is.
INPUT_APPEND = {'ps2': 'amithlon.input=ps2 i8042.nokbd=1 i8042.noaux=1',
                'bridge': 'amithlon.input=bridge psmouse.proto=imps',
                'bridge-ps2': 'amithlon.input=bridge psmouse.proto=imps'}
# A real keyboard cannot send two bytes less than a millisecond apart, and
# the emulator loses a key when that happens; QEMU's keyboard can, after
# any hiccup of the host, unless it is told to keep that gap.
THROTTLE = ['-global', 'i8042.kbd-throttle=on']
INPUT_QEMU = {
    'ps2': THROTTLE,
    'bridge': ['-usb', '-device', 'usb-kbd', '-device', 'usb-mouse'],
    'bridge-ps2': THROTTLE,
}


# The sound cards of --sound-card: the QEMU devices of each, which all play
# through the audio backend named "snd". The HD Audio models are a
# controller (the one of the ICH6 chipset, or of the ICH9 that the q35
# machine is built around) and a codec on its bus. The USB device needs a
# USB controller: the hw machine has one, the pc machine gets one.
SOUND_CARDS = {
    'ac97': ['-device', 'AC97,audiodev=snd'],
    'hda': ['-device', 'intel-hda,id=hda', '-device', 'hda-duplex,bus=hda.0,audiodev=snd'],
    'hda-output': ['-device', 'intel-hda,id=hda', '-device', 'hda-output,bus=hda.0,audiodev=snd'],
    'hda-micro': ['-device', 'intel-hda,id=hda', '-device', 'hda-micro,bus=hda.0,audiodev=snd'],
    'ich9-hda': ['-device', 'ich9-intel-hda,id=hda', '-device', 'hda-duplex,bus=hda.0,audiodev=snd'],
    'usb': ['-device', 'usb-audio,audiodev=snd'],
    # Only the audio backend: for cards given with --qemu, with audiodev=snd.
    'none': [],
}


def sound_argv(a):
    """The QEMU arguments of --sound and --sound-card."""
    if not a.sound:
        if a.sound_card:
            sys.exit('--sound-card needs --sound BACKEND, the QEMU audio backend the card plays through')
        return []
    card = a.sound_card or ('ich9-hda' if a.machine == 'hw' else 'ac97')
    argv = ['-audiodev', a.sound + ',id=snd']
    if card == 'usb' and a.machine == 'pc' and a.input != 'bridge':
        argv += ['-usb']        # --input bridge has added the controller already
    return argv + SOUND_CARDS[card]


# The emulator holds the rate of the processor's time-stamp counter in 32
# bits, as hertz: docs/CPU_FREQUENCY_LIMIT.md.
COUNTER_LIMIT_KHZ = 0xffffffff // 1000

KVM_CREATE_VM, KVM_CHECK_EXTENSION, KVM_CREATE_VCPU, KVM_GET_TSC_KHZ = 0xae01, 0xae03, 0xae41, 0xaea3
KVM_CAP_TSC_CONTROL = 60


def host_counter():
    """The rate of this machine's time-stamp counter in kHz, and whether its
    processor can give a guest a counter of another rate (TSC scaling), both
    as KVM reports them: the rate is the one KVM gives a guest that asks for
    nothing else. (None, False) if KVM cannot be asked."""
    try:
        kvm = os.open('/dev/kvm', os.O_RDWR | os.O_CLOEXEC)
    except OSError:
        return None, False
    vm = vcpu = -1
    try:
        scaling = fcntl.ioctl(kvm, KVM_CHECK_EXTENSION, KVM_CAP_TSC_CONTROL) > 0
        vm = fcntl.ioctl(kvm, KVM_CREATE_VM, 0)
        vcpu = fcntl.ioctl(vm, KVM_CREATE_VCPU, 0)
        return fcntl.ioctl(vcpu, KVM_GET_TSC_KHZ), scaling
    except OSError:
        return None, False
    finally:
        for fd in (vcpu, vm, kvm):
            if fd >= 0:
                os.close(fd)


def counter(a):
    """The -cpu model, with a rate for the guest's time-stamp counter if
    --tsc-hz comes to one.

    Only a processor with TSC scaling can give a guest a counter of another
    rate than its own, and QEMU refuses to start if asked for one without
    it. (KVM has a way without the hardware, for a faster counter only,
    which QEMU does not use; made to use it, QEMU 11.1 on Linux 7.2 gave
    the guest a counter at the host's rate all the same.)
    """
    model = a.cpu or ('host' if a.accel == 'kvm' else 'max')
    if a.tsc_hz == 'host' or (a.accel != 'kvm' and a.tsc_hz == 'auto'):
        return model
    if a.accel != 'kvm':
        sys.exit('--tsc-hz needs KVM: under --accel tcg the guest reads the host\'s counter.')
    host_khz, scaling = host_counter()
    if a.tsc_hz == 'auto':
        if not host_khz or host_khz <= COUNTER_LIMIT_KHZ:
            return model
        if not scaling:
            print('The time-stamp counter of this machine runs at %d kHz, more than the emulator '
                  'can hold, and the processor cannot give the guest a slower one: the guest will '
                  'scale it itself, by trapping RDTSC.' % host_khz, file=sys.stderr)
            return model
        hz = host_khz * 1000 // 2
        print('The time-stamp counter of this machine runs at %d kHz, more than the emulator can '
              'hold: the guest gets one at half that rate.' % host_khz, file=sys.stderr)
        return '%s,tsc-frequency=%d' % (model, hz)
    if not scaling:
        sys.exit('This processor has no TSC scaling: KVM cannot give a guest another counter than '
                 'its own, which runs at %s kHz.' % host_khz)
    return '%s,tsc-frequency=%d' % (model, int(a.tsc_hz))


# The clock chip of the virtual machine: QEMU's -rtc base=. It keeps UTC, as
# that of a real PC does unless Windows set it, and the guest is given this
# machine's time zone to make the Amiga's local time of it (mkusb.py,
# zone_rule). Until 2026-10-13 the chip was run on local time instead,
# which hid that a real PC showed the Amiga UTC.
RTC_BASE = {'utc': 'utc', 'local': 'localtime'}


def clock_append(a):
    """The kernel options of --timezone and --rtc, for the pc machine; the
    hw machine has them on its stick."""
    return 'amithlon.timezone=' + mkusb.zone_rule(a.timezone) + (' amithlon.rtc=local' if a.rtc == 'local' else '')


# What boot.py, drive.py and regress.py start when --cpus is not given. Two,
# not one, because a real machine has several and that is the case to keep
# tested; docs/MULTI_CPU.md.
DEFAULT_CPUS = 2


def qmp(sock, reader, command, **arguments):
    sock.sendall((json.dumps({'execute': command, 'arguments': arguments}) + '\n').encode())
    while True:
        reply = json.loads(reader.readline())
        if 'return' in reply or 'error' in reply:
            return reply


LIVE_DISK = os.path.join(HERE, 'disk', 'boot.hdf')
INSTALLED_DISK = os.path.join(HERE, 'disk', 'os39.hdf')


def parser(description):
    p = argparse.ArgumentParser(description=description)
    p.add_argument('--initrd', default=os.path.join(HERE, 'build', 'initramfs.cpio.gz'))
    p.add_argument('--kernel',
                   help='kernel the modules in the initramfs were built for: a bzImage, or an '
                        'uncompressed vmlinux with the PVH entry point. Default: the one '
                        '"make initramfs" recorded in INITRD.kernel')
    p.add_argument('--firmware', choices=['uefi', 'bios'], default='uefi',
                   help='the firmware of --machine hw: uefi (default), or bios, a PC of before that')
    p.add_argument('--boot-iso', metavar='cd|usb:FILE',
                   help='--machine hw: start from this image of mkiso.py, as a disc in the CD-ROM drive '
                        'or as a USB stick, in place of the stick of mkusb.py')
    p.add_argument('--boot-from', choices=['medium', 'disk'], default='medium',
                   help='--machine hw: disk leaves the stick out, and the first --target-disk is started')
    p.add_argument('--serial-socket', metavar='PATH',
                   help='the serial line is this Unix socket as well as OUT/serial.log, to answer on it')
    p.add_argument('--target-disk', action='append', default=[], metavar='BUS:FILE',
                   help='--machine hw: a hard disk made of this image file, on sata, nvme or usb; may be '
                        'repeated')
    p.add_argument('--iso', default=os.path.join(ROOT, 'AmigaOS XL', 'AmigaOS XL.iso'),
                   help='ISO presented read-only as the Amiga CD0: drive')
    p.add_argument('--accel', choices=['kvm', 'tcg'],
                   default='kvm' if os.access('/dev/kvm', os.R_OK | os.W_OK) else 'tcg')
    p.add_argument('--machine', choices=['pc', 'hw'], default='pc',
                   help='pc: QEMU\'s default PC with SeaBIOS, the kernel handed over with '
                        '-kernel, virtio disks, PS/2 keyboard and mouse (default). hw: what a '
                        'current real PC looks like, as far as QEMU can: the q35 machine with '
                        'UEFI firmware, started from a USB stick image built by mkusb.py that '
                        'holds the Amiga disks as files, a USB keyboard and mouse on xHCI and '
                        'no PS/2 controller, the CD-ROM drive on AHCI, the firmware\'s '
                        'framebuffer as the only display, 4 GiB of RAM, no virtio')
    p.add_argument('--memory', help='guest RAM in MiB (default: 512 for pc, 4096 for hw)')
    p.add_argument('--pool', type=int, metavar='MIB',
                   help='pc: the Amiga\'s fast memory is a pool of this size that amithlon_compat '
                        'allocates from Linux, as on a stick, instead of the 64 MiB reserved at '
                        'boot (programs such as Creative Minds\' demos want 64 MiB free); leave '
                        'room for Linux in --memory')
    p.add_argument('--stick', help='hw: start this stick image as it is (e.g. '
                                   'build/amithlon-usb.img) and leave it as the machine leaves '
                                   'it. Default: a stick is built in OUT from --disk, --image '
                                   'and the built kernel and initramfs, and the two Amiga '
                                   'disks are copied back out of it when QEMU ends')
    p.add_argument('--keep-stick', action='store_true',
                   help='hw: leave OUT/stick.img there after the run (it is as large as the '
                        'Amiga disks together)')
    p.add_argument('--entry', default='amithlon', metavar='NAME',
                   help='hw: the menu entry of the stick that starts, as for mkusb.py --entry: '
                        'amithlon (the normal one, default), careful, nogpu, verbose, ...')
    p.add_argument('--stick-options', action='append', default=[], metavar='OPTIONS',
                   help='hw: options written into amithlon/options.txt on the stick, which /init '
                        'adds to the command line (mkusb.py --options); may be repeated')
    p.add_argument('--cd', choices=['drive', 'usb', 'image', 'none'], default='drive',
                   help='where the ISO is. drive (default): in the machine\'s own CD-ROM drive, '
                        'on IDE for pc and on AHCI for hw. usb: in a USB CD-ROM drive, which is '
                        'what a current PC is given, and whose QEMU model knows SCSI commands '
                        'that the other does not (MODE SELECT, for one). image, hw only: it is '
                        'the file amithlon/cd.iso on the stick. none: there is no CD-ROM drive. '
                        'To QEMU\'s monitor the disc is "cd": "eject -f cd", "change cd FILE", and '
                        'the USB drive is the device "cdusbdrive", serial number AMITHLONCD1: "device_del cdusbdrive"')
    p.add_argument('--screen', default='1280x1024', metavar='WxH',
                   help='hw: the resolution the firmware starts the screen in, which is the '
                        'one it keeps (default %(default)s)')
    p.add_argument('--cpus', type=int, default=DEFAULT_CPUS, metavar='N',
                   help='number of virtual CPUs (default %(default)s). The emulator and its '
                        'threads all run on one of them; Linux uses the others for the '
                        'display, the CD-ROM, sound and network')
    p.add_argument('--cpu', metavar='MODEL',
                   help='the processor QEMU shows the guest (its -cpu model). Default: the '
                        'host\'s own with KVM, "max" without. Under KVM a model only hides what '
                        'the processor reports: an instruction the host has still runs, except '
                        'that without AVX in the model no AVX or AVX2 instruction does. '
                        'Westmere (2010, no AVX) shows a program that uses them without asking; '
                        'the Wi-Fi tests of regress.py use it')
    p.add_argument('--disk', default=LIVE_DISK,
                   help='Amiga boot disk image, kept between runs. Default: disk/boot.hdf, created '
                        'from the original on first use; boot.py itself takes disk/os39.hdf if '
                        'there is one')
    p.add_argument('--no-disk', action='store_true',
                   help='boot from the copy inside the initramfs; changes are lost at power-off')
    p.add_argument('--image', default=os.path.join(HERE, 'disk', 'work.hdf'),
                   help='second Amiga disk; created empty (1 GiB, partition DH1) on first use')
    p.add_argument('--no-image', action='store_true', help='do not attach a second disk')
    p.add_argument('--ide', help='Amiga disk image presented to the emulator as IDE drive hda')
    p.add_argument('--exchange', metavar='DIRECTORY',
                   help='exchange the files of this directory with the Amiga through a FAT volume '
                        'that AmigaOS has as PC0:, as a real stick\'s second partition is '
                        '(docs/REAL_HARDWARE.md). The volume is made for the run with the '
                        'directory\'s files on it, and when QEMU has ended the directory is made '
                        'what the volume then holds. pc: a disk of its own, given to the Amiga '
                        'with amithlon.disk=. hw: the second partition of the stick')
    p.add_argument('--exchange-size', type=int, default=0, metavar='MIB',
                   help='the size of that volume, as mkusb.py --exchange-size; at least what holds '
                        'the directory\'s files twice over, which is also the default')
    p.add_argument('--shared', metavar='DIRECTORY',
                   help='the same for the files that PCGet and PCPut move, after the setup CD\'s '
                        'install: on the hw machine they are in amithlon/shared on the stick, on '
                        'the pc machine on a FAT disk of their own')
    p.add_argument('--sound', metavar='BACKEND',
                   help='add a sound card that plays through this QEMU audio backend, '
                        'e.g. sdl, pipewire, or wav,path=FILE to record what the Amiga plays')
    p.add_argument('--sound-card', choices=sorted(SOUND_CARDS), metavar='MODEL',
                   help='the sound card that --sound adds: %s. Default: ac97 for --machine pc, '
                        'ich9-hda for --machine hw. ac97 is the card the port was developed '
                        'with and that no PC has had for fifteen years; the hda models are HD '
                        'Audio controllers with one of QEMU\'s three codecs (duplex: line out '
                        'and line in; output: line out only; micro: speaker and microphone); '
                        'usb is a USB sound device that plays at 48000 Hz only; none adds '
                        'no card, for cards given with --qemu (audiodev=snd)'
                        % ', '.join(sorted(SOUND_CARDS)))
    p.add_argument('--net', action='store_true',
                   help='add a network card (e1000) on QEMU user-mode networking; the Amiga '
                        'gets its address from QEMU\'s DHCP server')
    p.add_argument('--subnet', metavar='NET/BITS',
                   help='the network of QEMU user-mode networking (default 10.0.2.0/24), e.g. '
                        '192.168.76.0/24: QEMU is then the gateway at .2 and the name server at '
                        '.3 of that network, and its DHCP server hands out .15')
    p.add_argument('--ne2k', action='store_true',
                   help='add an NE2000 PCI card on QEMU user-mode networking and leave it to '
                        'the Amiga: Linux loads no driver for it, AmigaOS drives it itself '
                        'with powerne2k.device (Amithlon\'s direct PCI access)')
    p.add_argument('--wifi-ssid', default='', metavar='NAME',
                   help='the wireless network the Linux side is to join, with --wifi-password its '
                        'passphrase: they become amithlon/wifi.txt, as on a stick (mkusb.py). No '
                        'virtual machine has a wireless card; this is for the test image of "make '
                        'rig" (--initrd build/initramfs-wifirig.cpio.gz --append '
                        'amithlon.wifi_rig=wpa2), which makes one of software, with an access '
                        'point in front of --net\'s network card (userspace/wifi_rig.c)')
    p.add_argument('--wifi-password', default='', metavar='TEXT', help='see --wifi-ssid')
    p.add_argument('--input', choices=sorted(INPUT_QEMU),
                   help='ps2: the emulator drives QEMU\'s PS/2 keyboard and mouse itself (default '
                        'for --machine pc). bridge: a USB keyboard and mouse, driven by Linux and '
                        'presented to the emulator as PS/2 devices (default for --machine hw, '
                        'which then has no PS/2 controller). bridge-ps2: the PS/2 keyboard and '
                        'mouse, driven by Linux and presented the same way, as a laptop\'s '
                        'internal keyboard is; no USB keyboard or mouse')
    p.add_argument('--tsc-hz', default='auto', metavar='HZ',
                   help='with KVM, the rate of the guest\'s time-stamp counter. auto (default): '
                        'the host\'s, unless that is more than the 4294967295 Hz the emulator can '
                        'hold and the processor can scale a guest\'s counter; then half the '
                        'host\'s. host: always the host\'s. A number of hertz: that rate, for '
                        'tests, on a processor that can scale a guest\'s counter')
    p.add_argument('--timezone', metavar='ZONE',
                   help='the time zone of the Amiga\'s clock, as for mkusb.py: a name like '
                        'Europe/Madrid, a rule like CET-1CEST,M3.5.0,M10.5.0/3, or utc (default: '
                        'this machine\'s zone, so that the Amiga shows the time of this machine)')
    p.add_argument('--rtc', choices=sorted(RTC_BASE), default='utc',
                   help='what the clock chip of the virtual machine keeps: utc (default), as on a '
                        'PC that runs Linux, or local, the local time of this machine, as on a PC '
                        'that also runs Windows; the guest is told (amithlon.rtc=local)')
    p.add_argument('--append', action='append', default=[], metavar='OPTIONS',
                   help='extra kernel command line options; may be repeated')
    p.add_argument('--qemu', action='append', default=[], metavar='ARG',
                   help='extra QEMU argument; repeat for each one, e.g. --qemu=-nic --qemu=user')
    p.add_argument('--out', default=os.path.join(HERE, 'build', 'run'),
                   help='directory for serial.log and screenshots')
    return p


def kernel_image(a):
    if a.kernel:
        return a.kernel
    recorded = a.initrd + '.kernel'
    if not os.path.exists(recorded):
        sys.exit('%s is missing: run "make initramfs", or pass --kernel' % recorded)
    with open(recorded) as f:
        return f.read().strip()


def firmware(a):
    """The two pflash drives of UEFI firmware. The settings memory is a
    fresh copy for every run, so that nothing a run does to the boot order
    is carried into the next."""
    for code, settings in OVMF:
        if os.path.exists(code) and os.path.exists(settings):
            copy = os.path.join(a.out, 'OVMF_VARS.fd')
            shutil.copyfile(settings, copy + '.tmp')
            os.replace(copy + '.tmp', copy)
            return ['-drive', 'if=pflash,format=raw,unit=0,readonly=on,file=' + code,
                    '-drive', 'if=pflash,format=raw,unit=1,file=' + copy]
    sys.exit('no UEFI firmware (OVMF) found; looked for %s' % ', '.join(c for c, _ in OVMF))


def stick_image(a):
    """Builds the USB stick of this run in OUT, from the same Amiga disks
    the pc machine would get as virtio disks."""
    if a.stick:
        return a.stick
    append = ' '.join(a.append)
    if a.input != 'bridge':
        append = INPUT_APPEND[a.input] + ' ' + append
    if a.ne2k:
        # The card is kept away from Linux's ne2k-pci driver (userspace/pci_init.c).
        append += ' amithlon_pci.claim=10ec:8029'
    options = mkusb.parser().parse_args([
        '-o', os.path.join(a.out, 'stick.img'), '--initrd', a.initrd, '--kernel', kernel_image(a),
        '--work-size', '0', '--timeout', '0', '--hold', '0', '--append=' + append.strip(),
        # No virtual machine has a card that firmware could be for.
        '--firmware-dir', 'none', '--wifi-ssid', a.wifi_ssid, '--wifi-password', a.wifi_password,
        '--exchange-size', str(volume_size(a.exchange, a.exchange_size) if a.exchange else 0),
        # The screen of the hw machine is what --screen gives the firmware.
        '--rtc', a.rtc, '--screen-mode', 'firmware', '--entry', a.entry] +
        ['--options=' + options for options in a.stick_options] +
        (['--timezone', a.timezone] if a.timezone else []))
    options.exchange_files = a.exchange
    options.shared_files = a.shared
    if not a.no_disk:
        ensure_boot_disk(a)
        options.disk = a.disk
    if not a.no_image:
        ensure_work_disk(a)
        options.image = a.image
    if a.cd == 'image':
        options.iso = a.iso
    mkusb.build(options)
    return options.output


def volume_size(directory, wanted=0):
    """MiB for a FAT volume that holds the directory's files twice over, or
    `wanted` if that is more."""
    content = sum(os.path.getsize(os.path.join(where, name))
                  for where, _, names in os.walk(directory) for name in names)
    return max(96, 72 + 2 * content // (1 << 20), wanted)


def fat_argv(a, role, directory):
    """pc: a FAT volume for the run, with the directory's files on it, as a
    virtio disk whose serial number says what it is for."""
    size = volume_size(directory, a.exchange_size if role == 'exchange' else 0)
    image = os.path.join(a.out, role + '.img')
    if os.path.exists(image):
        os.unlink(image)
    with open(image, 'wb') as f:
        f.truncate(size << 20)
    if role == 'exchange':
        mkdisk.fat_volume(image, 0, size << 20, mkusb.EXCHANGE_NAME,
                          os.path.join(HERE, 'payload', 'uaefiles', 'diskfile_haage'),
                          os.path.join(HERE, 'payload', 'uaefiles', 'fat95'))
    else:
        mkusb.run(['mkfs.vfat', '-F', '32', '-n', 'SHARED', image])
    for name in sorted(os.listdir(directory)):
        mkusb.run(['mcopy', '-s', '-i', image, os.path.join(directory, name), '::'],
                  env=dict(os.environ, MTOOLS_SKIP_CHECK='1'))
    return virtio_disk(image, role)


def copy_back(a):
    """After the run: the disks and the exchanged files as the machine left
    them."""
    stick_copy_back(a)
    for role, directory in (('exchange', a.exchange), ('shared', a.shared)):
        image = os.path.join(a.out, role + '.img')
        if directory and a.machine == 'pc' and os.path.exists(image):
            mkusb.extract_tree(image, 0, '', directory)
            os.unlink(image)


def stick_copy_back(a):
    """After the run: what AmigaOS wrote to its disks is in the stick image.
    Bring it back to the files the disks came from, and the log with it."""
    image = os.path.join(a.out, 'stick.img')
    if a.machine != 'hw' or a.stick or a.boot_iso or a.boot_from == 'disk' or not os.path.exists(image):
        return
    if a.exchange:
        mkusb.extract_tree(image, mkusb.exchange_offset(image), '', a.exchange)
    if a.shared:
        mkusb.extract_tree(image, mkusb.PARTITION_START, 'amithlon/shared', a.shared)
    if not a.no_disk:
        mkusb.extract(image, 'amithlon/boot.hdf', a.disk)
    if not a.no_image:
        mkusb.extract(image, 'amithlon/work.hdf', a.image)
    try:
        mkusb.extract(image, 'amithlon/log.txt', os.path.join(a.out, 'log.txt'))
    except SystemExit:
        pass        # the machine did not get as far as writing one
    if not a.keep_stick:
        os.unlink(image)


def initrd_with_wifi(a):
    """The pc machine has no stick that amithlon/wifi.txt could be on. The
    file is given to it in a second archive behind the initramfs, which the
    kernel unpacks over the first: it then stands in the empty directory
    that the stick would be mounted on."""
    if not a.wifi_ssid:
        return a.initrd
    text = (mkusb.WIFI % (a.wifi_ssid, a.wifi_password, '')).replace('\n', '\r\n').encode()
    extra = mkinitramfs.newc([('medium/amithlon', mkinitramfs.DIR | 0o755, b'', (0, 0)),
                              ('medium/amithlon/wifi.txt', mkinitramfs.FILE | 0o600, text, (0, 0))])
    path = os.path.join(a.out, 'initramfs-with-wifi.cpio.gz')
    # Compressed like the first: an archive that is not must begin at a
    # multiple of four bytes, which the end of the first is not.
    with open(a.initrd, 'rb') as f:
        data = f.read() + gzip.compress(extra, mtime=0)
    with open(path + '.tmp', 'wb') as f:
        f.write(data)
    os.replace(path + '.tmp', path)
    return path


def ensure_boot_disk(a):
    if not os.path.exists(a.disk):
        os.makedirs(os.path.dirname(a.disk), exist_ok=True)
        shutil.copyfile(os.path.join(HERE, 'payload', 'uaefiles', 'diskfile_haage'), a.disk + '.tmp')
        os.replace(a.disk + '.tmp', a.disk)


def ensure_work_disk(a):
    if not os.path.exists(a.image):
        os.makedirs(os.path.dirname(a.image), exist_ok=True)
        subprocess.check_call([sys.executable, os.path.join(HERE, 'mkdisk.py'), a.image,
                               '--size', '1024', '--name', 'DH1'])


def user_network(a):
    """What --subnet adds to the options of QEMU's user-mode network."""
    return ',net=' + a.subnet if a.subnet else ''


def cd_argv(a, own_drive, usb_bus):
    """The CD-ROM drive of --cd, with the ISO as the disc named "cd"."""
    if a.cd in ('none', 'image'):
        return []
    if not os.path.exists(a.iso):
        sys.exit('%s is missing: name the CD image with --iso, or start without a CD-ROM '
                 'drive with --cd none' % a.iso)
    argv = ['-drive', 'if=none,id=cd,media=cdrom,readonly=on,format=raw,file=' + a.iso]
    if a.cd == 'usb':
        # -nodefaults: without a CD-ROM drive of its own kind QEMU gives the
        # machine an empty one, and the Amiga is to have one drive, this one.
        # That takes the pc machine's graphics card with it.
        argv += ['-nodefaults'] + ([] if usb_bus else ['-vga', 'std', '-device', 'qemu-xhci,id=cdusb'])
        return argv + ['-device', 'usb-storage,bus=%s,drive=cd,id=cdusbdrive,serial=AMITHLONCD1' % (usb_bus or 'cdusb.0')]
    return argv + ['-device', own_drive]


def hw_argv(a):
    """The machine that stands in for a real PC. Everything the kernel is
    told is on the stick (mkusb.py); nothing is passed from here."""
    if a.ide:
        sys.exit('--ide does not apply to --machine hw: its disks are files on the stick')
    width, _, height = a.screen.partition('x')
    # With USB input the machine has no PS/2 controller at all, like a
    # current desktop PC; with the other two kinds it has one, like a laptop.
    usb_input = a.input == 'bridge'
    argv = ['qemu-system-x86_64', '-machine', 'q35,i8042=off' if usb_input else 'q35', '-accel', a.accel,
            '-cpu', a.cpu_model, '-smp', str(a.cpus),
            '-m', a.memory or '4096', '-no-reboot', '-monitor', 'none',
            '-rtc', 'base=' + RTC_BASE[a.rtc],
            ] + serial_argv(a)
    argv += firmware(a) if a.firmware == 'uefi' else []
    # The firmware takes the resolution from the monitor data of the card
    # and Linux keeps what the firmware set (simpledrm). The card's 16 MB of
    # memory hold a picture of up to 2560x1440; a larger one needs more.
    card = 'VGA,xres=%d,yres=%d' % (int(width), int(height))
    if int(width) * int(height) * 4 > 16 << 20:
        card += ',vgamem_mb=64'
    argv += ['-vga', 'none', '-device', card]
    argv += ['-device', 'qemu-xhci,id=xhci',
             ] + boot_medium_argv(a) + target_disk_argv(a)
    argv += ['-device', 'usb-kbd,bus=xhci.0', '-device', 'usb-mouse,bus=xhci.0'] if usb_input else THROTTLE
    argv += cd_argv(a, 'ide-cd,drive=cd,bus=ide.1', 'xhci.0')
    if a.net:
        argv += ['-nic', 'user,model=e1000e' + user_network(a)]
    if a.ne2k:
        argv += ['-netdev', 'user,id=amiga' + user_network(a), '-device', 'ne2k_pci,netdev=amiga']
    if not a.net and not a.ne2k and '-nic' not in a.qemu and '-netdev' not in a.qemu:
        argv += ['-nic', 'none']
    return argv + sound_argv(a) + a.qemu


def serial_argv(a):
    log = os.path.join(a.out, 'serial.log')
    if not a.serial_socket:
        return ['-serial', 'file:' + log]
    return ['-chardev', 'socket,id=line,path=%s,server=on,wait=off,logfile=%s' % (a.serial_socket, log),
            '-serial', 'chardev:line']


def boot_medium_argv(a):
    """What the hw machine starts from: the stick; with --boot-iso the image
    of mkiso.py as a disc or as a stick; with "none" its hard disk."""
    if a.boot_from == 'disk':
        return []
    if a.boot_iso:
        medium, _, path = a.boot_iso.partition(':')
        if medium not in ('cd', 'usb') or not path:
            sys.exit('--boot-iso: cd:FILE or usb:FILE, not %s' % a.boot_iso)
        safety.image(path)
        if medium == 'cd':
            return ['-drive', 'if=none,id=bootcd,media=cdrom,readonly=on,format=raw,file=' + path,
                    '-device', 'ide-cd,drive=bootcd,bus=ide.2,bootindex=0']
        return ['-drive', 'if=none,id=stick,format=raw,readonly=on,file=' + path,
                '-device', 'usb-storage,bus=xhci.0,drive=stick,removable=on,bootindex=0']
    return ['-drive', 'if=none,id=stick,format=raw,file=' + stick_image(a),
            '-device', 'usb-storage,bus=xhci.0,drive=stick,removable=on,bootindex=0']


def target_disk_argv(a):
    """The hard disks of --target-disk, image files all of them."""
    argv, sata = [], 3
    for number, item in enumerate(a.target_disk):
        bus, _, path = item.partition(':')
        if bus not in ('sata', 'nvme', 'usb') or not path:
            sys.exit('--target-disk: sata:FILE, nvme:FILE or usb:FILE, not %s' % item)
        safety.image(path)
        name = 'target%d' % number
        # Written straight through, so that a machine that is killed loses
        # what a real one would lose, and no more.
        argv += ['-drive', 'if=none,id=%s,format=raw,cache=writethrough,discard=unmap,file=%s' % (name, path)]
        device = {'sata': 'ide-hd,bus=ide.%d' % sata, 'nvme': 'nvme', 'usb': 'usb-storage,bus=xhci.0'}[bus]
        sata += bus == 'sata'
        argv += ['-device', '%s,drive=%s,serial=AMITARGET%d%s' % (
            device, name, number, ',bootindex=1' if number == 0 else '')]
    return argv


def qemu_argv(a):
    """QEMU's command line, with nothing in it that reaches a device of this
    computer (safety.py)."""
    for path in (a.iso, a.disk, a.image, a.ide, a.stick):
        if path:
            safety.image(path)
    return safety.qemu(machine_argv(a))


def machine_argv(a):
    os.makedirs(a.out, exist_ok=True)
    a.cpu_model = counter(a)
    if not a.input:
        a.input = 'bridge' if a.machine == 'hw' else 'ps2'
    if a.machine == 'hw':
        return hw_argv(a)
    append = APPEND
    if a.pool:
        # no reservations: the module then allocates the first 16 MiB and the pool
        append = ' '.join(w for w in append.split() if not w.startswith('memmap='))
        append += ' amithlon.memory=allocated amithlon.pool=%d' % a.pool
    if a.ne2k:
        # The card is kept away from Linux's ne2k-pci driver (userspace/pci_init.c).
        append += ' amithlon_pci.claim=10ec:8029'
    argv = ['qemu-system-x86_64', '-machine', 'pc', '-accel', a.accel,
            '-cpu', a.cpu_model, '-smp', str(a.cpus), '-m', a.memory or '512',
            '-no-reboot', '-monitor', 'none',
            '-rtc', 'base=' + RTC_BASE[a.rtc],
            '-serial', 'file:' + os.path.join(a.out, 'serial.log'),
            '-kernel', kernel_image(a),
            '-append', ' '.join([append, INPUT_APPEND[a.input], clock_append(a)] + a.append).strip(),
            '-initrd', initrd_with_wifi(a)]
    if a.cd == 'image':
        sys.exit('--cd image is for --machine hw: the image file is on the stick')
    # The first drive of the second IDE channel, where a PC had its CD-ROM drive.
    argv += cd_argv(a, 'ide-cd,drive=cd,bus=ide.1,unit=0', None)
    if a.net:
        argv += ['-nic', 'user,model=e1000' + user_network(a)]
    if a.ne2k:
        argv += ['-netdev', 'user,id=amiga' + user_network(a), '-device', 'ne2k_pci,netdev=amiga']
    if not a.net and not a.ne2k and '-nic' not in a.qemu and '-netdev' not in a.qemu:
        argv += ['-nic', 'none']
    if not a.no_disk:
        ensure_boot_disk(a)
        argv += virtio_disk(a.disk, 'boot')
    if not a.no_image:
        ensure_work_disk(a)
        argv += virtio_disk(a.image, 'image')
    if a.ide:
        argv += virtio_disk(a.ide, 'ide')
    if a.exchange:
        argv += fat_argv(a, 'exchange', a.exchange)
        argv[argv.index('-append') + 1] += ' amithlon.disk=serial=exchange'
    if a.shared:
        argv += fat_argv(a, 'shared', a.shared)
    return argv + INPUT_QEMU[a.input] + sound_argv(a) + a.qemu


def virtio_disk(path, role):
    """The serial number tells the guest's /init what the disk is for."""
    return ['-drive', 'file=%s,format=raw,if=none,id=%s' % (path, role),
            '-device', 'virtio-blk-pci,drive=%s,serial=%s' % (role, role)]


class Headless:
    """A running machine without a window, controlled through QEMU's QMP socket."""

    def __init__(self, a):
        self.out = a.out
        self.options = a
        # Not in OUT: the path of a Unix socket may only be 107 characters long.
        self.sockets = tempfile.mkdtemp(prefix='amithlon-qmp-')
        path = os.path.join(self.sockets, 'qmp.sock')
        argv = qemu_argv(a)
        log = os.path.join(a.out, 'serial.log')
        # The firmware of the hw machine (OVMF, with QEMU's xHCI controller)
        # does not always get as far as the boot manager: now and then it
        # reports that it cannot load from the USB stick and stops. That is
        # between QEMU and its firmware and says nothing about the stick,
        # so the machine is simply switched on again.
        for attempt in range(4):
            if os.path.exists(log):
                os.unlink(log)
            self.proc = subprocess.Popen(argv + ['-display', 'none', '-qmp',
                                                 'unix:%s,server=on,wait=off' % path])
            for _ in range(100):
                if os.path.exists(path) or self.proc.poll() is not None:
                    break
                time.sleep(0.1)
            self.sock = socket.socket(socket.AF_UNIX)
            try:
                self.sock.connect(path)
            except OSError:
                # QEMU has said why on standard error. Do not leave it behind.
                self.proc.terminate()
                self.proc.wait()
                shutil.rmtree(self.sockets, ignore_errors=True)
                sys.exit('QEMU did not start')
            self.reader = self.sock.makefile('r')
            self.reader.readline()
            self.command('qmp_capabilities')
            self.start = time.time()
            if a.machine != 'hw' or self.wait_for_kernel(log):
                return
            print('the firmware of the hw machine did not start the stick, switching it on again',
                  flush=True)
            self.proc.terminate()
            self.proc.wait()
            self.sock.close()
            if os.path.exists(path):
                os.unlink(path)
        sys.exit('the hw machine did not reach Linux in four attempts; see %s' % log)

    def wait_for_kernel(self, log):
        """The hw machine spends a varying number of seconds in its firmware
        and boot manager before Linux starts (two as a rule, over thirty
        when the firmware waits for something), and everything that drives
        a machine counts seconds from power-on as the pc machine has them,
        where Linux starts at once. So the clock is started when the first
        boot stage reports. Returns False if that does not happen."""
        deadline = time.time() + 90
        while time.time() < deadline:
            if self.proc.poll() is not None:
                sys.exit('QEMU exited early with status %s' % self.proc.returncode)
            if os.path.exists(log):
                with open(log, 'rb') as f:
                    text = f.read()
                if b'init: ' in text:
                    # On the pc machine /init runs about a second after power-on.
                    self.start = time.time() - 1
                    return True
                if b'failed to load' in text:
                    return False
            time.sleep(0.2)
        return False

    def command(self, name, **arguments):
        return qmp(self.sock, self.reader, name, **arguments)

    def wait_until(self, second, marker=None):
        """True as soon as a line of the serial log has `marker`."""
        log, seen = os.path.join(self.out, 'serial.log'), 0
        while time.time() - self.start < second:
            if self.proc.poll() is not None:
                sys.exit('QEMU exited early with status %s' % self.proc.returncode)
            if marker and os.path.exists(log) and os.path.getsize(log) != seen:
                seen = os.path.getsize(log)
                with open(log, 'rb') as f:
                    if marker.encode() in f.read():
                        return True
            time.sleep(0.5)
        return False

    def screenshot(self, name, quiet=False):
        path = os.path.join(self.out, name + '.png')
        reply = self.command('screendump', filename=path, format='png')
        if 'return' not in reply or not quiet:
            print(path if 'return' in reply else reply)

    def picture(self):
        path = os.path.join(self.out, 'now.ppm')
        self.command('screendump', filename=path)
        with open(path, 'rb') as f:
            return f.read()

    def settle(self, quiet, limit):
        """Waits until the picture has stayed the same for `quiet` seconds.

        A picture of one single colour does not count: that is the screen
        before AmigaOS has opened one, however long it stays.
        """
        last, since, deadline = None, time.time(), time.time() + limit
        while time.time() < deadline:
            picture = self.picture()
            pixels = picture.split(b'\n', 3)[-1]     # after the three header lines of a PPM
            if picture != last or pixels == pixels[:3] * (len(pixels) // 3):
                last, since = picture, time.time()
            elif time.time() - since >= quiet:
                return True
            time.sleep(0.5)
        return False

    def __enter__(self):
        return self

    def __exit__(self, *unused):
        self.proc.terminate()
        self.proc.wait()
        shutil.rmtree(self.sockets, ignore_errors=True)
        copy_back(self.options)


def main():
    p = parser(__doc__.split('\n\n')[0])
    # Only here, not in parser(): drive.py and the scripts built on it act on
    # what is on the screen and say which disk they mean.
    p.set_defaults(disk=None)
    p.add_argument('--live', action='store_true',
                   help='boot the small Workbench of the CD (disk/boot.hdf) even if an '
                        'installed AmigaOS 3.9 (disk/os39.hdf) exists')
    p.add_argument('--display', default='sdl',
                   help='QEMU window backend. sdl captures the mouse correctly on Wayland; gtk does not')
    p.add_argument('--shots', help='headless: comma-separated seconds at which to save a screenshot')
    p.add_argument('--until', metavar='TEXT',
                   help='headless: stop as soon as the serial log has a line with TEXT (after a last screenshot)')
    a = p.parse_args()
    if a.disk is None:
        a.disk = INSTALLED_DISK if os.path.exists(INSTALLED_DISK) and not a.live else LIVE_DISK
        if not a.no_disk:
            print('Amiga boot disk: %s' % os.path.relpath(a.disk), file=sys.stderr)
    if not a.shots:
        status = subprocess.call(qemu_argv(a) + ['-display', a.display])
        copy_back(a)
        return status
    with Headless(a) as machine:
        for at in sorted(int(s) for s in a.shots.split(',')):
            if machine.wait_until(at, a.until):
                machine.screenshot('screen-done')
                print('boot: "%s" in the serial log after %d seconds' % (a.until, time.time() - machine.start))
                break
            machine.screenshot('screen-%03d' % at)
    return 0


if __name__ == '__main__':
    sys.exit(main())
