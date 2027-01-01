#!/usr/bin/env python3
"""Smoke test: boot the built image and use it the way a person would.

    python3 regress.py                 run every test
    python3 regress.py cd sound        run the named tests only
    python3 regress.py --cpus 4        every boot with that many virtual CPUs
    python3 regress.py --append amithlon.tsc_shift=1
                                       every boot with that kernel option

Each test boots the machine headless through drive.py, types into an Amiga
Shell and then checks a result that cannot be faked by a stale file: text
that AmigaOS wrote to a disk image, the size of a screenshot, or the
recorded sound. Screenshots and the serial log of every boot are kept in
build/regress/<test>/ for a human to look at.

    boot     Workbench comes up at 640x480.
    macsmc   QEMU as a Mac whose System Management Controller answers
             badly (QEMU's own model of it): applesmc, which waits for
             it, must not hold the start up; the Workbench is there on
             time and the log has the driver giving up long after.
    cd       mouse, keyboard and CD-ROM: a Shell is opened and "dir cd0:"
             is written to the boot disk.
    cdcmd    SCSI commands that an Amiga program (amiga/scsicmd.s) sends to
             the drive with HD_SCSICMD, beyond the few that mounting a CD
             takes: READ(12), a table of contents of another size, 64 kB in
             one READ(10) and 27 raw sectors with READ CD, each compared
             with the image; PLAY AUDIO, which the drive must be seen to
             refuse; a command with data for the drive; WRITE BUFFER and a
             manufacturer's command, which are not passed on and must be in
             the log with the reason; and more data than a command can
             carry. Then the disc is ejected by a command, another one is
             put in, and CD0: shows the other disc.
    cdusb    the same on a USB CD-ROM drive, whose QEMU model has commands
             that take data: a MODE SELECT that the drive accepts and one
             with a changed byte that it refuses, 64 kB sent with WRITE
             (the drive answers that the disc is write protected), and
             256 kB read and sent in one command, where the kernel carries
             that much.
    cdplug   two USB CD-ROM drives, told apart by serial number. The one in
             use is pulled out and plugged in again while the Amiga runs,
             as a drive with too little power resets itself: while it is
             out a program on the Amiga is answered "no disc" and the other
             drive is not taken; plugged in with another disc, the same
             drive is taken back, CD0: lists that disc and it is read. Then
             out and in at once; swapped for a new drive, which is taken
             only after 5 s; and out during an Amiga reset and in
             afterwards. Each time CD0: lists the right disc, and the log
             names the rule that chose the drive. With amithlon.cd_units=1,
             so that the other drive has no unit of its own.
    cdmulti  several CD-ROM drives at once: the machine's own drive and a
             USB drive are CD0: and CD1:, both listed and read; a third
             drive plugged in later becomes CD2:, and a USB disk plugged in
             before it does not; CD1:'s drive is pulled out and plugged in
             again with another disc while CD0: goes on working.
    cdstrict with amithlon.cd_commands=strict the CD is mounted and listed
             as ever, and READ(12) is refused and in the log.
    typing   lines typed into the Shell arrive complete, also when a key's
             two scan codes come at the same instant (lost keystrokes).
    usb      the same typing on a machine with no PS/2 controller, only a
             USB keyboard and mouse (boot.py --input bridge).
    laptop   the same typing on a machine whose only keyboard and mouse
             are PS/2 devices that Linux's own drivers have, which is a
             laptop with its internal keyboard (boot.py --input
             bridge-ps2): the keys and the mouse must arrive, and the log
             must have the counts of what each device sent and of the
             keyboard's interrupt; and Ctrl-Alt-Del, which Linux sees as
             well, must not restart the PC. On the hw machine also with the
             emulator driving that controller itself, the way of the
             stick's menu entry for a keyboard that stays dead.
    touchpad a touch surface (QEMU's virtio-multitouch) moves the pointer
             to the Shell icon and opens the Shell with two taps; then two
             fingers turn the mouse wheel, which fetches the command just
             typed back. On the pc machine the pointer's place is read off
             the picture, also after a stroke with a second finger lying
             still.
    keys     a laptop's volume keys on Linux's PS/2 keyboard, pressed in
             the middle of a Shell line: three times down, once up, mute
             twice. /hotkeys must report each with the keyboard it came
             from and the sound card's new main volume, the line must
             arrive exactly as typed (nothing of the keys reaches the
             Amiga), and amithlon_ps2 must count the six keys at the end.
             QEMU has no backlight and no keyboard light: the report at
             the start must say that there is none.
    picture  Print Screen, pressed twice on Linux's PS/2 keyboard (once as
             SysRq), and F13: each press saves two PNG pictures, the Amiga's video
             memory at 640x480 and the screen as the presenter drew it, on
             the stick (amithlon/pictures) on the hw machine and on the disk
             of shared files on the pc machine. They must decode, have
             those sizes, show the same pixels as each other and as QEMU's
             own screenshot, and be in the log.
    picturedeep  the same with the Workbench saved in 16 bits (1920x1080, the
             Dell M4600's panel) and in 32 bits (800x600, enlarged on the hw
             machine) and one press each: also the colours must be the
             Workbench's, and in 16 bits every pixel RGB565 widened.
    power    the power button: a line is written from the Amiga and the
             button pressed in the same moment; the machine has to switch
             itself off, the line has to be on the disk, and on the hw
             machine the stick's file system has to be marked as closed
             properly. The same with the power key, which is how many
             Intel laptops report the button (intel-hid). Then the Amiga's
             own "reboot powerdown" and
             "reboot", after the setup CD's install. And the button during
             the pause before a failed start is switched off.
    disks    a second disk is formatted; files written to it and to the
             boot disk are read back after a power-off.
    display  an 800x600 16-bit mode is saved in the ScreenMode preferences
             and the next boot comes up in it.
    native   the resolution of the real screen as an Amiga screen mode,
             which the emulator's own table of modes does not have. On the
             hw machine: on screens of 1920x1200, 1920x1080 and 1360x768 it
             is in the ScreenMode preferences, is saved in 32, 8 and 16
             bits and the next boot comes up in it, filling the screen; the
             disk with the saved mode then comes up at the full size of
             another screen, and at 640x480 on a screen that adds no mode.
             On the pc machine, whose card takes any resolution: the same
             with a mode named by amithlon.mode=1920x1080.
    scale    hw only: a 640x480 Workbench on a screen of 1920x1200 is
             enlarged to 1600x1200 by default, to 1280x960 with every pixel
             a clean square with amithlon.scale=integer, and to the whole
             screen with amithlon.scale=stretch; the pointer is where it
             was put each time.
    sound    after the setup CD's install, a stereo tone played through
             AHI is found in QEMU's recording. The sound card is the
             machine's default: AC97 on the pc machine, HD Audio on hw.
    hda      the same tone on HD Audio, as the second of two sound cards,
             chosen and set to a volume on the kernel command line, with a
             codec that cannot record.
    usbsound the same tone on a USB sound device, which plays at 48000 Hz
             only.
    net      after the same install, on a network that is not the 10.0.2.x
             of QEMU's default: the Linux side gets the Amiga's address
             from the DHCP server, the TCP/IP stack is up at boot with that
             address, router and name server, pings the gateway with
             1400-byte packets and, if this host can, resolves a name.
    static   the same with the address, router and name servers given on
             the kernel command line (amithlon.ip=, amithlon.gateway=,
             amithlon.dns=), which no DHCP server would hand out.
    nodhcp   a network card with a link and nobody behind it: the
             Workbench is in use while the Linux side is still asking, the
             log says that no DHCP server answered, and the TCP/IP stack
             runs without an address.
    usbnet   a USB network adapter as the only network card: there when
             the machine starts, where the kernel finds it after /netinit
             has run and under another name than eth0; and plugged in when
             the Amiga has been up for a while without any card, with
             "ping" already usable. Each time the Amiga gets its address
             by DHCP and pings the gateway.
    wifi     a wireless card, which no virtual machine has: the test image
             of "make rig" makes one of software (the kernel's
             mac80211_hwsim), and an access point for it (hostapd) with
             the virtual machine's network card behind it
             (userspace/wifi_rig.c). The network's name and passphrase,
             both with a space in them, are in amithlon/wifi.txt. On a WPA2
             network the Linux side joins, gets the Amiga's address from
             the DHCP server behind the access point, and the Amiga pings
             the gateway and resolves a name; the passphrase is nowhere in
             the log. The same on a WPA3 network, where the access point
             is then switched off for ten seconds: the log must tell of
             the loss and of the return, and the Amiga must ping again.
    wifibad  the same card with a passphrase that the access point does
             not accept, and with a network name that is not there: each
             time the Amiga starts and its Shell is used, the log says in
             plain words what is wrong (for the second, also which
             networks are in reach), and the Amiga is told to go on asking.
    wificable  a cable beside the wireless card. With a link the cable is
             the Amiga's network and the wireless card is left alone;
             without one the wired card is set aside after five seconds
             and the wireless network is joined.
    pci      direct PCI access, after the same install. An NE2000 card
             that Linux leaves alone is found by the CD's pciscan and
             driven by the Amiga's own powerne2k.device: the stack comes
             up on it at boot and pings the gateway. A 68k program and a
             small x86 test driver (amiga/pcitest_x86.c) read and write a
             second card's memory-mapped registers, and the driver has
             the card copy to and from Amiga memory.
             The Amiga is then reset, which must run the drivers' release
             code and leave the cards usable again.
    reset    the Amiga is reset twice, by a program that calls ColdReboot()
             and with Ctrl-Amiga-Amiga, and each time comes back with its
             CD-ROM drive, keyboard and mouse, in the same emulator
             process: an emulator that aborts in a reset is started again
             by its parent, which looks the same but loses what a reset
             must keep.
    counter  the Amiga's clock keeps time when the emulator is shown a
             scaled time-stamp counter (docs/CPU_FREQUENCY_LIMIT.md), with
             the scaling forced on. Then the kernel is told that its
             counter runs at 4.7 GHz, more than the emulator can hold: the
             scaling has to come on by itself, and the Amiga's clock has
             to be slow by exactly the factor of that lie.
    clock    the Amiga shows local time. The rules of every time zone of
             this host's zone database, as the one line each that the guest
             is given, are worked out by the guest's code
             (userspace/timezone.h, built for the host) and compared with
             the database. Then, with the clock chip of the machine on UTC
             as a real PC's is, the Amiga's "date" is compared with the
             time in New York and in Auckland; on the hw machine log.txt
             on the stick must be dated in the zone's time too. The Amiga
             saves a time to its battery clock and loads it again. And
             with the chip on local time, as Windows keeps it, and
             amithlon.rtc=local the Amiga shows this host's time.
    menu     hw only: the stick's menu entries are one EFI program,
             EFI/Linux/AMITHLON.EFI, with one profile for each entry, in
             the order the old loader/entries/*.conf files had. The
             default start has the normal entry's options, and an option
             written into amithlon/options.txt (amithlon.pool=96) takes
             effect. The careful entry, chosen in loader.conf, starts
             with its own options and leaves that file alone.
    log      the serial log of the "boot" test is short and every boot
             stage has reported in it.
    speed    C:Speed, installed by the setup CD, measures the Amiga: CPU,
             FPU, fast and chip memory, drawing in a window, and 8 MB
             written to Work: and read
             back. Fails only if a number is missing; each run adds a line
             to build/speed-history.txt, to compare (docs/SPEED.md).
    soak     only when named: the Amiga busy for an hour (--soak-minutes)
             with a script in rounds of about 10 s: Speed with the disk,
             4 MB from the CD through RAM: to Work:, pings of the gateway,
             its free memory. At the end a round still comes every 30 s at
             the least; speed (integer, screen fill, disk write) in the
             last ten rounds is not below 60 % of the first ten; the
             Amiga's free memory has not fallen by 2 MB nor Linux's by
             32 MB (amithlon.power_report=60); at most one round's pings
             failed; no kernel oops or emulator exit; the power button
             still switches off in good order.
    realdisk disks of the machine. Six of them on SATA, NVMe and USB, with
             Amiga partition tables on them, and the Amiga sees none and
             amithlon.device has no unit for them. Then three are named on
             the kernel command line (amithlon.disk=): a disk to read
             only, where a write must fail and leave the image as it was; a
             disk to write, and a partition of a GPT disk, where a write
             must arrive in exactly the block meant. Refused, with the
             reason in the log: a serial number that two disks have, a
             whole disk with a PC's partitions, one that is not there, and
             on the hw machine the boot medium.
    bigdisk  a disk of 12 GiB with partitions beyond its first 4 GiB, one
             of them larger than 4 GiB: data is written below 4 GiB first,
             then the partitions above are formatted, written and copied
             between, and every 512-byte record of every file has to be in
             the image where it belongs, with nothing below 4 GiB changed.
    exchange files in both directions through a FAT32 volume that the
             emulator mounts as PC0: without anything installed (mkdisk.py
             --exchange; on the hw machine the stick's second partition):
             long names, 5 MB there and back byte for byte, a drawer made
             by the Amiga.
    pcfiles  the same with PCGet, PCPut and PCDir after the setup CD's
             install, through the directory amithlon/shared of the stick.
    update1, update2, updatebyhand, updateabort (hw): the installer's update of a disk
             with an older system, from the stick and the CD; the Amiga's
             partition, PC0:, the partition table and the settings must stay
             byte for byte as they were, and a power cut while it copies
             must leave the old system whole.
    prebuiltupdate (hw): installs from a prebuilt stick (--old-stick: of an
             older release) and updates with build/amithlon-prebuilt.img,
             without the CD on it.
    os39     the same setup CD on an installed AmigaOS 3.9, through
             mkos39.py: the installed system then starts with the nine
             patches loaded, pings the gateway (of a network that is not
             QEMU's default, by DHCP) and plays the tone, with no
             second disk; CD1: is mounted, PlayCD started as from its
             icon finds the drive, and the update's reboot command typed
             as it is restarts the PC (S:Shell-Startup's stack). Installing AmigaOS 3.9 takes five minutes, so
             that part is done once and the disk is kept in build/cache/
             until the CD, the installer steps in mkos39.py or mkdisk.py
             change. Without that disk
             the test is skipped unless it is named: "regress.py os39"
             makes it.

Needs the built image (make && make initramfs), the original CD and, for
the sound and network tests, pci and pcfiles, what mksetupcd.py needs; pci and pcfiles also
need a gcc that can compile for i386 (-m32; no 32-bit C library is needed), pcfiles the
assembler vasmm68k_mot; realdisk, exchange and pcfiles sfdisk, mkfs.vfat and mtools.
"""
import argparse
import atexit
import datetime
import hashlib
import json
import os
import random
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import zlib
import zoneinfo

import boot
import mkgrub
import mkos39
import mksetupcd
import mkusb
import safety

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
OUT = os.path.join(HERE, 'build', 'regress')
PRISTINE_DISK = os.path.join(HERE, 'payload', 'uaefiles', 'diskfile_haage')

# Seconds from power-on until Workbench accepts input, under KVM.
READY = 'wait:14'


class Failed(Exception):
    pass


class Skipped(Exception):
    pass


def check(condition, message):
    if not condition:
        raise Failed(message)


def read(path):
    with open(path, 'rb') as f:
        return f.read()


def fresh_boot_disk(directory):
    path = os.path.join(directory, 'boot.hdf')
    shutil.copyfile(PRISTINE_DISK, path)
    return path


def directory_for(name):
    path = os.path.join(OUT, name)
    shutil.rmtree(path, ignore_errors=True)
    os.makedirs(path)
    return path


def drive(a, run, options, steps):
    """One boot. Returns the directory with serial.log and the screenshots."""
    os.makedirs(run, exist_ok=True)
    command = [sys.executable, os.path.join(HERE, 'drive.py'), '--out', run, '--cpus', str(a.cpus),
               '--machine', a.machine]
    if a.machine == 'hw' and '--screen' not in options:
        command += ['--screen', '%dx%d' % HW_SCREEN]
    if a.memory and '--memory' not in options:
        command += ['--memory', a.memory]
    if '--cd' not in options:
        command += ['--cd', a.cd]
    if '--iso' not in options:
        command += ['--iso', a.iso]
    for extra in a.append:
        command += ['--append', extra]
    if a.machine == 'pc' and a.shows_amiga_size:
        command += ['--append', 'amithlon.presenter=cpu']
    if not os.access('/dev/kvm', os.W_OK):
        # Without KVM everything takes longer, and not always equally long:
        # the Workbench and the Shell are waited for, not a time, and other
        # waits are doubled.
        if steps[0].startswith('wait:') and steps[1:2] == ['shell']:
            steps = [READY] + steps[1:]
        steps = [slower for step in steps for slower in (
            UP if step == READY else ['shell', 'wait:3', 'settle:3,60'] if step == 'shell' else ['wait:%g' % (2 * float(step[5:]))] if step.startswith('wait:') else [step])]
    # What drive.py says, which is why it gave up if it did, is kept.
    with open(os.path.join(run, 'drive.log'), 'w') as log:
        result = subprocess.run(command + options + steps, stdout=log, stderr=subprocess.STDOUT)
    if result.returncode:
        with open(os.path.join(run, 'drive.log')) as log:
            said = [line.strip() for line in log if line.strip() and 'terminating on signal' not in line]
        raise Failed('the scripted session in %s stopped: %s' % (run, said[-1] if said else 'no message'))
    return run


def tool(arguments):
    """Runs one of the helper scripts in this directory; its output is only
    shown if it fails."""
    result = subprocess.run([sys.executable, os.path.join(HERE, arguments[0])] + arguments[1:],
                            capture_output=True, text=True)
    check(result.returncode == 0, '%s failed:\n%s%s' % (arguments[0], result.stdout, result.stderr))


def typed(text, wait=3):
    """Steps that type one Shell command and give it time to finish."""
    return ['type:' + text, 'key:ret', 'wait:%d' % wait]


def png_pixels(path):
    """Width, height and the RGB rows of a non-interlaced 8-bit PNG."""
    data = read(path)
    check(data[:8] == b'\x89PNG\r\n\x1a\n', '%s is not a PNG' % path)
    position, packed, header = 8, b'', None
    while position < len(data):
        length, kind = struct.unpack('>I4s', data[position:position + 8])
        body = data[position + 8:position + 8 + length]
        if kind == b'IHDR':
            header = struct.unpack('>IIBBBBB', body)
        elif kind == b'IDAT':
            packed += body
        position += 12 + length
    width, height, depth, colour = header[:4]
    check(depth == 8 and colour in (2, 6), 'unexpected PNG format in %s' % path)
    size = 3 if colour == 2 else 4
    raw = zlib.decompress(packed)
    stride = width * size
    rows, previous = [], bytearray(stride)
    for y in range(height):
        start = y * (stride + 1)
        kind, line = raw[start], bytearray(raw[start + 1:start + 1 + stride])
        for i in range(stride):
            left = line[i - size] if i >= size else 0
            up = previous[i]
            corner = previous[i - size] if i >= size else 0
            if kind == 1:
                line[i] = (line[i] + left) & 255
            elif kind == 2:
                line[i] = (line[i] + up) & 255
            elif kind == 3:
                line[i] = (line[i] + (left + up) // 2) & 255
            elif kind == 4:
                estimate = left + up - corner
                nearest = min((abs(estimate - left), 0, left), (abs(estimate - up), 1, up),
                              (abs(estimate - corner), 2, corner))[2]
                line[i] = (line[i] + nearest) & 255
        rows.append(bytes(line) if size == 3 else
                    bytes(b for i, b in enumerate(line) if i % 4 != 3))
        previous = line
    return width, height, rows


# The screen of the hw machine, which cannot change its resolution: an Amiga
# screen of 640x480 is shown at twice its size on it, one of 800x600 at 1.6
# times its size, both reaching from its left edge to its right one.
HW_SCREEN = (1280, 1024)


def shown_rectangle(screen, width, height, scale='fit'):
    """Where the hw machine shows an Amiga screen of width x height: left,
    top, width and height on its own screen. The arithmetic is that of
    layout_set() in userspace/supervisor/presenter.h."""
    shown_width, shown_height = screen
    if scale == 'integer':
        factor = min(screen[0] // width, screen[1] // height)
        shown_width, shown_height = width * factor, height * factor
    elif scale == 'fit':
        if screen[0] * height <= screen[1] * width:
            shown_height = (height * screen[0] + width // 2) // width
        else:
            shown_width = (width * screen[1] + height // 2) // height
    return ((screen[0] - shown_width) // 2, (screen[1] - shown_height) // 2, shown_width, shown_height)


def amiga_picture(path, rows, width, height, screen=HW_SCREEN, scale='fit'):
    """The Amiga's screen out of a screenshot of the hw machine: there it is
    enlarged and centred, with black around it where it does not reach. Of
    each Amiga pixel the screen pixel in its middle is taken."""
    left, top, shown_width, shown_height = shown_rectangle(screen, width, height, scale)
    black = bytes(3)
    for y in range(0, screen[1], 7):
        inside = top <= y < top + shown_height
        for x in range(0, screen[0], 5):
            if not (inside and left <= x < left + shown_width):
                check(rows[y][x * 3:x * 3 + 3] == black,
                      '%s is not black at %d,%d, outside a %dx%d Amiga screen shown as %dx%d'
                      % (path, x, y, width, height, shown_width, shown_height))
    across = [(left + (2 * x + 1) * shown_width // (2 * width)) * 3 for x in range(width)]
    picture = []
    for y in range(height):
        row = rows[top + (2 * y + 1) * shown_height // (2 * height)]
        picture.append(b''.join(row[x:x + 3] for x in across))
    check(any(row != bytes(len(row)) for row in picture[::16]), '%s: the Amiga screen is black' % path)
    for name, row in (('top', picture[1]), ('bottom', picture[-2])):
        check(row != bytes(len(row)), '%s: the %s of the Amiga screen is black' % (path, name))
    return picture


def presented(amiga, width, height, screen, scale='fit'):
    """The screen the presenter draws from the Amiga's picture (rows of RGB
    pixels, width x height): enlarged into shown_rectangle(), black around
    it. Each screen pixel is the average of the part of the Amiga's picture
    it covers, first across, then down, in 256ths and rounded down, as
    layout_axis(), wide_row() and draw_frame() in
    userspace/supervisor/presenter.h do it."""
    left, top, shown_width, shown_height = shown_rectangle(screen, width, height, scale)

    def axis(source, target):
        steps = []
        for d in range(target):
            first = d * source // target
            end, edge = (d + 1) * source, (first + 1) * target
            steps.append((first, (end - edge) * 256 // source if end > edge else 0))
        return steps

    def mixed(a_pixels, b_pixels, share):
        return bytes((x * (256 - share) + y * share) >> 8 for x, y in zip(a_pixels, b_pixels))

    across, down, wide = axis(width, shown_width), axis(height, shown_height), {}

    def wide_row(y):
        if y not in wide:
            row = amiga[min(y, height - 1)]
            row += row[-3:]     # the last pixel once more, as wide_row() has it
            wide[y] = b''.join(row[3 * f:3 * f + 3] if not s else mixed(row[3 * f:3 * f + 3], row[3 * f + 3:3 * f + 6], s)
                               for f, s in across)
        return wide[y]

    black, margin = bytes(3 * screen[0]), bytes(3 * left)
    after = bytes(3 * (screen[0] - left - shown_width))
    rows = [black] * top
    for first, share in down:
        row = wide_row(first) if not share else mixed(wide_row(first), wide_row(first + 1), share)
        rows.append(margin + row + after)
    return rows + [black] * (screen[1] - len(rows))


def check_desktop(a, path, width, height, screen=HW_SCREEN, scale='fit', colours=8):
    """The screenshot has the expected size and looks like a Workbench:
    mostly one background colour, with other things drawn on it in at
    least `colours` colours. Returns the Amiga's screen as rows of RGB
    pixels."""
    got_width, got_height, rows = png_pixels(path)
    if a.machine == 'hw':
        check((got_width, got_height) == screen,
              '%s is %dx%d, expected the screen\'s %dx%d' % ((path, got_width, got_height) + screen))
        rows = amiga_picture(path, rows, width, height, screen, scale)
    else:
        check((got_width, got_height) == (width, height),
              '%s is %dx%d, expected %dx%d' % (path, got_width, got_height, width, height))
    counts = {}
    for row in rows[::4]:
        for x in range(0, len(row), 12):
            pixel = row[x:x + 3]
            counts[pixel] = counts.get(pixel, 0) + 1
    share = max(counts.values()) / sum(counts.values())
    # The icons and the dock of the CD's Workbench cover 6% of a screen of
    # 640x480, and of a larger one that much less.
    most = 1 - 0.02 * (640 * 480) / (width * height)
    check(len(counts) >= colours and 0.4 < share < most,
          '%s does not look like a desktop (%d colours, %.1f%% background)'
          % (path, len(counts), share * 100))
    return rows


# The resolutions the emulator has always offered, and the order in which
# the ScreenMode preferences list all of them: by their names, as text.
STANDARD_MODES = ((640, 400), (640, 480), (800, 600), (1024, 768), (1152, 864), (1280, 1024))


def offered_modes(screen, base=None):
    """The resolutions that Prefs/ScreenMode offers, in its order: the
    standard ones that fit the screen, if it cannot change its resolution,
    and the screen's own with its whole fractions (extra_modes_choose() in
    userspace/supervisor/framebuffer.h), or those of amithlon.mode=; where
    there is no such fraction, a mode of 320 pixels' width."""
    modes = [mode for mode in STANDARD_MODES
             if not screen or (mode[0] <= screen[0] and mode[1] <= screen[1])]
    base = base or screen
    for divisor in (1, 2, 3, 4) if base else ():
        mode = (base[0] // divisor, base[1] // divisor)
        if not (base[0] % divisor or base[1] % divisor or mode in STANDARD_MODES or
                mode[0] < (640 if divisor > 1 else 320) or mode[1] < (400 if divisor > 1 else 200)):
            modes.append(mode)
        elif divisor > 1:       # the emulator's own entry stays there, of 320 pixels' width
            modes.append({2: (320, 400), 3: (320, 256), 4: (320, 240)}[divisor])
    return sorted(modes, key=lambda mode: '%dx%d' % mode)


def save_mode(modes, mode, depth):
    """Steps that choose a screen mode in the ScreenMode preferences and
    save it (depth: 8, 16 and 32 in the PC's byte order, '16be' and '32be'
    in the Amiga's, and 15 bits in both; in the order of the list):
    a click on its line in the list, on Save, and on Save again in
    the "not tested" requester. For a Workbench of 640x480 in 8 bits that
    has just opened the preferences. The list shows nine lines and its
    arrows move it by one; which line is first when it opens depends on
    how many modes there are, so it is first moved to its beginning."""
    lines = [(m, d) for m in modes for d in (8, '15be', 15, '16be', 16, '32be', 32)]
    line = lines.index((mode, depth))
    steps = ['at:279,236'] + ['click', 'wait:0.3'] * (lines.index(((640, 480), 8)) + 3) + ['wait:1']
    if line > 8:
        steps += ['at:279,248'] + ['click', 'wait:0.3'] * (line - 8) + ['wait:1']
        line = 8
    return steps + ['at:150,%d' % (175 + 8 * line), 'wait:1', 'click', 'wait:2', 'shot:selected',
                    'at:97,343', 'wait:1', 'click', 'wait:3',
                    'at:35,75', 'wait:1', 'click', 'wait:8', 'shot:saved']


# --- the tests ---------------------------------------------------------------

def test_safety(a):
    """No script opens a device of this computer, whatever it is told. It
    runs before every other test, and none runs if it fails."""
    # Of this process alone: two runs may go on at the same time.
    run = directory_for('safety-%d' % os.getpid())
    atexit.register(shutil.rmtree, run, ignore_errors=True)
    link, ordinary = os.path.join(run, 'link.img'), os.path.join(run, 'file.img')
    os.symlink('/dev/null', link)
    with open(ordinary, 'wb') as f:
        f.truncate(1 << 20)

    def refused(what, action, *arguments):
        try:
            action(*arguments)
        except SystemExit as said:
            check(str(said).startswith('refused:'), '%s: stopped, but with "%s"' % (what, said))
            return 1
        raise Failed('%s was not refused' % what)

    count = 0
    for path in ('/dev/null', '/dev/sda', '/dev/disk2', '/dev/not-there', link, run, os.path.relpath('/dev/sda')):
        count += refused(path, safety.image, path)
    check(safety.image(ordinary) == ordinary, 'an ordinary file was refused')
    for argument in ('file=/dev/sda,format=raw', 'if=none,file=%s,format=raw' % link, 'host_device,filename=/dev/sda',
                     'driver=host_cdrom,filename=x', 'usb-host,vendorid=0x1234', 'vfio-pci,host=01:00.0',
                     'scsi-block,drive=d', 'scsi-generic,drive=d', '/dev/nvme0n1', 'file:/dev/sda', 'json:{"driver":"host_device"}'):
        count += refused('QEMU argument ' + argument, safety.qemu, ['-drive', argument])
    safety.qemu(['-drive', 'file=%s,format=raw' % ordinary, '-device', 'usb-storage,drive=d', '-accel', 'kvm'])
    # The scripts themselves, by their command lines. /dev/null and the link to it take no harm if one is not refused.
    for script, arguments in (('mkdisk.py', ['/dev/null', '--size', '8']), ('mkdisk.py', [link, '--size', '8']),
                              ('mkusb.py', ['-o', '/dev/null']), ('mkusb.py', ['-o', link]),
                              ('boot.py', ['--accel', 'tcg', '--no-image', '--shots', '1', '--out', run, '--disk', link])):
        result = subprocess.run([sys.executable, os.path.join(HERE, script)] + arguments, capture_output=True, text=True)
        check(result.returncode and 'refused:' in result.stderr,
              '%s %s was not refused: %s' % (script, ' '.join(arguments), result.stderr[-300:]))
        count += 1
    return '%d paths and options that name a device refused, ordinary files taken' % count


def test_boot(a):
    run = directory_for('boot')
    drive(a, run, ['--disk', fresh_boot_disk(run), '--no-image'], [READY, 'shot:workbench'])
    check_desktop(a, os.path.join(run, 'workbench.png'), 640, 480)
    if a.machine == 'hw':
        # The log file that /init keeps on the stick has the kernel's
        # messages too, which the serial line only shows from warnings up.
        check(os.path.exists(os.path.join(run, 'log.txt')), 'no log file was written to the stick')
        log = read(os.path.join(run, 'log.txt'))
        for text in (b'efi: EFI v', b'init: this log is amithlon/log.txt',
                     b'Amiga memory allocated from Linux', b'graphics driver simple-framebuffer',
                     b'input through the Linux input layer', b'supervisor: screen mode 640x480'):
            check(text in log, 'the log file on the stick lacks "%s"' % text.decode())
        # A kernel message goes between two lines of the programs, never
        # into one (userspace/diskinit.c, log_writer).
        cut = re.search(rb'[^\n]\[\d+\.\d{3}\] ', log)
        check(not cut, 'a kernel message is in the middle of a line of the log: %r' %
              (log[max(cut.start() - 40, 0):cut.end() + 20] if cut else b''))
        # Nor a program's: print() keeps the line end of a message too long
        # for its buffer (userspace/sys.h). Not after a blank or a hyphen:
        # the kernel's "mem auto-init: ".
        cut = re.search(rb'[^\s\-]\b(?:pciinit|soundinit|netinit|cdinit|coreinit|init|session|supervisor): ', log)
        check(not cut, 'a message of a program is in the middle of a line of the log: %r' %
              (log[max(cut.start() - 40, 0):cut.end() + 20] if cut else b''))
        serial = read(os.path.join(run, 'serial.log'))
        for text in (b'init: the boot medium is', b'init: the Amiga boot disk is amithlon/boot.hdf'):
            check(text in serial, 'the serial log lacks "%s"' % text.decode())
        return ('Workbench at 640x480, enlarged twice on the firmware\'s %dx%d screen; started '
                'by UEFI from the USB stick, memory allocated, log written to the stick' % HW_SCREEN)
    return 'Workbench at 640x480'


def test_macsmc(a):
    run = directory_for('macsmc')
    # QEMU as a Mac: Apple's names in the firmware tables, which applesmc
    # wants, and QEMU's model of the controller, which knows only a few keys
    # and so holds the driver up the way a T2 Mac's silent one does.
    mac = ['--qemu=-smbios', '--qemu=type=1,manufacturer=Apple Inc.,product=MacBookAir6',
           '--qemu=-smbios', '--qemu=type=2,manufacturer=Apple Inc.', '--qemu=-device', '--qemu=isa-applesmc']
    drive(a, run, ['--disk', fresh_boot_disk(run), '--no-image'] + mac, [READY, 'shot:workbench', 'wait:16'])
    check_desktop(a, os.path.join(run, 'workbench.png'), 640, 480)
    # The driver tries twice, as on the MacBook Pro (at 57 s and 115 s):
    # the first failure is enough to show that it was still waiting when
    # the Workbench was there.
    log = read(os.path.join(run, 'serial.log'))
    match = re.search(rb'\[ *(\d+)\.\d+\] applesmc applesmc\.768: probe with driver applesmc failed', log)
    check(match, 'applesmc did not fail its probe within 30 s (it should, on QEMU\'s controller)')
    check(int(match.group(1)) > 14, 'applesmc failed its probe at %s s, expected the long wait that QEMU\'s '
          'controller causes' % match.group(1).decode())
    return ('a Mac\'s controller that answers badly (QEMU\'s): Workbench at 640x480 on time while applesmc '
            'waited, its first try failing at %s s' % match.group(1).decode())


def test_cd(a):
    run = directory_for('cd')
    disk = fresh_boot_disk(run)
    names = [n for n in (b'OS-Version3.9', b'StormScreenManager', b'WhoDidIt', b'ArtEffect')
             if n not in read(disk)]
    check(len(names) >= 2, 'the CD names used as evidence are already on the boot disk')
    drive(a, run, ['--disk', disk, '--no-image'],
          [READY, 'shell'] + typed('dir cd0:', 4) + typed('dir >SYS:cd.txt cd0:', 5) + ['shot:cd'])
    written = read(disk)
    missing = [n.decode() for n in names if n not in written]
    check(not missing, 'the CD listing on the boot disk lacks %s' % ', '.join(missing))
    return 'CD directory listed (%d names found on the boot disk)' % len(names)


# amiga/scsicmd.s as an AmigaOS executable, kept here in assembled form so
# that the tests need no 68k assembler. After a change of the source:
#     vasmm68k_mot -Fhunkexe -nosym -o scsicmd amiga/scsicmd.s
#     python3 -c "d = open('scsicmd', 'rb').read().hex(); \
#                 print('\n'.join(repr(d[i:i + 64]) for i in range(0, len(d), 64)))"
SCSICMD = bytes.fromhex(
    '000003f300000000000000030000000000000002000000cc0000003200000062'
    '000003e9000000cc2c78000443f90000000070244eaefdd823c0000000006700'
    '026a2c40223c0000000c243c0000000876004eaefce223c0000000046700023a'
    '20790000001043f90000006672106100023e33c0000000587a007c0320390000'
    '0014670620402a10601c20390000001880b90000001c670e7c0220390000001c'
    '670420402a102005d0bc0000100023c00000002c223c000100012c7800044eae'
    'ff3a23c000000028670001bebc3c00026634204022057000600410c05e005381'
    '6af8203900000018671c2040227900000028223c00001000610001b44ab90000'
    '001c66022a002c7800044eaefd6623c0000000206700015e204070304eaefd72'
    '23c0000000246700013e20790000000822790000000c20112279000000247200'
    '4eaefe444a80660000f441f90000004820b90000002821450004217c00000066'
    '000c11460014217c000000760016317c0020001a227900000024337c001c001c'
    '23480028701e234000244eaefe38488048c045f90000003024c041f900000048'
    '70001028001524c024e8000870003028001224c03028001c24c0227900000028'
    '22057000740060041419d08253816af824c02c7900000000223c0000003e243c'
    '000000304eaefc4641f90000004870003028001cb07c00206302702041f90000'
    '007643f9000000aa610000fcbc3c0003661a20057240b0816302200120790000'
    '002843f9000000b1610000dc2c7800042279000000244eaefe3e601c23c00000'
    '00302c7900000000223c0000008a243c000000304eaefc462c78000420790000'
    '00244eaefd6c2c7800042079000000204eaefd602c7800042279000000282039'
    '0000002c4eaeff2e2c79000000002239000000044eaefca62c78000422790000'
    '00004eaefe6270004e7570144e7548e730007000b081641461186b101602e90b'
    '61106b08860212c3528060e84cdf000c4e7574001418b43c00306524b43c0039'
    '6316843c0020b43c00616514b43c0066620e943c00576004943c00304a824e75'
    '538874ff4e7548e7303045f90000009614d966fc538a47f9000000b760187400'
    '14182602e80b14f33000c47c000f14f3200014fc002053806ae414fc000a4212'
    '2c7900000000223c000000964eaefc4c4cdf0c0c4e754e71000003f700070001'
    '0006001e01b201dc01fc022202f0002f0002001200240030003a0040004c0056'
    '0064006a00740088009c00bc00c600d600e800fa0104010a01120124012a0134'
    '0140014e016c0174019401ac01b801c201d601f6020a0216021c022802360244'
    '0252025802620268027602e4031a032000000000000003f2000003ea00000032'
    '646f732e6c696272617279004445564943452f412c554e49542f4e2f412c4344'
    '422f412c524541442f4b2f4e2c57524954452f4b2c46494c4c2f4b2f4e005343'
    '5349434d4420696f3d256c64207374617475733d256c782061637475616c3d25'
    '6c6420636d6461637475616c3d256c642073656e736561637475616c3d256c64'
    '2073756d3d256c780a0053435349434d44204f70656e44657669636520666169'
    '6c65643a20256c640a0053454e53452000444154412000303132333435363738'
    '3961626364656600000003f2000003eb00000062000003f2')

# Sense data that the tests expect: (sense key, additional sense code).
NO_COMMAND = (5, 0x20)          # illegal request, invalid command operation code
BAD_PARAMETER = (5, 0x26)       # illegal request, invalid field in parameter list
NO_DISC = (2, 0x3a)             # not ready, medium not present
WRITE_PROTECTED = (7, 0x27)     # data protect, write protected


def scsi_script(scsicmd, commands, unit=0):
    """An AmigaDOS script that sends each command, (tag, command bytes in
    hexadecimal, arguments of scsicmd), to the CD-ROM drive of this unit of
    cdrom.device and leaves what scsicmd prints in a file of its own on the
    boot disk, behind the tag."""
    lines = ['FailAt 21']
    for tag, cdb, arguments in commands:
        lines += ['Echo >RAM:%s "%s"' % (tag, tag),
                  ('%s >>RAM:%s cdrom.device %d %s %s' % (scsicmd, tag, unit, cdb, arguments)).strip(),
                  'Copy RAM:%s SYS:' % tag]
    return '\n'.join(lines + ['Echo "commands sent"', ''])


def scsi_results(written):
    """What scsicmd printed, by tag: io_Error, the SCSI status, the bytes
    transferred, the sum of the bytes read, the sense data and the first
    bytes read."""
    results = {}
    for found in re.finditer(rb'(S[A-Z0-9]{3})\nSCSICMD io=(-?\d+) status=([0-9A-Fa-f]+) actual=(\d+) '
                             rb'cmdactual=\d+ senseactual=\d+ sum=([0-9A-Fa-f]+)\n'
                             rb'SENSE ([0-9a-f ]*)\n(?:DATA ([0-9a-f ]*)\n)?', written):
        results[found.group(1).decode()] = {
            'io': int(found.group(2)), 'status': int(found.group(3), 16), 'actual': int(found.group(4)),
            'sum': int(found.group(5), 16), 'sense': bytes.fromhex(found.group(6).decode()),
            'data': bytes.fromhex((found.group(7) or b'').decode())}
    return results


def check_scsi(results, tag, what, sense=None, failed=False, total=None, data=b''):
    """One result. By default the command must have worked. `sense`: the
    drive, or the module in its place, must have answered CHECK CONDITION
    with this key and code. `failed`: the request must have failed without
    an answer from a drive. `total`, `data`: the sum and the first bytes of
    what was read."""
    check(tag in results, '%s: the Amiga program left no result on the boot disk' % what)
    r = results[tag]
    said = 'io_Error %d, status %d, sense data %s' % (r['io'], r['status'], r['sense'].hex(' ') or 'none')
    if sense:
        check(r['io'] != 0 and r['status'] == 2 and len(r['sense']) >= 13 and
              (r['sense'][2] & 15, r['sense'][12]) == sense,
              '%s: expected CHECK CONDITION with sense %x/%02x, got %s' % ((what,) + sense + (said,)))
    elif failed:
        check(r['io'] != 0 and r['status'] == 0 and not r['sense'] and not r['actual'],
              '%s: the request should have failed without a status, got %s' % (what, said))
    else:
        check(r['io'] == 0 and r['status'] == 0 and not r['sense'], '%s: failed with %s' % (what, said))
        check(total is None or r['sum'] == total,
              '%s: the bytes read add up to %d, those of the image to %s' % (what, r['sum'], total))
        check(r['data'].startswith(data), '%s: the data begins %s, not %s' % (what, r['data'][:16].hex(' '),
                                                                              data.hex(' ')))


def kernel_log(a, run):
    """The kernel's messages of a boot. On the pc machine they are on the
    serial line as far as loglevel= lets them (cd_log() raises it to take
    warnings). On the hw machine they are in the log file on the stick,
    all of them and at the default level, which is where a real machine
    leaves them."""
    path = os.path.join(run, 'log.txt' if a.machine == 'hw' else 'serial.log')
    check(os.path.exists(path), 'no log: %s is missing' % path)
    return read(path)


def cd_log(a):
    return [] if a.machine == 'hw' else ['--append', 'loglevel=5']


def make_disc(directory, name, files):
    """Makes an ISO image of the files (name: content) and returns its path
    and content."""
    tree, path = os.path.join(directory, name), os.path.join(directory, name + '.iso')
    os.makedirs(tree)
    for file_name, content in files.items():
        with open(os.path.join(tree, file_name), 'wb') as f:
            f.write(content)
    subprocess.run([os.environ.get('XORRISO', 'xorriso'), '-as', 'mkisofs', '-quiet', '-R', '-U', '-V', name, '-file-mode', '0755',
                    '-o', path, tree], check=True, capture_output=True)
    return path, read(path)


def raw_sectors(image, first, count):
    """The sum of the bytes of `count` sectors as READ CD returns them with
    everything asked for, 2352 bytes each, from QEMU's drive: the
    synchronisation pattern, the address as minute, second and frame, the
    mode (1), the 2048 bytes of data, and zeros where the checksums are."""
    total = 0
    for sector in range(first, first + count):
        frames = sector + 150
        total += 10 * 255 + frames // 75 // 60 + frames // 75 % 60 + frames % 75 + 1
        total += sum(image[sector * 2048:(sector + 1) * 2048])
    return total


def cd_commands(a, name, kind, options):
    """Sends SCSI commands to the drive from the Amiga and changes the disc.
    `kind` is what answers: 'atapi', QEMU's IDE and AHCI drive; 'usb', its
    USB drive, which has commands that take data; 'image', the image file
    that the Linux side presents as a USB drive, which cannot be changed."""
    run = directory_for(name)
    disk = fresh_boot_disk(run)
    mode_page = '0e0e' + '00' * 14               # the audio control page as QEMU's USB drive has it
    commands = [
        ('SINQ', '120000002400', 'READ 36'),
        ('SR12', 'a80000000010000000010000', 'READ 2048'),          # READ(12), sector 16
        ('STOC', '43000000000000000c00', 'READ 12'),                # READ TOC, 12 bytes
        ('S64K', '28000000001000002000', 'READ 65536'),             # READ(10), 32 sectors
        ('SPLY', '47000000020000050000', ''),                       # PLAY AUDIO MSF
        ('SWBF', '3b020000000000000400', 'WRITE 01020304'),         # WRITE BUFFER
        ('SVND', 'c00000000000', ''),                               # a manufacturer's command
        ('SBIG', '28000000000000040100', 'READ 2099200'),           # READ(10), 1025 sectors
        ('STUR', '000000000000', '')]                               # TEST UNIT READY
    if kind == 'usb':
        commands += [
            ('SMS1', '55100000000000001800', 'WRITE ' + '00' * 8 + mode_page),           # MODE SELECT(10)
            ('SMS2', '55100000000000001800', 'WRITE ' + '00' * 8 + mode_page[:8] + 'ff' + mode_page[10:]),
            ('SW10', '2a000000010000002000', 'FILL 65536'),             # WRITE(10), 32 sectors
            ('SW12', 'aa0000000100000000800000', 'FILL 262144'),        # WRITE(12), 128 sectors
            ('S256', '28000000001000008000', 'READ 262144')]            # READ(10), 128 sectors
    else:
        commands += [
            ('SMS1', '55100000000000001800', 'WRITE ' + '00' * 8 + mode_page),
            ('S256', '28000000001000008000', 'READ 262144')]
        if kind == 'atapi':
            commands += [('SRAW', 'be000000001000001bf80000', 'READ 63504')]   # READ CD, 27 sectors
    if kind != 'image':
        commands += [('SEJC', '1b0000000200', ''),                  # START STOP UNIT: eject
                     ('SGON', '000000000000', '')]
    second = ('FailAt 21\nDir >SYS:second-disc.txt CD0:\n'
              + scsi_script('RAM:scsicmd', [('SNEW', '28000000001000000100', 'READ 2048')]))
    cd, image = make_disc(run, 'CdTest', {
        'scsicmd': SCSICMD, 'first': scsi_script('RAM:scsicmd', commands).encode(),
        'second': second.encode(), 'OnlyOnTheFirstCD': b'\n',
        # So that the image is longer than the 16 + 128 sectors read from it.
        'filler': random.Random(39).randbytes(400000)})
    other, other_image = make_disc(run, 'Second', {'OnlyOnTheSecondCD': b'\n'})

    steps = [READY, 'shell'] + typed('copy CD0:#? RAM:', 4) + typed('execute RAM:first', 24) + ['shot:first']
    if kind != 'image':
        steps += ['monitor:change cd ' + other, 'wait:9'] + typed('execute RAM:second', 8) + ['shot:second']
    drive(a, run, ['--disk', disk, '--no-image', '--iso', cd] + cd_log(a) + options, steps + ['wait:3'])

    written, log = read(disk), kernel_log(a, run)
    serial = read(os.path.join(run, 'serial.log'))
    results = scsi_results(written)
    check(b'cdinit: every command of the Amiga\'s software reaches the drive' in serial,
          'cdinit did not say that every command is passed on')
    check_scsi(results, 'SINQ', 'INQUIRY', data=b'\x05\x80')
    check_scsi(results, 'SR12', 'READ(12)', total=sum(image[16 * 2048:17 * 2048]), data=b'\x01CD001')
    check_scsi(results, 'STOC', 'READ TOC in 12 bytes', data=b'\x00\x12\x01\x01')
    check_scsi(results, 'S64K', '64 kB in one READ(10)', total=sum(image[16 * 2048:48 * 2048]))
    check_scsi(results, 'SPLY', 'PLAY AUDIO MSF, which this drive does not have', sense=NO_COMMAND)
    for tag, what, text in (('SWBF', 'WRITE BUFFER', b'command 3b not passed to the drive: WRITE BUFFER'),
                            ('SVND', 'a manufacturer\'s command', b'command c0 not passed to the drive: C0h')):
        check_scsi(results, tag, what + ', which is not passed on', sense=NO_COMMAND)
        check(text in log, 'the log does not say that %s was not passed on: it lacks "%s"' % (what, text.decode()))
    check_scsi(results, 'SBIG', '2 MiB in one command, more than fits', failed=True)
    check(b'command 28 not passed to the drive: more data than one command can carry' in log,
          'the log does not say that a command with too much data was refused')
    check_scsi(results, 'STUR', 'TEST UNIT READY after the refused commands')
    # How much the kernel carries to this drive in one command: 128 kB on
    # IDE and AHCI, 120 kB on USB 2 (the image file, and the USB drive of
    # the hw machine), 1024 kB on USB 3 (the USB drive of the pc machine).
    limit = re.search(rb'cdinit: CD-ROM drive ready as /dev/sga: .*one command carries up to (\d+) kB', serial)
    check(limit, 'cdinit did not say how much data one command carries')
    limit = int(limit.group(1))
    if limit >= 256:
        check_scsi(results, 'S256', '256 kB in one READ(10)', total=sum(image[16 * 2048:144 * 2048]))
        large = '256 kB read at once'
    else:
        check_scsi(results, 'S256', '256 kB in one READ(10), more than the kernel carries', failed=True)
        check(b'cdbridge: the kernel did not take command 28 00 00 00 00 10 00 00 80 00 with 262144 bytes'
              in serial, 'cdbridge did not say that the kernel refused a command of 256 kB')
        large = '256 kB at once refused by the kernel (its limit here is %d kB) and reported' % limit
    if kind == 'usb':
        check_scsi(results, 'SMS1', 'MODE SELECT with the audio control page as it is')
        check_scsi(results, 'SMS2', 'MODE SELECT with a byte of that page changed', sense=BAD_PARAMETER)
        check_scsi(results, 'SW10', '64 kB sent with WRITE(10)', sense=WRITE_PROTECTED)
        if limit >= 256:
            check_scsi(results, 'SW12', '256 kB sent with WRITE(12)', sense=WRITE_PROTECTED)
        else:
            check_scsi(results, 'SW12', '256 kB sent with WRITE(12), more than the kernel carries', failed=True)
        data = ('a MODE SELECT the drive accepts and one it refuses for its data, 64 kB sent with WRITE '
                '(write protected), ' + large)
    else:
        check_scsi(results, 'SMS1', 'MODE SELECT, which this drive does not have', sense=NO_COMMAND)
        data = 'MODE SELECT with its data refused by the drive itself, ' + large
        if kind == 'atapi':
            check_scsi(results, 'SRAW', '27 raw sectors with READ CD', total=raw_sectors(image, 16, 27),
                       data=bytes([0] + [255] * 10 + [0, 0, 2, 16, 1]) + b'\x01CD001')
            data += ', 27 raw sectors with READ CD'
    if kind == 'image':
        return ('READ(12), READ TOC, 64 kB at once; PLAY AUDIO refused by the drive; WRITE BUFFER and a '
                'manufacturer\'s command not passed on, and in the log; %s' % data)
    check_scsi(results, 'SEJC', 'START STOP UNIT to eject the disc')
    check_scsi(results, 'SGON', 'TEST UNIT READY with the disc ejected', sense=NO_DISC)
    check(b'OnlyOnTheSecondCD' in written, 'CD0: does not show the second disc after the change')
    check(b'OnlyOnTheFirstCD' not in written, 'CD0: still shows the first disc after the change')
    check_scsi(results, 'SNEW', 'READ(10) of the second disc', total=sum(other_image[16 * 2048:17 * 2048]),
               data=b'\x01CD001')
    return ('READ(12), READ TOC, 64 kB at once; PLAY AUDIO refused by the drive; WRITE BUFFER and a '
            'manufacturer\'s command not passed on, and in the log; %s; disc ejected by command, '
            'changed, the new one listed and read' % data)


def test_cdcmd(a):
    kind = {'drive': 'atapi', 'usb': 'usb', 'image': 'image'}[a.cd]
    return cd_commands(a, 'cdcmd', kind, [])


def test_cdusb(a):
    if a.cd == 'usb':
        raise Skipped('every test of this run has the USB drive: see "cdcmd"')
    return 'USB drive: ' + cd_commands(a, 'cdusb', 'usb', ['--cd', 'usb'])


def test_cdplug(a):
    """The USB drive is pulled out and plugged in again while the Amiga runs
    (QEMU's device_del and device_add), the way a drive with too little
    power resets itself on a real machine and comes back as a new device.
    A second USB CD-ROM drive is there throughout and must never be taken.
    The drives are told apart by their USB serial numbers. With one unit
    only (amithlon.cd_units=1), so that the second drive has none of its
    own, as with more drives than units; "cdmulti" has a unit for each."""
    run = directory_for('cdplug')
    disk = fresh_boot_disk(run)
    bus = 'xhci.0' if a.machine == 'hw' else 'cdusb.0'
    gone = [('SGNT', '000000000000', ''),                              # TEST UNIT READY
            ('SGNR', '28000000001000000100', 'READ 2048')]             # READ(10), sector 16
    back = ('FailAt 21\nDir >SYS:back.txt CD0:\n'
            + scsi_script('RAM:scsicmd', [('SBCK', '28000000001000000100', 'READ 2048')]))
    cd, image = make_disc(run, 'CdTest', {
        'scsicmd': SCSICMD, 'gone': scsi_script('RAM:scsicmd', gone).encode(), 'back': back.encode(),
        'OnlyOnTheFirstCD': b'\n'})
    second, second_image = make_disc(run, 'Second', {'OnlyOnTheSecondCD': b'\n'})
    third, _ = make_disc(run, 'Third', {'OnlyOnTheThirdCD': b'\n'})
    fourth, _ = make_disc(run, 'Fourth', {'OnlyOnTheFourthCD': b'\n'})
    fifth, _ = make_disc(run, 'Fifth', {'OnlyOnTheFifthCD': b'\n'})

    def plug(name, iso, serial):
        """A USB CD-ROM drive with this serial number and disc."""
        return ['monitor:drive_add 0 if=none,id=%s,media=cdrom,readonly=on,format=raw,file=%s' % (name, iso),
                'plug:usb-storage,bus=%s,drive=%s,id=%s,serial=%s' % (bus, name, name, serial)]

    # A USB disk plugged in while the drive is out takes the drive's old
    # number, sgN, so that the drive comes back under another one, as it
    # did on the iMac; and the bridge must not take the disk.
    stick = os.path.join(run, 'usbdisk.img')        # stick.img is the hw machine's boot stick
    with open(stick, 'wb') as f:
        f.truncate(1024 * 1024)

    # The other drive, with its own disc, there from the start.
    steps = [READY] + plug('otherdrive', fourth, 'AMITHLONCD2') + ['wait:5', 'shell'] + typed('copy CD0:#? RAM:', 4)
    # The drive in use pulled out for a while, longer than the five seconds
    # after which a newly plugged drive would be taken; looked at; and
    # plugged in again, the same drive, with another disc.
    steps += (['monitor:device_del cdusbdrive', 'wait:4',
               'monitor:drive_add 0 if=none,id=usbdisk,format=raw,file=' + stick,
               'plug:usb-storage,bus=%s,drive=usbdisk,id=usbdisk' % bus, 'wait:4']
              + typed('execute RAM:gone', 6) + ['shot:gone']
              + plug('again1', second, 'AMITHLONCD1') + ['wait:10'] + typed('execute RAM:back', 8) + ['shot:back'])
    # Out and in again at once, as a drive that resets itself.
    steps += (['monitor:device_del again1'] + plug('again2', cd, 'AMITHLONCD1') + ['wait:10']
              + typed('dir >SYS:again.txt CD0:', 5) + ['shot:again'])
    # The owner swaps drives: the first goes, a new one comes at once, and
    # is taken once the first has been away for five seconds.
    steps += (['monitor:device_del again2'] + plug('newdrive', third, 'AMITHLONCD3') + ['wait:12']
              + typed('dir >SYS:swap.txt CD0:', 5) + ['shot:swap'])
    # The new drive out while the Amiga is reset, which opens the drive
    # again, and in afterwards with a fifth disc.
    steps += (['monitor:device_del newdrive', 'wait:3', 'chord:ctrl+meta_l+meta_r', 'wait:26']
              + plug('newagain', fifth, 'AMITHLONCD3') + ['wait:8', 'shell'] + typed('dir >SYS:reset.txt CD0:', 6)
              + ['shot:reset', 'wait:3'])
    drive(a, run, ['--disk', disk, '--no-image', '--iso', cd, '--cd', 'usb', '--append', 'amithlon.cd_units=1']
          + cd_log(a), steps)

    written, serial = read(disk), read(os.path.join(run, 'serial.log'))
    monitor = os.path.join(run, 'monitor.log')
    said = [line.strip() for line in (read(monitor).decode(errors='replace').splitlines()
                                      if os.path.exists(monitor) else [])
            if line.strip() not in ('', 'OK') and not line.startswith('> ')]
    check(not said, 'QEMU\'s monitor answered: %s' % ' / '.join(said))
    check(re.search(rb'cdbridge: /dev/sga: the drive is .*, known by USB [0-9a-f]{4}:[0-9a-f]{4} serial AMITHLONCD1', serial),
          'cdbridge did not say that it knows the drive by its USB serial number')
    results = scsi_results(written)
    check_scsi(results, 'SGNT', 'TEST UNIT READY with the drive pulled out and the other drive there',
               sense=NO_DISC)
    check_scsi(results, 'SGNR', 'READ(10) with the drive pulled out', sense=NO_DISC)
    check(b'OnlyOnTheSecondCD' in written, 'CD0: does not show the disc of the drive plugged in again')
    check_scsi(results, 'SBCK', 'READ(10) after the drive was plugged in again',
               total=sum(second_image[16 * 2048:17 * 2048]), data=b'\x01CD001')
    check(b'OnlyOnTheFirstCD' in written, 'CD0: does not show the disc after the drive was out and in at once')
    check(b'OnlyOnTheThirdCD' in written, 'CD0: does not show the disc of the drive swapped in')
    check(b'OnlyOnTheFifthCD' in written, 'CD0: does not show the disc plugged in after an Amiga reset')
    check(b'OnlyOnTheFourthCD' not in written, 'CD0: showed the disc of the other drive, which must never be taken')
    lost = re.findall(rb'cdbridge: /dev/sga: the drive \(([^)]*)\) is gone \(error (\d+)\)', serial)
    rules = re.findall(rb'cdbridge: /dev/sga: (the same drive is back|another drive, plugged in after the first went away, '
                       rb'is taken) after (\d+)\.\d s: ([^;]*);', serial)
    kinds = [b'same' if r.startswith(b'the same') else b'another' for r, _, _ in rules]
    check(len(lost) == 4 and kinds == [b'same', b'same', b'another', b'same'],
          'cdbridge reported the drive gone %d times (not 4) and took drives by the rules %s, not same, same, '
          'another, same' % (len(lost), ', '.join(k.decode() for k in kinds) or 'none'))
    check(int(rules[2][1]) >= 5, 'the swapped-in drive was taken after %s s, before the first had been away 5 s'
          % rules[2][1].decode())
    check(b'AMITHLONCD3' in rules[2][2], 'the swapped-in drive was logged as %s' % rules[2][2].decode())
    check(serial.count(b'1 other CD-ROM drive was there while it was in use') >= 3,
          'cdbridge did not note the other drive when the first went away')
    check(serial.count(b'finds every unit taken and is left alone') == 1,
          'cdbridge did not say once that the other drive found no unit')
    check(lost[0][0].split(b', ')[-1] != rules[0][2].split(b', ')[-1],
          'the drive came back as %s, under its old number: the USB disk did not take that' % rules[0][2].decode())
    check(b'could not open the drive' not in serial, 'cdbridge could not open the drive after the reset')
    return ('two USB drives; the one in use pulled out: no disc to the Amiga, the other drive not taken; the '
            'same drive taken back with another disc, under a new number (%s), and read; out and in at once; '
            'swapped for a new drive, taken after %s s; out during an Amiga reset and back'
            % (rules[0][2].split(b', ')[-1].decode(), rules[2][1].decode()))

def listing(written, mark):
    """What one "Dir" of the test wrote to the boot disk: the file begins
    with LIST<mark> and ends with END<mark>, so that its text can be told
    from that of other files."""
    found = re.search(rb'LIST%s\n(.*?)END%s' % (mark.encode(), mark.encode()), written, re.S)
    check(found, 'the listing %s is not on the boot disk' % mark)
    return found.group(1)


def listed(drive, mark):
    """Steps that list a CD-ROM drive into a file that listing() finds."""
    return (typed('Echo >SYS:%s.txt LIST%s' % (mark, mark), 2) + typed('Dir >>SYS:%s.txt %s' % (mark, drive), 4)
            + typed('Echo >>SYS:%s.txt END%s' % (mark, mark), 2))


def test_cdmulti(a):
    """Several CD-ROM drives at once: the machine's own drive (IDE, or AHCI
    on the hw machine) and a USB drive are there from the start and become
    cdrom.device units 0 and 1, CD0: and CD1: (mounted by hand from the
    setup CD's mount file, as the setup does). A third drive plugged in
    while the Amiga runs takes the unit that waits for one, CD2:; a USB
    disk plugged in before it is not taken. The USB drive of CD1: is pulled
    out and plugged in again with another disc while CD0: goes on working.
    Each unit is read by its own SCSI commands too."""
    run = directory_for('cdmulti')
    disk = fresh_boot_disk(run)
    bus = 'xhci.0' if a.machine == 'hw' else 'cdusb.0'
    second, second_image = make_disc(run, 'Second', {'OnlyOnTheSecondCD': b'\n'})
    third, third_image = make_disc(run, 'Third', {'OnlyOnTheThirdCD': b'\n'})
    fourth, fourth_image = make_disc(run, 'Fourth', {'OnlyOnTheFourthCD': b'\n'})
    read10 = '28000000001000000100'                   # READ(10), sector 16
    cd, image = make_disc(run, 'CdTest', {
        'scsicmd': SCSICMD, 'CD1': mksetupcd.cd_mount(1), 'CD2': mksetupcd.cd_mount(2),
        'OnlyOnTheFirstCD': b'\n',
        'reads': (scsi_script('RAM:scsicmd', [('SM0R', read10, 'READ 2048')], 0) +
                  scsi_script('RAM:scsicmd', [('SM1R', read10, 'READ 2048')], 1)).encode(),
        'third': scsi_script('RAM:scsicmd', [('SM2R', read10, 'READ 2048')], 2).encode(),
        'gone': (scsi_script('RAM:scsicmd', [('SM1T', '000000000000', '')], 1) +
                 scsi_script('RAM:scsicmd', [('SM0G', read10, 'READ 2048')], 0)).encode(),
        'back': scsi_script('RAM:scsicmd', [('SM1B', read10, 'READ 2048')], 1).encode()})
    stick = os.path.join(run, 'usbdisk.img')        # stick.img is the hw machine's boot stick
    with open(stick, 'wb') as f:
        f.truncate(1024 * 1024)

    def plug(name, iso, serial):
        """A USB CD-ROM drive with this serial number and disc."""
        return ['monitor:drive_add 0 if=none,id=%s,media=cdrom,readonly=on,format=raw,file=%s' % (name, iso),
                'plug:usb-storage,bus=%s,drive=%s,id=%s,serial=%s' % (bus, name, name, serial)]

    usb = (['--qemu=-device', '--qemu=qemu-xhci,id=cdusb'] if a.machine != 'hw' else []) + [
        '--qemu=-drive', '--qemu=if=none,id=usbcd,media=cdrom,readonly=on,format=raw,file=' + second,
        '--qemu=-device', '--qemu=usb-storage,bus=%s,drive=usbcd,id=usbcd,serial=AMITHLONCD1' % bus]
    steps = ([READY, 'shell'] + typed('copy CD0:#? RAM:', 4)
             + typed('copy RAM:CD1 DEVS:DOSDrivers/CD1') + typed('copy RAM:CD2 DEVS:DOSDrivers/CD2')
             + typed('mount DEVS:DOSDrivers/CD1', 4) + typed('mount DEVS:DOSDrivers/CD2', 4)
             + listed('CD0:', 'A0') + listed('CD1:', 'A1') + typed('execute RAM:reads', 8) + ['shot:two'])
    # A disk on USB, which must not become a CD-ROM unit, then a third drive.
    steps += (['monitor:drive_add 0 if=none,id=usbdisk,format=raw,file=' + stick,
               'plug:usb-storage,bus=%s,drive=usbdisk,id=usbdisk' % bus, 'wait:4']
              + plug('newdrive', third, 'AMITHLONCD3') + ['wait:10']
              + listed('CD2:', 'C2') + typed('execute RAM:third', 6) + ['shot:three'])
    # CD1:'s drive out: no disc there, CD0: goes on; then in again with
    # another disc.
    steps += (['monitor:device_del usbcd', 'wait:4'] + typed('execute RAM:gone', 8) + listed('CD0:', 'G0')
              + ['shot:gone'] + plug('again', fourth, 'AMITHLONCD1') + ['wait:10']
              + listed('CD1:', 'B1') + typed('execute RAM:back', 6) + ['shot:back', 'wait:3'])
    drive(a, run, ['--disk', disk, '--no-image', '--iso', cd, '--cd', 'drive'] + cd_log(a) + usb, steps)

    written, serial = read(disk), read(os.path.join(run, 'serial.log'))
    monitor = os.path.join(run, 'monitor.log')
    said = [line.strip() for line in (read(monitor).decode(errors='replace').splitlines()
                                      if os.path.exists(monitor) else [])
            if line.strip() not in ('', 'OK') and not line.startswith('> ')]
    check(not said, 'QEMU\'s monitor answered: %s' % ' / '.join(said))
    units = re.search(rb'cdinit: (\d+) CD-ROM units for AmigaOS.*: (\d+) with a drive, (\d+) waiting', serial)
    check(units and units.groups() == (b'3', b'2', b'1'),
          'cdinit did not make 3 units, 2 with a drive and 1 waiting: %s'
          % (units.group(0).decode() if units else 'no line'))
    ready = re.findall(rb'cdinit: CD-ROM drive ready as (/dev/sg[a-z]): ([^;]*);', serial)
    check([r[0] for r in ready] == [b'/dev/sga', b'/dev/sgb'], 'cdinit made %s, not /dev/sga and /dev/sgb'
          % ', '.join(r[0].decode() for r in ready))
    for mark, name, what in (('A0', b'OnlyOnTheFirstCD', 'CD0: at the start'),
                             ('A1', b'OnlyOnTheSecondCD', 'CD1: at the start'),
                             ('C2', b'OnlyOnTheThirdCD', 'CD2:, the drive plugged in later'),
                             ('G0', b'OnlyOnTheFirstCD', 'CD0: while CD1:\'s drive was out'),
                             ('B1', b'OnlyOnTheFourthCD', 'CD1: plugged in again')):
        text = listing(written, mark)
        check(name in text, '%s does not list %s: %s' % (what, name.decode(), text.decode(errors='replace')))
        others = [n for n in (b'OnlyOnTheFirstCD', b'OnlyOnTheSecondCD', b'OnlyOnTheThirdCD', b'OnlyOnTheFourthCD')
                  if n != name and n in text]
        check(not others, '%s lists the disc of another drive too: %s' % (what, b', '.join(others).decode()))
    results = scsi_results(written)
    for tag, what, disc in (('SM0R', 'READ(10) on unit 0', image), ('SM1R', 'READ(10) on unit 1', second_image),
                            ('SM2R', 'READ(10) on unit 2', third_image),
                            ('SM0G', 'READ(10) on unit 0 with unit 1\'s drive out', image),
                            ('SM1B', 'READ(10) on unit 1 plugged in again', fourth_image)):
        check_scsi(results, tag, what, total=sum(disc[16 * 2048:17 * 2048]), data=b'\x01CD001')
    check_scsi(results, 'SM1T', 'TEST UNIT READY on unit 1 with its drive out', sense=NO_DISC)
    taken = re.findall(rb'cdbridge: (/dev/sg[a-z]): (a drive plugged in is taken|the same drive is back'
                       rb'|another drive, plugged in after the first went away, is taken)[^:]*: ([^\n]*)', serial)
    summary = ['%s %s' % (t[0].decode(), t[1].decode()) for t in taken]
    check(summary == ['/dev/sgc a drive plugged in is taken', '/dev/sgb the same drive is back'],
          'cdbridge took drives as: %s; expected the new one on /dev/sgc, then the same one back on /dev/sgb'
          % ('; '.join(summary) or 'none'))
    check(b'AMITHLONCD3' in taken[0][2], 'the drive taken by /dev/sgc is not the one plugged in: %s'
          % taken[0][2].decode())
    check(re.search(rb'cdbridge: /dev/sgb: the drive \([^)]*\) is gone', serial),
          'cdbridge did not say that the drive of /dev/sgb was gone')
    check(not re.search(rb'cdbridge: /dev/sg[ac]: the drive \(', serial), 'cdbridge lost the drive of another unit')
    check(b'not a CD-ROM drive' not in serial and b'could not open the drive' not in serial,
          'cdbridge tried a device that is not a CD-ROM drive, or could not open one')
    return ('IDE/AHCI drive and USB drive as CD0: and CD1:, each listed and read; a third drive plugged in '
            'became CD2: (a USB disk plugged in before it was not taken); CD1:\'s drive pulled out (no disc '
            'there, CD0: read and listed meanwhile) and back with another disc, listed and read')


def test_cdstrict(a):
    run = directory_for('cdstrict')
    disk = fresh_boot_disk(run)
    commands = [('SR12', 'a80000000010000000010000', 'READ 2048'),      # READ(12): not on the list
                ('SR10', '28000000001000000100', 'READ 2048'),          # READ(10), 1 sector: on it
                ('S64K', '28000000001000002000', 'READ 65536'),         # 32 sectors: more than its 8
                ('STUR', '000000000000', '')]
    cd, image = make_disc(run, 'CdTest', {
        'scsicmd': SCSICMD, 'OnlyOnTheStrictCD': b'\n',
        'strict': ('FailAt 21\nDir >SYS:strict-disc.txt CD0:\n' + scsi_script('CD0:scsicmd', commands)).encode()})
    drive(a, run, ['--disk', disk, '--no-image', '--iso', cd, '--append', 'amithlon.cd_commands=strict'] + cd_log(a),
          [READY, 'shell'] + typed('execute CD0:strict', 12) + ['shot:strict', 'wait:3'])
    written, log = read(disk), kernel_log(a, run)
    results = scsi_results(written)
    check(b'cdinit: amithlon.cd_commands=strict' in read(os.path.join(run, 'serial.log')),
          'cdinit did not report the strict mode')
    check(b'OnlyOnTheStrictCD' in written, 'the CD was not listed in strict mode')
    check_scsi(results, 'SR12', 'READ(12) in strict mode', failed=True)
    check(b'command a8 not passed to the drive: amithlon.cd_commands=strict is set' in log,
          'the log does not say that READ(12) was refused because of the strict mode')
    check_scsi(results, 'SR10', 'READ(10) of one sector', total=sum(image[16 * 2048:17 * 2048]), data=b'\x01CD001')
    check_scsi(results, 'S64K', 'READ(10) of 32 sectors in strict mode', failed=True)
    check_scsi(results, 'STUR', 'TEST UNIT READY')
    return ('amithlon.cd_commands=strict: the CD is mounted and listed, one sector is read; READ(12) and '
            'a READ(10) of 64 kB are refused, with the reason in the log')


def typing(a, name, options, first=()):
    """Types ten commands that each append a line to a file on the boot disk:
    two the ordinary way, eight as bursts (drive.py), Return included.
    `first`: steps to run when the Workbench is up, before any of that."""
    run = directory_for(name)
    disk = fresh_boot_disk(run)
    lines = ['%s%d the quick brown fox jumps over the lazy dog 0123456789' % (name, n)
             for n in range(10)]
    steps = [READY] + list(first) + ['shell']
    for n, line in enumerate(lines):
        steps += ['%s:echo >>SYS:typed.txt %s\n' % ('type' if n < 2 else 'burst', line), 'wait:1']
    drive(a, run, ['--disk', disk, '--no-image'] + options, steps + ['wait:4', 'shot:typed'])
    written = read(disk)
    start = written.find(lines[0].encode())
    check(start >= 0, 'not even the first line typed reached the boot disk')
    expected = ''.join(line + '\n' for line in lines).encode()
    got = written[start:start + len(expected)]
    arrived = sum(1 for line in lines if (line + '\n').encode() in got)
    check(got == expected, 'only %d of %d typed lines arrived complete; the file begins:\n%s'
          % (arrived, len(lines), got.split(b'\0')[0].decode('latin-1')))
    return '%d characters typed, %d of them in bursts, all arrived' % (
        len(expected), sum(len(line) + 1 for line in lines[2:]))


def test_typing(a):
    return typing(a, 'typing', [])


def test_usb(a):
    if a.machine == 'hw':
        raise Skipped('the hw machine has nothing but a USB keyboard and mouse: see "typing"')
    # i8042=off removes QEMU's PS/2 controller, so the USB devices that
    # --input bridge adds are the only keyboard and mouse there are.
    return typing(a, 'usb', ['--input', 'bridge', '--qemu=-machine', '--qemu=pc,i8042=off'])


def test_laptop(a):
    # The first real machine was a laptop whose internal keyboard, a PS/2
    # device that Linux's atkbd driver had found, gave the Amiga no keys.
    # Until then this path had never run: every machine with Linux's
    # drivers in charge had been one without a PS/2 controller.
    # Ctrl-Alt-Del comes first: with Linux driving the keyboard, Linux sees
    # those keys too, and used to restart the machine on the spot.
    said = typing(a, 'laptop', ['--input', 'bridge-ps2'], ['chord:ctrl+alt+delete', 'wait:2'])
    log = read(os.path.join(OUT, 'laptop', 'serial.log')).decode('latin-1')
    report = '\n'.join(line for line in log.splitlines() if line.startswith('session: after 30 seconds'))
    keyboard = re.search(r'AT Translated Set 2 keyboard \(PS/2\): (\d+) key events', report)
    mouse = re.search(r'Mouse \(PS/2\): 0 key events, (\d+) button events, (\d+) movements', report)
    interrupt = re.search(r'interrupt 1 \(.*i8042\) has come (\d+) times', report)
    taken = re.search(r'taken (\d+) bytes from the keyboard and (\d+) from the mouse', report)
    check(keyboard and int(keyboard.group(1)) > 20 and mouse and int(mouse.group(1)) >= 4 and
          int(mouse.group(2)) > 5 and interrupt and int(interrupt.group(1)) > 20 and taken and
          int(taken.group(1)) > 20 and int(taken.group(2)) > 10,
          'the log does not have the counts of the PS/2 keyboard and mouse after 30 seconds; it has:\n'
          + report)
    counts = ('Linux\'s PS/2 keyboard and mouse through amithlon_ps2: %s; after 30 s the log counts %s '
              'key events and %s keyboard interrupts' % (said, keyboard.group(1), interrupt.group(1)))
    if a.machine != 'hw':
        return counts
    # The stick's last resort for a dead keyboard: no drivers of Linux, the
    # emulator at the real controller. --input ps2 puts the same options
    # behind the stick's own as that menu entry does.
    typing(a, 'laptop-direct', ['--input', 'ps2'])
    log = read(os.path.join(OUT, 'laptop-direct', 'serial.log'))
    check(b'amithlon_input_irq) has come' in log and b'keyboard and mouse come from Linux' not in log,
          'with --input ps2 the emulator did not drive the PS/2 controller itself')
    return counts + '; and with the emulator driving the controller itself, started from the stick'


def test_touchpad(a):
    # The wheel is "cursor up" to the Amiga with the setup CD's mouse
    # patch, and cursor up in a Shell is the command before.
    disks = installed_disks(a)
    run = directory_for('touchpad')
    mark = 'TOUCH%08d' % random.randrange(10 ** 8)
    # On the pc machine the pointer's place can be read off the picture.
    # The hw machine's picture is enlarged, which that check does not allow
    # for; there the two taps opening the Shell say that it arrived.
    # The second time with another finger lying still on the surface, which
    # must not be taken for scrolling with two fingers.
    steps = ['wait:22'] + (['touchat:300,200', 'shot:moved', 'touchat:180,260,rest', 'shot:thumb']
                           if a.machine != 'hw' else [])
    steps += ['move:-1400,-1100', 'wait:1', 'glide:40,440', 'wait:1', 'shot:pointed', 'dtap']
    steps += typed('echo >>Work:touch.txt %s' % mark, 2)
    # Two fingers, 6 mm upwards: one step of the wheel.
    steps += ['glide:0,-60,2', 'wait:1', 'key:ret', 'wait:3', 'shot:scrolled']
    drive(a, run, disks + ['--qemu=-device', '--qemu=virtio-multitouch-pci']
          + ([] if a.machine == 'hw' else ['--input', 'bridge-ps2']), steps + ['wait:9'])
    written = read(disks[3])
    lines = written.count(mark.encode() + b'\n')
    check(lines >= 1, 'the Shell was not opened by taps on the touch surface, or nothing could be typed '
          'into it: the pointer did not get to the icon, or the taps were no clicks')
    check(lines == 2, 'two fingers moving up on the touch surface did not fetch the last command back '
          '(the mark is on the disk %d times, not twice): no wheel step arrived' % lines)
    log = read(os.path.join(run, 'serial.log')).decode('latin-1')
    report = '\n'.join(line for line in log.splitlines() if line.startswith('session: after 30 seconds'))
    check(re.search(r'\(virtual, touch surface\): 0 key events, 0 button events, 0 movements, [1-9]', report),
          'the log does not count the touches of the touch surface after 30 seconds; it has:\n' + report)
    return ('a finger on a touch surface moves the pointer%s, two taps open the Shell, two fingers '
            'turn the wheel' % ('' if a.machine == 'hw' else ' to where the picture shows it'))


def test_keys(a):
    # A laptop's volume keys, on Linux's PS/2 keyboard as a laptop has it:
    # pressed in the middle of a Shell line, they must change the sound
    # card's main volume (as /hotkeys reports it) and put nothing into the
    # line. QEMU has no brightness or keyboard light keys and no backlight
    # devices: the report at the start must say so cleanly.
    run = directory_for('keys')
    disk = fresh_boot_disk(run)
    mark = 'KEYS%08d' % random.randrange(10 ** 8)
    keys = ['volumedown', 'volumedown', 'volumedown', 'volumeup', 'audiomute', 'audiomute']
    steps = [READY, 'shell', 'type:echo >>SYS:keys.txt %s-' % mark]
    for key in keys:
        steps += ['key:' + key, 'wait:1']
    steps += ['type:END', 'key:ret', 'wait:3', 'shot:typed', 'powerbutton', 'off:20']
    drive(a, run, ['--disk', disk, '--no-image', '--input', 'bridge-ps2', '--sound', 'none'], steps)
    written = read(disk)
    check(('%s-END\n' % mark).encode() in written,
          'the line typed around the volume keys did not arrive as typed: the keys put something into it, '
          'or a key was lost; the disk has: %r' % written[written.find(mark.encode()) - 40:][:120]
          if mark.encode() in written else 'the line typed around the volume keys is not on the disk')
    log = read(os.path.join(run, 'serial.log')).decode('latin-1')
    said = [line for line in log.splitlines() if line.startswith('hotkeys:')]
    told = '\n'.join(said) or '(nothing from hotkeys)'
    start = re.search(r'hotkeys: volume keys: card (\d+), (\w+) Playback Volume (\d+) of (\d+)\.\.(\d+)', log)
    check(start, 'hotkeys did not report the volume control the keys change; it said:\n' + told)
    for text in ('hotkeys: at the start: no screen backlight that Linux can set',
                 'hotkeys: at the start: no keyboard light that Linux can set'):
        check(text in log, 'hotkeys did not report "%s"; it said:\n%s' % (text, told))
    device = r'\(AT Translated Set 2 keyboard\)'
    steps = re.findall(r'hotkeys: volume (up|down) %s: \w+ Playback Volume (\d+) of' % device, log)
    check([direction for direction, _ in steps] == ['down', 'down', 'down', 'up'],
          'hotkeys did not report three times "volume down" and once "volume up" from the PS/2 keyboard; '
          'it said:\n' + told)
    levels = [int(start.group(3))] + [int(level) for _, level in steps]
    check(levels[1] < levels[0] and levels[2] < levels[1] and levels[3] < levels[2] and levels[4] > levels[3],
          'the volume did not go down three times and up once: %s; hotkeys said:\n%s' % (levels, told))
    mutes = re.findall(r'hotkeys: mute %s: sound (on|off)' % device, log)
    check(mutes == ['off', 'on'], 'mute pressed twice did not switch the sound off and on (%s); hotkeys said:\n%s'
          % (mutes, told))
    passed = re.search(r'session: at the end: keys for volume, brightness, keyboard light and pictures: (\d+) '
                       r'passed to /hotkeys, (\d+) lost', log)
    check(passed and passed.group(1) == str(len(keys)) and passed.group(2) == '0',
          'amithlon_ps2 does not count %d keys passed to /hotkeys at the end: %s'
          % (len(keys), passed.group(0) if passed else 'no such line'))
    return ('volume keys on the PS/2 keyboard: card %s %s from %d down to %d and up to %d in 3 dB steps, mute '
            'off and on, the Shell line around them intact; no backlight and no keyboard light reported'
            % (start.group(1), start.group(2), levels[0], levels[3], levels[4]))


def png_size(path):
    """Width and height of a PNG, and whether its pixel data decompresses
    to exactly the size they call for (zlib checks the Adler-32 sum)."""
    data = read(path)
    check(data[:8] == b'\x89PNG\r\n\x1a\n', '%s is not a PNG' % path)
    position, packed, header = 8, b'', None
    while position < len(data):
        length, kind = struct.unpack('>I4s', data[position:position + 8])
        body = data[position + 8:position + 8 + length]
        check(struct.unpack('>I', data[position + 8 + length:position + 12 + length])[0] == zlib.crc32(kind + body),
              '%s: the CRC of a %s chunk is wrong' % (path, kind.decode('latin-1')))
        if kind == b'IHDR':
            header = struct.unpack('>IIBBBBB', body)
        elif kind == b'IDAT':
            packed += body
        position += 12 + length
    check(header and header[2:4] == (8, 2), '%s is not an 8-bit RGB PNG' % path)
    check(len(zlib.decompress(packed)) == header[1] * (1 + 3 * header[0]),
          '%s: the pixel data has the wrong size' % path)
    return header[:2]


def share_alike(a_rows, b_rows, near=0):
    """The share of pixels that are the same in two pictures of one size, or
    differ by `near` at most in each colour."""
    same = total = 0
    for a_row, b_row in zip(a_rows, b_rows):
        for x in range(0, min(len(a_row), len(b_row)), 3):
            a_pixel, b_pixel = a_row[x:x + 3], b_row[x:x + 3]
            same += a_pixel == b_pixel or bool(near) and all(abs(i - j) <= near for i, j in zip(a_pixel, b_pixel))
            total += 1
    return same / max(total, 1)


def test_picture(a):
    # Print Screen on a laptop's PS/2 keyboard, under the two names QEMU
    # has for it (Print Screen, and SysRq, which is Alt with it), and F13,
    # the key of Apple's keyboards: each press must save two pictures, the
    # Amiga's video memory at its own size and what the presenter put on
    # the screen at the screen's, on the stick on the hw machine
    # (amithlon/pictures) and on the disk of shared files on the pc machine,
    # which has no stick. The pictures must be what the screen showed:
    # compared with QEMU's own screenshot, and with each other.
    run = directory_for('picture')
    shared = os.path.join(run, 'shared')
    os.makedirs(shared)
    options = ['--disk', fresh_boot_disk(run), '--no-image', '--input', 'bridge-ps2']
    options += ['--keep-stick'] if a.machine == 'hw' else ['--shared', shared]
    numbers = ('001', '002', '003')
    drive(a, run, options, [READY, 'key:print', 'wait:6', 'shot:screen', 'key:sysrq', 'wait:6', 'key:f13',
                            'wait:6', 'powerbutton', 'off:20'])
    if a.machine == 'hw':
        stick = os.path.join(run, 'stick.img')
        boot.mkusb.extract_tree(stick, boot.mkusb.PARTITION_START, 'amithlon/pictures',
                                os.path.join(shared, 'pictures'))
        os.unlink(stick)
    log = read(os.path.join(run, 'serial.log')).decode('latin-1')
    said = '\n'.join(line for line in log.splitlines() if 'hotkeys: Print' in line or 'hotkeys: F13' in line
                     or 'display: ' in line and 'picture' in line) or '(nothing about pictures)'
    asked = re.findall(r'hotkeys: (Print Screen|F13) \(AT Translated Set 2 keyboard\): a picture of the screen is '
                       r'being saved', log)
    check(asked == ['Print Screen', 'Print Screen', 'F13'],
          'hotkeys did not report two presses of Print Screen and one of F13; the log says:\n' + said)
    screen = HW_SCREEN if a.machine == 'hw' else (640, 480)
    where = 'amithlon/pictures' if a.machine == 'hw' else 'pictures on the disk of shared files'
    times = []
    for number in numbers:
        line = re.search(r'display: picture %s in %s: %s-amiga\.png, the Amiga\'s 640x480 in 8 bits, (\d+) kB; '
                         r'%s-screen\.png, the screen\'s %dx%d, (\d+) kB; (\d+) ms, the picture stood still '
                         r'(\d+|less than 1) ms' % (number, where, number, number, screen[0], screen[1]), log)
        check(line, 'the display did not report picture %s as saved; the log says:\n%s' % (number, said))
        times.append('%s ms (still %s ms)' % (line.group(3), line.group(4)))
    pictures = os.path.join(shared, 'pictures')
    names = sorted(os.listdir(pictures)) if os.path.isdir(pictures) else []
    check(names == [number + kind for number in numbers for kind in ('-amiga.png', '-screen.png')],
          'the pictures directory has %s, not the two pictures of three presses' % (names or 'nothing'))
    for number in numbers:
        check(png_size(os.path.join(pictures, number + '-amiga.png')) == (640, 480),
              '%s-amiga.png is not 640x480' % number)
        check(png_size(os.path.join(pictures, number + '-screen.png')) == screen,
              '%s-screen.png is not %dx%d' % ((number,) + screen))
    # The first pair, pixel by pixel.
    amiga = check_desktop(a, os.path.join(pictures, '001-amiga.png'), 640, 480, screen=(640, 480))
    shown = check_desktop(a, os.path.join(pictures, '001-screen.png'), 640, 480)
    alike = share_alike(amiga, shown)
    check(alike > 0.99, 'the Amiga\'s picture and the screen\'s differ in %.1f%% of the pixels'
          % (100 - 100 * alike))
    _, _, shot = png_pixels(os.path.join(run, 'screen.png'))
    _, _, whole = png_pixels(os.path.join(pictures, '001-screen.png'))
    alike_shot = share_alike(whole, shot)
    check(alike_shot > 0.98, 'the screen\'s picture and QEMU\'s screenshot differ in %.1f%% of the pixels'
          % (100 - 100 * alike_shot))
    passed = re.search(r'session: at the end: keys for volume, brightness, keyboard light and pictures: (\d+) '
                       r'passed to /hotkeys, (\d+) lost', log)
    check(passed and passed.group(1) == '3' and passed.group(2) == '0',
          'amithlon_ps2 does not count 3 keys passed to /hotkeys at the end: %s'
          % (passed.group(0) if passed else 'no such line'))
    return ('Print Screen, SysRq and F13: two pictures each in %s, the Amiga\'s 640x480 and the screen\'s %dx%d; '
            'the same pixels as each other (%.1f%%) and as QEMU\'s screenshot (%.1f%%); saved in %s'
            % (where, screen[0], screen[1], 100 * alike, 100 * alike_shot, ', '.join(times)))


# The colours of the CD's Workbench in 8 bits: its background, the blue of
# its highlighted things, white and black, as its 8-bit pictures have them.
WORKBENCH_COLOURS = (b'\xaa\xaa\xaa', b'\x66\x88\xbb', b'\xff\xff\xff', b'\x00\x00\x00')


def test_picturedeep(a):
    # The test above, with the Workbench in 16 bits (RGB565) and in 32 bits
    # (XRGB8888) instead of 8 through a palette: the two conversions of
    # picture_row() in userspace/supervisor/picture.h that the 8-bit test
    # never reaches. 16 bits at 1920x1080 is the Dell M4600 of
    # docs/REAL_HARDWARE.md, a panel of that size; on the hw machine it is
    # shown at its own size, and 800x600 in 32 bits is enlarged 1.6 times.
    # The screen mode is saved as the native and display tests do, and
    # Print Screen pressed once at the next boot.
    run = directory_for('picturedeep')
    if a.machine == 'hw':
        cases = (((1920, 1080), 16, (1920, 1080), None), ((800, 600), 32, HW_SCREEN, None),
                 ((800, 600), '16be', HW_SCREEN, None))
    else:
        # QEMU's card takes any resolution; 1920x1080 must be named.
        cases = (((1920, 1080), 16, None, (1920, 1080)), ((800, 600), 32, None, None),
                 ((800, 600), '16be', None, None))
    where = 'amithlon/pictures' if a.machine == 'hw' else 'pictures on the disk of shared files'
    found = []
    for mode, kind, screen, base in cases:
        depth = int(str(kind)[:2])
        case = os.path.join(run, '%dx%dx%s' % (mode + (kind,)))
        options = mode_saved(a, case, screen, base, mode, kind)
        shared = os.path.join(case, 'shared')
        os.makedirs(shared)
        options += ['--input', 'bridge-ps2']
        options += ['--keep-stick'] if a.machine == 'hw' else ['--shared', shared]
        second = drive(a, os.path.join(case, 'second'), options,
                       ['wait:16', 'at:%d,%d' % (mode[0] * 2 // 3, mode[1] * 2 // 3), 'key:print',
                        'wait:10', 'shot:screen', 'powerbutton', 'off:20'])
        if a.machine == 'hw':
            stick = os.path.join(second, 'stick.img')
            boot.mkusb.extract_tree(stick, boot.mkusb.PARTITION_START, 'amithlon/pictures',
                                    os.path.join(shared, 'pictures'))
            os.unlink(stick)
        log = read(os.path.join(second, 'serial.log')).decode('latin-1')
        said = '\n'.join(line for line in log.splitlines() if 'hotkeys: Print' in line or 'screen mode' in line
                         or 'display: ' in line) or '(nothing about pictures)'
        check('supervisor: screen mode %dx%d, %d bits' % (mode + (depth,)) in log,
              'the Workbench did not come up at %dx%d in %d bits; the log says:\n%s' % (mode + (depth, said)))
        shown = screen or mode
        line = re.search(r'display: picture 001 in %s: 001-amiga\.png, the Amiga\'s %dx%d in %d bits, (\d+) kB; '
                         r'001-screen\.png, the screen\'s %dx%d, (\d+) kB; (\d+) ms, the picture stood still '
                         r'(\d+|less than 1) ms' % ((where,) + mode + (depth,) + shown), log)
        check(line, 'the display did not report picture 001 as saved; the log says:\n' + said)
        pictures = os.path.join(shared, 'pictures')
        names = sorted(os.listdir(pictures)) if os.path.isdir(pictures) else []
        check(names == ['001-amiga.png', '001-screen.png'],
              'the pictures directory has %s, not the two pictures of one press' % (names or 'nothing'))
        amiga_path, screen_path = (os.path.join(pictures, name) for name in names)
        check(png_size(amiga_path) == mode, '001-amiga.png is not %dx%d' % mode)
        check(png_size(screen_path) == shown, '001-screen.png is not %dx%d' % shown)
        amiga = check_desktop(a, amiga_path, mode[0], mode[1], screen=mode)
        check_desktop(a, screen_path, mode[0], mode[1], screen=shown)
        # The screen's picture must be the Amiga's as the presenter
        # enlarges it, pixel for pixel, also where an enlargement of 1.6
        # mixes two Amiga pixels into one screen pixel.
        _, _, whole = png_pixels(screen_path)
        # A graphics chip rounds the mixed ones its own way.
        near = 3 if 'display: GPU presenter: ' in log else 0
        alike = share_alike(presented(amiga, mode[0], mode[1], shown), whole, near)
        check(alike > 0.99, '%dx%d in %d bits: the screen\'s picture differs from the Amiga\'s, as the presenter '
              'shows it, in %.1f%% of the pixels' % (mode + (depth, 100 - 100 * alike)))
        _, _, shot = png_pixels(os.path.join(second, 'screen.png'))
        alike_shot = share_alike(whole, shot)
        check(alike_shot > 0.98, '%dx%d in %d bits: the screen\'s picture and QEMU\'s screenshot differ in %.1f%% '
              'of the pixels' % (mode + (depth, 100 - 100 * alike_shot)))
        # The colours themselves, which the comparisons above cannot tell
        # if the presenter and the picture got them wrong the same way (red
        # and blue swapped, say): the four most common ones must be those
        # of the Workbench in 8 bits, in that order, to the 3 bits RGB565
        # drops. In 16 bits every pixel must also be 5 and 6 bits widened
        # by repeating their top bits.
        counts = {}
        for row in amiga:
            for x in range(0, len(row), 3):
                counts[row[x:x + 3]] = counts.get(row[x:x + 3], 0) + 1
        colours = sorted(counts, key=counts.get, reverse=True)
        check(len(colours) >= 4 and all(abs(c[i] - wanted[i]) <= 8 for c, wanted in zip(colours, WORKBENCH_COLOURS)
                                        for i in range(3)),
              '%dx%d in %d bits: the most common colours of the Amiga\'s picture are %s, not near the '
              'Workbench\'s %s' % (mode + (depth, ' '.join(c.hex() for c in colours[:4]),
                                          ' '.join(c.hex() for c in WORKBENCH_COLOURS))))
        if depth == 16:
            odd = [c.hex() for c in colours if c[0] & 7 != c[0] >> 5 or c[1] & 3 != c[1] >> 6 or c[2] & 7 != c[2] >> 5]
            check(not odd, '%dx%d in 16 bits: colours that are not RGB565 widened in the Amiga\'s picture: %s'
                  % (mode + (', '.join(sorted(odd)[:8]),)))
        found.append('%dx%d in %d bits (screen %dx%d): %s kB and %s kB, %s ms, the same pixels as each other '
                     '(%.1f%%) and as QEMU\'s screenshot (%.1f%%), %d colours, the most common %s'
                     % (mode + (depth,) + shown + (line.group(1), line.group(2), line.group(3), 100 * alike,
                                                   100 * alike_shot, len(colours),
                                                   ' '.join(c.hex() for c in colours[:4]))))
    return 'Print Screen with the Workbench in deeper modes, in %s: %s' % (where, '; '.join(found))


def fat_closed(image):
    """Is the FAT32 file system of a stick image marked as properly
    unmounted? Linux sets a bit in the boot sector while the volume is
    mounted for writing and clears it when it is unmounted or made
    read-only."""
    with open(image, 'rb') as f:
        f.seek(boot.mkusb.PARTITION_START + 0x41)
        return not f.read(1)[0] & 1


def test_power(a):
    run = directory_for('power')
    # 1. The button, in the moment after a line was written.
    button = os.path.join(run, 'button')
    os.makedirs(button)
    disk, mark = fresh_boot_disk(button), b'POWER%08d' % random.randrange(10 ** 8)
    drive(a, button, ['--disk', disk, '--no-image'] + (['--keep-stick'] if a.machine == 'hw' else []),
          [READY, 'shell', 'type:echo >SYS:p.txt %s' % mark.decode(), 'key:ret', 'powerbutton', 'off:20'])
    log = read(os.path.join(button, 'serial.log'))
    check(b'session: the power button was pressed' in log and b'session: switching off' in log,
          'the machine went off, but /session does not say that it did it for the power button')
    check(mark in read(disk), 'the line the Amiga wrote just before the power button was pressed is not '
          'on its disk')
    closed = ''
    if a.machine == 'hw':
        stick = os.path.join(button, 'stick.img')
        check(fat_closed(stick), 'the stick\'s file system was not unmounted: it is still marked as in use')
        os.unlink(stick)
        closed = ', the stick\'s file system closed properly'

    # 1b. The power key, which is how intel-hid and intel-vbtn report the
    # button of many Intel laptops: here the keyboard's own, on PS/2 as a
    # laptop's. Its line is at the kernel's info level, which the pc
    # machine's serial line only shows with loglevel=7.
    key = os.path.join(run, 'key')
    os.makedirs(key)
    disk, mark = fresh_boot_disk(key), b'POWERKEY%08d' % random.randrange(10 ** 8)
    drive(a, key, ['--disk', disk, '--no-image']
          + (['--keep-stick'] if a.machine == 'hw' else ['--input', 'bridge-ps2', '--append', 'loglevel=7']),
          [READY, 'shell', 'type:echo >SYS:k.txt %s' % mark.decode(), 'key:ret', 'key:power', 'off:20'])
    # The pc machine's PS/2 keyboard, the hw machine's USB one.
    check(b'amithlon_ps2: power key from ' + (b'QEMU QEMU USB Keyboard' if a.machine == 'hw'
                                              else b'AT Translated Set 2 keyboard') in kernel_log(a, key),
          'amithlon_ps2 did not report the power key from the keyboard')
    log = read(os.path.join(key, 'serial.log'))
    check(b'session: the power button was pressed' in log and b'session: switching off' in log,
          'the power key reached amithlon_ps2, but /session did not switch off for it')
    check(mark in read(disk), 'the line the Amiga wrote just before the power key is not on its disk')
    if a.machine == 'hw':
        stick = os.path.join(key, 'stick.img')
        check(fat_closed(stick), 'after the power key the stick\'s file system is still marked as in use')
        os.unlink(stick)

    # 2. The Amiga's own command, of the Amithlon update.
    disks = installed_disks(a)
    results = []
    for name, command, said, done in (
            ('powerdown', 'C:AmithlonC/reboot powerdown', b'the Amiga asks for the PC to be switched off',
             b'session: switching off'),
            ('restart', 'C:AmithlonC/reboot', b'the Amiga asks for the PC to be started again',
             b'session: restarting')):
        mark = b'%s%08d' % (name.upper().encode(), random.randrange(10 ** 8))
        # QEMU is run with -no-reboot: it ends when the machine restarts.
        drive(a, os.path.join(run, name), disks,
              ['wait:22', 'shell'] + typed('echo >Work:%s.txt %s' % (name, mark.decode()), 1)
              + ['type:' + command, 'key:ret', 'off:25'])
        log = read(os.path.join(run, name, 'serial.log'))
        check(said in log and b'session: the Amiga asked for it' in log and done in log,
              '"%s" ended the machine, but not through /session; the log ends:\n%s'
              % (command, b'\n'.join(log.splitlines()[-6:]).decode('latin-1')))
        check(mark in read(disks[3]), 'the line written before "%s" is not on the disk' % command)
        results.append('"%s"' % command)

    # 3. The button while a start that failed is kept on the screen.
    held = os.path.join(run, 'held')
    os.makedirs(held)
    broken = 'amithlon.memory=reserved' if a.machine == 'hw' else 'amithlon.display=firmware'
    drive(a, held, ['--disk', fresh_boot_disk(held), '--no-image', '--append', 'amithlon.hold=300 ' + broken],
          ['wait:12', 'shot:held', 'powerbutton', 'off:10'])
    log = read(os.path.join(held, 'serial.log'))
    check(b'The machine switches itself off in 300 seconds' in log,
          'the start that was to fail did not; the log ends:\n%s'
          % b'\n'.join(log.splitlines()[-6:]).decode('latin-1'))
    return ('power button: off in good order with the line written just before on the disk%s; the same '
            'for the power key, as intel-hid reports the button; %s from '
            'the Amiga; the button also ends the pause after a failed start' % (closed, ' and '.join(results)))


def test_disks(a):
    run = directory_for('disks')
    disk, work = fresh_boot_disk(run), os.path.join(run, 'work.hdf')
    tool(['mkdisk.py', work, '--size', '64', '--name', 'DH1'])
    on_work = b'WORKDISK%08d' % random.randrange(10 ** 8)
    on_boot = b'BOOTDISK%08d' % random.randrange(10 ** 8)
    options = ['--disk', disk, '--image', work]
    drive(a, os.path.join(run, 'first'), options,
          [READY, 'shell', 'type:format drive DH1: name Work quick ffs intl noicons', 'key:ret',
           'wait:2', 'key:ret', 'wait:8']
          + typed('echo %s >Work:w.txt' % on_work.decode())
          + typed('echo %s >SYS:s.txt' % on_boot.decode(), 5) + ['shot:written'])
    check(on_work in read(work), 'the file written to Work: did not reach the image')
    check(on_boot in read(disk), 'the file written to SYS: did not reach the image')
    # After the power-off each file is copied to the other disk, which only
    # works if AmigaOS can read it back.
    drive(a, os.path.join(run, 'second'), options,
          [READY, 'shell'] + typed('copy Work:w.txt SYS:w2.txt') + typed('copy SYS:s.txt Work:s2.txt')
          + typed('type Work:w.txt') + typed('type SYS:s.txt', 5) + ['shot:readback'])
    check(on_work in read(disk), 'Work:w.txt could not be read back after the power-off')
    check(on_boot in read(work), 'SYS:s.txt could not be read back after the power-off')
    return 'DH1: formatted; files on both disks survive a power-off'


def test_display(a):
    run = directory_for('display')
    options = ['--disk', fresh_boot_disk(run), '--no-image']
    modes = offered_modes(HW_SCREEN if a.machine == 'hw' else None)
    drive(a, os.path.join(run, 'first'), options,
          [READY, 'shell'] + typed('SYS:Prefs/ScreenMode', 5) + save_mode(modes, (800, 600), 16))
    second = drive(a, os.path.join(run, 'second'), options, ['wait:16', 'shot:workbench'])
    check_desktop(a, os.path.join(second, 'workbench.png'), 800, 600)
    log = read(os.path.join(second, 'serial.log'))
    check(b'800x600' in log, 'the serial log does not mention the 800x600 mode')
    if a.machine == 'hw':
        return ('saved 800x600 16-bit mode is used at the next boot, shown 1.6 times its size '
                'on the %dx%d screen' % HW_SCREEN)
    return 'saved 800x600 16-bit mode is used at the next boot'


def mode_saved(a, run, screen, base, mode, depth):
    """Saves a screen mode on a new boot disk, in a first boot. `screen` is
    the hw machine's; `base` is what amithlon.mode= names, if anything.
    Returns the options for booting from that disk."""
    os.makedirs(run)
    options = ['--disk', fresh_boot_disk(run), '--no-image']
    if a.machine == 'hw':
        options += ['--screen', '%dx%d' % screen]
    if base:
        options += ['--append', 'amithlon.mode=%dx%d' % base]
    modes = offered_modes(screen if a.machine == 'hw' else None, base)
    check(mode in modes, 'a mode of %dx%d would not be offered' % mode)
    drive(a, os.path.join(run, 'first'), options,
          [READY, 'shell'] + typed('SYS:Prefs/ScreenMode', 5) + save_mode(modes, mode, depth))
    return options


def mode_saved_and_used(a, run, screen, base, mode, depth):
    """Saves a screen mode on a new boot disk and starts from that disk
    again, which must come up in the mode. `screen` is the hw machine's;
    `base` is what amithlon.mode= names, if anything. Returns the options
    of the two boots."""
    options = mode_saved(a, run, screen, base, mode, depth)
    # The pointer is put somewhere, which drive.py checks on the picture.
    second = drive(a, os.path.join(run, 'second'), options,
                   ['wait:16', 'at:%d,%d' % (mode[0] * 2 // 3, mode[1] * 2 // 3), 'shot:workbench'])
    check_desktop(a, os.path.join(second, 'workbench.png'), mode[0], mode[1], screen)
    said = b'supervisor: screen mode %dx%d, %d bits' % (mode[0], mode[1], depth)
    check(said in read(os.path.join(second, 'serial.log')), 'the serial log lacks "%s"' % said.decode())
    return options


def test_native(a):
    run = directory_for('native')
    if a.machine != 'hw':
        # QEMU's card takes any resolution, so the screen has none of its
        # own and amithlon.mode= names one.
        mode = (1920, 1080)
        options = mode_saved_and_used(a, os.path.join(run, 'named'), None, mode, mode, 16)
        # Without the option the saved mode does not exist. AmigaOS then
        # opens the Workbench at 640x480 in few colours, as a window onto a
        # screen of the saved size that follows the pointer.
        without = drive(a, os.path.join(run, 'without'), options[:3], ['wait:16', 'shot:workbench'])
        check_desktop(a, os.path.join(without, 'workbench.png'), 640, 480, colours=4)
        return ('amithlon.mode=1920x1080 is offered, saved in 16 bits and used at the next boot, '
                'with the graphics card in that mode; without the option the same disk comes '
                'up at 640x480')
    # The screen's own resolution in each depth, on three screens.
    full = (1920, 1200)
    options = mode_saved_and_used(a, os.path.join(run, '1920x1200'), full, None, full, 32)
    mode_saved_and_used(a, os.path.join(run, '1920x1080'), (1920, 1080), None, (1920, 1080), 8)
    mode_saved_and_used(a, os.path.join(run, '1360x768'), (1360, 768), None, (1360, 768), 16)
    # The disk of the first one on a machine with another screen: "the
    # screen's own resolution" is that screen's.
    other = (1920, 1080)
    moved = drive(a, os.path.join(run, 'moved'), options[:3] + ['--screen', '%dx%d' % other],
                  ['wait:16', 'shot:workbench'])
    check_desktop(a, os.path.join(moved, 'workbench.png'), other[0], other[1], other)
    check(b'supervisor: screen mode 1920x1080, 32 bits' in read(os.path.join(moved, 'serial.log')),
          'the disk with the saved mode did not come up at 1920x1080 on a screen of that size')
    # And on one whose resolution the emulator has always had, so that no
    # mode is added: the saved one does not exist, AmigaOS takes 640x480.
    small = (1024, 768)
    plain = drive(a, os.path.join(run, 'plain'), options[:3] + ['--screen', '%dx%d' % small],
                  ['wait:16', 'shot:workbench'])
    check_desktop(a, os.path.join(plain, 'workbench.png'), 640, 480, small, colours=4)
    return ('the screen\'s own resolution is offered, saved and used at the next boot: 1920x1200 '
            'in 32 bits, 1920x1080 in 8, 1360x768 in 16, the pointer where it was put; the first '
            'disk comes up at 1920x1080 on such a screen and at 640x480 on one of 1024x768')


def test_scale(a):
    if a.machine != 'hw':
        raise Skipped('QEMU\'s card is switched to the Amiga\'s resolution: nothing is enlarged. '
                      'See --machine hw')
    run = directory_for('scale')
    screen, mode = (1920, 1200), (640, 480)
    found = []
    for scale in ('fit', 'integer', 'stretch'):
        options = ['--disk', fresh_boot_disk(run), '--no-image', '--screen', '%dx%d' % screen]
        if scale != 'fit':      # fit is what happens without the option
            options += ['--append', 'amithlon.scale=' + scale]
        # The pointer is put somewhere, which drive.py checks on the picture.
        shots = drive(a, os.path.join(run, scale), options, [READY, 'at:300,200', 'shot:workbench'])
        path = os.path.join(shots, 'workbench.png')
        check_desktop(a, path, mode[0], mode[1], screen, scale)
        left, top, width, height = shown_rectangle(screen, mode[0], mode[1], scale)
        _, _, rows = png_pixels(path)
        if scale == 'integer':
            # Nothing is smoothed: every Amiga pixel is a square of one colour.
            factor = width // mode[0]
            for y in range(top, top + height, factor * 3):
                row = rows[y]
                for x in range(left, left + width, factor):
                    check(row[x * 3:(x + factor) * 3] == row[x * 3:x * 3 + 3] * factor and
                          rows[y + factor - 1][x * 3:(x + factor) * 3] == row[x * 3:(x + factor) * 3],
                          '%s: the Amiga pixel at %d,%d is not one colour' % (path, x, y))
        found.append('%s %dx%d' % (scale, width, height))
    return ('a 640x480 Workbench on a screen of %dx%d: %s; the pointer where it was put each time'
            % (screen + (', '.join(found),)))


INSTALLED = []  # set once the install below has run in this session


def installed_disks(a):
    """A boot disk and a work disk on which the setup CD's install has been run once."""
    run = os.path.join(OUT, 'setup')
    disk, work = os.path.join(run, 'boot.hdf'), os.path.join(run, 'work.hdf')
    if not INSTALLED:
        run = directory_for('setup')
        cd = os.path.join(run, 'setup.iso')
        fresh_boot_disk(run)
        tool(['mkdisk.py', work, '--size', '128', '--name', 'DH1'])
        tool(['mksetupcd.py', '--iso', a.iso, '--update', a.update, '-o', cd])
        drive(a, os.path.join(run, 'install'), ['--disk', disk, '--image', work, '--iso', cd],
              [READY, 'shell', 'type:format drive DH1: name Work quick ffs intl noicons', 'key:ret',
               'wait:2', 'key:ret', 'wait:10'] + typed('execute CD0:install', 25) + ['shot:installed'])
        INSTALLED.append(run)
    return ['--disk', disk, '--image', work]


def tone_recorded(wav, report_file):
    """Checks a recording of the setup CD's test tone; returns the two frequencies."""
    report = subprocess.run([sys.executable, os.path.join(HERE, 'wavcheck.py'), wav],
                            capture_output=True, text=True).stdout
    with open(report_file, 'w') as f:
        f.write(report)
    tones = {}
    for line in report.splitlines():
        found = re.match(r'\s*channel ([01]):.*dominant ([0-9.]+) Hz', line)
        if found:
            tones['left' if found.group(1) == '0' else 'right'] = float(found.group(2))
    check(abs(tones.get('left', 0) - 440) < 5 and abs(tones.get('right', 0) - 880) < 10,
          'expected 440 Hz left and 880 Hz right, wavcheck says:\n' + report)
    return tones['left'], tones['right']


def play_tone(a, name, options, expected):
    """Plays the setup CD's test tone on the sound card that the options
    give the machine and checks the recording, and that /soundinit said
    each of the expected things about the card it chose."""
    disks = installed_disks(a)
    run = directory_for(name)
    wav = os.path.join(run, 'tone.wav')
    drive(a, os.path.join(run, 'play'), disks + ['--sound', 'wav,path=' + wav] + options,
          ['wait:22', 'shell'] + typed('copy Work:tone.aiff AUDIO:', 7) + ['shot:played'])
    log = read(os.path.join(run, 'play', 'serial.log'))
    for text in expected:
        check(text in log, 'the serial log lacks "%s"; soundinit said:\n%s' % (
            text.decode(), b'\n'.join(l for l in log.splitlines() if l.startswith(b'soundinit:')).decode()))
    return tone_recorded(wav, os.path.join(run, 'wavcheck.txt'))


def test_sound(a):
    # The card each machine has by default: the pc machine the AC97 card the
    # port was developed with, the hw machine HD Audio, as a real PC.
    card, said = (('HD Audio', b'(driver HDA-Intel)') if a.machine == 'hw' else
                  ('AC97', b'(driver ICH)'))
    tones = play_tone(a, 'sound', [], [said, b'soundinit: /dev/dsp0 (14:3) is card 0 device 0'])
    return 'tone recorded on %s: %.0f Hz left, %.0f Hz right' % ((card,) + tones)


def test_hda(a):
    # Two cards, as a real PC often has: an AC97 card, which becomes card 0
    # and would be chosen, and HD Audio with a codec that has an output and
    # nothing to record from. The command line chooses the second and sets
    # the volume: 80 is 10 dB below full, 64 of the 0..74 of this codec.
    tones = play_tone(a, 'hda', ['--sound-card', 'none', '--append', 'amithlon.sound=1 amithlon.volume=80',
                                 '--qemu=-device', '--qemu=AC97,audiodev=snd',
                                 '--qemu=-device', '--qemu=intel-hda,id=hda',
                                 '--qemu=-device', '--qemu=hda-output,bus=hda.0,audiodev=snd'],
                      [b'soundinit: using card 1 device 0 (amithlon.sound is set)',
                       b'soundinit: card 1: Master Playback Switch: on, was off',
                       b'soundinit: card 1: Master Playback Volume: 64 of 0..74 (-10.00 dB)',
                       b'soundinit: /dev/dsp0 (14:19) is card 1 device 0',
                       b'it cannot record'])
    return ('HD Audio as the second of two cards, chosen with amithlon.sound=1, an output that '
            'cannot record: %.0f Hz left, %.0f Hz right' % tones)


def test_usbsound(a):
    # QEMU's USB sound device plays at 48000 Hz and at no other rate, which
    # is not the 44100 Hz that AHI is set to.
    tones = play_tone(a, 'usbsound', ['--sound-card', 'usb'],
                      [b'(driver USB-Audio)', b'not at 44100 Hz: at 48000 to 48000 Hz',
                       b'soundinit: /dev/dsp0 (14:3) is card 0 device 0'])
    return 'USB sound device that only plays at 48000 Hz: %.0f Hz left, %.0f Hz right' % tones


def host_resolves(name):
    """Can this host turn a name into an address? Then the Amiga, whose name
    server is QEMU passing questions on to the host's, has to as well."""
    try:
        return subprocess.run([sys.executable, '-c', 'import socket, sys; socket.gethostbyname(sys.argv[1])',
                               name], capture_output=True, timeout=8).returncode == 0
    except subprocess.TimeoutExpired:
        return False


def netinit_said(run):
    """The lines of /netinit. On the hw machine from the log file on the
    stick: the serial line there is written without waiting for it, and
    loses lines when many come at once, as they do when a wireless network
    is joined. A line of /netinit's child, which comes when the emulator is
    running, may stand behind something the emulator printed without
    ending its line."""
    log = os.path.join(run, 'log.txt')
    return b'\n'.join(line[line.find(b'netinit:'):]
                      for line in read(log if os.path.exists(log) else os.path.join(run, 'serial.log')).splitlines()
                      if b'netinit:' in line).decode('latin-1')


def network_session(a, name, options, net, address, pings, extra=(), card=None, before=(), first=()):
    """One boot on QEMU's user network moved to 192.168.<net>.0/24. The Amiga
    writes what it has to the work disk, each answer to a file of its own,
    short enough to be in one piece there: its interface, pings of the
    gateway (.2) and of the name server (.3), and its resolv.conf, which
    is on that disk anyway. Returns the work disk's contents and what
    /netinit said. `card`: the QEMU options of another network card than
    the machine's usual one. `before`: steps to run once the Shell is open,
    before any of that. `first`: steps at once, before Linux has started."""
    disks = installed_disks(a)
    run = directory_for(name)
    net = '192.168.%d' % net
    steps = (typed('AmiTCP:bin/ping >RAM:n-gateway -c %d -s 1400 %s.2' % (pings, net), pings + 3)
             + typed('AmiTCP:bin/ifconfig >RAM:n-address eth0', 2)
             + typed('AmiTCP:bin/ping >RAM:n-dns -c 1 %s.3' % net, 3))
    for step in extra:
        steps += typed(*step)
    drive(a, run, disks + (card or ['--net', '--subnet', net + '.0/24']) + options,
          list(first) + ['wait:22', 'shell'] + list(before) + steps + typed('type RAM:n-gateway', 2)
          + typed('copy RAM:n-#? Work:', 5) + ['shot:ping'])
    written, said = read(disks[3]), netinit_said(run)
    for text, meaning in (
            (b'inet %s netmask FFFFFF00' % address.encode(), 'the Amiga\'s eth0 does not have the address ' + address),
            (b'--- %s.2 ping statistics ---\n%d packets transmitted, %d packets received, 0%% packet loss'
             % (net.encode(), pings, pings), 'ping of the gateway %s.2: not %d of %d answers' % (net, pings, pings)),
            (b'--- %s.3 ping statistics ---\n1 packets transmitted, 1 packets received' % net.encode(),
             'no answer to a ping of the name server %s.3' % net)):
        check(text in written, '%s; /netinit said:\n%s' % (meaning, said))
    return written, said


def test_net(a):
    # If this host cannot resolve names, neither can the Amiga behind it.
    name = 'example.com' if host_resolves('example.com') else None
    written, said = network_session(a, 'net', [], 76, '192.168.76.15', 3,
                                    [('AmiTCP:bin/ping >RAM:n-name -c 1 ' + name, 6)] if name else [])
    check('netinit: DHCP after' in said and
          'the Amiga gets 192.168.76.15/24, gateway 192.168.76.2, name server 192.168.76.3' in said,
          'the Linux side did not get the address from the DHCP server; /netinit said:\n' + said)
    check(b'S:Configure-Network (dhcp)\nNAMESERVER 192.168.76.3\n' in written,
          'the Amiga\'s resolv.conf does not name the DHCP server\'s name server')
    # "PING example.com (ADDRESS)": the name was resolved, whether or not
    # this host lets a ping out to the Internet.
    check(not name or b'PING %s (' % name.encode() in written, 'the Amiga could not resolve %s' % name)
    return ('address by DHCP on 192.168.76.0/24; ping of the gateway with 1400-byte packets: 0%% loss; %s'
            % ('%s resolved' % name if name else 'name resolution not checked (this host resolves no names)'))


def test_static(a):
    # .50 is not what QEMU's DHCP server hands out (.15), and it would not
    # name the second name server.
    written, said = network_session(
        a, 'static', ['--append', 'amithlon.ip=192.168.77.50/24 amithlon.gateway=192.168.77.2 '
                      'amithlon.dns=192.168.77.3,192.168.77.2'], 77, '192.168.77.50', 2)
    check('netinit: amithlon.ip: the Amiga gets 192.168.77.50/24, gateway 192.168.77.2, name server '
          '192.168.77.3, 192.168.77.2' in said and 'DHCP' not in said,
          'the Linux side did not take the address from the command line; /netinit said:\n' + said)
    check(b'S:Configure-Network (static)\nNAMESERVER 192.168.77.3\nNAMESERVER 192.168.77.2\n' in written,
          'the Amiga\'s resolv.conf does not have the two name servers of the command line')
    return 'address, gateway and name servers from the kernel command line: 192.168.77.50, ping of the gateway'


def test_nodhcp(a):
    disks = installed_disks(a)
    run = directory_for('nodhcp')
    mark = b'NODHCP-%08d' % random.randrange(10 ** 8)
    # A card on a hub with no other port. The Linux side asks for 40 s; the
    # Shell is opened and used before that is over.
    drive(a, run, disks + ['--append', 'amithlon.net_wait=40', '--qemu=-netdev', '--qemu=hubport,id=nobody,hubid=0',
                           '--qemu=-device', '--qemu=%s,netdev=nobody' % ('e1000e' if a.machine == 'hw' else 'e1000')],
          ['wait:22', 'shell'] + typed('echo >RAM:d-early %s' % mark.decode(), 1)
          + typed('type >>RAM:d-early T:Network-Settings', 1) + typed('copy RAM:d-early Work:', 2)
          + ['shot:early', 'wait:24'] + typed('type >RAM:d-late T:Network-Settings', 1)
          + typed('AmiTCP:bin/ping >RAM:d-self -c 2 127.0.0.1', 4)
          + typed('AmiTCP:bin/ifconfig >RAM:d-address eth0', 2) + typed('copy RAM:d-#? Work:', 5) + ['shot:late'])
    written, said = read(disks[3]), netinit_said(run)
    check(mark in written, 'the Amiga did not start, or its Shell could not be used')
    check(mark + b'\n; The network settings of this start, from the Linux side (/netinit).\n'
          b'; DHCP has not answered yet.\nSet netstate pending\n' in written,
          'the Shell was not in use while the Linux side was still asking for an address')
    check('eth0 has a link, but no DHCP server answered within 40 s' in said,
          'the log does not say that no DHCP server answered; /netinit said:\n' + said)
    check(b'; No DHCP server answered within 40 seconds.\nSet netstate none\n' in written,
          'the Amiga was not told that there is no address')
    check(b'--- 127.0.0.1 ping statistics ---\n2 packets transmitted, 2 packets received' in written,
          'the TCP/IP stack was not started without an address')
    check(b'inet 0.0.0.0 netmask 0' in written, 'the Amiga\'s eth0 has an address although nobody gave one')
    return ('no DHCP answer: the Shell is in use while Linux still asks; after 40 s the log says so and '
            'the stack runs with its loopback interface only')


def test_netcard(a):
    # Two cards, as on the ASUS Rampage V Edition 10 of 2026-10-19: eth0
    # on a hub with nothing else on it, the DHCP network behind eth1, and
    # amithlon.net_card=eth1. The hardware addresses tell which card the
    # Amiga got.
    model = 'e1000e' if a.machine == 'hw' else 'e1000'
    written, said = network_session(
        a, 'netcard', ['--append', 'amithlon.net_card=eth1'], 87, '192.168.87.15', 2,
        card=['--qemu=-netdev', '--qemu=hubport,id=nobody,hubid=0',
              '--qemu=-device', '--qemu=%s,netdev=nobody,mac=52:54:00:87:00:01' % model,
              '--qemu=-netdev', '--qemu=user,id=wired,net=192.168.87.0/24',
              '--qemu=-device', '--qemu=%s,netdev=wired,mac=52:54:00:87:00:02' % model])
    check('amithlon.net_card=eth1: that card is now eth0, the Amiga\'s, and the one the kernel called eth0 '
          'is now eth1' in said and 'hardware address 52:54:00:87:00:02)' in said and
          'there is a second network card, eth1' in said and
          'the Amiga gets 192.168.87.15/24, gateway 192.168.87.2' in said,
          'the second card was not made the Amiga\'s; /netinit said:\n' + said)
    return ('two cards, the network behind the second: amithlon.net_card=eth1 gives the Amiga that one, '
            'address by DHCP and ping of the gateway')


def usb_network(a, net, device=True):
    """The QEMU options of a USB network adapter on 192.168.<net>.0/24: the
    network behind it, and the adapter itself unless it is to be plugged in
    later. The hw machine has a USB 3 controller; the pc machine gets one."""
    options = ['--qemu=-netdev', '--qemu=user,id=adapter,net=192.168.%d.0/24' % net]
    if a.machine != 'hw':
        options += ['--qemu=-device', '--qemu=qemu-xhci,id=xhci']
    return options + (['--qemu=-device', '--qemu=' + USB_ADAPTER] if device else [])


USB_ADAPTER = 'usb-net,netdev=adapter,bus=xhci.0'


def test_usbnet(a):
    # There from the start. QEMU's adapter reports a hardware address that
    # is marked as made up, so the kernel calls it usb0, and it is found
    # when /netinit has already looked.
    written, said = network_session(a, 'usbnet', [], 80, '192.168.80.15', 3, card=usb_network(a, 80))
    driver = re.search(r'netinit: eth0 is up \(driver (\w+), card usb-', said)
    check(driver and 'it is now eth0, the name the Amiga\'s driver opens' in said and
          'the Amiga gets 192.168.80.15/24, gateway 192.168.80.2' in said,
          'the USB network adapter was not taken, renamed and given an address; /netinit said:\n' + said)
    first = 'there at the start (driver %s, renamed from usb0)' % driver.group(1)

    # Plugged in when the Amiga has been running without any card. Before
    # that the stack's commands must be there, and its loopback interface.
    # Another name and another number of pings than the other network tests
    # use: their answers are still somewhere on this work disk.
    name = 'example.org' if host_resolves('example.org') else None
    written, said = network_session(
        a, 'usbnet-late', [], 81, '192.168.81.15', 3, card=usb_network(a, 81, device=False),
        before=typed('ping >RAM:n-self -c 3 127.0.0.1', 5) + typed('type >RAM:n-early T:Network-Settings', 1)
        + ['plug:' + USB_ADAPTER, 'wait:20'],
        extra=[('ping >RAM:n-name -c 1 ' + name, 6)] if name else [])
    check(b'--- 127.0.0.1 ping statistics ---\n3 packets transmitted, 3 packets received' in written,
          'without a network card "ping" was not to be had from the Shell, or the stack\'s own '
          'interface was not up')
    check(b'Set netstate nocard' in written, 'the Amiga was not told that there is no card yet')
    check('no network card yet' in said and re.search(r'that network card appeared \d+ s after', said) and
          'the Amiga gets 192.168.81.15/24, gateway 192.168.81.2' in said,
          'the adapter that was plugged in later was not taken; /netinit said:\n' + said)
    check(not name or b'PING %s (' % name.encode() in written,
          'with the adapter plugged in late the Amiga could not resolve %s' % name)

    # A card there from the start, but its cable has no link until the Amiga has
    # been running for a while (QEMU takes the cable out before Linux has
    # started and puts it back later). Until 2026-10-14 the Linux side gave
    # up after amithlon.net_wait seconds and a cable plugged in later was
    # never used.
    written, said = network_session(
        a, 'usbnet-link', ['--append', 'amithlon.net_wait=10'], 79, '192.168.79.15', 2,
        # QEMU's USB adapter does not tell Linux of a missing link; its
        # PCI cards do.
        card=['--qemu=-netdev', '--qemu=user,id=late,net=192.168.79.0/24', '--qemu=-device',
              '--qemu=%s,netdev=late,id=latecard' % ('e1000e' if a.machine == 'hw' else 'e1000')],
        first=['monitor:set_link latecard off'],
        before=['monitor:set_link latecard on', 'wait:15'])
    check('eth0 has no link after 10 s (no cable?); the Amiga starts without a network' in said and
          re.search(r'netinit: eth0 has a link, \d+ s after it was brought up', said) and
          'the Amiga gets 192.168.79.15/24, gateway 192.168.79.2' in said,
          'a cable that got its link after the Amiga had started was not used; /netinit said:\n' + said)
    return ('USB network adapter %s and plugged in after the Amiga had started without a card: address by '
            'DHCP and ping of the gateway each time; "ping" works before there is a card%s; a cable that '
            'gets its link only after the Amiga has started is used then'
            % (first, '; %s resolved after the late one' % name if name else ''))


RIG_IMAGE = os.path.join(HERE, 'build', 'initramfs-wifirig.cpio.gz')
# With spaces, as a home network's often are; the rig's own options, which
# are words of the kernel command line, have a + for each.
WIFI_NAME, WIFI_PASSWORD = 'Rig Net', 'correct horse battery'
# The processor of every boot with a wireless card: a Westmere of 2010,
# without AVX. wpa_supplicant and hostapd are the only programs of the
# image that are not built here with -nostdlib, and on 2026-10-15
# wpa_supplicant died at once of an AVX2 instruction on a Dell Precision
# M4600 (Sandy Bridge: AVX, no AVX2): it had been linked with the build
# host's static glibc, compiled for newer processors.
#
# Why not "SandyBridge", the processor of that laptop: under KVM the -cpu
# model only changes what the processor says it has (CPUID). An
# instruction the host has still runs, and that wpa_supplicant ran fine
# under it (tried). What KVM can stop is AVX as a whole: on a processor
# that does not report it the guest kernel never switches on its
# registers, and every AVX or AVX2 instruction then traps, as on the
# laptop. Under it that wpa_supplicant ended with signal 4, three times,
# as on the laptop. It is stricter than the laptop, which is fine: nothing
# in the image may use AVX without asking the processor first.
#
# Always, not as an option, because the Wi-Fi tests are where those
# programs run and an option would not be given; it costs nothing, and the
# other tests keep the host's processor.
WIFI_CPU = 'Westmere'


def check_supplicant_ran(said):
    """wpa_supplicant has not ended of a signal, as one built for a newer
    processor does (signal 4, SIGILL)."""
    check('wpa_supplicant has ended (signal' not in said,
          'wpa_supplicant ended of a signal on a %s processor; /netinit said:\n%s' % (WIFI_CPU, said))


def wifi_options(kind, name=WIFI_NAME, password=WIFI_PASSWORD, rig_name=WIFI_NAME, rig_password=WIFI_PASSWORD,
                 more=''):
    """The options of a boot with a wireless card: the test image, what the
    owner's amithlon/wifi.txt says, and the access point that is there."""
    if not os.path.exists(RIG_IMAGE):
        raise Skipped('no build/initramfs-wifirig.cpio.gz: "make wifi" and "make rig" build the test '
                      'image with the wireless network of software in it')
    return ['--initrd', RIG_IMAGE, '--cpu', WIFI_CPU, '--wifi-ssid', name, '--wifi-password', password,
            '--append', ('amithlon.wifi_rig=%s amithlon.wifi_rig_ssid=%s amithlon.wifi_rig_password=%s %s'
                         % (kind, rig_name.replace(' ', '+'), rig_password.replace(' ', '+'), more)).strip()]


def whole_log(run):
    """Everything a boot logged: the serial line and, on the hw machine, the
    file on the stick, which has the kernel's messages as well."""
    log = read(os.path.join(run, 'serial.log'))
    if os.path.exists(os.path.join(run, 'log.txt')):
        log += read(os.path.join(run, 'log.txt'))
    return log


def test_wifi(a):
    name = 'example.net' if host_resolves('example.net') else None
    written, said = network_session(a, 'wifi', wifi_options('wpa2'), 82, '192.168.82.15', 3,
                                    [('AmiTCP:bin/ping >RAM:n-name -c 1 ' + name, 6)] if name else [])
    joined = re.search(r'netinit: Wi-Fi: joined "Rig Net" after \d+ s: access point 02:00:00:00:01:00, '
                       r'2437 MHz, signal (-\d+) dBm, security WPA2-PSK, cipher CCMP', said)
    check_supplicant_ran(said)
    check('driver mac80211_hwsim' in said and 'it is now eth0, the name the Amiga\'s driver opens' in said
          and joined, 'the wireless card did not join the WPA2 network; /netinit said:\n' + said)
    # A kernel message can cut into this line on the serial port (seen once,
    # 2026-10-14: "the Amiga gets 192.168.82[10.132] amithlon_sg_front: ...").
    # The address itself is proven by the Amiga's ifconfig above; the cut
    # line is then taken for what it begins as.
    check('netinit: DHCP after' in said and
          ('the Amiga gets 192.168.82.15/24, gateway 192.168.82.2, name server 192.168.82.3' in said
           or re.search(r'the Amiga gets 192\.168\.82[.0-9/]*\[ *\d+\.\d+\] ', said)),
          'no address from the DHCP server behind the access point; /netinit said:\n' + said)
    check(not name or b'PING %s (' % name.encode() in written,
          'over the wireless network the Amiga could not resolve %s' % name)
    log = whole_log(os.path.join(OUT, 'wifi'))
    check(WIFI_PASSWORD.encode() not in log, 'the passphrase of the wireless network is in the log')
    check(b'regulatory.db is malformed' not in log and b'failed to load regulatory.db' not in log
          and b'Problem loading in-kernel X.509' not in log,
          'the kernel did not take the regulatory database of the image')

    # WPA3, and an access point that goes away 90 s after the start, for
    # ten seconds. The Amiga's "wait" spans that, from about 50 s on a fast
    # host and 80 s on one that emulates the processor (there, with 70 s and
    # a wait of 50, the one ping of the name server fell into the gap).
    written, said = network_session(
        a, 'wifi-wpa3', wifi_options('wpa3', more='amithlon.wifi_rig_restart=90'), 83, '192.168.83.15', 3,
        [('wait 70', 72), ('AmiTCP:bin/ping >RAM:n-again -c 4 192.168.83.2', 8)])
    check_supplicant_ran(said)
    check(re.search(r'Wi-Fi: joined "Rig Net" after \d+ s: .* security SAE \(WPA3\), cipher CCMP', said),
          'the wireless card did not join the WPA3 network; /netinit said:\n' + said)
    check(re.search(r'Wi-Fi: the connection to "Rig Net" is lost \(reason \d+\)', said)
          and re.search(r'Wi-Fi: back on "Rig Net" after \d+ s', said),
          'the log does not tell of the access point going away and coming back; /netinit said:\n' + said)
    check(b'--- 192.168.83.2 ping statistics ---\n4 packets transmitted, 4 packets received' in written,
          'after the access point had come back, the Amiga\'s pings were not all answered; /netinit '
          'said:\n' + said)
    return ('software radio and access point: WPA2 network joined (signal %s dBm), address by DHCP through '
            'it, ping of the gateway with 1400-byte packets: 0%% loss, %s; passphrase not in the log; '
            'WPA3 network joined, lost when the access point was switched off, joined again, pings answered'
            % (joined.group(1), '%s resolved' % name if name else 'name resolution not checked'))


def wifi_without_network(a, name, options, expected):
    """A boot in which the wireless network cannot be joined: the Amiga has
    to start all the same, and has to be told to go on asking. Returns
    what /netinit said."""
    disks = installed_disks(a)
    run = directory_for(name)
    mark = b'WIFI-%08d' % random.randrange(10 ** 8)
    drive(a, run, disks + ['--net', '--subnet', '192.168.84.0/24', '--append', 'amithlon.net_wait=25'] + options,
          ['wait:22', 'shell'] + typed('echo >RAM:w-%s %s' % (name, mark.decode()), 1) + ['wait:12']
          + typed('type >>RAM:w-%s T:Network-Settings' % name, 1)
          + typed('AmiTCP:bin/ping >>RAM:w-%s -c 2 127.0.0.1' % name, 4)
          + typed('copy RAM:w-#? Work:', 4) + ['shot:used'])
    written, said = read(disks[3]), netinit_said(run)
    check(mark in written, 'the Amiga did not start, or its Shell could not be used; /netinit said:\n' + said)
    check_supplicant_ran(said)
    for text in expected:
        check(re.search(text, said), 'the log lacks "%s"; /netinit said:\n%s' % (text, said))
    check('is not joined after 25 s; the Amiga starts without a network' in said,
          'the log does not say that the network was not joined in time; /netinit said:\n' + said)
    start = written.find(mark)
    check(b'Set netstate nocard' in written[start:start + 700],
          'the Amiga was not told to go on asking for its network settings')
    check(b'--- 127.0.0.1 ping statistics ---\n2 packets transmitted, 2 packets received'
          in written[start:start + 1500], 'the TCP/IP stack was not started without a network')
    check(WIFI_PASSWORD.encode() not in whole_log(run) and b'wrong horse' not in whole_log(run),
          'a passphrase is in the log')
    return said


def test_wifibad(a):
    wifi_without_network(a, 'wifi-key', wifi_options('wpa2', password='wrong horse battery'),
                         ['Wi-Fi: "Rig Net" was found, and its access point does not accept the passphrase'])
    wifi_without_network(a, 'wifi-name', wifi_options('wpa2', name='rig net'),
                         ['Wi-Fi: no network named "rig net" is in reach',
                          r'Wi-Fi: in reach: "Rig Net" 2437 MHz -\d+ dBm'])
    return ('wrong passphrase, and a network name that is not there: the log says which, and for the '
            'second which networks are in reach; the Amiga starts each time, with its TCP/IP stack on '
            'the loopback interface, and goes on asking')


def test_wificable(a):
    card = 'e1000e' if a.machine == 'hw' else 'e1000'
    run = directory_for('wifi-cable')
    disks = installed_disks(a)
    # The network card is not put behind the access point: it is a cable
    # with a DHCP server, beside a wireless card that could join a network.
    drive(a, run, disks + ['--net', '--subnet', '192.168.85.0/24']
          + wifi_options('wpa2', more='amithlon.wifi_rig_cable=keep'), ['wait:20'])
    said = netinit_said(run)
    check('eth0 has a link: the cable is the Amiga\'s network, and the wireless card is not used' in said
          and 'the Amiga gets 192.168.85.15/24' in said and 'joined' not in said,
          'with a cable that has a link, the cable was not used; /netinit said:\n' + said)

    # The same card without a link: QEMU takes the cable out before Linux
    # has started.
    run = directory_for('wifi-nolink')
    drive(a, run, disks + ['--qemu=-netdev', '--qemu=user,id=cable,net=192.168.86.0/24',
                           '--qemu=-device', '--qemu=%s,netdev=cable,id=cablecard' % card,
                           '--append', 'amithlon.net_wait=15']
          + wifi_options('wpa2', more='amithlon.wifi_rig_cable=keep'),
          ['monitor:set_link cablecard off', 'wait:28'])
    said = netinit_said(run)
    check_supplicant_ran(said)
    check('the wired card has no link after 5 s: it is set aside as cable0' in said
          and re.search(r'Wi-Fi: joined "Rig Net" after \d+ s', said),
          'with a cable that has no link, the wireless network was not joined; /netinit said:\n' + said)
    # Nothing is behind this access point.
    check('eth0 has a link, but no DHCP server answered within 15 s' in said,
          'the Linux side did not ask for an address on the wireless network; /netinit said:\n' + said)
    return ('a wired card with a link is used and the wireless card left alone; one without a link is set '
            'aside after 5 s and the wireless network joined')


PCITEST_FLAGS = ['-m32', '-march=i586', '-mno-sse', '-mno-mmx', '-std=gnu11', '-O2',
                 '-ffreestanding', '-nostdinc', '-fno-pic', '-fno-pie', '-fno-stack-protector',
                 '-fno-asynchronous-unwind-tables', '-Wa,-mx86-used-note=no',
                 # The test reads exec's base from address 4, which is a valid address here.
                 '-fno-delete-null-pointer-checks', '--param=min-pagesize=0',
                 '-Wall', '-Wextra', '-Werror']

# A 68k program for the pci test, as an AmigaOS executable: it reads and
# writes the second card's registers at their address with ordinary 68k
# instructions and returns 0 if the card answered. It is kept here in
# assembled form so that the test needs no 68k assembler. The source, for
# vasmm68k_mot -Fhunkexe -nosym:
#
#         move.l  $80000000,d0        ; identification register: 0x010000ed,
#         cmp.l   #$ED000001,d0       ; which a 68k program sees byte-swapped
#         bne.s   bad
#         move.l  #$12345678,$80000004
#         move.l  $80000004,d0        ; this register returns the complement
#         cmp.l   #$EDCBA987,d0
#         bne.s   bad
#         moveq   #0,d0
#         rts
# bad:    moveq   #20,d0
#         rts
PEEK68K = bytes.fromhex(
    '000003f3000000000000000100000000000000000000000c000003e90000000c'
    '203980000000b0bced000001661c23fc1234567880000004203980000004b0bc'
    'edcba987660470004e7570144e754e71000003f2')

# What the Amiga runs in the pci test, before the reset and after it. The
# x86 test driver is loaded by the CD's own "elftest" program, which looks
# for "elftest.elf" in the current directory.
PCI_SCRIPT = '''FailAt 21
Stack 40000
CD0:pciscan >Work:pciscan-%(run)s.txt
AmiTCP:bin/ping >Work:ne2k-%(run)s.txt -c %(pings)d -s 1400 10.0.2.2
CD CD0:
elftest
dumplog >RAM:log
Search >Work:pcitest-%(run)s.txt RAM:log PCITEST
CD0:peek68k
If NOT WARN
  Echo >Work:peek68k-%(run)s.txt "68K-REGISTERS-OK-%(run)s"
EndIf
Echo "pci test %(run)s done"
'''


def echo_replies(path):
    """How many ICMP echo replies a QEMU packet capture holds."""
    data, position, count = read(path), 24, 0
    while position + 16 <= len(data):
        length = struct.unpack('<I', data[position + 8:position + 12])[0]
        frame = data[position + 16:position + 16 + length]
        if frame[12:14] == b'\x08\x00' and frame[23:24] == b'\x01' and frame[34:35] == b'\x00':
            count += 1
        position += 16 + length
    return count


def test_pci(a):
    installed = installed_disks(a)
    run = directory_for('pci')
    disk, work = os.path.join(run, 'boot.hdf'), os.path.join(run, 'work.hdf')
    shutil.copyfile(installed[1], disk)
    shutil.copyfile(installed[3], work)

    # The test CD: three programs of the original CD, our x86 test driver
    # and the two scripts.
    tree = os.path.join(run, 'cd')
    os.makedirs(tree)
    for name in ('pciscan', 'elftest', 'dumplog'):
        data = subprocess.run(['bsdtar', '-xOf', a.iso, 'AMIthlon/Extras/Testprogs/' + name],
                              stdout=subprocess.PIPE).stdout
        check(data, 'the CD has no AMIthlon/Extras/Testprogs/%s' % name)
        with open(os.path.join(tree, name), 'wb') as f:
            f.write(data)
    # Where the second card's registers are. On the pc machine the firmware
    # puts them out of the Amiga's reach and amithlon_pci moves them to the
    # start of its part of the window. The firmware of the hw machine puts
    # card memory from 0x80000000 up by itself: the graphics card's first,
    # then this card's, and they stay where they are.
    edu = 0x81000000 if a.machine == 'hw' else 0x80000000
    with open(os.path.join(tree, 'peek68k'), 'wb') as f:
        f.write(PEEK68K.replace(bytes.fromhex('80000000'), edu.to_bytes(4, 'big'))
                .replace(bytes.fromhex('80000004'), (edu + 4).to_bytes(4, 'big')))
    built = subprocess.run(['gcc'] + PCITEST_FLAGS + ['-c', os.path.join(HERE, 'amiga', 'pcitest_x86.c'),
                                                     '-o', os.path.join(run, 'pcitest.o')],
                           capture_output=True, text=True)
    check(built.returncode == 0, 'gcc -m32 could not compile amiga/pcitest_x86.c:\n' + built.stderr)
    subprocess.run(['ld', '-m', 'elf_i386', '-d', '-r', '-o', os.path.join(tree, 'elftest.elf'),
                    os.path.join(run, 'pcitest.o')], check=True)
    for name, pings in (('first', 4), ('second', 5)):
        with open(os.path.join(tree, name), 'w') as f:
            f.write(PCI_SCRIPT % {'run': name, 'pings': pings})
    cd = os.path.join(run, 'pci.iso')
    subprocess.run([os.environ.get('XORRISO', 'xorriso'), '-as', 'mkisofs', '-quiet', '-R', '-U', '-V', 'PciTest', '-o', cd, tree],
                   check=True, capture_output=True)

    after_reset = ['shell']
    capture = os.path.join(run, 'ne2k.pcap')
    drive(a, run, ['--disk', disk, '--image', work, '--iso', cd, '--ne2k',
                   '--append', 'loglevel=7',     # the module's messages are informational
                   # The second card. Amiga memory lies above the 256 MiB that
                   # the edu device's DMA addresses are limited to by default.
                   '--qemu=-device', '--qemu=edu,dma_mask=4294967295',
                   '--qemu=-object', '--qemu=filter-dump,id=capture,netdev=amiga,file=' + capture],
          ['wait:24', 'shell'] + typed('execute CD0:first', 14) + ['shot:first',
           'chord:ctrl+meta_l+meta_r', 'wait:28'] + (after_reset and after_reset + typed('execute CD0:second', 14))
          + ['shot:second'])

    written = read(work)
    log = read(os.path.join(run, 'serial.log'))
    for text in (b'10ec/8029', b'1234/11e8', b'mem at addr %08x (%08x)' % (edu, edu + 0xfffff)):
        check(text in written, 'pciscan did not print "%s"' % text.decode())
    check(b'4 packets received, 0% packet loss' in written,
          'ping through powerne2k.device: not 4 of 4 packets received')
    check(not after_reset or b'5 packets received, 0% packet loss' in written,
          'ping through powerne2k.device after the Amiga reset: not 5 of 5 packets received')
    check(echo_replies(capture) >= (9 if after_reset else 4),
          'the packet capture has only %d echo replies' % echo_replies(capture))
    for text, meaning in (
            (b'PCITEST id 010000ed', 'the card\'s identification register was not read'),
            (b'PCITEST liveness edcba987', 'a register write did not reach the card'),
            (b'PCITEST dma finished 1, 4096 of 4096 bytes came back',
             'the card did not copy to and from Amiga memory')) + len(after_reset) * (
            (b'PCITEST liveness after reset ffffffff',
             'the release code did not reach the card when the Amiga was reset'),):
        check(text in written, 'x86 test driver: ' + meaning)
    if not after_reset:
        check(log.count(b'taken by the Amiga driver "powerne2k"') == 2,
              'powerne2k.device did not take its card again after the Amiga reset')
    for name in (b'first', b'second')[:2 if after_reset else 1]:
        check(b'68K-REGISTERS-OK-' + name in written,
              '68k code could not read and write the card\'s registers (%s run)' % name.decode())
    for text in (b'[10ec:8029] is the Amiga\'s now', b'taken by the Amiga driver "powerne2k"',
                 b'goes to the Amiga, switched off at the card',
                 b'memory region 0 moved from 0x00000000fe' if a.machine == 'pc' else b'[1234:11e8]',
                 b'running the release code of "pcitest"', b'given back by the Amiga after'):
        check(text in log, 'the serial log lacks "%s"' % text.decode())
    check(b'nobody cared' not in log, 'the kernel gave up on an interrupt line ("nobody cared")')
    if not after_reset:
        return ('pciscan lists the cards; powerne2k.device pings (%d echo replies captured); card '
                'registers from 68k and x86 code, DMA to the allocated pool; at an Amiga reset the '
                'release code runs and the driver takes its card again (not tested: use after the '
                'reset, the Amiga has no keyboard then)' % echo_replies(capture))
    return ('pciscan lists the cards; powerne2k.device pings before and after an Amiga reset '
            '(%d echo replies captured); card registers from 68k and x86 code, DMA, release code'
            % echo_replies(capture))


# ColdReboot() as an AmigaOS executable, for the reset test:
#         move.l  4.w,a6
#         jsr     -726(a6)            ; exec.library ColdReboot()
#         rts
COLDREBOOT = bytes.fromhex('000003f3000000000000000100000000' '0000000000000003'
                           '000003e900000003' '2c7800044eaefd2a4e754e71' '000003f2')


def test_reset(a):
    run = directory_for('reset')
    disk = fresh_boot_disk(run)
    tree, cd = os.path.join(run, 'cd'), os.path.join(run, 'reset.iso')
    os.makedirs(tree)
    with open(os.path.join(tree, 'coldreboot'), 'wb') as f:
        f.write(COLDREBOOT)
    with open(os.path.join(tree, 'OnlyOnTheResetCD'), 'w') as f:
        f.write('\n')
    subprocess.run([os.environ.get('XORRISO', 'xorriso'), '-as', 'mkisofs', '-quiet', '-R', '-U', '-V', 'ResetTest',
                    '-file-mode', '0755', '-o', cd, tree], check=True, capture_output=True)
    marks = [b'RESET%d-%08d' % (n, random.randrange(10 ** 8)) for n in (1, 2)]
    drive(a, run, ['--disk', disk, '--no-image', '--iso', cd, '--append', 'loglevel=7'],
          [READY, 'shell', 'type:CD0:coldreboot', 'key:ret', 'wait:26', 'shot:after-coldreboot', 'shell']
          + typed('dir >SYS:cd1.txt CD0:') + typed('echo >SYS:r1.txt %s' % marks[0].decode(), 4)
          + ['chord:ctrl+meta_l+meta_r', 'wait:26', 'shot:after-keys', 'shell']
          + typed('echo >SYS:r2.txt %s' % marks[1].decode(), 5) + ['shot:used'])
    written = read(disk)
    log = read(os.path.join(run, 'serial.log'))
    check(marks[0] in written, 'no Shell, keyboard or mouse after ColdReboot()')
    check(b'OnlyOnTheResetCD' in written, 'no CD-ROM drive after ColdReboot()')
    check(marks[1] in written, 'no Shell, keyboard or mouse after Ctrl-Amiga-Amiga')
    resets = log.count(b'Customreset called')
    check(resets >= 4, 'the emulator logged %d resets; two are from the start, and ColdReboot() '
          'and Ctrl-Amiga-Amiga should have added at least one each' % resets)
    starts = log.count(b'Starting standalone UAE-JIT')
    check(starts == 1 and b'Abort in line' not in log,
          'the emulator did not survive the resets: it was started %d times' % starts)
    return 'ColdReboot() and Ctrl-Amiga-Amiga: the Amiga restarts, the emulator is not restarted'


def test_f12(a):
    """The emulator's own keys, F12 held with R and with K (the CD's Readme).
    The emulator waits for them behind Print Screen; amithlon_ps2 sends F12
    as that key. With amithlon_input_irq the emulator gets the PC's bytes
    as they are, and there it is Print Screen with R and K."""
    if a.machine != 'hw':
        raise Skipped('hw only: on the pc machine the emulator reads the keyboard\'s own bytes, '
                      'and the keys are Print Screen with R and K')
    run = directory_for('f12')
    disk = fresh_boot_disk(run)
    mark = b'F12-%08d' % random.randrange(10 ** 8)
    drive(a, run, ['--disk', disk, '--no-image', '--append', 'loglevel=7'],
          [READY, 'chord:f12+r', 'wait:26', 'shot:after-r', 'chord:f12+k', 'wait:30', 'shot:after-k',
           'shell'] + typed('echo >SYS:f12.txt %s' % mark.decode(), 4))
    log = read(os.path.join(run, 'serial.log'))
    starts = log.count(b'Starting standalone UAE-JIT')
    check(starts == 2, 'F12-K: the emulator was started %d times, not twice' % starts)
    # Each start of the emulator logs one reset of its own; F12-R adds one
    # to the first.
    first = log.split(b'Starting standalone UAE-JIT')[1]
    resets = first.count(b'Customreset called')
    check(resets == 2, 'F12-R: the first emulator logged %d resets, not 2' % resets)
    check(mark in read(disk), 'no Shell, keyboard or mouse after F12-K')
    return 'F12-R resets the Amiga, F12-K starts the emulator again; the keyboard works after'


def test_f12_held(a):
    """F12-R let go of within a moment, as a person does: while the emulator,
    resetting, has given the keyboard's interrupt back. The releases used to
    be dropped then, and the emulator took F12 for held from then on: it
    swallowed what was typed and acted on every R, C or K (a tester,
    2026-10-28). Afterwards a K alone: with F12 taken for held it starts
    the emulator again."""
    if a.machine != 'hw':
        raise Skipped('hw only, as the test f12')
    run = directory_for('f12_held')
    disk = fresh_boot_disk(run)
    drive(a, run, ['--disk', disk, '--no-image', '--append', 'loglevel=7'],
          [READY, 'hold:f12', 'hold:r', 'wait:0.15', 'release:r', 'release:f12', 'wait:26',
           'key:k', 'wait:10', 'shot:after-k', 'powerbutton', 'off:30'])
    log = read(os.path.join(run, 'serial.log'))
    starts = log.count(b'Starting standalone UAE-JIT')
    resets = log.count(b'Customreset called')
    check(resets == 2, 'F12-R: the emulator logged %d resets, not 2' % resets)
    check(starts == 1, 'a K after F12-R started the emulator again: it took F12 for still held')
    taken = re.search(rb'at the end: the emulator has used .* taken (\d+) bytes from the keyboard', log)
    check(taken and int(taken.group(1)) == 8, 'the emulator took %s bytes from the keyboard, not the 8 '
          'of F12-R and K, pressed and let go of' % (taken.group(1).decode() if taken else 'no'))
    return 'F12-R let go of during the reset; F12 is not held after it, a K is only a K'


def amiga_clock(a, run, options, seconds=60):
    """Boots, has the Amiga write its time to the boot disk twice, `seconds`
    apart, and returns how long that was for the Amiga and for the host,
    and the serial log."""
    os.makedirs(run)
    disk = fresh_boot_disk(run)
    marks = ['CLOCK%d-%08d' % (n, random.randrange(10 ** 8)) for n in (1, 2)]
    steps = [READY, 'shell']
    for n, mark in enumerate(marks):
        # `date` in backticks: the Shell puts the command's output there.
        steps += ['type:echo >SYS:c%d.txt "%s `date`"' % (n, mark), 'stamp:' + mark, 'key:ret',
                  'wait:%d' % (5 if n else seconds)]
    drive(a, run, ['--disk', disk, '--no-image'] + options, steps + ['shot:clock'])
    written = read(disk)
    with open(os.path.join(run, 'stamps.txt')) as f:
        host = dict(line.split() for line in f)
    amiga = []
    for mark in marks:
        found = re.search(mark.encode() + rb' [^\n]*?(\d\d):(\d\d):(\d\d)\n', written)
        check(found, 'the Amiga did not write its time to the boot disk (%s)' % mark)
        amiga.append(int(found.group(1)) * 3600 + int(found.group(2)) * 60 + int(found.group(3)))
    return ((amiga[1] - amiga[0]) % 86400, float(host[marks[1]]) - float(host[marks[0]]),
            read(os.path.join(run, 'serial.log')).decode('latin-1'))


def check_counter(what, amiga, host, log, shift, speed=1.0):
    """The emulator was shown the counter shifted right by `shift`, believes
    the rate that goes with that, and its clock runs at `speed` times the
    host's."""
    module = re.search(r'the emulator is shown it shifted right by (\d+), (\d+) Hz, and its RDTSC '
                       r'is answered by the (\w+)', log)
    check(module, '%s: the module did not report a scaled counter' % what)
    check(int(module.group(1)) == shift, '%s: the counter is shifted by %s, not by %d'
          % (what, module.group(1), shift))
    check(module.group(3) == 'kernel' and 'its RDTSC is answered by the kernel' in log,
          '%s: the emulator\'s RDTSC is not answered in the kernel' % what)
    believed = re.search(r'^ok - ([0-9.]+) BogoMIPS', log, re.M)
    check(believed, '%s: the emulator did not report the rate it was told' % what)
    told = int(module.group(2))
    check(told <= 0xffffffff and abs(float(believed.group(1)) * 1e6 - told) < 1e4,
          '%s: the emulator was told %d Hz and believes %s MHz' % (what, told, believed.group(1)))
    # Each time is read to the second, and typing is not instantaneous.
    check(abs(amiga - host * speed) <= 3,
          '%s: the Amiga\'s clock counted %d s while %.1f s passed, expected %.1f s'
          % (what, amiga, host, host * speed))
    return told


def test_counter(a):
    run = directory_for('counter')
    amiga, host, log = amiga_clock(a, os.path.join(run, 'forced'),
                                   ['--append', 'loglevel=7 amithlon.tsc_shift=1'])
    check_counter('scaling forced', amiga, host, log, 1)
    forced = '%d s for the Amiga in %.1f s' % (amiga, host)
    real = re.search(r'tsc: Detected ([0-9.]+) MHz', log)
    check(real, 'the kernel did not report the rate of the counter')
    # No machine at hand has a counter above the limit, and a virtual one
    # cannot be given one here. So the kernel is told a rate (4.7 GHz, the
    # base frequency of the fastest current desktop processors) that its
    # counter does not have. That exercises the automatic part: the module
    # has to find the rate too high, halve it and tell the emulator 2350
    # MHz. The Amiga's clock is then slow by the true rate divided by the
    # claimed one, which shows that this number is what it runs on.
    speed = float(real.group(1)) / 4700
    amiga, host, log = amiga_clock(a, os.path.join(run, 'claimed'),
                                   ['--append', 'loglevel=7 tsc_early_khz=4700000'])
    check('more than the emulator can hold' in log,
          'the module did not find a 4.7 GHz counter too fast for the emulator')
    told = check_counter('claimed 4.7 GHz', amiga, host, log, 1, speed)
    return ('counter shown halved, forced: %s; kernel told 4.7 GHz: halved by itself to %.0f MHz, '
            '%d s in %.1f s as predicted (%.1f)' % (forced, told / 1e6, amiga, host, host * speed))


MONTHS = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec']
# Zones whose rule line cannot say what their zone file says: Morocco sets
# its clocks back for Ramadan, by a table. (Africa/El_Aaiun follows it.)
ZONES_BY_TABLE = ('Africa/Casablanca', 'Africa/El_Aaiun')


def zone_rules_agree(run):
    """userspace/timezone.h against the zone database of this host: for
    every zone, its rule line must give the offset and the date the
    database gives, at random moments of the next twelve years and around
    every change of the next three. Returns how many moments were compared."""
    program = os.path.join(run, 'timezone_test')
    subprocess.run(['gcc', '-O2', '-Wall', '-Wextra', '-Wconversion', '-Werror', '-o', program,
                    os.path.join(HERE, 'userspace', 'timezone_test.c')], check=True)
    dice = random.Random(1)
    # From today on: the line is the rule in force now, and says nothing
    # of a time before a country last changed its rule.
    begin = int(time.time())
    cases = []
    for name in sorted(zoneinfo.available_timezones()):
        rule = boot.mkusb.zone_rule_of_file(os.path.join('/usr/share/zoneinfo', name))
        if not rule or name in ZONES_BY_TABLE:
            continue
        zone = zoneinfo.ZoneInfo(name)
        moments = [begin + dice.randrange(12 * 365 * 86400) for _ in range(20)]
        before = None
        for moment in range(begin, begin + 3 * 365 * 86400, 6 * 3600):
            offset = datetime.datetime.fromtimestamp(moment, zone).utcoffset()
            if before is not None and offset != before:
                low, high = moment - 6 * 3600, moment
                while high - low > 1:
                    middle = (low + high) // 2
                    if datetime.datetime.fromtimestamp(middle, zone).utcoffset() == before:
                        low = middle
                    else:
                        high = middle
                moments += [high - 3600, high - 1, high, high + 1, high + 3600]
            before = offset
        cases += [(name, rule, moment, zone) for moment in moments]
    said = subprocess.run([program], input=''.join('%s %d\n' % (rule, moment) for _, rule, moment, _ in cases),
                          capture_output=True, text=True, check=True).stdout.splitlines()
    check(len(said) == len(cases), 'the test program of timezone.h answered %d of %d questions'
          % (len(said), len(cases)))
    for (name, rule, moment, zone), line in zip(cases, said):
        local = datetime.datetime.fromtimestamp(moment, zone)
        expected = '%d %s %d' % (local.utcoffset().total_seconds(), local.strftime('%Y-%m-%d %H:%M:%S'),
                                 (local.weekday() + 1) % 7)
        check(line.rsplit(' ', 1)[0] == expected,
              'timezone.h on %s (%s) at %d: "%s", the zone database says "%s"' % (name, rule, moment, line, expected))
        # Found back from the clock reading: the same offset, except in the
        # hour a clock shows twice, where either of the two will do.
        again = local.replace(fold=1 - local.fold).utcoffset()
        check(int(line.rsplit(' ', 1)[1]) in (local.utcoffset().total_seconds(), again.total_seconds()),
              'timezone.h on %s: the offset found back from the clock reading at %d is wrong: %s'
              % (name, moment, line))
    return len(cases), len(set(case[0] for case in cases))


def amiga_date(written, mark):
    """The date and time the Amiga wrote after `mark`, as a datetime."""
    found = re.search(mark.encode() + rb' [^\n]*?(\d\d)-(\w\w\w)-(\d\d) (\d\d):(\d\d):(\d\d)\n', written)
    check(found, 'the Amiga did not write its date to the boot disk (%s)' % mark)
    day, month, year, hour, minute, second = (part.decode() for part in found.groups())
    check(month in MONTHS, 'the Amiga wrote a date that is not understood: %s' % found.group(0))
    return datetime.datetime(2000 + int(year), MONTHS.index(month) + 1, int(day), int(hour), int(minute),
                             int(second))


def amiga_shows(a, run, zone, options, extra=()):
    """One boot with the Amiga's clock in `zone` (a name of the zone
    database). Returns the Amiga's date and time, what a clock in that zone
    showed at that moment, what the boot disk holds, and the log."""
    os.makedirs(run)
    disk = fresh_boot_disk(run)
    mark = 'DATE-%08d' % random.randrange(10 ** 8)
    drive(a, run, ['--disk', disk, '--no-image', '--timezone', zone] + options,
          [READY, 'shell', 'type:echo >SYS:d.txt "%s `date`"' % mark, 'stamp:' + mark, 'key:ret', 'wait:3']
          + list(extra) + ['shot:clock'])
    written = read(disk)
    with open(os.path.join(run, 'stamps.txt')) as f:
        host = dict(line.split() for line in f)
    local = datetime.datetime.fromtimestamp(float(host[mark]), zoneinfo.ZoneInfo(zone)).replace(tzinfo=None)
    return amiga_date(written, mark), local, written, read(os.path.join(run, 'serial.log')).decode('latin-1')


def check_shows(what, amiga, local):
    # The clock chip, Linux and the Amiga each count whole seconds, and
    # the line is typed before it is run.
    check(abs((amiga - local).total_seconds()) <= 5,
          '%s: the Amiga shows %s when it is %s there' % (what, amiga, local.replace(microsecond=0)))


def test_clock(a):
    run = directory_for('clock')
    moments, zones = zone_rules_agree(run)
    here = os.path.realpath('/etc/localtime')
    check('zoneinfo/' in here, 'the time zone of this machine is not a file of the zone database: %s' % here)
    here = here.split('zoneinfo/', 1)[1]

    # 1. A clock chip on UTC, as a real PC's, and a zone west of Greenwich.
    # On the hw machine also: the times of the files on the stick.
    west = 'America/New_York'
    keep = ['--keep-stick'] if a.machine == 'hw' else []
    amiga, local, _, log = amiga_shows(a, os.path.join(run, 'west'), west, keep)
    check_shows('clock chip on UTC, zone %s' % west, amiga, local)
    check('init: the clock: it is ' in log and 'supervisor: the Amiga\'s clock shows the time of zone' in log,
          'the log does not say what was done about the clock')
    files = ''
    if a.machine == 'hw':
        stick = os.path.join(run, 'west', 'stick.img')
        listing = boot.mkusb.mtools(stick, 'mdir', '::amithlon/log.txt')
        os.unlink(stick)
        stamp = re.search(r'(\d{4})-(\d\d)-(\d\d)\s+(\d+):(\d\d)', listing)
        check(stamp, 'the stick\'s directory was not understood:\n%s' % listing)
        written = datetime.datetime(*(int(part) for part in stamp.groups()))
        # The log was last written to when the machine was switched off,
        # some seconds after the Amiga's date; the directory has minutes.
        check(-60 <= (written - local).total_seconds() <= 180,
              'log.txt on the stick is dated %s; in the zone of the stick it was %s' % (written, local))
        files = '; log.txt on the stick is dated in that zone\'s time'

    # 2. A zone east of it and south of the equator, and the Amiga setting
    # its clock: saved to its battery clock, changed, and loaded again.
    east = 'Pacific/Auckland'
    amiga, local, written, log = amiga_shows(
        a, os.path.join(run, 'east'), east, [],
        typed('date 01-Feb-30 12:00:00', 1) + typed('setclock save', 2) + typed('date 01-Mar-31 03:00:00', 1)
        + typed('setclock load', 2) + typed('echo >SYS:s.txt "SETBACK `date`"'))
    check_shows('clock chip on UTC, zone %s' % east, amiga, local)
    check('supervisor: the Amiga set its clock' in log, 'the Amiga saved its clock and the supervisor did '
          'not notice')
    back = amiga_date(written, 'SETBACK')
    check(abs((back - datetime.datetime(2030, 2, 1, 12, 0, 0)).total_seconds()) <= 30,
          'the Amiga saved 12:00 on 1 February 2030 to its battery clock and loaded %s from it' % back)

    # 3. A clock chip on local time, as Windows leaves it. QEMU's is then
    # on this machine's local time, so the zone is this machine's.
    amiga, local, _, log = amiga_shows(a, os.path.join(run, 'chip-local'), here, ['--rtc', 'local'])
    check_shows('clock chip on local time, zone %s' % here, amiga, local)
    check('the PC\'s clock chip was read as local time' in log, 'the log does not say that the clock chip '
          'was read as local time')
    return ('timezone.h agrees with the zone database at %d moments in %d zones; the Amiga shows the '
            'time of %s and of %s on a UTC clock chip%s, and of %s on a chip that keeps local time; a '
            'clock the Amiga saves is loaded again and the PC\'s is left alone' % (moments, zones, west, east, files, here))


def uki_sections(path):
    """The sections of a unified kernel image that hold text: (name, text)
    in the order of its section table."""
    data = read(path)
    found = []
    for line in subprocess.run([os.environ.get('OBJDUMP', 'objdump'), '-h', path], capture_output=True, text=True,
                               check=True).stdout.splitlines():
        fields = line.split()
        if len(fields) == 7 and fields[0].isdigit() and fields[1] in ('.osrel', '.profile', '.cmdline'):
            size, offset = int(fields[2], 16), int(fields[5], 16)
            found.append((fields[1], data[offset:offset + size].decode()))
    return found


def kernel_line(log):
    """The options the boot loader gave, without the ones built into the
    kernel (CONFIG_CMDLINE, snd_hda_core.gpu_bind=0), which the kernel puts
    in front of them in its "Kernel command line"."""
    found = re.search(rb'Kernel command line: (.*)', log)
    check(found, 'the log on the stick has no "Kernel command line"')
    words = found.group(1).decode().split()
    config = read(os.path.join(HERE, 'kernel-build', 'amithlon.config')).decode()
    built_in = re.search(r'^CONFIG_CMDLINE="(.*)"$', config, re.M)
    prefix = built_in.group(1).split() if built_in else []
    return words[len(prefix):] if words[:len(prefix)] == prefix else words


def grub_line(config, ident):
    """The kernel options of an entry of grub.cfg, without the words that
    are the menu's variables."""
    entry = re.search(r"menuentry [^\n]* --id %s \{(.*?)\n\}" % ident, config, re.S)
    check(entry, 'the menu has no entry "%s"' % ident)
    line = re.search(r'linux \$top/amithlon/vmlinuz (.*)', entry.group(1)).group(1)
    return [word.strip("'").replace('$medium', 'AMITHLON') for word in line.split()
            if not re.fullmatch(r'\$\w+', word)]


def test_menu(a):
    if a.machine != 'hw':
        raise Skipped('hw only: the menu is the stick\'s')
    run = directory_for('menu')
    # Two options on one line, with a tab between them, in a file with
    # comments and the line ends of Windows, as mkusb.py writes it.
    added = 'amithlon.pool=96 \t amithlon.power_report=3600'

    # 1. The default entry, with an option in amithlon/options.txt.
    first = os.path.join(run, 'default')
    drive(a, first, ['--disk', fresh_boot_disk(run), '--no-image', '--keep-stick', '--stick-options', added],
          UP + ['shot:workbench'])
    check_desktop(a, os.path.join(first, 'workbench.png'), 640, 480)
    stick = os.path.join(first, 'stick.img')
    listing = boot.mkusb.mtools(stick, 'mdir', '-/', '-b', '::').splitlines()
    config = boot.mkusb.mtools(stick, 'mtype', '::amithlon/grub/grub.cfg')
    for name in ('EFI/BOOT/BOOTX64.EFI', 'amithlon/vmlinuz', 'amithlon/initramfs.cpio.gz', 'amithlon/boot.cfg',
                 'amithlon/install/core.img', 'amithlon/install/ffs.rdb'):
        check('::/' + name in listing, 'the stick has no %s' % name)
    order = re.findall(r'^menuentry .* --id (\w+) ', config, re.M)
    check([name for name in order if name != 'other'] ==
          ['amithlon', 'live', 'verbose', 'nogpu', 'keyboard2', 'keyboard1', 'careful', 'install', 'update',
           'settings'],
          'the menu entries are in the wrong order: %s' % order)
    if 'other' in order:                # the host had systemd's stub
        uki = os.path.join(first, 'AMITHLON.EFI')
        boot.mkusb.extract(stick, boot.mkusb.ONE_FILE, uki)
        profiles = re.findall(r'ID=(\S+)', ''.join(text for name, text in uki_sections(uki) if name == '.profile'))
        os.unlink(uki)
        check(profiles == ['amithlon', 'verbose', 'nogpu', 'keyboard2', 'keyboard1', 'careful'],
              'the entries of AMITHLON.EFI are in the wrong order: %s' % profiles)
    os.unlink(stick)
    log = read(os.path.join(first, 'log.txt'))
    line = [word for word in kernel_line(log) if not word.startswith('BOOT_IMAGE=')]
    check(line == grub_line(config, 'amithlon'), 'the default start did not have the normal entry\'s options:\n%s\n%s'
          % (' '.join(line), ' '.join(grub_line(config, 'amithlon'))))
    check(('init: options from amithlon/options.txt: %s\n' % ' '.join(added.split())).encode() in log,
          'the log does not say that amithlon/options.txt was read, with its two options')
    check(b'a pool of 96 MiB' in log, 'amithlon.pool=96 in amithlon/options.txt did not reach the Amiga '
          '(the kernel line has amithlon.pool=256)')

    # 2. The careful entry, chosen as the default, which leaves the file alone.
    second = os.path.join(run, 'careful')
    drive(a, second, ['--disk', fresh_boot_disk(run), '--no-image', '--entry', 'careful',
                      '--stick-options', added], ['log:supervisor: screen mode 640x480', 'wait:6', 'shot:workbench'])
    # Not check_desktop: without a CD (amithlon.cd=none) AmigaOS asks for
    # one in a requester, which the picture of a desktop does not have.
    log = read(os.path.join(second, 'log.txt'))
    line = [word for word in kernel_line(log) if not word.startswith('BOOT_IMAGE=')]
    check(line == grub_line(config, 'careful'), 'the careful start did not have that entry\'s options:\n%s'
          % ' '.join(line))
    check(b'options from amithlon/options.txt' not in log and b'a pool of 64 MiB' in log,
          'the careful start did not leave amithlon/options.txt alone')
    return ('GRUB\'s menu with %d entries; the default start had the normal options and the one of '
            'amithlon/options.txt, the careful one its own options and not the file\'s' % len(order))


def test_log(a):
    path = os.path.join(OUT, 'boot', 'serial.log')
    check(os.path.exists(path), 'run the "boot" test first')
    lines = read(path).decode('latin-1').splitlines()
    kernel = [l for l in lines if re.match(r'\[ *\d+\.\d+\]', l)]
    ours = [l for l in lines if re.match(r'(init|pciinit|soundinit|netinit|cdinit|coreinit|session|'
                                         r'cdbridge|supervisor|display): ', l)]
    check(len(ours) >= 8, 'the boot stages did not all report: %r' % ours)
    check(len(lines) <= a.log_lines,
          'serial log has %d lines, more than %d' % (len(lines), a.log_lines))
    return 'serial log: %d lines (%d from the kernel, %d from the boot stages, the rest from the emulator)' % (
        len(lines), len(kernel), len(ours))


def installed_os39(a, make):
    """An AmigaOS 3.9 disk as mkos39.py --no-setup makes it, from the cache."""
    cache = os.path.join(HERE, 'build', 'cache')
    disk, key_file = os.path.join(cache, 'os39-plain.hdf'), os.path.join(cache, 'os39-plain.key')
    # What the installed disk is made from: the CD, the empty disk and the
    # answers given to the installer. Not drive.py or the image under
    # test: they decide whether an installation succeeds, not what it leaves.
    status = os.stat(a.iso)
    key = hashlib.sha256(('%s %d %d\n%r\n' % (os.path.abspath(a.iso), status.st_size,
                                             status.st_mtime_ns, mkos39.INSTALL)).encode()
                         + read(os.path.join(HERE, 'mkdisk.py'))).hexdigest()
    if os.path.exists(disk) and os.path.exists(key_file) and read(key_file).decode().strip() == key:
        return disk
    if not make:
        raise Skipped('no installed AmigaOS 3.9 in build/cache/ for this CD and mkos39.py; '
                      '"regress.py os39" makes one (five minutes)')
    os.makedirs(cache, exist_ok=True)
    for path in (disk, key_file):
        if os.path.exists(path):
            os.unlink(path)
    tool(['mkos39.py', '--no-setup', '-o', disk, '--iso', a.iso, '--cpus', str(a.cpus),
          '--out', os.path.join(OUT, 'os39-install')])
    with open(key_file + '.tmp', 'w') as f:
        f.write(key + '\n')
    os.replace(key_file + '.tmp', key_file)
    return disk


def test_os39(a):
    if a.machine == 'hw':
        # mkos39.py installs and sets up on the pc machine, whatever machine
        # the run is for, and what is checked afterwards is read from the
        # serial line, which the hw machine's start does not write in full.
        # (The enlarged picture is no longer in the way: drive.py allows
        # for it. Tried once: the installed system was used on the hw
        # machine, and the check of the log was what failed.)
        raise Skipped('not adapted to the hw machine: the setup runs on the pc machine and the '
                      'checks read the serial log')
    base = installed_os39(a, make='os39' in a.tests)
    run = directory_for('os39')
    disk = os.path.join(run, 'os39.hdf')
    # Runs the setup CD's install on a copy and then checks the result as
    # this test does below: once more here, so that the result does not
    # rest on the script under test alone.
    tool(['mkos39.py', '--base', base, '-o', disk, '--iso', a.iso, '--update', a.update,
          '--cpus', str(a.cpus), '--out', os.path.join(run, 'setup')]
         + [word for extra in a.append for word in ('--append', extra)])
    wav = os.path.join(run, 'tone.wav')
    mark = 'OS39-%08d' % random.randrange(10 ** 8)
    # No second disk, and the Shell icon of the dock of AmigaOS 3.9.
    # mkos39.py has checked the network on QEMU's default, 10.0.2.x; here
    # the same disk is on another one, and has to follow.
    # At the end PlayCD is started as from its icon, with the tool types of
    # the icon install put there, and the PC is restarted by the update's
    # command as it is typed, without C:RestartPC: a Shell of AmigaOS 3.9
    # has 8192 bytes of stack, it asks for 10000. A script does both, as
    # PlayCD's window takes the keyboard from the Shell.
    drive(a, os.path.join(run, 'use'), ['--disk', disk, '--no-image', '--net', '--subnet', '192.168.78.0/24',
                                        '--sound', 'wav,path=' + wav,
                                        '--append', 'loglevel=7'],     # amithlon_sg_front's first commands
          ['wait:8', 'settle:5,180', 'at:285,440', 'open',
           'line:echo >RAM:r %s' % mark, 'line:version >>RAM:r full',
           'line:ping >>RAM:r -c 3 -s 1400 192.168.78.2', 'wait:5', 'line:stack >>RAM:r',
           'line:assign >>RAM:r devices',
           'line:copy RAM:r SYS:T/regress', 'line:copy SYS:tone.aiff AUDIO:', 'wait:6',
           'shot:used', 'line:echo >RAM:p "WBRun SYS:Utilities/PlayCD"', 'line:echo >>RAM:p "Wait 10"',
           'line:echo >>RAM:p "C:AmithlonC/reboot"', 'line:execute RAM:p', 'wait:7', 'shot:playcd',
           'off:25'])
    written = read(disk)
    start = written.find(mark.encode() + b'\n')
    check(start >= 0, 'the installed system wrote nothing to its disk')
    answer = written[start:start + 2000]
    check(b'Workbench 45.' in answer, 'the installed system did not report its version')
    check(b'--- 192.168.78.2 ping statistics ---\n3 packets transmitted, 3 packets received, 0% packet loss'
          in answer, 'ping of the gateway 192.168.78.2 did not report 3 packets received and 0%% loss; '
          '/netinit said:\n%s' % netinit_said(os.path.join(run, 'use')))
    log = read(os.path.join(run, 'use', 'serial.log'))
    patches = re.findall(rb'^Installing (.*[Pp]atch \d+)', log, re.M)
    check(len(patches) == 8 and b'compemu_fpp Patch 4' in patches and b'Applying P4 fix' in log,
          'the emulator log does not show the nine patches being loaded, but: %s'
          % b', '.join(patches).decode('latin-1'))
    check(re.search(rb'stack size is 20000\b', answer),
          'the Shell does not have the 20000 bytes of stack that install puts in S:Shell-Startup')
    devices = answer[answer.find(b'Devices:'):]
    check(re.search(rb'\bCD0\b', devices) and re.search(rb'\bCD1\b', devices),
          'CD0: and CD1: are not both among the mounted devices; "assign devices" said:\n%s'
          % devices[:300].decode('latin-1'))
    # PlayCD asks the drive where it is playing, again and again; without
    # a drive it asks nothing and shows a requester instead.
    check(b'amithlon_sg_front: first command 42' in log,
          'PlayCD, started from its icon, did not ask the drive anything (no READ SUB-CHANNEL, 42): '
          'it did not find the drive; see playcd.png')
    check(b'the Amiga asks for the PC to be started again' in log and b'session: restarting' in log,
          '"C:AmithlonC/reboot" typed in a Shell did not restart the PC; the log ends:\n%s'
          % b'\n'.join(log.splitlines()[-6:]).decode('latin-1'))
    left, right = tone_recorded(wav, os.path.join(run, 'wavcheck.txt'))
    return ('setup CD on AmigaOS 3.9 (%s): patches loaded, network up at boot by DHCP on '
            '192.168.78.0/24, tone %.0f/%.0f Hz, CD1: mounted, PlayCD finds the drive from its icon, '
            '"C:AmithlonC/reboot" as typed restarts the PC'
            % (re.search(rb'Workbench \d+\.\d+', answer).group().decode(), left, right))


# --- disks of the machine, and exchanging files -----------------------------------

def sha256(path):
    """Of a file that may be large and mostly holes."""
    digest = hashlib.sha256()
    with open(path, 'rb') as f:
        for piece in iter(lambda: f.read(1 << 20), b''):
            digest.update(piece)
    return digest.hexdigest()


def machine_disks(a, disks):
    """QEMU arguments for disks of the machine itself: (image file, 'sata',
    'nvme' or 'usb', serial number) each. They are what a PC has: nothing
    here tells the guest what a disk is for."""
    argv, port = [], 0
    if a.machine == 'pc':
        argv += ['-device', 'ahci,id=sata', '-device', 'qemu-xhci,id=diskusb']
    for number, (image, kind, serial) in enumerate(disks):
        argv += ['-drive', 'file=%s,format=raw,if=none,id=machine%d' % (image, number)]
        if kind == 'sata':
            # The hw machine has its CD-ROM drive on the second port of its own controller.
            argv += ['-device', 'ide-hd,drive=machine%d,serial=%s,bus=%s.%d'
                     % (number, serial, 'sata' if a.machine == 'pc' else 'ide', port if a.machine == 'pc' else port + 2)]
            port += 1
        elif kind == 'nvme':
            argv += ['-device', 'nvme,drive=machine%d,serial=%s' % (number, serial)]
        else:
            argv += ['-device', 'usb-storage,drive=machine%d,serial=%s,bus=%s.0'
                     % (number, serial, 'diskusb' if a.machine == 'pc' else 'xhci')]
    return ['--qemu=' + word for word in argv]


def gpt_disk(path, inner, name):
    """A disk with a GPT partition table whose one partition, with this
    name, holds the image `inner`. Returns where the partition begins."""
    data = read(inner)
    with open(path + '.tmp', 'wb') as f:
        f.truncate(len(data) + (4 << 20))
        f.seek(1 << 20)
        f.write(data)
    subprocess.run(['sfdisk', '--quiet', path + '.tmp'], check=True, capture_output=True, text=True,
                   input='label: gpt\nstart=2048, size=%d, name=%s\n' % (len(data) // 512, name))
    os.replace(path + '.tmp', path)
    return 1 << 20


FILL = bytes(n * 7 % 256 for n in range(512))      # what "scsicmd ... FILL 512" sends


def test_realdisk(a):
    """No disk of the machine reaches the Amiga unless it is named, and
    then exactly what was named."""
    run = directory_for('realdisk')
    names = {}
    for name in ('DCY1', 'DCY2', 'DCY3', 'DUPE'):
        names[name] = os.path.join(run, name.lower() + '.hdf')
        tool(['mkdisk.py', names[name], '--size', '16', '--name', name])
    twin = os.path.join(run, 'dupe2.hdf')
    shutil.copyfile(names['DUPE'], twin)
    gpt, whole = os.path.join(run, 'gpt.img'), os.path.join(run, 'gptwhole.img')
    start = gpt_disk(gpt, names['DCY3'], 'AMIGAP')
    gpt_disk(whole, names['DCY3'], 'OTHERS')
    disks = [(names['DCY1'], 'sata', 'DCY1'), (names['DCY2'], 'usb', 'DCY2'), (gpt, 'nvme', 'NVGPT'),
             (names['DUPE'], 'sata', 'DUPE'), (twin, 'usb', 'DUPE'), (whole, 'usb', 'GPTW')]
    read10, write10 = '280000000000000001 00'.replace(' ', ''), '2a000000012c00000100'
    script = ['FailAt 21', 'Echo >RAM:o "REALDISK-%s"', 'Info >>RAM:o']
    for unit in range(4):
        script += ['Echo >>RAM:o "UNIT%d READ"' % unit,
                   'CD0:scsicmd >>RAM:o amithlon.device %d %s READ 512' % (unit, read10),
                   'Echo >>RAM:o "UNIT%d WRITE"' % unit,
                   'CD0:scsicmd >>RAM:o amithlon.device %d %s FILL 512' % (unit, write10)]
    script += ['Echo >>RAM:o "REALDISK-END"', 'Copy RAM:o SYS:realdisk-%s', '']
    cd, _ = make_disc(run, 'DiskTest', {'scsicmd': SCSICMD,
                                         'first': ('\n'.join(script) % ('FIRST', 'first')).encode(),
                                         'second': ('\n'.join(script) % ('SECOND', 'second')).encode()})
    before = {image: sha256(image) for image, _, _ in disks}
    boot_disk = fresh_boot_disk(run)
    options = ['--disk', boot_disk, '--no-image', '--iso', cd] + machine_disks(a, disks)

    def answers(tag):
        found = re.search(rb'REALDISK-%s\n(.*?)REALDISK-END' % tag, read(boot_disk), re.S)
        check(found, 'the Amiga program left no result on the boot disk (%s boot)' % tag.decode().lower())
        text = found.group(1).decode('latin-1')
        units = {}
        for unit, kind, said in re.findall(r'UNIT(\d) (READ|WRITE)\n(SCSICMD [^\n]*)', text):
            units[int(unit), kind] = said
        return text, units

    # Without the option: six disks in the machine, none for the Amiga.
    first = drive(a, os.path.join(run, 'first'), options, [READY, 'shell'] + typed('execute CD0:first', 12)
                  + ['shot:first'])
    text, units = answers(b'FIRST')
    check(not re.search(r'DCY|DUPE', text), 'a disk of the machine is among the Amiga\'s without being named:\n' + text)
    check(all('OpenDevice failed' in said for said in units.values()) and len(units) == 8,
          'amithlon.device has a unit 0 to 3 without a disk being named: %s' % units)
    check(b'given to the Amiga as' not in kernel_log(a, first), 'the log says a disk was given to the Amiga')
    changed = [image for image in before if sha256(image) != before[image]]
    check(not changed, 'disks of the machine were written to without being named: %s' % changed)

    # With it: one to read only, one to write, one partition; and five refusals.
    items = ['serial=DCY1:ro', 'serial=DCY2', 'partlabel=AMIGAP', 'serial=DUPE', 'serial=GPTW', 'serial=NOSUCH']
    if a.machine == 'hw':
        items.append('partlabel=AMITHLON')
    second = drive(a, os.path.join(run, 'second'),
                   options + ['--append', 'amithlon.disk=%s amithlon.disk_wait=4' % ','.join(items)],
                   [READY, 'wait:14', 'shell'] + typed('execute CD0:second', 16) + ['shot:second'])
    text, units = answers(b'SECOND')
    log = kernel_log(a, second).decode('latin-1')
    for name in ('DCY1', 'DCY2', 'DCY3'):
        check(re.search(r'^%s:\s+Not a DOS disk' % name, text, re.M),
              'the Amiga does not have the partition %s of the disk it was given:\n%s' % (name, text))
    check('DUPE' not in text, 'the Amiga has a disk whose name was ambiguous')
    for wanted in ('serial=DCY1 is sd', 'given to the Amiga as /dev/hda, to read only',
                   'given to the Amiga as /dev/hdb, to read and to write',
                   'partlabel=AMIGAP is nvme0n1p1, a partition of nvme0n1',
                   'given to the Amiga as /dev/hdc, to read and to write',
                   'serial=DUPE names 2 things', 'NOT given to the Amiga: it has partitions of a PC',
                   'amithlon.disk_overwrite=GPTW', 'nothing with serial=NOSUCH was found') + (
                   ('NOT given to the Amiga: it is the boot medium',) if a.machine == 'hw' else ()):
        check(wanted in log, 'the log lacks "%s"; it says:\n%s' % (
            wanted, '\n'.join(line for line in log.splitlines() if line.startswith('init:'))))
    check(log.count('given to the Amiga as') == 3, 'not exactly three disks were given to the Amiga')
    for unit in range(3):
        check('io=0 status=0 actual=512' in units.get((unit, 'READ'), ''),
              'unit %d of amithlon.device could not be read: %s' % (unit, units.get((unit, 'READ'))))
    check('OpenDevice failed' in units.get((3, 'READ'), ''), 'amithlon.device has a fourth unit')
    check('io=0 ' not in units[0, 'WRITE'], 'a write to the read-only disk was answered as done: ' + units[0, 'WRITE'])
    check('io=0 status=0' in units[1, 'WRITE'] and 'io=0 status=0' in units[2, 'WRITE'],
          'a write to a disk given for writing failed: %s, %s' % (units[1, 'WRITE'], units[2, 'WRITE']))
    # What the writes did to the images: block 300 of the disk, and of the
    # partition, and nothing else anywhere.
    def with_block(image, offset):
        data = bytearray(read(image))
        was = hashlib.sha256(bytes(data)).hexdigest()
        ok = data[offset:offset + 512] == FILL
        data[offset:offset + 512] = bytes(512)
        return ok and hashlib.sha256(bytes(data)).hexdigest() == before[image] and was != before[image]
    check(sha256(names['DCY1']) == before[names['DCY1']], 'the disk given to read only was written to')
    check(with_block(names['DCY2'], 300 * 512), 'the write to the second disk is not block 300 of its image, and only that')
    check(with_block(gpt, start + 300 * 512),
          'the write to the partition is not block 300 of the partition, and only that')
    for image in (names['DUPE'], twin, whole):
        check(sha256(image) == before[image], 'a disk that was refused was written to: %s' % image)
    return ('six disks on SATA, NVMe and USB: none reaches the Amiga unnamed; named, a disk to read only '
            '(a write fails, the image is unchanged), a disk and a partition of a GPT disk to write '
            '(block 300 of each, nothing else), as units 0 to 2; refused and logged: an ambiguous serial '
            'number, a disk with PC partitions, a missing one%s'
            % (', the boot medium' if a.machine == 'hw' else ''))


def big_record(tag, index):
    seed = hashlib.sha256(b'%s%d' % (tag, index)).digest()
    return (b'AMI4G' + tag + struct.pack('>I', index) + seed * 16)[:512]


def big_scan(image, limit):
    """Where the records of big_record() are in a disk image: {tag: {GiB:
    [index...]}}, the number of damaged records, and a digest of everything
    below `limit`. Only the parts of the file that hold data are read."""
    found, damaged, low, empty = {}, 0, hashlib.sha256(), bytes(512)
    with open(image, 'rb') as f:
        end, at, extents = f.seek(0, os.SEEK_END), 0, []
        while at < end:
            try:
                start = f.seek(at, os.SEEK_DATA)
            except OSError:
                break
            at = f.seek(start, os.SEEK_HOLE)
            extents.append((start - start % 512, at))
        for start, stop in extents:
            f.seek(start)
            while start < stop:
                piece = f.read(min(1 << 20, stop - start))
                if not piece:
                    break
                for offset in range(0, len(piece) - 511, 512):
                    # Every block that is not empty, with its place.
                    if start + offset < limit and piece[offset:offset + 512] != empty:
                        low.update(struct.pack('>Q', start + offset) + piece[offset:offset + 512])
                    if piece[offset:offset + 5] == b'AMI4G':
                        tag, index = piece[offset + 5:offset + 8], struct.unpack('>I', piece[offset + 8:offset + 12])[0]
                        if piece[offset:offset + 512] != big_record(tag, index):
                            damaged += 1
                        else:
                            found.setdefault(tag, {}).setdefault((start + offset) >> 30, []).append(index)
                start += len(piece)
    return found, damaged, low.hexdigest()


def test_bigdisk(a):
    """A disk of 12 GiB: partitions beyond the first 4 GiB, and one larger
    than 4 GiB, with the FastFileSystem 45.9 that the boot disk carries.
    The classic fault is a write beyond 4 GiB that lands at its address
    modulo 4 GiB: so known data goes below that line first, and has to be
    there untouched after the partitions above it have been written."""
    run = directory_for('bigdisk')
    big = os.path.join(run, 'big.hdf')
    tool(['mkdisk.py', big, '--size', '12288', '--parts', 'DH2:1024,GAP:3584,DH3:2048,DH4'])
    count = 8 * 2048                # records of each file: 8 MiB
    files = {tag: b''.join(big_record(tag, n) for n in range(count)) for tag in (b'AAA', b'BBB', b'CCC')}
    first = ['FailAt 21', 'Echo >RAM:nl ""',
             'Format <RAM:nl >RAM:o DRIVE DH2: NAME Low QUICK FFS INTL NOICONS',
             'Copy CD0:aaa Low:a1', 'Copy CD0:aaa Low:a2', 'Echo >SYS:bigdisk-first "BIGDISK-FIRST-DONE"', '']
    second = ['FailAt 21', 'Echo >RAM:nl ""',
              'Format <RAM:nl >RAM:o DRIVE DH3: NAME High QUICK FFS INTL NOICONS',
              'Format <RAM:nl >RAM:o DRIVE DH4: NAME Huge QUICK FFS INTL NOICONS',
              'Copy CD0:bbb High:b1', 'Copy CD0:bbb High:b2', 'Copy CD0:ccc Huge:c1', 'Copy CD0:ccc Huge:c2',
              'Copy Huge:c2 High:c-from-huge', 'Copy High:b1 Huge:b-from-high',
              'Echo >RAM:o "BIGDISK-SECOND"', 'Info >>RAM:o', 'Version >>RAM:o DH4: FULL',
              'Echo >>RAM:o "BIGDISK-END"', 'Copy RAM:o SYS:bigdisk-second', '']
    cd, _ = make_disc(run, 'BigTest', {'aaa': files[b'AAA'], 'bbb': files[b'BBB'], 'ccc': files[b'CCC'],
                                        'first': '\n'.join(first).encode(), 'second': '\n'.join(second).encode()})
    boot_disk = fresh_boot_disk(run)
    options = (['--disk', boot_disk, '--no-image', '--iso', cd, '--append', 'amithlon.disk=serial=BIGDISK']
               + machine_disks(a, [(big, 'nvme', 'BIGDISK')]))
    line = 4 << 30
    drive(a, os.path.join(run, 'first'), options, [READY, 'wait:4', 'shell'] + typed('execute CD0:first', 50)
          + ['shot:first'])
    check(b'BIGDISK-FIRST-DONE' in read(boot_disk), 'formatting and filling the partition below 4 GiB did not finish')
    found, damaged, low = big_scan(big, line)
    check(sorted(found.get(b'AAA', {}).get(0, [])) == sorted(2 * list(range(count))) and len(found) == 1 and not damaged,
          'the two files written below 4 GiB are not in the first GiB of the image, record for record')
    drive(a, os.path.join(run, 'second'), options, [READY, 'wait:4', 'shell'] + typed('execute CD0:second', 120)
          + ['shot:second'])
    written = re.search(rb'BIGDISK-SECOND\n(.*?)BIGDISK-END', read(boot_disk), re.S)
    check(written, 'formatting and filling the partitions above 4 GiB did not finish')
    text = written.group(1).decode('latin-1')
    found, damaged, after = big_scan(big, line)
    check(after == low, 'data below 4 GiB changed while only partitions above 4 GiB were written')
    check(not damaged, '%d records in the image are damaged' % damaged)
    # DH3 lies from 4.57 to 6.57 GiB of the disk, DH4 from there to the end.
    where = {tag: {area: len(indexes) for area, indexes in sorted(areas.items())} for tag, areas in found.items()}
    for tag, low_area, high_area in ((b'BBB', 4, 12), (b'CCC', 4, 12)):
        indexes = sorted(n for area, part in found.get(tag, {}).items() if low_area <= area < high_area for n in part)
        check(indexes == sorted(3 * list(range(count))),
              'the three copies of a file written above 4 GiB are not there record for record: %s' % where)
    check(set(found[b'AAA']) == {0} and min(min(found[b'BBB']), min(found[b'CCC'])) >= 4,
          'records are in the wrong part of the disk: %s' % where)
    sizes = re.findall(r'^(DH[34]):\s+(\S+)\s+\d+\s+\d+\s+\d+%\s+0\s+Read/Write', text, re.M)
    check(len(sizes) == 2, 'DH3: and DH4: are not both mounted for reading and writing:\n' + text)
    version = re.search(r'filesystem (\d+\.\d+)', text, re.I)
    return ('a 12 GiB disk on NVMe: partitions at 4.6 GiB (2 GiB) and at 6.6 GiB (5.5 GiB, %s by Info) '
            'formatted, 8 MiB files written and copied between them, every record found where it '
            'belongs; what was below 4 GiB is untouched%s'
            % (dict(sizes).get('DH4'), ' (file system %s)' % version.group(1) if version else ''))


# Until the Workbench has come up, however slow the host (without KVM the
# fixed times of the older tests are too short): its screen is opened, and
# then nothing is drawn on it any more. The pointer is moved with a look at
# the picture, which shows that the Amiga takes input.
UP = ['log:supervisor: screen mode 640x480', 'settle:7,80', 'at:60,300', 'at:0,0']


def test_longline(a):
    """The emulator hangs at its start when the kernel command line is
    longer than about 500 characters, so it gets a short one
    (supervisor/cmdline.h). Here it is far longer, by options that are ours
    and by others."""
    run = directory_for('longline')
    padding = ' '.join('amithlon.unused%d=%s' % (n, 'x' * 40) for n in range(12)) + ' ' + ' '.join(
        'padding%d=%s' % (n, 'y' * 40) for n in range(12))
    drive(a, os.path.join(run, 'run'), ['--disk', fresh_boot_disk(run), '--no-image', '--append', padding],
          UP + ['shot:workbench'])
    log = kernel_log(a, os.path.join(run, 'run'))
    check(b'too much for the emulator' in log, 'the log does not say that options were left out for the emulator')
    return 'the Workbench comes up with a kernel command line of more than %d characters' % len(padding)


def big_partition(a, system):
    """The two file systems the installer offers, on partitions as it makes
    them. FFS puts its data around the middle of a partition: in one of 11
    GiB, more than 4 GiB from the partition's own start. PFS3 fills a
    partition from its beginning, so its second one begins beyond 4 GiB."""
    run = directory_for('big' + system)
    if system == 'pfs3' and not os.path.exists(mkusb.mkdisk.PFS3_PROGRAM):
        raise Skipped('no extra/pfs3aio (getpfs3.py)')
    big, count = os.path.join(run, 'big.hdf'), 4 * 2048
    parts = 'DH2:1024,DH3' if system == 'ffs' else 'DH2:1024,GAP:3584,DH3'
    tool(['mkdisk.py', big, '--size', '12288', '--parts', parts, '--fs', system,
          '--boot-priority', '-5'])
    # What /init looks for before it lets the Amiga start from a disk.
    lookup = os.path.join(run, 'amigadisk')
    subprocess.run(['cc', '-O2', '-Wall', '-o', lookup, os.path.join(HERE, 'tests', 'amigadisk_test.c'),
                    '-I' + os.path.join(HERE, 'userspace')], check=True)

    def system_on_it():
        return subprocess.run([lookup, big], capture_output=True, text=True, check=True).stdout.split()[1:]
    check(system_on_it() == ['none'], 'an AmigaOS was found on a disk that is not formatted: %s' % system_on_it())
    kind = 'FFS INTL NOICONS' if system == 'ffs' else 'NOICONS'
    script = ['FailAt 21', 'Echo >RAM:nl ""',
              'Format <RAM:nl >RAM:o DRIVE DH2: NAME Low QUICK ' + kind, 'Copy CD0:aaa Low:a1',
              'Format <RAM:nl >RAM:o DRIVE DH3: NAME High QUICK ' + kind,
              'Copy CD0:bbb High:b1', 'MakeDir High:Drawer', 'Copy High:b1 High:Drawer/b2',
              'Copy Low:a1 High:a-from-low', 'Copy High:Drawer/b2 Low:b-from-high', 'Delete >NIL: High:b1',
              'MakeDir Low:Prefs', 'MakeDir Low:S', 'Copy CD0:first Low:S/User-Startup',
              'Copy CD0:first Low:S/Startup-Sequence',
              'Echo >RAM:o "BIGPART-BEGIN"', 'Info >>RAM:o', 'Version >>RAM:o DH3: FULL', 'List >>RAM:o High: ALL',
              'Echo >>RAM:o "BIGPART-END"', 'Copy RAM:o SYS:bigpart', '']
    cd, _ = make_disc(run, 'BigTest', {'aaa': b''.join(big_record(b'AAA', n) for n in range(count)),
                                       'bbb': b''.join(big_record(b'BBB', n) for n in range(count)),
                                       'first': '\n'.join(script).encode()})
    boot_disk = fresh_boot_disk(run)
    drive(a, os.path.join(run, 'run'), ['--disk', boot_disk, '--no-image', '--iso', cd, '--append',
                                        'amithlon.disk=serial=BIGDISK'] + machine_disks(a, [(big, 'nvme', 'BIGDISK')]),
          UP + ['shell', 'wait:2', 'line:execute CD0:first', 'wait:5', 'settle:10,90', 'shot:done', 'wait:2'])
    written = re.search(rb'BIGPART-BEGIN\n(.*?)BIGPART-END', read(boot_disk), re.S)
    check(written, 'formatting and copying did not finish; see the picture in %s' % run)
    text = written.group(1).decode('latin-1')
    check(system_on_it() == ['system', 'DH2'],
          'S/Startup-Sequence is on DH2:, but the look-up of /init says %s' % system_on_it())
    found, damaged, _ = big_scan(big, 0)
    check(not damaged, '%d records in the image are damaged' % damaged)
    where = {tag.decode(): {area: len(part) for area, part in sorted(areas.items())} for tag, areas in found.items()}
    whole = list(range(count))
    for tag in (b'AAA', b'BBB'):
        low = sorted(n for area, part in found.get(tag, {}).items() if area < 1 for n in part)
        high = sorted(n for area, part in found.get(tag, {}).items() if area >= 1 for n in part)
        # Of BBB one file was deleted, whose records may still be there.
        check(low == whole and (high == whole or tag == b'BBB' and high in (sorted(2 * whole),)),
              'the files are not where they belong, record for record: %s\n%s' % (where, text))
        areas = [area for area in found[tag] if area >= 1]
        check(min(areas) >= (5 if system == 'ffs' else 4), 'records are in the wrong part of the disk: %s' % where)
    version = re.search(r'(\S+ \d+\.\d+)', re.sub(r'(?s).*(?=(filesystem|Professional))', '', text, count=1))
    size = re.search(r'^DH3:\s+(\S+)', text, re.M)
    return ('12 GiB on NVMe, partitions of 1 GiB and %s: formatted, 4 MiB files copied within and between them, '
            'every record where it belongs, by GiB: %s; its start files found as /init does it (%s)'
            % (size.group(1) if size else '?', where, version.group(1) if version else 'version not read'))


def test_bigffs(a):
    return big_partition(a, 'ffs')


def test_bigpfs(a):
    return big_partition(a, 'pfs3')


class Dialogs:
    """The installer's dialogs (userspace/installer.c) on the machine's
    serial line: waits for one by its name, reads it, presses keys."""

    KEYS = {'up': b'\x1b[A', 'down': b'\x1b[B', 'enter': b'\r', 'esc': b'\x1b', 'erase': b'\x15'}

    def __init__(self, path, log):
        # What the machine says is read from its log, which has it all, also
        # what came before this end of the line was there.
        self.log = open(log, 'rb')
        self.line = socket.socket(socket.AF_UNIX)
        deadline = time.time() + 20
        while True:
            try:
                self.line.connect(path)
                break
            except OSError:
                if time.time() > deadline:
                    raise Failed('no serial line')
                time.sleep(0.2)
        self.data, self.name, self.seen = b'', None, []
        # QEMU holds the line back while this end of it is not read.
        threading.Thread(target=self.drain, daemon=True).start()

    def drain(self):
        try:
            while self.line.recv(65536):
                pass
        except OSError:
            pass

    def read(self, seconds):
        deadline = time.time() + seconds
        while True:
            piece = self.log.read()
            self.data += piece
            if piece or time.time() > deadline:
                return bool(piece)
            time.sleep(0.05)

    def screen(self, wait=30, quiet=0.4):
        """The newest dialog, once nothing more of it comes: its name, and
        its lines as they stand on the screen."""
        deadline = time.time() + wait
        while time.time() < deadline:
            while self.read(quiet):
                pass
            start = self.data.rfind(b'\x1b]2;[screen: ')
            if start >= 0:
                break
        else:
            raise Failed('no dialog came within %d seconds; the line said: %r' % (wait, self.data[-600:]))
        text = self.data[start:].decode('latin-1')
        self.name = re.match(r'\x1b\]2;\[screen: (\w+)\]', text).group(1)
        rows = {}
        for row, column, content in re.findall(r'\x1b\[(\d+);(\d+)H([^\x1b]*(?:\x1b\[[\d;]*m[^\x1b]*)?)', text):
            content = re.sub(r'\x1b\[[\d;?]*[a-zA-Z]', '', content)
            line = rows.setdefault(int(row), [' '] * 240)
            line[int(column) - 1:int(column) - 1 + len(content)] = content
        self.lines = [''.join(rows[row]).rstrip() for row in sorted(rows)]
        self.seen.append(self.name)
        return self.name

    def press(self, *keys):
        self.data = b''
        for key in keys:
            self.line.sendall(self.KEYS.get(key) or key.encode())
            time.sleep(0.1)

    def expect(self, name, wait=30):
        deadline = time.time() + wait
        while self.screen(max(1, deadline - time.time())) != name:
            check(self.name == 'progress' and time.time() < deadline,
                  'the installer shows "%s" and not "%s":\n%s' % (self.name, name, '\n'.join(self.lines)))
            self.read(1)

    def choose(self, name, wanted, wait=30):
        """In the list `name`, moves to the line with this text and takes it."""
        self.expect(name, wait)
        for _ in range(40):
            marked = [line for line in self.lines if line.lstrip().startswith('> ')]
            if marked and wanted in marked[0]:
                self.press('enter')
                return
            self.press('down')
            self.screen()
        raise Failed('"%s" cannot be marked in the list "%s":\n%s' % (wanted, name, '\n'.join(self.lines)))


def hw_machine(run, options, dialogs=False):
    """A machine of boot.py --machine hw, running, for a test that talks to
    it itself. Use it with "with"."""
    os.makedirs(run, exist_ok=True)
    command = ['--machine', 'hw', '--out', run, '--no-image'] + options
    if dialogs:
        path = os.path.join(tempfile.mkdtemp(prefix='amithlon-'), 'line')
        atexit.register(shutil.rmtree, os.path.dirname(path), ignore_errors=True)
        command += ['--serial-socket', path]
    machine = boot.Headless(boot.parser('').parse_args(command))
    machine.line = path if dialogs else None
    return machine


def wait_log(machine, run, text, seconds):
    deadline = time.time() + seconds
    path = os.path.join(run, 'serial.log')
    while True:
        log = read(path) if os.path.exists(path) else b''
        if text.encode() in log:
            return log.decode('latin-1')
        check(machine.proc.poll() is None, 'the machine went off before its log had "%s"; the end of it:\n%s' % (
            text, log[-1500:].decode('latin-1')))
        check(time.time() < deadline, 'the log did not have "%s" after %d seconds; the end of it:\n%s' % (
            text, seconds, log[-1500:].decode('latin-1')))
        time.sleep(0.5)


def target_disk(run, name='target.img', mib=8192):
    path = os.path.join(run, name)
    with open(path, 'wb') as f:
        f.truncate(mib << 20)
    return path


def install_medium(a, run, medium, entry='install'):
    """The options for a machine that starts from this medium's installer."""
    common = ['--append', 'amithlon.install_tty=ttyS0', '--memory', a.memory or '2048', '--cpus', '2']
    if medium == 'stick':
        return common + ['--entry', entry, '--cd', 'image', '--iso', a.iso,
                         '--disk', fresh_boot_disk(run)]
    return common + ['--cd', 'none', '--boot-iso', '%s:%s' % (medium.replace('iso-', ''), install_iso(a, entry))]


def install_iso(a, entry='install'):
    """The image of mkiso.py for these tests, made once for each state of
    the system (two runs beside each other may both make it)."""
    path = os.path.join(OUT, 'install-%s.iso' % entry)
    newest = max(os.path.getmtime(name) for name in (
        os.path.join(HERE, 'build', 'initramfs.cpio.gz'), os.path.join(HERE, 'mkiso.py'),
        os.path.join(HERE, 'mkusb.py'), os.path.join(HERE, 'mkgrub.py')))
    if not os.path.exists(path) or os.path.getmtime(path) < newest:
        own = '%s.%d' % (path, os.getpid())
        update = os.environ.get('AMITHLON_UPDATE')
        tool(['mkiso.py', '--iso', a.iso, '-o', own, '--append', 'amithlon.install_tty=ttyS0', '--firmware-dir',
              'none', '--entry', entry, '--timeout', '1', '--screen-mode', 'firmware'] +
             (['--update', update] if update else ['--no-setup']))
        os.replace(own, path)
    return path


def run_installer(dialogs, layout, size='2048 MiB', target='AMITARGET0'):
    """From the first dialog to the end of the installation."""
    dialogs.choose('keyboard', 'American', 90)
    dialogs.choose('disk', target)
    dialogs.choose('amiga', {'ffs': 'FFS', 'pfs3': 'PFS3', 'hdtoolbox': 'HDToolBox'}[layout])
    if layout != 'hdtoolbox':
        dialogs.choose('size', size)
    dialogs.choose('settings', 'Continue')
    dialogs.expect('confirm')
    asked = '\n'.join(dialogs.lines)
    dialogs.press('DELETE', 'enter')
    dialogs.expect('done', 400)
    return asked


def check_installed(run, image, layout, active):
    """The disk the installer made, looked at as a file."""
    table = json.loads(subprocess.run(['sfdisk', '--json', image], check=True, capture_output=True,
                                      text=True).stdout)['partitiontable']
    said = subprocess.run(['sfdisk', '--verify', image], capture_output=True, text=True)
    check(said.returncode == 0 and 'No errors' in said.stdout, 'sfdisk --verify: ' + said.stdout + said.stderr)
    parts = {part['name']: part for part in table['partitions']}
    check(set(parts) == {'AMITHLONHD', 'AMIEXCHHD', 'AMIGAHD', 'BIOSBOOT'}, 'partitions: %s' % sorted(parts))
    with open(image, 'rb') as f:
        first = f.read(512)
        for name in ('AMITHLONHD', 'AMIEXCHHD'):
            volume = os.path.join(run, name + '.fat')
            f.seek(parts[name]['start'] * 512)
            with open(volume, 'wb') as out:
                for _ in range(parts[name]['size'] // 2048):
                    piece = f.read(1 << 20)
                    if piece.count(0) == len(piece):
                        out.seek(len(piece), 1)
                    else:
                        out.write(piece)
                out.truncate(parts[name]['size'] * 512)
            said = subprocess.run(['fsck.vfat', '-n', volume], capture_output=True, text=True)
            check(said.returncode == 0, 'fsck.vfat on %s: %s' % (name, said.stdout + said.stderr))
            os.unlink(volume)
        f.seek(parts['AMIGAHD']['start'] * 512)
        table = f.read(1 << 20)
    check(first[446] == (0x80 if active else 0), 'the first partition\'s "active" flag is %x' % first[446])
    if layout == 'hdtoolbox':
        check(not any(table), 'the Amiga\'s disk for HDToolBox is not empty')
        return
    wanted = os.path.join(run, 'wanted.hdf')
    tool(['mkdisk.py', wanted, '--size', str(parts['AMIGAHD']['size'] // 2048), '--parts', 'DH0:2048,DH1',
          '--boot-priority', '-5'] + (['--fs', 'pfs3'] if layout == 'pfs3' else ['--filesystem']))
    with open(wanted, 'rb') as f:
        check(f.read(1 << 20) == table, 'the Amiga\'s partition table is not the one mkdisk.py writes')
    os.unlink(wanted)


def installation(a, name, medium, firmware, layout, others=()):
    """Installs from one medium on an empty disk, with two other disks in
    the machine, and starts the disk without the medium."""
    run = directory_for(name)
    target = target_disk(run)
    # Two disks that must not be touched: an Amiga's, and one with data.
    beside = [os.path.join(run, 'amiga.hdf'), os.path.join(run, 'other.img')]
    tool(['mkdisk.py', beside[0], '--size', '64', '--name', 'KEEP'])
    with open(beside[1], 'wb') as f:
        f.write(random.randbytes(4 << 20))
        f.truncate(6 << 30)             # large enough to be offered
    before = [sha256(path) for path in beside]
    disks = ['--target-disk', 'sata:' + target, '--target-disk', 'nvme:' + beside[0], '--target-disk',
             'usb:' + beside[1]]
    first = os.path.join(run, 'install')
    started = time.time()
    with hw_machine(first, install_medium(a, run, medium) + ['--firmware', firmware] + disks, True) as machine:
        dialogs = Dialogs(machine.line, os.path.join(first, 'serial.log'))
        asked = run_installer(dialogs, layout)
        finished = '\n'.join(dialogs.lines)
        dialogs.press('enter')
        machine.proc.wait(30)
    took = time.time() - started
    check('AMITARGET0' in asked and 'copy of the CD' in asked, 'the summary does not name the disk and the CD:\n' + asked)
    check('did not take a boot entry' not in finished, finished)
    if firmware == 'uefi':
        check('Amithlon'.encode('utf-16-le') in read(os.path.join(first, 'OVMF_VARS.fd')),
              'the firmware has no boot entry of ours')
    check([sha256(path) for path in beside] == before, 'a disk that was not chosen was written to')
    check_installed(run, target, layout, firmware == 'bios')
    # Alone in the machine; also under the other kind of firmware.
    for kind in (firmware,) + tuple(others):
        second = os.path.join(run, 'start-' + kind)
        with hw_machine(second, ['--boot-from', 'disk', '--firmware', kind, '--memory', a.memory or '2048', '--cd',
                                 'image', '--target-disk', 'sata:' + target]) as machine:
            log = wait_log(machine, second, 'supervisor: screen mode 640x480', 100)
            machine.settle(6, 60)
            machine.screenshot('workbench')
        for wanted in ('init: the boot medium is sda1', 'given to the Amiga as /dev/hda, to read and to write',
                       'given to the Amiga as /dev/hdb', 'the Amiga starts the CD\'s small Workbench'):
            check(wanted in log, 'the log of the installed disk lacks "%s":\n%s' % (
                wanted, '\n'.join(line for line in log.splitlines() if line.startswith('init:'))))
        check(re.search(r'cdinit: [^\n]*cd\.iso', log), 'the installed disk has no CD-ROM drive made of its cd.iso')
    return '%s, %s, %s: installed in %d s, tables and file systems in order, other disks untouched, starts %s' % (
        medium, firmware, layout, took, ' and '.join((firmware,) + tuple(others)))


def test_install1(a):
    return installation(a, 'install1', 'stick', 'bios', 'ffs', ['uefi'])


def test_install2(a):
    return installation(a, 'install2', 'stick', 'uefi', 'pfs3', ['bios'])


def test_install3(a):
    return installation(a, 'install3', 'iso-cd', 'bios', 'hdtoolbox')


def test_install4(a):
    return installation(a, 'install4', 'iso-cd', 'uefi', 'ffs')


def test_install5(a):
    return installation(a, 'install5', 'iso-usb', 'bios', 'pfs3')


def test_install6(a):
    return installation(a, 'install6', 'iso-usb', 'uefi', 'hdtoolbox')


def install_os39(a, system):
    """What the owner of an installed disk does: format DH0:, install
    AmigaOS 3.9 with the CD's own installer from CD0:, which is the copy on
    the disk, and switch the PC on again. Nothing else is touched: AmigaOS
    3.9 has to come up by itself."""
    if a.machine != 'hw':
        raise Skipped('hw only: it starts from an installed disk')
    import mkos39
    run = directory_for('installos39' + system)
    disk = os.path.join(run, 'disk.img')
    # The CD in the disk's copy is the install medium, as the installer
    # leaves it there: it has the setup files in a drawer.
    update = os.environ.get('AMITHLON_UPDATE')
    tool(['mkusb.py', '--harddisk', '8192', '--amiga-fs', system, '-o', disk, '--iso', install_iso(a), '--firmware-dir',
          'none', '--timeout', '0', '--screen-mode', 'firmware', '--timezone', 'utc'])
    options = ['--boot-from', 'disk', '--firmware', 'uefi', '--cd', 'image', '--no-image', '--target-disk',
               'sata:' + disk]
    formatting = 'line:format drive DH0: name System quick ffs intl noicons'
    check(formatting in mkos39.INSTALL, 'mkos39.py formats in another way now')
    steps = [step if step != formatting or system == 'ffs' else 'line:format drive DH0: name System quick noicons'
             for step in mkos39.INSTALL]
    drive(a, os.path.join(run, 'install'), options, UP + steps[2:])
    mark = 'installos39-%08d' % random.randrange(10 ** 8)
    cold = os.path.join(run, 'cold')
    drive(a, cold, options, ['log:supervisor: screen mode 640x480'] + mkos39.check_steps(mark))
    log = read(os.path.join(cold, 'serial.log')).decode('latin-1')
    check("the Amiga starts from the machine's disk" in log, 'the CD\'s Workbench was not left out:\n%s' % (
        '\n'.join(line for line in log.splitlines() if line.startswith('init: the Amiga'))))
    answer = mkos39.find(disk, mark.encode() + rb'\nKickstart \d+\.\d+, Workbench \d+\.\d+')
    check(answer, 'the installed AmigaOS did not answer from its own disk')
    more = ''
    if update:
        drive(a, os.path.join(run, 'setup'), options, ['log:supervisor: screen mode 640x480'] + [
            step.replace('CD0:install', 'CD0:AmithlonSetup/install') for step in mkos39.SETUP])
        after = os.path.join(run, 'after')
        drive(a, after, options, ['log:supervisor: screen mode 640x480', 'wait:8', 'settle:5,180', 'shot:workbench'])
        patches = re.findall(rb'^Installing (.*[Pp]atch \d+)', read(os.path.join(after, 'serial.log')), re.M)
        check(len(patches) == len(mkos39.PATCH_LINES), 'after CD0:AmithlonSetup/install the log names %d of the %d '
              'emulator patches' % (len(patches), len(mkos39.PATCH_LINES)))
        more = '; CD0:AmithlonSetup/install works from there'
    return '%s: formatted, AmigaOS 3.9 installed from the disk\'s own CD0:, and a start without a touch gives %s%s' % (
        system.upper(), answer.split('\n')[1], more)


def test_os39ffs(a):
    return install_os39(a, 'ffs')


def test_os39pfs(a):
    return install_os39(a, 'pfs3')


def test_hdtoolbox(a):
    """The way of 2001: the Amiga's part of an installed disk is empty,
    HDToolBox from the CD's Workbench partitions it, and after a restart its
    partitions are there to be formatted. Nothing outside the Amiga's part
    changes."""
    if a.machine != 'hw':
        raise Skipped('hw only: it starts from an installed disk')
    run = directory_for('hdtoolbox')
    disk = os.path.join(run, 'disk.img')
    tool(['mkusb.py', '--harddisk', '8192', '--amiga-layout', 'hdtoolbox', '-o', disk, '--iso', a.iso,
          '--firmware-dir', 'none', '--timeout', '0', '--screen-mode', 'firmware', '--timezone', 'utc'])
    start = (1 + mkusb.SYSTEM_MIB + mkusb.EXCHANGE_MIB) << 20
    with open(disk, 'rb') as f:
        front = f.read(1 << 20)
    options = ['--boot-from', 'disk', '--firmware', 'uefi', '--cd', 'image', '--no-image', '--target-disk',
               'sata:' + disk]
    drive(a, os.path.join(run, 'partition'), options, UP + [
        'shell', 'wait:3', 'settle:3,60', 'type:run SYS:Tools/HDToolBox amithlon.device', 'key:ret', 'wait:6',
        'settle:3,60', 'shot:drives',
        'at:100,187', 'press', 'wait:1', 'at:172,319', 'press', 'wait:3', 'settle:2,40', 'shot:not-installed',
        # Over the busy window the pointer is a clock, which "at" does not know.
        'move:-144,-236', 'wait:1', 'press', 'wait:4', 'settle:2,40', 'shot:definition',
        'at:168,340', 'press', 'wait:4', 'settle:2,40', 'at:28,76', 'press', 'wait:4', 'settle:2,40',
        'at:476,319', 'press', 'wait:4', 'settle:2,40', 'shot:partitions',
        'at:168,340', 'press', 'wait:5', 'settle:2,40', 'at:320,336', 'press', 'wait:5', 'shot:saved'])
    with open(disk, 'rb') as f:
        check(f.read(1 << 20) == front, 'the beginning of the disk, outside the Amiga\'s part, changed')
        f.seek(start)
        table = f.read(1 << 20)
    names = []
    for at in range(0, 64 * 512, 512):
        block = table[at:at + 512]
        if block[:4] in (b'RDSK', b'PART', b'FSHD'):
            words = struct.unpack('>128I', block)
            check(sum(words[:words[1]]) & 0xffffffff == 0, 'block %d of the Amiga\'s table is damaged' % (at // 512))
        if block[:4] == b'PART':
            names.append(block[37:37 + block[36]].decode())
    check(table[:4] == b'RDSK' and names == ['QDH0', 'QDH1', 'QDH2'], 'HDToolBox wrote no table, or partitions %s' % names)
    mark = b'HDTOOLBOX-%08d' % random.randrange(10 ** 8)
    drive(a, os.path.join(run, 'format'), options, UP + [
        'shell', 'wait:3', 'settle:3,60', 'line:format drive QDH1: name Made quick ffs intl noicons', 'wait:2',
        'return', 'wait:4', 'settle:3,60', 'line:echo >Made:hello %s' % mark.decode(), 'wait:3', 'line:info', 'wait:3',
        'shot:formatted'])
    first = start + 1735 * 2016 * 512
    with open(disk, 'rb') as f:
        f.seek(first)
        check(f.read(4) == b'DOS\3', 'the partition QDH1: was not formatted')
        f.seek(first)
        check(any(mark in piece for piece in iter(lambda: f.read(1 << 24), b'')), 'the file on QDH1: is not on the disk')
    return 'HDToolBox made three partitions in the Amiga\'s empty part, nothing outside changed; after a restart one ' \
           'was formatted and holds a file'


def untouched(path):
    """Whether an image made by target_disk() is still all zeros."""
    with open(path, 'rb') as f:
        while piece := f.read(1 << 20):
            if piece.count(0) != len(piece):
                return False
    return True


def test_tui(a):
    """Every dialog by keyboard: Esc goes back one step from each of them, a
    wrong word is refused, and whoever leaves has changed no disk."""
    run = directory_for('tui')
    target = target_disk(run)
    out = os.path.join(run, 'dialogs')
    with hw_machine(out, install_medium(a, run, 'iso-cd') + ['--firmware', 'bios', '--target-disk',
                                                             'sata:' + target], True) as machine:
        d = Dialogs(machine.line, os.path.join(out, 'serial.log'))

        def forward(until):
            for name, wanted in (('keyboard', 'American'), ('disk', 'AMITARGET0'), ('amiga', 'FFS'),
                                 ('size', '2048 MiB'), ('settings', 'Continue')):
                if name == until:
                    break
                d.choose(name, wanted, 90)
            d.expect(until)

        forward('confirm')
        for word in ('delete', 'DELET', ''):
            d.press(*([word] if word else []), 'enter')
            d.expect('wrong')
            d.press('enter')
            d.expect('confirm')
        # Back from each step to the first, and out.
        back = []
        for _ in range(12):
            d.press('esc')
            back.append(d.screen())
            if back[-1] == 'leave':
                break
        check(back[:1] == ['settings'] and back[-2:] == ['keyboard', 'leave'] and 'disk' in back and 'amiga' in back,
              'Esc went through %s' % back)
        d.press('esc')
        d.expect('keyboard')
        # Every settings dialog opens and closes.
        forward('settings')
        opened = []
        for line in range(1, 9):
            d.press(*['down'] * line, 'enter')
            opened.append(d.screen())
            check(opened[-1] != 'settings', 'line %d of the settings opens nothing' % line)
            d.press('esc')
            d.expect('settings')
            d.press(*['up'] * line)
            d.screen()
        check(len(set(opened)) == 8, 'the settings opened %s' % opened)
        check(all(len(text) <= 80 for text in d.lines), 'a line is longer than 80 characters')
        for _ in range(12):
            d.press('esc')
            if d.screen() == 'leave':
                break
        d.press('enter')
        machine.proc.wait(40)
    check(untouched(target), 'leaving the installer changed the disk')
    return 'all dialogs, Esc from each, three wrong words refused, 8 settings opened; the disk is untouched'


def test_installabort(a):
    """The power fails in the middle of an installation: the disk does not
    half-start, and installing again works."""
    run = directory_for('installabort')
    target = target_disk(run)
    options = install_medium(a, run, 'iso-usb') + ['--firmware', 'bios', '--target-disk', 'sata:' + target]
    out = os.path.join(run, 'cut')
    with hw_machine(out, options, True) as machine:
        d = Dialogs(machine.line, os.path.join(out, 'serial.log'))
        for name, wanted in (('keyboard', 'American'), ('disk', 'AMITARGET0'), ('amiga', 'PFS3'),
                             ('size', '2048 MiB'), ('settings', 'Continue')):
            d.choose(name, wanted, 90)
        d.expect('confirm')
        d.press('DELETE', 'enter')
        deadline = time.time() + 60
        while b'Copying the files' not in d.data:
            check(time.time() < deadline, 'the copying did not begin')
            d.read(0.2)
        time.sleep(1)
        machine.proc.kill()
        machine.proc.wait()
    check(not untouched(target), 'the power was cut before anything was written: this test shows nothing')
    with open(target, 'rb') as f:
        check(not any(f.read(440)), 'the interrupted installation left boot code in the first block')
    out = os.path.join(run, 'again')
    with hw_machine(out, options, True) as machine:
        d = Dialogs(machine.line, os.path.join(out, 'serial.log'))
        run_installer(d, 'pfs3')
        d.press('enter')
        machine.proc.wait(30)
    check_installed(run, target, 'pfs3', True)
    return 'power cut while copying: no boot code on the disk; the second installation is in order'


def partitions(image):
    """The partitions of a disk image: name -> (first byte, bytes)."""
    table = json.loads(subprocess.run(['sfdisk', '--json', image], check=True, capture_output=True,
                                      text=True).stdout)['partitiontable']
    return {part['name']: (part['start'] * 512, part['size'] * 512) for part in table['partitions']}


def region(image, start, size):
    """The digest of a piece of an image."""
    digest = hashlib.sha256()
    with open(image, 'rb') as f:
        f.seek(start)
        while size:
            piece = f.read(min(size, 1 << 20))
            check(piece, 'the image is too short')
            digest.update(piece)
            size -= len(piece)
    return digest.hexdigest()


class SystemPartition:
    """The files of a FAT partition of a disk image, the first by default,
    by mtools."""

    def __init__(self, image, start=1 << 20):
        self.fat = '%s@@%d' % (image, start)
        self.environment = dict(os.environ, MTOOLS_SKIP_CHECK='1')

    def put(self, name, data):
        subprocess.run(['mcopy', '-o', '-i', self.fat, '-', '::' + name], input=data, check=True, env=self.environment,
                       capture_output=True)

    def get(self, name):
        """The file's bytes, or None."""
        said = subprocess.run(['mcopy', '-i', self.fat, '::' + name, '-'], capture_output=True, env=self.environment)
        return None if said.returncode else said.stdout

    def names(self):
        return subprocess.run(['mdir', '-i', self.fat, '-/', '-b', '::'], check=True, capture_output=True, text=True,
                              env=self.environment).stdout.splitlines()


OWN_FILES = {                   # an update leaves these as they are
    'amithlon/options.txt': b'# mine\r\namithlon.pool=96\r\n',
    'amithlon/boot.cfg': b'# mine\nmenu_timeout=0\nkernel_options="test.mine=1"\n',
    'amithlon/wifi.txt': b'ssid="my network"\r\npassword="my password"\r\ncountry=ES\r\n',
    'amithlon/shared/letter.txt': b'from the Amiga\n',
    'amithlon/pictures/one.png': b'a picture',
}


def old_disk(a, run):
    """A disk as the installer makes it, with an older Amithlon on it, made
    up: other files where an update has to replace them, and marks where
    it must not write. Returns its path and what the disk has to have after
    the update: digests by (start, size), and the first partition's files."""
    disk = os.path.join(run, 'disk.img')
    tool(['mkusb.py', '--harddisk', '4096', '-o', disk, '--iso', a.iso, '--firmware-dir', 'none', '--timeout', '0',
          '--screen-mode', 'firmware', '--timezone', 'utc'])
    parts = partitions(disk)
    files = SystemPartition(disk)
    new = {name: files.get(name) for name in ('amithlon/vmlinuz', 'amithlon/initramfs.cpio.gz', 'amithlon/README.txt',
                                              'EFI/BOOT/BOOTX64.EFI')}
    core = parts['BIOSBOOT']
    good = {(0, 512): region(disk, 0, 512), core: region(disk, *core)}
    for name, data in new.items():
        # An older one of our boot program is still known as ours by the path in it.
        files.put(name, data[:-8] + b'old code' if name.endswith('.EFI') else b'old ' + data[:len(data) // 2])
    files.put('amithlon/version.txt', b'built from the test\'s old commit\r\n')
    subprocess.run(['mmd', '-i', files.fat, '::amithlon/pictures'], capture_output=True, env=files.environment)
    for name, data in OWN_FILES.items():
        files.put(name, data)
    subprocess.run(['mcopy', '-o', '-i', '%s@@%d' % (disk, parts['AMIEXCHHD'][0]), '-', '::mine.txt'], input=b'on PC0:',
                   check=True, env=files.environment, capture_output=True)
    start, size = parts['AMIGAHD']
    with open(disk, 'r+b') as f:
        f.seek(100)                     # in GRUB's code
        f.write(b'old code')
        f.seek(core[0] + 5000)
        f.write(b'old code')
        for at in (2 << 20, 700 << 20, size - (1 << 20)):
            f.seek(start + at)
            f.write(random.randbytes(1 << 20))
    good[(512, core[0] - 512)] = region(disk, 512, core[0] - 512)       # the partition table
    good[parts['AMIEXCHHD']] = region(disk, *parts['AMIEXCHHD'])
    good[(start, os.path.getsize(disk) - start)] = region(disk, start, os.path.getsize(disk) - start)
    return disk, good, new


def run_updater(dialogs, target='AMITARGET0'):
    """From the first dialog to the end of the update."""
    dialogs.choose('disk', target, 90)
    dialogs.expect('confirm')
    asked = '\n'.join(dialogs.lines)
    dialogs.press('enter')
    dialogs.expect('done', 400)
    return asked


def check_updated(disk, good, new, system=1 << 20):
    for (start, size), digest in good.items():
        check(region(disk, start, size) == digest, 'after the update the %d bytes from %d on are not what they '
              'should be' % (size, start))
    files = SystemPartition(disk, system)
    for name, data in list(new.items()) + list(OWN_FILES.items()):
        check(files.get(name) == data, 'after the update %s is not as it should be' % name)
    check(not any('update.new' in name for name in files.names()), 'the update left its working files')
    version = files.get('amithlon/version.txt')
    check(version and b'old commit' not in version, 'version.txt after the update: %r' % version)


def start_updated(a, run, disk, kind, system=1 << 20):
    out = os.path.join(run, 'start-' + kind)
    with hw_machine(out, ['--boot-from', 'disk', '--firmware', kind, '--memory', a.memory or '2048', '--cd', 'image',
                          '--target-disk', 'sata:' + disk]) as machine:
        wait_log(machine, out, 'supervisor: screen mode 640x480', 150)
        time.sleep(3)                   # the log file
    log = SystemPartition(disk, system).get('amithlon/log.txt') or b''
    check(b'test.mine=1' in log and b'a pool of 96 MiB' in log, 'the updated disk did not start with its own settings')


def updating(a, name, medium, firmware, other):
    """Updates a disk with an older system, beside a disk that is not
    Amithlon's, and starts it."""
    check(a.machine == 'hw', 'this test runs with --machine hw')
    run = directory_for(name)
    disk, good, new = old_disk(a, run)
    beside = os.path.join(run, 'other.img')
    with open(beside, 'wb') as f:
        f.write(random.randbytes(4 << 20))
        f.truncate(6 << 30)
    before = sha256(beside)
    out = os.path.join(run, 'update')
    started = time.time()
    with hw_machine(out, install_medium(a, run, medium, 'update') + [
            '--firmware', firmware, '--target-disk', 'sata:' + disk, '--target-disk', 'nvme:' + beside],
            True) as machine:
        dialogs = Dialogs(machine.line, os.path.join(out, 'serial.log'))
        dialogs.expect('disk', 90)
        dialogs.press('esc')
        dialogs.expect('leave')
        dialogs.press('esc')
        asked = run_updater(dialogs)
        finished = '\n'.join(dialogs.lines)
        dialogs.press('enter')
        machine.proc.wait(30)
    took = time.time() - started
    check("the test's old commit" in asked and 'commit?' not in asked, 'the updater does not name the old version:\n' + asked)
    check(('setup CD' if medium == 'stick' else 'execute CD0:AmithlonSetup/install') in finished, finished)
    check(sha256(beside) == before, 'a disk that was not chosen was written to')
    check_updated(disk, good, new)
    for kind in (firmware, other):
        start_updated(a, run, disk, kind)
    return ('%s, %s: updated in %d s; the Amiga\'s part, PC0:, the partition table, the settings and the other disk are '
            'unchanged; it starts on both kinds of firmware with its settings' % (medium, firmware, took))


def test_update1(a):
    return updating(a, 'update1', 'stick', 'bios', 'uefi')


def test_update2(a):
    return updating(a, 'update2', 'iso-cd', 'uefi', 'bios')


def by_hand(a, run):
    """A disk that somebody divided by hand: our files are on the third of
    seven partitions, none has a name of ours, the Amiga's system and
    programs share one and another two are its as well, and the disk starts
    by a boot loader of its owner. Returns path, digests, files, and where
    our partition begins."""
    source, _, new = old_disk(a, run)
    table = json.loads(subprocess.run(['sfdisk', '--json', source], check=True, capture_output=True,
                                      text=True).stdout)['partitiontable']['partitions']
    old = {part['name']: part for part in table}
    disk = os.path.join(run, 'by-hand.img')
    fat, amiga, linux = 'EBD0A0A2-B9E5-4433-87C0-68B6B72699C7', old['AMIGAHD']['type'], \
        '0FC63DAF-8483-4772-8E79-3D69D8477DE4'
    wanted = [('start', 64, 'C12A7328-F81F-11D2-BA4B-00A0C93EC93B', None), ('photos', 100, linux, None),
              ('stuff', old['AMITHLONHD']['size'] >> 11, fat, 'AMITHLONHD'),
              ('all in one', old['AMIGAHD']['size'] >> 11, amiga, 'AMIGAHD'), ('games', 80, amiga, None),
              ('swap space', 60, linux, None), ('demos', 90, amiga, None)]
    lines, at = ['label: gpt'], 2048
    for name, size, kind, copied in wanted:
        lines.append('start=%d, size=%d, type=%s, name="%s"%s' % (
            at, size << 11, kind, name, ', uuid=' + old[copied]['uuid'] if copied else ''))
        at += size << 11
    with open(disk, 'wb') as f:
        f.truncate((at << 9) + (4 << 20))
    subprocess.run(['sfdisk', '-q', disk], input='\n'.join(lines) + '\n', text=True, check=True)
    parts = partitions(disk)
    with open(source, 'rb') as origin, open(disk, 'r+b') as f:
        f.seek(0)
        f.write(random.randbytes(440))      # the owner's code for a BIOS
        for name, _, _, copied in wanted:
            start, size = parts[name]
            if not copied:
                f.seek(start)
                f.write(random.randbytes(8 << 20))
                continue
            origin.seek(old[copied]['start'] * 512)
            for done in range(0, size, 1 << 20):
                piece = origin.read(1 << 20)
                if piece.count(0) != len(piece):
                    f.seek(start + done)
                    f.write(piece)
    # The owner's boot loader: another GRUB, which looks for our menu.
    loader = os.path.join(run, 'loader.efi')
    config = os.path.join(run, 'loader.cfg')
    with open(config, 'w') as f:
        f.write('search --no-floppy --set=root --file /amithlon/grub/grub.cfg\n'
                'set prefix=($root)/amithlon/grub\nconfigfile $prefix/grub.cfg\n')
    mkgrub.mkimage(mkgrub.find_grub(os.environ.get('GRUB_DIR')), 'x86_64-efi', loader, mkgrub.EFI_MODULES,
                   '/nowhere', config)
    first = '%s@@%d' % (disk, parts['start'][0])
    environment = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    subprocess.run(['mformat', '-i', first, '-F', '-T', str(64 << 11), '::'], check=True, env=environment)
    subprocess.run(['mmd', '-i', first, '::EFI', '::EFI/BOOT'], check=True, env=environment)
    subprocess.run(['mcopy', '-i', first, loader, '::EFI/BOOT/BOOTX64.EFI'], check=True, env=environment)
    os.unlink(source)
    system, size = parts['stuff']
    good = {(0, system): region(disk, 0, system),
            (system + size, os.path.getsize(disk) - system - size):
            region(disk, system + size, os.path.getsize(disk) - system - size)}
    del new['EFI/BOOT/BOOTX64.EFI']         # on this partition nothing starts it
    return disk, good, new, system


def test_updatebyhand(a):
    """A disk that its owner divided: Amithlon is found by its files, and
    everything outside its partition stays, the boot loader too."""
    check(a.machine == 'hw', 'this test runs with --machine hw')
    run = directory_for('updatebyhand')
    disk, good, new, system = by_hand(a, run)
    out = os.path.join(run, 'update')
    with hw_machine(out, install_medium(a, run, 'stick', 'update') + [
            '--firmware', 'uefi', '--target-disk', 'sata:' + disk], True) as machine:
        dialogs = Dialogs(machine.line, os.path.join(out, 'serial.log'))
        asked = run_updater(dialogs)
        finished = ' '.join(' '.join(dialogs.lines).split())
        dialogs.press('enter')
        machine.proc.wait(30)
    check('sda3' in asked, 'the updater does not name the partition:\n' + asked)
    check('Its boot loader is not' in finished, 'the updater does not say that the boot loader is another: ' + finished)
    check_updated(disk, good, new, system)
    start_updated(a, run, disk, 'uefi', system)
    return ('Amithlon on the third of seven partitions, one of them for the Amiga\'s system and programs, was found by '
            'its files and updated; all else is unchanged, and it starts by its owner\'s boot loader')


def test_updateabort(a):
    """The power fails while the new files are written: the disk has all of
    its old ones, and the update can be done again."""
    check(a.machine == 'hw', 'this test runs with --machine hw')
    run = directory_for('updateabort')
    disk, good, new = old_disk(a, run)
    files = SystemPartition(disk)
    old = {name: files.get(name) for name in new}
    options = install_medium(a, run, 'iso-usb', 'update') + ['--firmware', 'uefi', '--target-disk', 'sata:' + disk]
    out = os.path.join(run, 'cut')
    with hw_machine(out, options, True) as machine:
        d = Dialogs(machine.line, os.path.join(out, 'serial.log'))
        d.choose('disk', 'AMITARGET0', 90)
        d.expect('confirm')
        d.press('enter')
        deadline = time.time() + 120
        while b'Copying the files' not in d.data:
            check(time.time() < deadline, 'the copying did not begin')
            d.read(0.05)
        time.sleep(0.5)
        machine.proc.kill()
        machine.proc.wait()
    files = SystemPartition(disk)
    for name, data in old.items():
        check(files.get(name) == data, 'the interrupted update changed ' + name)
    out = os.path.join(run, 'again')
    with hw_machine(out, options, True) as machine:
        d = Dialogs(machine.line, os.path.join(out, 'serial.log'))
        run_updater(d)
        d.press('enter')
        machine.proc.wait(30)
    check_updated(disk, good, new)
    start_updated(a, run, disk, 'uefi')
    return 'power cut while copying: all old files still in place; the second update is in order and starts'


def test_bootcfg(a):
    """amithlon/boot.cfg of an installed disk: a kernel option gets to
    Linux, also from a file with Windows' line ends; a broken file does not
    stop the start; the Settings entry writes it."""
    run = directory_for('bootcfg')
    disk = os.path.join(run, 'disk.img')
    tool(['mkusb.py', '--harddisk', '4096', '-o', disk, '--iso', a.iso, '--firmware-dir', 'none', '--timeout', '0',
          '--screen-mode', 'firmware', '--timezone', 'utc', '--append', 'amithlon.install_tty=ttyS0'])
    fat = '%s@@%d' % (disk, 1 << 20)
    environment = dict(os.environ, MTOOLS_SKIP_CHECK='1')

    def put(text):
        path = os.path.join(run, 'boot.cfg')
        with open(path, 'wb') as f:
            f.write(text)
        subprocess.run(['mcopy', '-o', '-i', fat, path, '::amithlon/boot.cfg'], check=True, env=environment)

    def get(name):
        return subprocess.run(['mtype', '-i', fat, '::amithlon/' + name], check=True, capture_output=True,
                              env=environment).stdout

    def start(name, firmware):
        out = os.path.join(run, name)
        with hw_machine(out, ['--boot-from', 'disk', '--firmware', firmware, '--memory', a.memory or '2048', '--cd',
                              'image', '--target-disk', 'sata:' + disk]) as machine:
            wait_log(machine, out, 'supervisor: screen mode 640x480', 100)
            time.sleep(2)               # the log file
        line = re.search(rb'ommand line: ([^\r\n]*)', get('log.txt'))
        check(line, 'the log has no command line')
        return line.group(1).decode()

    put(b'# mine\r\nmenu_timeout=0\r\nkernel_options="test.windows=1 loglevel=5"\r\n')
    line = start('windows', 'bios')
    check('test.windows=1 loglevel=5' in line and '\\r' not in line and '\r' not in line,
          'the options are not on the command line: ' + line)
    put(b'menu_timeout=0\nkernel_options="test.broken=1\nif [ fi }\n')
    start('broken', 'uefi')
    put(b'menu_timeout=0\nmenu_entry=settings\n# kept\n')
    out = os.path.join(run, 'settings')
    with hw_machine(out, ['--boot-from', 'disk', '--firmware', 'bios', '--memory', a.memory or '2048', '--cd', 'image',
                          '--target-disk', 'sata:' + disk], True) as machine:
        d = Dialogs(machine.line, os.path.join(out, 'serial.log'))
        d.expect('settings', 90)
        d.press(*['down'] * 8, 'enter')
        d.expect('kernel')
        d.press('test.settings=1', 'enter')
        d.expect('settings')
        d.press(*['up'] * 8)
        d.screen()
        d.choose('settings', 'Save and restart')
        machine.proc.wait(40)
    text = get('boot.cfg')
    check(b'# kept' in text and b'kernel_options="test.settings=1"' in text, 'boot.cfg after Settings: %r' % text)
    put(text.replace(b'menu_entry=settings\n', b''))
    check('test.settings=1' in start('after', 'uefi'), 'the option set in Settings did not get to Linux')
    return 'kernel options from boot.cfg (Windows line ends too) and from Settings get to Linux; a broken file starts'


def test_harddisk(a):
    """The ready image of mkusb.py --harddisk is the disk the installer
    makes, and starts."""
    run = directory_for('harddisk')
    for layout, firmware in (('ffs', 'uefi'), ('pfs3', 'bios')):
        image = os.path.join(run, layout + '.img')
        tool(['mkusb.py', '--harddisk', '8192', '--amiga-fs', layout, '-o', image, '--iso', a.iso, '--firmware-dir',
              'none', '--timeout', '0', '--screen-mode', 'firmware', '--timezone', 'utc'])
        check_installed(run, image, layout, False)
        out = os.path.join(run, firmware)
        with hw_machine(out, ['--boot-from', 'disk', '--firmware', firmware, '--memory', a.memory or '2048', '--cd',
                              'image', '--target-disk', 'nvme:' + image]) as machine:
            log = wait_log(machine, out, 'supervisor: screen mode 640x480', 100)
        check('given to the Amiga as /dev/hdb' in log, 'the Amiga did not get both volumes')
    return 'ready disk images, FFS and PFS3: tables as the installer writes them; they start on UEFI and BIOS'


def test_iso(a):
    """The install medium keeps every file of the AmigaOS XL CD, and starts
    the Workbench without installing, as a disc and as a stick, with itself
    as CD0:."""
    run = directory_for('iso')
    image = install_iso(a, 'amithlon')

    def names(path):
        listing = subprocess.run([os.environ.get('XORRISO', 'xorriso'), '-indev', path, '-find', '/', '-exec',
                                  'lsdl', '--'], capture_output=True, check=True).stdout.decode('latin-1')
        found = {}
        for line in listing.splitlines():
            match = re.match(r"(\S+)\s+\d+\s+\S+\s+\S+\s+(\d+) .{12} '(.*)'$", line)
            if match and not re.match(r'/(PCBOOT|AmithlonSetup)(/|$)', match.group(3)):
                found[match.group(3)] = match.group(1), match.group(2)
        return found
    before, after = names(a.iso), names(image)
    before.pop('/isolinux/boot.cat', None)      # the list of the old boot record, not a file of the CD's
    check(len(before) > 1000 and before == after, 'the names, modes or sizes of the CD\'s files changed: %s' % (
        sorted(set(before.items()) ^ set(after.items()))[:10]))
    for way, firmware in (('cd', 'bios'), ('usb', 'uefi')):
        out = os.path.join(run, way)
        with hw_machine(out, ['--cd', 'none', '--boot-iso', '%s:%s' % (way, image), '--firmware', firmware, '--memory',
                              a.memory or '2048']) as machine:
            log = wait_log(machine, out, 'supervisor: screen mode 640x480', 100)
            machine.settle(6, 60)
            machine.screenshot('workbench')
        check('mounted on /medium, for reading only' in log, 'the medium is not mounted for reading only')
        check(re.search(r'cdinit: CD-ROM drive ready', log), 'there is no CD-ROM drive for CD0:')
        check_desktop(a, os.path.join(out, 'workbench.png'), 640, 480, (800, 600) if firmware == 'bios' else HW_SCREEN)
    return '%d files of the AmigaOS XL CD unchanged; starts the Workbench as a disc and as a stick' % len(before)


def exchange_files(directory):
    """Files for the Amiga with known content: a text with a long name and
    five megabytes that do not compress."""
    os.makedirs(directory)
    files = {'A long file name from the PC side.txt': b'EXCHANGE-%08d\r\n' % random.randrange(10 ** 8),
             'big.bin': random.randbytes(5000000)}
    for name, content in files.items():
        with open(os.path.join(directory, name), 'wb') as f:
            f.write(content)
    return files


def test_exchange(a):
    """Files in both directions through the FAT volume that the emulator
    mounts as PC0: with nothing installed on the Amiga."""
    run = directory_for('exchange')
    shared = os.path.join(run, 'files')
    files = exchange_files(shared)
    mark = b'FROM-AMIGA-%08d' % random.randrange(10 ** 8)
    script = ['FailAt 21', 'Echo >RAM:o "EXCHANGE-BEGIN"', 'Info >>RAM:o', 'List >>RAM:o PC0: NOHEAD',
              'Copy PC0:big.bin RAM:b', 'Copy RAM:b "PC0:The same five megabytes, back from the Amiga.bin"',
              'MakeDir "PC0:A drawer made by the Amiga"',
              'Copy "PC0:A long file name from the PC side.txt" "PC0:A drawer made by the Amiga/A copy of the text.txt"',
              'Echo >"PC0:Written by the Amiga.txt" "%s"' % mark.decode(),
              'Echo >>RAM:o "EXCHANGE-END"', 'Copy RAM:o SYS:exchange-out', '']
    cd, _ = make_disc(run, 'XchgTest', {'go': '\n'.join(script).encode()})
    boot_disk = fresh_boot_disk(run)
    # As large as a stick's is.
    size = mkusb.parser().get_default('exchange_size')
    drive(a, os.path.join(run, 'use'), ['--disk', boot_disk, '--no-image', '--iso', cd, '--exchange', shared,
                                        '--exchange-size', str(size)],
          [READY, 'wait:4', 'shell'] + typed('execute CD0:go', 40) + ['shot:exchanged', 'wait:3'])
    written = re.search(rb'EXCHANGE-BEGIN\n(.*?)EXCHANGE-END', read(boot_disk), re.S)
    check(written, 'the Amiga script did not finish')
    text = written.group(1).decode('latin-1')
    check(re.search(r'^PC0:.*Read/Write\s+AMIGAXCHG', text, re.M), 'PC0: is not mounted as the volume AMIGAXCHG:\n' + text)
    check('A long file name from the PC side.txt' in text, 'the Amiga does not list the long file name')
    def got(*name):
        path = os.path.join(shared, *name)
        check(os.path.exists(path), 'after the run the volume has no "%s"; it has %s'
              % ('/'.join(name), sorted(os.listdir(shared))))
        return read(path)
    for name, content in files.items():
        check(got(name) == content, 'the file "%s" that the PC side put there has changed' % name)
    check(got('The same five megabytes, back from the Amiga.bin') == files['big.bin'],
          'five megabytes copied to the Amiga and back are not the same bytes')
    check(got('A drawer made by the Amiga', 'A copy of the text.txt') == files['A long file name from the PC side.txt'],
          'the text copied into a drawer made by the Amiga is not the same')
    check(got('Written by the Amiga.txt') == mark + b'\n', 'the file written by the Amiga does not have its line')
    return ('PC0: (FAT32, FAT95 loaded from the volume itself, nothing installed): long names listed, 5 MB '
            'to the Amiga and back byte for byte, a drawer and files with long names made by the Amiga and '
            'read by the PC side, on a volume of %d MiB; %s' % (size, 'the stick\'s second partition' if a.machine == 'hw'
                                                               else 'a disk given with amithlon.disk='))


def test_pcfiles(a):
    """Files in both directions with PCGet and PCPut, after the setup CD's
    install: through Linux's own FAT driver, on the stick's first
    partition."""
    installed = installed_disks(a)
    run = directory_for('pcfiles')
    disk, work = os.path.join(run, 'boot.hdf'), os.path.join(run, 'work.hdf')
    shutil.copyfile(installed[1], disk)
    shutil.copyfile(installed[3], work)
    shared = os.path.join(run, 'files')
    files = exchange_files(shared)
    script = ['FailAt 21', 'Echo >RAM:o "PCFILES-BEGIN"', 'PCDir >>RAM:o',
              'PCGet >>RAM:o "A long file name from the PC side.txt" RAM:text',
              'PCPut >>RAM:o RAM:text "The text, back from the Amiga.txt"',
              'PCGet >>RAM:o big.bin RAM:b', 'PCPut >>RAM:o RAM:b "Five megabytes, back from the Amiga.bin"',
              'PCGet >>RAM:o ../linuxrc RAM:n', 'PCGet >>RAM:o nothing.txt RAM:n', 'PCDir >>RAM:o',
              'Echo >>RAM:o "PCFILES-END"', 'Copy RAM:o SYS:pcfiles-out', '']
    cd, _ = make_disc(run, 'PcTest', {'go': '\n'.join(script).encode()})
    drive(a, os.path.join(run, 'use'), ['--disk', disk, '--image', work, '--iso', cd, '--shared', shared],
          ['wait:24', 'shell'] + typed('execute CD0:go', 30) + ['shot:copied', 'wait:3'])
    written = re.search(rb'PCFILES-BEGIN\n(.*?)PCFILES-END', read(disk), re.S)
    check(written, 'the Amiga script did not finish')
    text = written.group(1).decode('latin-1')
    for wanted in ('   5000000 big.bin', 'big.bin: 5000000 bytes copied from the PC side',
                   'Five megabytes, back from the Amiga.bin: 5000000 bytes copied to the PC side',
                   '../linuxrc: failed on the PC side (Linux error 36', 'nothing.txt: failed on the PC side (Linux error 2',
                   '   5000000 Five megabytes, back from the Amiga.bin'):
        check(wanted in text, 'the commands did not print "%s" but:\n%s' % (wanted, text))
    for name, original in (('The text, back from the Amiga.txt', 'A long file name from the PC side.txt'),
                           ('Five megabytes, back from the Amiga.bin', 'big.bin')):
        path = os.path.join(shared, name)
        check(os.path.exists(path), 'after the run the shared directory has no "%s"' % name)
        check(read(path) == files[original], '"%s" is not the bytes that were sent' % name)
        check(read(os.path.join(shared, original)) == files[original], '"%s" has changed' % original)
    return ('PCGet, PCPut and PCDir, installed by the setup CD: a text with a long name and 5 MB to the '
            'Amiga and back byte for byte through %s; a name that leads out of the directory is refused'
            % ('amithlon/shared on the stick' if a.machine == 'hw' else 'a FAT disk'))


SPEED_LINES = (('integer', 'integer', 'million loops/s'), ('fpu', 'floating point', 'million loops/s'),
               ('fast', 'fast memory', 'MB/s'), ('chip', 'chip memory', 'MB/s'),
               ('fill', 'screen fill', 'million pixels/s'), ('scroll', 'screen scroll', 'million pixels/s'),
               ('text', 'text', 'thousand characters/s'),
               ('write', 'disk write', 'MB/s'), ('read', 'disk read', 'MB/s'))


def test_speed(a):
    """C:Speed, installed by the setup CD, measures the Amiga; the numbers
    are kept in build/speed-history.txt, one line for each run. Speed
    saves what it printed on the PC side too, in a file named after the
    machine and the time, with the machine's and processor's names."""
    run = directory_for('speed')
    disks = installed_disks(a)
    shared = os.path.join(run, 'shared')
    os.makedirs(shared)
    drive(a, os.path.join(run, 'use'), disks + (['--keep-stick'] if a.machine == 'hw' else ['--shared', shared]),
          ['wait:22', 'shell'] + typed('Speed >Work:speed.txt Work:', 40) + typed('type Work:speed.txt', 3)
          + ['shot:speed', 'wait:3'])
    if a.machine == 'hw':
        stick = os.path.join(run, 'stick.img')
        boot.mkusb.extract_tree(stick, boot.mkusb.PARTITION_START, 'amithlon/shared', shared)
        os.unlink(stick)
    written = amiga_file(read(disks[3]), 'speed.txt')
    values = {}
    for key, label, unit in SPEED_LINES:
        found = re.findall(rb'\b' + label.encode() + rb' +(\d+\.\d) (?:MB|million|thousand)', written)
        check(found, 'Speed wrote no line "%s" to Work:speed.txt; see speed.png' % label)
        values[key] = float(found[-1])
        check(values[key] > 0, 'Speed measured %s as 0' % label)
    saved = [name for name in os.listdir(shared) if name.startswith('speed-')]
    check(len(saved) == 1 and re.fullmatch(r'speed-QEMU-[A-Za-z0-9._-]+-\d{4}-\d\d-\d\d-\d{4}\.txt', saved[0]),
          'Speed did not save one file speed-QEMU-...-date-time.txt on the PC side, the shared files are %s'
          % (sorted(os.listdir(shared)) or 'none'))
    record = read(os.path.join(shared, saved[0])).decode('latin-1')
    check(re.match(r'Speed of Amithlon, \d{4}-\d\d-\d\d \d\d:\d\d\nmachine +QEMU .+\nprocessor +\S.*\n', record),
          'the file %s does not begin with the time, the machine and the processor:\n%s' % (saved[0], record))
    for _, label, _ in SPEED_LINES:
        check(re.search(r'^' + label + r' +\d+\.\d ', record, re.M),
              'the file %s has no line "%s":\n%s' % (saved[0], label, record))
    check(re.search(rb'\bsaved +amithlon/shared/' + re.escape(saved[0].encode()), written),
          'Speed did not say where it saved the file')
    accel = 'kvm' if os.access('/dev/kvm', os.R_OK | os.W_OK) else 'tcg'
    cpu = re.search(r'^model name\s*: (.*)$', open('/proc/cpuinfo').read(), re.M)
    line = '%s machine=%s cpus=%d accel=%s host="%s" %s\n' % (
        datetime.datetime.now().strftime('%Y-%m-%d %H:%M'), a.machine, a.cpus, accel,
        cpu.group(1).strip() if cpu else '?', ' '.join('%s=%.1f' % (k, values[k]) for k, _, _ in SPEED_LINES))
    history = os.path.join(HERE, 'build', 'speed-history.txt')
    old = read(history) if os.path.exists(history) else b''
    with open(history + '.tmp', 'wb') as f:
        f.write(old + line.encode())
    os.replace(history + '.tmp', history)
    return (', '.join('%s %.1f %s' % (label, values[key], unit) for key, label, unit in SPEED_LINES)
            + '; saved as %s' % saved[0])


# The soak test's Amiga side, a script on its CD. One round: a mark, the
# date and the free memory, Speed with the disk, 4 MB from the CD through
# RAM: to Work:, two pings of the gateway. Until the power button.
SOAK_SCRIPT = '''Set n 0
Lab round
Set n `Eval $n + 1`
Echo >>Work:soak.txt "SOAK $n"
Date >>Work:soak.txt
Avail >>Work:soak.txt TOTAL
Speed >>Work:soak.txt Work: NOSAVE
Copy CD0:data.bin RAM:data.bin
Copy RAM:data.bin Work:data.bin
Delete >NIL: RAM:data.bin
AmiTCP:bin/ping >>Work:soak.txt -c 2 192.168.79.2
Skip round BACK
'''


def amiga_file(image, name):
    """The contents of a file in the root directory of the first partition
    of an Amiga disk image (RDB, FastFileSystem, 512-byte blocks), followed
    through its blocks: a file that grows bit by bit, as a log does, is
    not in one piece on the disk."""
    def longs(block):
        return struct.unpack('>128L', image[block * 512:block * 512 + 512])
    rdb = next(block for block in range(16) if image[block * 512:block * 512 + 4] == b'RDSK')
    environment = longs(longs(rdb)[7])[32:]         # the first partition's DosEnvec
    surfaces, sectors, reserved, low, high = (environment[i] for i in (3, 5, 6, 9, 10))
    start, total = low * surfaces * sectors, (high - low + 1) * surfaces * sectors
    code = len(name)
    for character in name.upper().encode('latin-1'):
        code = (code * 13 + character) & 0x7ff
    block = longs(start + (total - 1 + reserved) // 2)[6 + code % 72]    # the root's hash table
    while block:
        header = longs(start + block)
        stored = image[(start + block) * 512 + 432:]                       # the name, as BCPL string
        if stored[1:1 + stored[0]].decode('latin-1').upper() == name.upper():
            break
        block = header[124]                                                # the next of the same hash
    else:
        raise Failed('the disk has no file %s' % name)
    size, blocks = header[81], []
    while True:
        blocks += [data for data in reversed(header[6:78]) if data]
        if not header[126]:                                                # extension block
            break
        header = longs(start + header[126])
    return b''.join(image[(start + data) * 512:(start + data + 1) * 512] for data in blocks)[:size]


def median(values):
    values = sorted(values)
    return values[len(values) // 2]


def test_soak(a):
    """The Amiga busy for a long time (--soak-minutes, default 60); only
    run when named. What has to hold at the end is in the docstring of
    this file."""
    if 'soak' not in a.tests:
        raise Skipped('takes %d minutes: only run when named ("regress.py soak", --soak-minutes)'
                      % a.soak_minutes)
    disks = installed_disks(a)
    run = directory_for('soak')
    data = random.randbytes(4 << 20)
    cd, _ = make_disc(run, 'SoakTest', {'soak': SOAK_SCRIPT.encode(), 'data.bin': data})
    drive(a, os.path.join(run, 'use'),
          disks + ['--iso', cd, '--net', '--subnet', '192.168.79.0/24',
                   '--append', 'amithlon.power_report=60'],
          ['wait:22', 'shell'] + typed('execute CD0:soak', 5) + ['shot:start', 'wait:%d' % (a.soak_minutes * 60),
                                                                  'shot:end', 'powerbutton', 'off:60'])
    log = read(os.path.join(run, 'use', 'serial.log'))
    written = amiga_file(read(disks[3]), 'soak.txt')
    check(b'session: the power button was pressed' in log and b'session: switching off' in log,
          'after %d minutes the power button did not switch the machine off in good order' % a.soak_minutes)
    for bad in (b'Oops', b'BUG:', b'segfault', b'general protection', b'Out of memory', b'hung_task',
                b'session: the emulator has exited', b'session: the supervisor ended'):
        check(bad not in log, 'the log has "%s"' % bad.decode())

    # The rounds, each up to the next mark; the last may be cut short.
    rounds = {}
    marks = list(re.finditer(rb'SOAK (\d+)\n', written))
    for mark, following in zip(marks, marks[1:] + [None]):
        body = written[mark.end():following.start() if following else mark.end() + 2000]
        found = {key: re.search(rb'\b' + label.encode() + rb' +(\d+\.\d) ', body)
                 for key, label in (('integer', 'integer'), ('fill', 'screen fill'), ('write', 'disk write'))}
        avail = re.match(rb'[^\n]*\n *(\d+)\n', body)
        if all(found.values()) and avail:
            rounds[int(mark.group(1))] = dict({k: float(v.group(1)) for k, v in found.items()},
                                              avail=int(avail.group(1)), ping=b'2 packets received' in body)
    check(len(rounds) >= 10, 'only %d complete rounds were found in Work:soak.txt' % len(rounds))
    last = max(rounds)
    # A round takes about 10 s; one every 30 s at the least, to the end.
    check(last >= a.soak_minutes * 2, 'only %d rounds in %d minutes: the Amiga slowed down or stopped'
          % (last, a.soak_minutes))
    numbers = sorted(rounds)
    first, final = [rounds[n] for n in numbers[2:12]], [rounds[n] for n in numbers[-10:]]
    for key, label in (('integer', 'integer'), ('fill', 'screen fill'), ('write', 'disk write')):
        before, after = median([r[key] for r in first]), median([r[key] for r in final])
        check(after >= before * 0.6, '%s: %.1f in the first rounds, %.1f in the last' % (label, before, after))
    amiga_before, amiga_after = median([r['avail'] for r in first]), min(r['avail'] for r in final)
    check(amiga_before - amiga_after < 2 << 20, 'the Amiga\'s free memory fell from %d to %d bytes'
          % (amiga_before, amiga_after))
    failed = [n for n in numbers if not rounds[n]['ping']]
    check(len(failed) <= 1, 'pings of the gateway failed in rounds %s' % failed[:10])
    linux = [int(m) for m in re.findall(rb'session: after [^:]*: memory: (\d+) MB that Linux', log)]
    check(len(linux) >= a.soak_minutes // 2, 'only %d memory reports in the log' % len(linux))
    check(linux[1] - min(linux[-5:]) < 32, 'Linux\'s available memory fell from %d MB to %d MB'
          % (linux[1], min(linux[-5:])))
    return ('%d minutes, %d rounds: integer %.0f then %.0f, screen fill %.0f then %.0f, disk write %.0f then %.0f '
            '(medians of the first and last ten); the Amiga\'s free memory %d then %d kB, Linux\'s %d then %d MB; '
            '%d failed pings; off in good order'
            % (a.soak_minutes, last, median([r['integer'] for r in first]), median([r['integer'] for r in final]),
               median([r['fill'] for r in first]), median([r['fill'] for r in final]),
               median([r['write'] for r in first]), median([r['write'] for r in final]),
               amiga_before // 1024, amiga_after // 1024, linux[1], linux[-1], len(failed)))


def fat_offset(image, number):
    """The byte offset of partition NUMBER (from 1) of a GPT image."""
    with open(image, 'rb') as f:
        f.seek(512)
        header = f.read(92)
        entries, size = struct.unpack_from('<QIxxxxI', header, 72)[0], struct.unpack_from('<I', header, 84)[0]
        f.seek(entries * 512 + (number - 1) * size + 32)
        return struct.unpack('<Q', f.read(8))[0] * 512


def test_prebuilt(a, firmware='uefi'):
    """The stick that is given away (make prebuilt): nothing of Amithlon on
    it until the PC has made it from the CD image and the 1.31 update the
    user copies onto it. Starts it twice: the first start makes the
    emulator's files, the boot disk, the CD and PC0:AmithlonSetup; the second
    finds everything made and changes nothing."""
    check(a.machine == 'hw', 'prebuilt runs with --machine hw')
    run = directory_for('prebuilt' if firmware == 'uefi' else 'prebuilt-' + firmware)
    given = os.path.join(HERE, 'build', 'amithlon-prebuilt.img')
    check(os.path.exists(given), 'no %s: make prebuilt builds it' % given)
    stick = os.path.join(run, 'stick.img')
    subprocess.run(['cp', '--sparse=always', given, stick], check=True)
    medium = '%s@@%d' % (stick, fat_offset(stick, 1))
    subprocess.run(['mcopy', '-i', medium, a.iso, '::AmigaOS XL.iso'], check=True)
    subprocess.run(['mcopy', '-i', medium, a.update, '::AmithlonUpdate131.lha'], check=True)
    logs = []
    for start in ('first', 'second'):
        where = os.path.join(run, start)
        started = time.time()
        with hw_machine(where, ['--stick', stick, '--cd', 'none', '--memory', a.memory or '2048',
                                '--firmware', firmware]) as machine:
            log = wait_log(machine, where, 'supervisor: screen mode', 900)
            # The emulator resets the Amiga once early on; the Workbench
            # comes about three minutes later under TCG.
            time.sleep(150)
            machine.settle(6, 120)
            machine.screenshot('workbench')
        logs.append((log, time.time() - started))
    made = '\n'.join(line for line in logs[0][0].splitlines() if line.startswith('originals:'))
    again = '\n'.join(line for line in logs[1][0].splitlines() if line.startswith('originals:'))
    for wanted in ('the emulator\'s files are in place', 'is now amithlon/cd.iso', 'is now amithlon/update.lha',
                   'the Amiga\'s boot disk', 'PC0:AmithlonSetup is ready'):
        check(wanted in made, 'the first start did not say "%s":\n%s' % (wanted, made))
    check('problem' not in made and 'different' not in made, made)
    check('making' not in again and 'made' not in again and 'is now' not in again,
          'the second start made something again:\n' + again)
    listing = subprocess.run(['mdir', '-i', '%s@@%d' % (stick, fat_offset(stick, 2)), '-/', '-b', '::AmithlonSetup'],
                             capture_output=True, text=True).stdout
    recipe = [line.split('\t') for line in read(os.path.join(HERE, 'build', 'setup-recipe', 'setup.list')).decode().splitlines()]
    expected = sum(1 for field in recipe if field[0] == 'file')
    found = sum(1 for line in listing.splitlines() if line.strip() and not line.endswith('/'))
    check(found >= expected, 'PC0:AmithlonSetup has %d files, the recipe makes %d' % (found, expected))
    return firmware.upper() + ': first start %d s: payload, boot disk, CD, update and PC0:AmithlonSetup (%d files) made; second start %d s, ' \
           'nothing made again' % (logs[0][1], found, logs[1][1])


def test_prebuiltupdate(a):
    """Someone installed Amithlon on a disk from a prebuilt stick (of an older
    release: --old-stick) and updates it with the new prebuilt stick as it was
    downloaded, without the CD on it."""
    check(a.machine == 'hw', 'prebuiltupdate runs with --machine hw')
    run = directory_for('prebuiltupdate')
    given = os.path.join(HERE, 'build', 'amithlon-prebuilt.img')
    target = target_disk(run)
    environment = dict(os.environ, MTOOLS_SKIP_CHECK='1')
    lines = {}

    def stick(name, source, entry, extra=()):
        """A copy of a prebuilt stick whose menu starts this entry, with its
        dialogs on the serial line."""
        path = os.path.join(run, name + '.img')
        subprocess.run(['cp', '--sparse=always', source, path], check=True)
        medium = '%s@@%d' % (path, fat_offset(path, 1))
        subprocess.run(['mcopy', '-o', '-i', medium, '-', '::amithlon/boot.cfg'], check=True, env=environment, input=(
            'menu_entry=%s\nmenu_timeout=0\nkernel_options="amithlon.install_tty=ttyS0"\n' % entry).encode())
        for file, to in extra:
            subprocess.run(['mcopy', '-i', medium, file, '::' + to], check=True, env=environment)
        return ['--stick', path, '--cd', 'none', '--memory', a.memory or '2048', '--firmware', 'uefi', '--target-disk',
                'sata:' + target]

    def start(name):
        out = os.path.join(run, name)
        with hw_machine(out, ['--boot-from', 'disk', '--firmware', 'uefi', '--memory', a.memory or '2048', '--cd',
                              'image', '--target-disk', 'sata:' + target]) as machine:
            log = wait_log(machine, out, 'supervisor: screen mode', 600)
            time.sleep(150)
            machine.settle(6, 120)
            machine.screenshot('workbench')
        lines[name] = [line for line in log.splitlines() if line.startswith(('originals:', 'init: this system'))]
        return '\n'.join(lines[name])

    out = os.path.join(run, 'install')
    with hw_machine(out, stick('old', a.old_stick or given, 'install', (
            (a.iso, 'AmigaOS XL.iso'), (a.update, 'AmithlonUpdate131.lha'))), True) as machine:
        d = Dialogs(machine.line, os.path.join(out, 'serial.log'))
        d.choose('keyboard', 'American', 600)
        d.choose('disk', 'AMITARGET0')
        d.choose('amiga', 'FFS')
        d.choose('size', '2048 MiB')
        d.choose('settings', 'Continue')
        d.expect('confirm')
        d.press('DELETE', 'enter')
        d.expect('done', 400)
        d.press('enter')
        machine.proc.wait(30)
    check('AmithlonSetup is ready' in start('before'), 'the installed disk made no AmithlonSetup:\n%s' % lines)
    parts = partitions(target)
    marks = {name: region(target, *parts[name]) for name in ('AMIGAHD', 'AMIEXCHHD')}
    settings = SystemPartition(target).get('amithlon/boot.cfg')
    out = os.path.join(run, 'update')
    with hw_machine(out, stick('new', given, 'update'), True) as machine:
        d = Dialogs(machine.line, os.path.join(out, 'serial.log'))
        asked = run_updater(d)
        finished = '\n'.join(d.lines)
        d.press('enter')
        machine.proc.wait(30)
    check('built from commit' in asked, 'the updater does not name the versions:\n' + asked)
    check('execute PC0:AmithlonSetup/install' in finished, finished)
    check({name: region(target, *parts[name]) for name in marks} == marks,
          'the update wrote to the Amiga\'s partition or to PC0:')
    files, fresh = SystemPartition(target), SystemPartition(given)
    check(files.get('amithlon/boot.cfg') == settings, 'the update changed boot.cfg')
    for name in ('amithlon/vmlinuz', 'amithlon/initramfs.cpio.gz', 'amithlon/setup/setup.list'):
        check(files.get(name) == fresh.get(name), name + ' is not the new stick\'s')
    renew = files.get('amithlon/setup/renew') is not None
    said = start('after')
    check('problem' not in said, said)
    if a.old_stick:
        check(renew, 'the update did not ask for a new AmithlonSetup')
    if renew:
        check('AmithlonSetup is ready' in said, 'AmithlonSetup was not made again:\n' + said)
        check(files.get('amithlon/setup/renew') is None, 'the mark for a new AmithlonSetup is still there')
    drawer = '%s@@%d' % (target, parts['AMIEXCHHD'][0])
    for name in ('Libs/Warp3D.library', 'Libs/powerpc.library'):
        there = subprocess.run(['mcopy', '-i', drawer, '::AmithlonSetup/' + name, '-'], capture_output=True,
                               env=environment).stdout
        check(there and there == fresh.get('amithlon/setup/files/' + name), 'PC0:AmithlonSetup/%s is not the new one' % name)
    return 'from %s to %s, by a stick without the CD; the Amiga\'s partition and PC0: unchanged by it; %s' % (
        lines['before'][0].split('was ')[-1], lines['after'][0].split('was ')[-1],
        'AmithlonSetup made again at the next start' if renew else 'the same AmithlonSetup')


def test_prebuiltbios(a):
    """test_prebuilt on a PC with a BIOS: GRUB from the stick's block 0."""
    return test_prebuilt(a, 'bios')

TESTS = [('safety', test_safety), ('prebuilt', test_prebuilt), ('prebuiltbios', test_prebuiltbios), ('prebuiltupdate', test_prebuiltupdate), ('boot', test_boot), ('macsmc', test_macsmc), ('cd', test_cd), ('cdcmd', test_cdcmd), ('cdusb', test_cdusb),
         ('cdplug', test_cdplug), ('cdmulti', test_cdmulti), ('cdstrict', test_cdstrict), ('typing', test_typing), ('usb', test_usb), ('laptop', test_laptop),
         ('disks', test_disks), ('display', test_display), ('native', test_native), ('scale', test_scale),
         ('sound', test_sound), ('hda', test_hda), ('usbsound', test_usbsound),
         ('net', test_net), ('static', test_static), ('nodhcp', test_nodhcp), ('netcard', test_netcard), ('usbnet', test_usbnet),
         ('wifi', test_wifi), ('wifibad', test_wifibad), ('wificable', test_wificable),
         ('touchpad', test_touchpad), ('keys', test_keys), ('picture', test_picture), ('picturedeep', test_picturedeep), ('power', test_power), ('pci', test_pci), ('reset', test_reset), ('f12', test_f12), ('f12_held', test_f12_held),
         ('counter', test_counter), ('clock', test_clock), ('menu', test_menu), ('log', test_log),
         ('speed', test_speed), ('soak', test_soak), ('realdisk', test_realdisk), ('bigdisk', test_bigdisk), ('bigffs', test_bigffs), ('bigpfs', test_bigpfs),
         ('longline', test_longline), ('install1', test_install1), ('install2', test_install2),
         ('install3', test_install3), ('install4', test_install4), ('install5', test_install5),
         ('install6', test_install6), ('iso', test_iso), ('harddisk', test_harddisk), ('tui', test_tui),
         ('installabort', test_installabort), ('update1', test_update1), ('update2', test_update2),
         ('updatebyhand', test_updatebyhand), ('updateabort', test_updateabort), ('bootcfg', test_bootcfg),
         ('hdtoolbox', test_hdtoolbox), ('os39ffs', test_os39ffs), ('os39pfs', test_os39pfs),
         ('exchange', test_exchange),
         ('pcfiles', test_pcfiles),
         ('os39', test_os39)]


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    p.add_argument('tests', nargs='*', help='tests to run (default: all)')
    p.add_argument('--iso', default=os.path.join(ROOT, 'AmigaOS XL', 'AmigaOS XL.iso'),
                   help='the original AmigaOS XL CD')
    p.add_argument('--memory', metavar='MIB',
                   help='memory of each machine, where a test does not say (default: that of boot.py); with '
                        '1536 two runs of --machine hw fit beside each other in a host of 8 GB')
    p.add_argument('--cpus', type=int, default=boot.DEFAULT_CPUS, metavar='N',
                   help='number of virtual CPUs in every boot (default %(default)s)')
    p.add_argument('--machine', choices=['pc', 'hw'], default='pc',
                   help='the virtual machine of every boot, see boot.py: pc (default), or hw, '
                        'which stands in for a real PC. With hw the results are kept in '
                        'build/regress-hw/')
    p.add_argument('--cd', choices=['drive', 'usb', 'image'], default='drive',
                   help='the CD-ROM drive of every boot, see boot.py: the machine\'s own '
                        '(default: IDE for pc, AHCI for hw), a USB drive, or with --machine hw '
                        'an image file on the stick, which cdinit turns into a USB CD-ROM drive')
    p.add_argument('--append', action='append', default=[], metavar='OPTIONS',
                   help='extra kernel command line options for every boot; may be repeated')
    p.add_argument('--soak-minutes', type=int, default=60, metavar='N',
                   help='how long the "soak" test keeps the Amiga busy (default 60)')
    p.add_argument('--log-lines', type=int, default=1000,
                   help='the "log" test fails if a boot prints more lines than this')
    p.add_argument('--old-stick', metavar='IMAGE', help='prebuiltupdate: the prebuilt stick of an older release, to '
                   'install from before the update')
    p.add_argument('--update', help='the Amithlon update archive (default: Update/'
                   'AmithlonUpdate131.lha next to the CD image)')
    a = p.parse_args()
    if a.cd == 'image' and a.machine != 'hw':
        sys.exit('--cd image needs --machine hw: the image file is on the stick')
    if a.machine == 'hw':
        global OUT
        OUT = os.path.join(HERE, 'build', 'regress-hw')
    if not a.update:
        a.update = os.path.join(os.path.dirname(a.iso), 'Update', 'AmithlonUpdate131.lha')
    unknown = [t for t in a.tests if t not in dict(TESTS)]
    if unknown:
        sys.exit('unknown test: %s' % ', '.join(unknown))
    failures = 0
    for name, test in TESTS:
        if a.tests and name not in a.tests and name != 'safety':
            continue
        # These want the pc machine's screen in the Amiga's resolution, as the
        # supervisor's presenter sets it; the GPU's (in an image with GL=1)
        # keeps the screen's own, which the hw machine's tests know.
        a.shows_amiga_size = name in ('boot', 'picture', 'picturedeep', 'display')
        try:
            print('PASS %-9s %s' % (name, test(a)), flush=True)
        except Skipped as reason:
            print('SKIP %-9s %s' % (name, reason), flush=True)
        except (Failed, subprocess.CalledProcessError) as problem:
            failures += 1
            print('FAIL %-9s %s' % (name, problem), flush=True)
            if name == 'safety':
                print('nothing else is run', flush=True)
                break
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
