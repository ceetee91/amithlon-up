#!/usr/bin/env python3
"""Build the image of a USB stick that starts Amithlon on a real PC, or of
a hard disk that does.

    python3 mkusb.py                      # build/amithlon-usb.img
    python3 mkusb.py --harddisk 60000 --iso "AmigaOS XL.iso" -o build/disk.img
    python3 mkusb.py --work-size 2048 --iso "../AmigaOS XL/AmigaOS XL.iso"

The result is an image *file*. This script never writes to a device;
docs/REAL_HARDWARE.md says how to put the image on a stick and how not to
hit the wrong disk doing it.

The image has a GPT partition table. Its first partition is an EFI system
partition named AMITHLON with a FAT32 file system, which every operating
system can read and write. On it:

    EFI/BOOT/BOOTX64.EFI          GRUB, which UEFI firmware starts from a
                                  removable medium. For a BIOS it is in the
                                  first block and a small partition of its
                                  own behind the partition table (mkgrub.py)
    amithlon/grub/grub.cfg        its menu (grub_entries())
    amithlon/boot.cfg             the user's settings for it, plain text
    amithlon/vmlinuz              the kernel (kernel-build/)
    amithlon/initramfs.cpio.gz    the initramfs (make initramfs)
    amithlon/install/             what the installer puts on a hard disk
                                  beside copies of these files
    EFI/Linux/AMITHLON.EFI        kernel, initramfs and the command line of
                                  every menu entry in one EFI program
                                  (one_file(), profiles()), the other way
                                  for UEFI; with --boot-loader systemd the
                                  only one
    amithlon/options.txt          more options for every start, plain text,
                                  which /init adds to the kernel command
                                  line (userspace/diskinit.c, options_file)
    amithlon/boot.hdf             the Amiga boot disk
    amithlon/work.hdf             the second Amiga disk, DH1:
    amithlon/cd.iso               optional: a CD image, presented to AmigaOS
                                  as the CD-ROM drive
    amithlon/wifi.txt             the name and passphrase of the wireless
                                  network to join; plain text, empty until
                                  the owner fills it in (or --wifi-ssid does)
    amithlon/firmware/            the firmware files of wireless cards, of
                                  wired ones (Realtek, Broadcom: 70 KB), of
                                  NVIDIA graphics chips (what nouveau names,
                                  about 70 MB), and of
                                  AMD graphics chips (all of amdgpu/, about
                                  38 MB: firmware()) and the display
                                  firmware of Intel's (i915/*_dmc*, 0.3 MB),
                                  which are the makers'
                                  and are copied from the build host
                                  (--firmware-dir), with a list of what was
                                  taken
    amithlon/log.txt              written at every start: the boot log
    amithlon/shared/              files for the Amiga's PCGet and PCPut
    amithlon/pictures/            pictures of the screen, made with Print
                                  Screen (appears at the first press)
    amithlon/README.txt

The second partition, AMIGAXCHG, is for exchanging files (--exchange-size):
a FAT32 volume that other computers show as a second drive of the stick and
that AmigaOS has as PC0:. The Amiga has it as a disk of its own, because
Linux, which has the first partition mounted, must not share a file system
with a second writer; mkdisk.py (fat_bridge) says how the emulator comes to
mount it without anything installed.

Needs sfdisk (util-linux), mkfs.vfat (dosfstools), mcopy and mmd (mtools),
objcopy and objdump (binutils), and the EFI programs of systemd-boot and
systemd-stub of systemd 257 or later, which a host with systemd has in
/usr/lib/systemd/boot/efi/.
"""
import argparse
import glob
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys

import mkdisk
import mkgrub
import safety

HERE = os.path.dirname(os.path.abspath(__file__))
MIB = 1024 * 1024
PARTITION_START = MIB           # where the partition begins in the image
PARTITION_NAME = 'AMITHLON'     # /init looks for this name (amithlon.medium=)
EXCHANGE_NAME = 'AMIGAXCHG'     # the partition for exchanging files, and its FAT label
BASIC_DATA = 'EBD0A0A2-B9E5-4433-87C0-68B6B72699C7'     # what Windows gives a drive letter
LOADERS = ['/usr/lib/systemd/boot/efi/systemd-bootx64.efi',
           '/usr/lib64/systemd/boot/efi/systemd-bootx64.efi',
           '/usr/share/systemd/bootx64.efi']
STUBS = ['/usr/lib/systemd/boot/efi/linuxx64.efi.stub',
         '/usr/lib64/systemd/boot/efi/linuxx64.efi.stub']
ONE_FILE = 'EFI/Linux/AMITHLON.EFI'     # a name of 8.3 letters on purpose (one_file())
MENU_ID = 'amithlon.efi'                # what systemd-boot calls its first entry
OPTIONS_FILE = 'amithlon/options.txt'   # userspace/diskinit.c reads it (options_file)
BOOT_FILE = 'amithlon/boot.cfg'         # GRUB reads it (mkgrub.py)
# A disk made by the installer or --harddisk.
SYSTEM_MIB = 2048               # its first partition
EXCHANGE_MIB = 1024
INSTALLED_LABEL = 'AMITHLONHD'  # not the stick's: both may be in one machine
INSTALLED_FIRST = 2048         # MiB of its DH0:
AMIGA_DISK = '414D4947-4100-4F53-8D69-74686C6F6E00'     # the type of the Amiga's partition: our own (installer.c)
INSTALLED_PRIORITY = -5         # of its first Amiga partition: below the CD's Workbench (-2), so
                                # that a disk not formatted yet does not stop the start
BIOS_BOOT = '21686148-6449-6E6F-744E-656564454649'      # the partition type for GRUB's core.img

# The kernel command line of a real machine. What is not here on purpose:
# memmap= (the Amiga's memory is allocated when amithlon_compat loads, see
# include/memory_map.h) and anything that names a disk of the machine:
# amithlon.disk= is only there for the stick's own exchange partition and
# for what --amiga-disk names (entries()).
#   console=         messages on the screen, and on the first serial port for
#                    the rare machine that has one. /init's log writer copies
#                    everything to amithlon/log.txt as well.
#   amithlon.medium  the GPT name of the partition with the Amiga's disks
#   amithlon.input   keyboards and mice through Linux's drivers (USB, and
#                    a laptop's own)
#   psmouse.proto=imps  a PS/2 touchpad stays the wheel mouse it also is.
#                    Linux's driver would otherwise switch a Synaptics, ALPS
#                    or other touchpad it recognises to its own way of
#                    reporting; the maker's way of being a mouse, with taps
#                    as clicks, has worked on every PC for thirty years
#   amithlon.pool    MiB of Amiga fast memory
#   amithlon.hold    seconds the machine stays on, with the log on the
#                    screen, after the emulator has ended
#   amithlon.volume  the sound card's main volume: 100 is 0 dB, as loud as
#                    the card plays without amplifying, and each percent
#                    less is half a decibel (userspace/sound_init.c). Not
#                    100, because nobody knows what is connected: a
#                    laptop's speakers, an amplifier, headphones
#   processor.max_cstate=1  idle processors only halt; no deeper sleep state
#                    whose wake-up time would delay the emulator's timer.
#                    --deep-idle leaves it out: /session then keeps only the
#                    emulator's processor from sleeping deeply
#                    (userspace/session.c, idle_protect), and the others
#                    save what power they can. An experiment for a laptop,
#                    to be judged by the power figures in its log
#   split_lock_detect=off  current processors report a locked instruction
#                    whose operand crosses a cache line, and the kernel then
#                    slows the program down on purpose. Whether the emulator
#                    or the code it generates does that is not known; a
#                    program of 2001 was never checked for it
#   firmware_class.path  where the kernel looks first for a firmware file
#                    that a driver asks for: the directory on this stick.
#                    /init mounts the stick on /medium before any driver
#                    that needs a file is loaded (userspace/netinit_wifi.h)
#   (no acpi_backlight=)  which device sets the screen's brightness is left
#                    to the kernel. Until 2026-10-14 the line had
#                    acpi_backlight=video: ACPI's video driver, the
#                    firmware's way, which works without a driver for the
#                    graphics card; on the owner's Lenovo it took the values
#                    and the panel did not change, and on the Macs there was
#                    no such device at all. That option also keeps amdgpu
#                    from registering its own backlight device, which is
#                    what drives that Lenovo's panel. Read in
#                    drivers/acpi/video_detect.c and acpi_video.c (Linux
#                    7.2.7), without the option: when amdgpu starts it says
#                    it has a backlight of its own, and the kernel gives it
#                    that (type "native") on any machine whose firmware is
#                    written for Windows 8 or later, which is every laptop
#                    since about 2012; on an older one with ACPI's way, ACPI's
#                    device is registered in its place, as amdgpu asks for.
#                    A Mac with gmux, and a few machines that the kernel
#                    knows by name, get what the kernel has for them. i915
#                    (Intel) is the same. On a machine with Intel graphics
#                    ACPI's video driver does not start at all until i915
#                    starts it (intel_opregion_present() in acpi_video.c),
#                    which is why the Macs had no device even with
#                    acpi_backlight=video. The price is on machines without
#                    a graphics driver here (older AMD, or i915 not loaded):
#                    ACPI's video driver then registers no device by itself,
#                    because it waits for a graphics driver that never
#                    comes, so the brightness keys do nothing where
#                    acpi_backlight=video might have worked.
#                    The menu entry without the graphics driver (entries())
#                    has acpi_backlight=video as before; adding it at the
#                    end of the options line does the same for any entry.
#                    On a Mac without gmux acpi_backlight=vendor gives
#                    apple_bl, if the Mac has that
#   hid_apple.fnmode=2  on a Mac's keyboard F1 to F12 stay function keys for
#                    the Amiga, and Fn with them gives what is printed on
#                    them: brightness, keyboard light, volume (the kernel's
#                    default is the other way round)
#   console_level    an option of the emulator itself, and so is EMULATOR_IDLE
#
# EMULATOR_IDLE. The emulator reads the kernel command line too, and looks
# for two words in it that decide how it waits (read in its disassembly;
# docs/ARCHITECTURE.md, 3.9):
#   - When AmigaOS has nothing to run it stops its processor until the next
#     interrupt (the 68k STOP instruction), and the emulator then sleeps
#     until the next signal comes: the timer, a key, a disk. That is what
#     the original did on every PC; an idle Workbench takes a few percent
#     of one processor. With "nosleep" it goes round a loop instead and
#     takes a whole processor all the time.
#   - At its start it measures how late a timer signal comes, ten times.
#     It asks for a signal a few microseconds ahead and then waits for it
#     with sigpause(), without looking whether it has come already. On the
#     kernel of 2001 the signal came from the next timer interrupt, later;
#     here it can be there before the wait begins, and the emulator would
#     wait for ever. "nosleep" makes it wait in a loop there, and so does
#     "crusoe", which changes nothing else.
# So "crusoe" it is. This port ran with "nosleep" until 2026-10-13, taken
# over from the experiments it grew out of; to have that back, add the word
# nosleep to the options (anywhere: the emulator looks for the letters).
EMULATOR_IDLE = 'crusoe'
APPEND = ('rdinit=/init console=ttyS0,115200 console=tty0 loglevel=4 '
          'amithlon.medium=%s amithlon.input=bridge psmouse.proto=imps amithlon.pool=%%d amithlon.hold=%%d '
          'amithlon.volume=%%d processor.max_cstate=1 split_lock_detect=off '
          'firmware_class.path=/medium/amithlon/firmware hid_apple.fnmode=2 '
          'console_level=4 %s'
          % (PARTITION_NAME, EMULATOR_IDLE))

# The time zone. AmigaOS shows local time, the PC's clock and Linux keep
# UTC, and the system on the stick has no zone database: it is given the
# zone's rule in one line, the "POSIX TZ string" (userspace/timezone.h),
# as amithlon.timezone=. That line is the last one of every file of the
# zone database, so it is taken from the database of the machine that
# builds the stick: of its own zone, or of the zone named with --timezone.
ZONE_FILES = ['/usr/share/zoneinfo', '/usr/lib/zoneinfo', '/usr/share/lib/zoneinfo']
# std offset [dst [offset] [,date[/time],date[/time]]]
ZONE_RULE = re.compile(r'''(<[^<>\s]{3,}>|[A-Za-z]{3,}) [+-]?\d{1,2}(:\d\d){0,2}
                           ((<[^<>\s]{3,}>|[A-Za-z]{3,}) ([+-]?\d{1,2}(:\d\d){0,2})?
                            (,(M\d{1,2}\.\d\.\d|J?\d{1,3})(/[+-]?\d{1,3}(:\d\d){0,2})?){2})?$''', re.X)


def zone_rule_of_file(path):
    """The rule in a file of the zone database (TZif version 2 or later):
    its last line. None if the file is not one or has none."""
    try:
        with open(path, 'rb') as f:
            data = f.read()
    except OSError:
        return None
    if data[:4] != b'TZif' or data[4:5] < b'2' or not data.endswith(b'\n'):
        return None
    rule = data[:-1].rsplit(b'\n', 1)[-1].decode('ascii', 'replace')
    return rule if ZONE_RULE.match(rule) else None


def zone_rule(zone):
    """The value of amithlon.timezone= for --timezone ZONE: a zone's name
    (Europe/Madrid), a rule as it stands, "utc", or None for this machine's
    own zone."""
    if zone is None:
        rule = zone_rule_of_file('/etc/localtime')
        if not rule:
            print('The time zone of this machine could not be read from /etc/localtime: the Amiga '
                  'will show UTC. Name one with --timezone.', file=sys.stderr)
        return rule or 'UTC0'
    if zone.lower() == 'utc':
        return 'UTC0'
    if '..' not in zone and not zone.startswith('/'):
        for directory in ZONE_FILES:
            rule = zone_rule_of_file(os.path.join(directory, zone))
            if rule:
                return rule
    if ZONE_RULE.match(zone):
        return zone
    sys.exit('--timezone %s: neither a zone of this machine\'s zone database (like Europe/Madrid), nor a '
             'rule (like CET-1CEST,M3.5.0,M10.5.0/3), nor "utc"' % zone)


# For a laptop whose own keyboard gives the Amiga no keys (docs/
# REAL_HARDWARE.md, section 10). Two entries, each a different way.
#   KEYBOARD_GENTLE  Linux's drivers, told to treat the controller the
#                    careful way: reset and test it at the start (the
#                    firmware may have left it in a state of its own), do
#                    not look for a multiplexer behind it, and never send
#                    the keyboard a command (which also means no lights)
#   KEYBOARD_DIRECT  as in 2001: none of Linux's drivers, the emulator
#                    programs the controller itself. Nothing on USB is a
#                    keyboard or a mouse to the Amiga then, and a touchpad
#                    only if it is a PS/2 device
KEYBOARD_GENTLE = 'i8042.reset=1 i8042.nomux=1 i8042.dumbkbd=1'
KEYBOARD_DIRECT = 'amithlon.input=ps2 i8042.nokbd=1 i8042.noaux=1'

# For a machine on which the graphics chip's own driver (amdgpu, i915 or
# nouveau, loaded by userspace/core_init.c for an AMD, Intel or NVIDIA
# chip) leaves the
# screen black or wrong:
# the firmware's picture through simpledrm, as before that driver was
# added, with the brightness keys on ACPI's video driver as they were then
# (APPEND says why the normal line has no acpi_backlight=). The "careful"
# entry has the same.
NO_GPU_DRIVER = 'amithlon.display=firmware acpi_backlight=video'

# A menu entry in the form of systemd-boot's text files, as the stick had
# them until 2026-10-15. The stick no longer has the files: profiles()
# takes the title and the options out of them for one_file().
ENTRY = '''title   %(title)s
linux   /amithlon/vmlinuz
initrd  /amithlon/initramfs.cpio.gz
options %(options)s
'''

# amithlon/wifi.txt, which userspace/netinit_wifi.h reads.
WIFI = '''# The wireless network that Amithlon joins when the machine has a wireless
# card and no network cable with a link. Write the network's name and its
# passphrase behind the = signs, exactly as the access point has them
# (capital and small letters are different letters), and start again.
#
# Lines that begin with # are comments. A name or passphrase that begins or
# ends with a space goes in double quotes: ssid=" my network ". Leave
# password= empty for a network without one. country= is optional: the two
# letters of the country the machine is in (DE, ES, US, ...), for the
# channels its law allows before the access point has said so.
#
# Anyone who can read this stick can read this file. The passphrase is not
# written anywhere else: it is not in log.txt.
ssid=%s
password=%s
country=%s
'''

# amithlon/options.txt, which userspace/diskinit.c reads (options_file).
OPTIONS = '''# More options for every start from this stick. Write them below, without
# a # in front: one on a line, or several on a line with spaces between
# them. For example (README.txt lists them all):
#
#   amithlon.rtc=local
#   amithlon.disk=partlabel=AMIGA
#   amithlon.input=ps2 amithlon.display=firmware
#
# Lines that begin with # are comments. The options here come after those
# of the menu entry, and where one is given twice, the one here counts.
# The menu entry "careful" leaves this file alone (amithlon.options=off).
# log.txt shows what was read, in the line "init: options from
# amithlon/options.txt".
#
# Options of Linux itself cannot be given here, because the kernel has
# read its command line before this file can be read: acpi_backlight=,
# processor.max_cstate=, video=, nosmp, loglevel=, i8042.*, psmouse.*,
# hid_apple.*, intel_pstate=, amd_pstate=, cpufreq.*. Nor can
# amithlon.medium=, which says where this file is. For those press "e" on
# the entry in the boot menu: that changes the options of one start.
# amdgpu.* options do work here.
'''

# amithlon/firmware/README.txt, before the list of files.
FIRMWARE = '''Firmware of network cards and graphics chips
===========================================

A wireless card, some wired ones (Realtek, Broadcom), an AMD graphics
chip and the display part of an Intel one, is handed its own programs by its Linux driver when it is switched
on, from files that the maker
publishes. The files here are those files, unchanged, as the Linux
distribution of the computer
that built this stick packages them (the "linux-firmware" collection,
https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git).
They are not part of the Amithlon project and not free software: each
maker allows passing its files on unchanged, on the terms in the LICENCE
and LICENSE files of that collection. On a stick made to be given away they
are in LICENSES.txt beside this file.

The kernel looks here first for any firmware file a driver asks for
(firmware_class.path= on the kernel command line), under the name the
driver uses, as it is or compressed (.zst, .xz). A file that is missing
for a card is named in log.txt, in a line with "Direct firmware load for";
copying it here from /lib/firmware of any Linux, under the same name and
in the same directory, is all it takes.

Taken from %s
for the drivers %s:

'''

README = '''Amithlon on a modern Linux kernel: boot medium
==============================================

This stick starts the original Amithlon emulator (AmigaOS on a PC) on a
current PC with UEFI firmware. Switch Secure Boot off in the firmware
setup, then choose the stick in the firmware's boot menu.

The stick's menu waits a few seconds. If it does not appear and the
normal start begins at once, press the space bar a few times while the
machine starts from the stick: then it does. The whole system, with the
options of every menu entry, is one file, \\EFI\\Linux\\AMITHLON.EFI; a
firmware's own "boot from file" can also start it, and then gives the
normal start.

Nothing on this stick writes to any disk of the machine, unless you name a
disk for the Amiga yourself (amithlon.disk=, below). The Amiga's hard disks
are the two files boot.hdf and work.hdf in this directory, and they are the
only things that are written, with log.txt, the pictures of the screen and
what you exchange.

Exchanging files with the Amiga, two ways:
  - The stick's second partition, AMIGAXCHG, if it was made with one: a
    drive of its own on other computers, and on Windows the only one:
    Windows gives this partition, the EFI system partition, no drive
    letter. To get at it there (for log.txt, say): in a command prompt
    run as administrator, "diskpart", "list disk", "select disk N" (the
    stick, by its size), "select partition 1", "assign letter=Z", "exit",
    then copy from Z:\amithlon in that prompt; afterwards the same with
    "remove letter=Z". AmigaOS has AMIGAXCHG as PC0:,
    with the volume name AMIGAXCHG, with long file names. Use it when the
    Amiga is off: put files on it at another computer, start the Amiga.
    Do not let Windows format it: the Amiga would no longer find it.
  - The directory "shared" here: in an Amiga Shell, "PCDir" lists it,
    "PCGet NAME" fetches a file from it and "PCPut FILE" puts one there
    (after the setup CD has been installed on the Amiga's disk).

  boot.hdf            the Amiga boot disk (DH0:)
  work.hdf            the second Amiga disk (DH1:)
  shared              the directory of PCGet and PCPut
  cd.iso              if present, AmigaOS has it as its CD-ROM drive (CD0:)
  log.txt             the log of the last start. If something does not
                      work, this is the file to look at and to send.
  logs                the logs of the 20 starts before, numbered, each
                      named after the computer it ran on, e.g.
                      007-Apple-Inc.-MacBookAir7.txt
  pictures            pictures of the screen, two for each press of Print
                      Screen (below), numbered: 001-amiga.png, what the
                      Amiga drew, at the Amiga's resolution, and
                      001-screen.png, what was put on the screen, at the
                      screen's
  options.txt         more options for every start (below)

To switch the machine off, press the power button briefly. Three seconds
later it is off, with the Amiga's disks and log.txt written and the stick
closed properly. In an Amiga Shell "PowerOff" does the
same (and "RestartPC" restarts the PC), once the setup CD has
been installed on the Amiga's disk. If the button does nothing, hold it
until the power is cut: the Amiga's disks are written to the stick within
a second of every change, so give it two seconds after the last disk
activity. log.txt says near "session:" whether a power button was found.
On many Intel laptops the button comes as a key, through Intel's own
device; that works too, since 2026-10-19.

Keyboard, mouse, network:
  - USB keyboards and mice work, also plugged in later.
  - A laptop's own keyboard and its touchpad are meant to work and have
    not been seen to. If the keyboard gives no keys, press a few of its
    keys, switch off with the power button and look at log.txt for the
    lines that begin "session: at the end:": they count what the keyboard
    sent. Then try the two menu entries made for this, one after the
    other. docs/REAL_HARDWARE.md, section 10, says how to read the counts.
  - If the screen goes black a few seconds into the start, or the picture
    is wrong, on a machine with an AMD or Intel graphics chip: take the
    menu entry
    "without the graphics card's own driver".
  - If the touchpad is there but behaves badly, amithlon.touchpad=mouse
    (below) makes it a plain mouse.
  - The keys for volume, screen brightness and keyboard light work on the
    PC, not on the Amiga: volume 3 dB a press, mute, brightness a
    twentieth a press, keyboard light on/off and up/down. On a Mac's
    keyboard they are Fn+F1, F2, F5, F6, F10, F11, F12 (F1 to F12 alone
    stay function keys). The volume keys have been seen to work; the
    brightness keys on an AMD laptop work with the AMD graphics driver,
    and on an Intel laptop they need the Intel graphics driver, which had
    not run on a real machine when this stick was made. Whether this
    machine has a backlight and a keyboard
    light that Linux can set, and what each key did, log.txt says in the
    lines that begin "hotkeys:".
  - Print Screen (F13 on an Apple keyboard with one) saves a picture of
    the screen in the directory pictures, as two PNG files; the Amiga
    does not get the key. log.txt has a line "display: picture ..." for
    each press, with the names of the two files. A Mac's own keyboard has
    neither key, and there is no other way yet.
  - Network: a cable in the machine's Ethernet socket, or in a USB network
    adapter, which may be plugged in at any time; or a wireless network.

Wireless network: write the network's name and passphrase into wifi.txt in
this directory, with any editor on any computer, and start again. A cable
with a link is used first; without one the wireless card joins that
network (WPA2 or WPA3 with a passphrase, or an open network) and the Amiga
gets its address as on a cable. log.txt says what happened in the lines
that begin "netinit: Wi-Fi:": which card and driver, the network joined
with access point, frequency and signal, or why not (a passphrase that is
not accepted, no network of that name and which ones are in reach, the
radio switched off, a firmware file that is missing). The card's firmware
is in the directory firmware. The passphrase stands in wifi.txt as you
wrote it, for anyone who has the stick; it is never written to log.txt.
The wireless cards of MediaTek, Intel, Realtek and Qualcomm Atheros that
laptops have had since about 2013 have drivers here. Two have joined a
WPA2 network at 5 GHz on real laptops: a MediaTek MT7921 (driver mt7921e)
and an Intel Wireless 7260 (iwlwifi); the others have not met their cards
yet.

Options, two ways:
  - options.txt in this directory, plain text: what you write there is
    added to every start (but the "careful" one), with any editor on any
    computer. The file says how.
  - In the boot menu, press "e" on an entry: its options can be changed
    for this one start. Options of Linux itself (acpi_backlight=,
    processor.max_cstate=, video=, nosmp, i8042.*, ...) only work this
    way: the kernel reads them before options.txt can be read.

  video=efifb:auto      the screen mode Linux starts in, and so the largest
                        screen the Amiga is offered: auto, the largest the
                        machine's firmware has, normally the monitor's own;
                        or a size, e.g. video=efifb:1920x1080. Without it,
                        whatever the firmware left, which can be 1024x768.
                        If the picture is wrong with it, the menu entry
                        "the screen as the firmware left it" is without.
                        Where the AMD or Intel graphics driver takes over, the
                        screen is the monitor's own resolution as that
                        driver reads it from the monitor, whatever this says.

  amithlon.scale=fit    how an Amiga screen that is smaller than the monitor
                        is shown. fit, which is what happens without this
                        option: enlarged until it reaches the monitor's top
                        and bottom or its sides, shapes kept; where that is
                        not a whole factor, the edges of the Amiga's pixels
                        are a little soft. =integer: enlarged by a whole
                        factor only, every pixel sharp, with black around
                        it. =stretch: over the whole monitor, wider or
                        taller than it should be
  amithlon.mode=WxH     Prefs/ScreenMode offers the monitor's own resolution
                        ("builtin: 1920x1200" on such a monitor) and, where
                        they come out whole, a half, a third and a quarter
                        of it, which fill the monitor with sharp pixels.
                        With this option it is this resolution and its
                        fractions instead; it cannot be larger than the
                        monitor. =none: only the resolutions the emulator
                        has always had, up to 1280x1024
  amithlon.display_cost   every ten seconds, a line in log.txt on how long
                        drawing the Amiga's screen took
  amithlon.pool=N       MiB of Amiga fast memory (32 to 1024)
  amithlon.hold=N       seconds before the machine switches itself off after
                        the emulator has ended, so that the log can be read
  amithlon.cd=none      no CD-ROM drive; =drive only a real one; =image only
                        cd.iso
  amithlon.disk=ITEM[,ITEM...]   give the Amiga a disk or a partition of
                        this PC. Nothing else of the PC's disks can be
                        reached. ITEM is serial=NUMBER or wwid=ID for a
                        whole disk, partuuid=ID or partlabel=NAME for one
                        partition, each as log.txt lists them at every
                        start under "the disks of this machine"; with :ro
                        behind it the Amiga can only read. A whole disk is
                        given if it is an Amiga disk (RDB) or empty; a
                        partition also if it is FAT. Anything else is
                        refused, and log.txt says why, unless
  amithlon.disk_overwrite=VALUE[,VALUE...]   repeats the NUMBER, ID or NAME:
                        "I mean it, and what is on it may be overwritten".
                        docs/REAL_HARDWARE.md, section 5, before you do
  amithlon.cd_commands=strict   let only the few commands through to the
                        CD-ROM drive that reading a data CD takes. Without
                        this option the Amiga's programs can send the drive
                        nearly any command (audio, writing, ejecting), all
                        but a short list that could harm a drive. Whatever
                        is not let through is in log.txt with the reason,
                        in the lines with "not passed to the drive"; lines
                        that begin "cdbridge:" tell of commands the drive
                        or the kernel did not take
  amithlon.volume=N     sound volume: 100 is full, each percent less is half
                        a decibel quieter (80 is -10 dB)
  amithlon.sound=C      use sound card number C, or C,D for its output
                        number D. log.txt lists the cards and outputs that
                        were found, in the lines that begin "soundinit:".
                        Also =analog, =usb, =hdmi, =digital to prefer a kind
                        of output, and =off for no sound
  amithlon.ip=A.B.C.D/N   the Amiga's network address and the length of the
                        network part (192.168.1.50/24), for a network
                        without a DHCP server. Without this option the
                        address, the router and the name servers are asked
                        of the network's DHCP server at every start, and
                        log.txt says what came back in the lines that begin
                        "netinit:". =off gives the Amiga no address
  amithlon.gateway=A.B.C.D   the router; with DHCP, in place of the server's
  amithlon.dns=A.B.C.D[,A.B.C.D]   name servers; with DHCP, in place of the
                        server's
  amithlon.net_card=eth1   on a machine with two network sockets, the
                        Amiga uses the first card, eth0. When the cable is
                        in the other one (log.txt says "there is a second
                        network card, eth1"), this makes eth1 the Amiga's
  amithlon.wifi=off     leave the wireless card alone, whatever wifi.txt says
  amithlon.timezone=RULE   the time zone of the Amiga's clock, as the rule
                        that says how far local time is from UTC and when
                        summer time begins and ends. It was taken from the
                        computer that made this stick. Some rules:
                          CET-1CEST,M3.5.0,M10.5.0/3    Madrid, Paris, Berlin
                          WET0WEST,M3.5.0/1,M10.5.0     Lisbon, Canary Islands
                          GMT0BST,M3.5.0/1,M10.5.0      London
                          EET-2EEST,M3.5.0/3,M10.5.0/4  Helsinki, Athens
                          EST5EDT,M3.2.0,M11.1.0        New York
                          PST8PDT,M3.2.0,M11.1.0        Los Angeles
                          <-03>3                        Buenos Aires
                          UTC0                          no zone: UTC
                        The number is how far standard time is BEHIND UTC, so
                        east of Greenwich it has a minus sign; M3.5.0 is the
                        last Sunday of March, M3.2.0 the second, and /3 the
                        hour of the change (2 if not given). The rule of any
                        zone is the last line of its file in
                        /usr/share/zoneinfo on a Linux or macOS computer
                        (tail -1 /usr/share/zoneinfo/Europe/Madrid).
  amithlon.rtc=local    the PC's clock chip keeps local time, not UTC: add
                        this if the Amiga's clock is wrong by exactly the
                        zone's distance from UTC (one or two hours in most
                        of Europe). That is so on a PC that also runs
                        Windows. log.txt has the lines "init: the clock:"
                        with the time as this system understood it.
                        If the Amiga's clock is wrong by some other amount,
                        the PC's clock is wrong: set it in the firmware
                        setup. The Amiga's own Time preferences and
                        "SetClock SAVE" set the Amiga's clock until the PC
                        is switched off, never the PC's
  processor.max_cstate=1   on the options line as the stick is made: idle
                        processors only halt. Taken off, the processors
                        the emulator does not use may sleep more deeply,
                        which saves power on a laptop and has not been
                        tried on one. cpufreq.default_governor=powersave
                        is the other thing to try there: the processor
                        then weighs speed against power itself. The lines
                        "session: ... battery" and "... processor package"
                        in log.txt say what either does
  nosleep               the emulator never lets its processor rest: an idle
                        Amiga then takes a whole processor, where it takes
                        a few percent without this word. How this system
                        ran until October 2026; to try if sound, the clock
                        or the keyboard misbehave since
  amithlon.power_report=N   every N seconds, lines in log.txt on how busy
                        each processor is and, on a machine that can tell,
                        how much power it draws (the same lines are written
                        at the start, after 30 seconds, after 5 minutes and
                        at the end without this option)
  amithlon.pm=off       no device is put to sleep while it is idle (the
                        USB controllers, the touchpad's I2C controller,
                        the graphics chip...): to compare with and without,
                        by the same lines and by C:Speed
  amithlon.touchpad=mouse   leave a touchpad the plain mouse it starts as
  amithlon.touchpad_speed=N   pointer speed of a touchpad in percent
                        (default 100)
  amithlon.touchpad_taps=off   a tap on a touchpad is no click
  amithlon.display=firmware   the picture the machine's firmware left on
                        the screen, as it is, without the graphics chip's
                        own driver. Without this option an AMD, Intel or
                        NVIDIA graphics chip that the firmware's picture is
                        on gets its own driver (amdgpu, i915, nouveau),
                        which takes the
                        screen over a few seconds into the start, knows the
                        panel's resolution and is what sets the brightness
                        of most laptops' screens. The menu entry
                        "without the graphics card's own driver" has this
                        option: the one to take if the screen goes black
                        or wrong with the normal one. log.txt says what
                        happened in the lines that begin "coreinit:"
  acpi_backlight=video  the brightness keys set the firmware's backlight
                        (ACPI's). The normal entries leave the choice to
                        Linux, which gives the AMD driver's backlight where
                        there is one; with no graphics driver it may find
                        none ("no screen backlight" in log.txt), and this
                        option may help then. If log.txt shows one that
                        does not change the screen, try
                        acpi_backlight=vendor, or on a Mac with two graphics
                        chips acpi_backlight=apple_gmux, at the end of the
                        line
  hid_apple.fnmode=2    on the options line as the stick is made: on a Mac's
                        keyboard F1 to F12 are function keys and Fn gives
                        brightness, volume and so on. =1 the other way round
  amithlon.power_button=off   ignore the power button (if the machine
                        switches itself off unasked)
  i8042.reset=1  i8042.nomux=1  i8042.dumbkbd=1  i8042.nopnp=1
  i8042.direct=1        options of Linux's driver for a laptop's keyboard
                        controller, to try when that keyboard is dead; the
                        first three are what the menu entry "its
                        controller reset, no commands to it" adds
  amithlon.input=ps2 i8042.nokbd=1 i8042.noaux=1   (all three) the emulator
                        drives a PS/2 keyboard itself; nothing on USB is a
                        keyboard or mouse then. The menu entry "the
                        emulator drives that keyboard itself" has them
  amithlon_cpu=N        the processor the emulator runs on (default 0)
  loglevel=7            all kernel messages on the screen
  intel_pstate=disable, amd_pstate=disable   no processor frequency driver

The project's docs/REAL_HARDWARE.md has the rest.
'''


def run(command, **options):
    result = subprocess.run(command, capture_output=True, text=True, **options)
    if result.returncode:
        sys.exit('%s failed:\n%s%s' % (' '.join(command[:2]), result.stdout, result.stderr))
    return result.stdout


def mtools(image, command, *arguments):
    """Runs one mtools command on the partition inside the image file."""
    safety.image(image)
    return run([command, '-i', '%s@@%d' % (image, PARTITION_START)] + list(arguments),
               env=dict(os.environ, MTOOLS_SKIP_CHECK='1'))


def firmware_wanted(a):
    """The firmware files that the wireless and graphics drivers in the
    initramfs may ask for, as mkinitramfs.py recorded them beside it
    (OUTPUT.wifi, OUTPUT.gpu, and OUTPUT.net for the wired network cards):
    (family, name) pairs. A name may end in /*
    for a whole directory. For amdgpu that is all of amdgpu/, for i915 the
    display's files (DMC) that i915.ko names: mkinitramfs.py (GPU_FIRMWARE)
    says why."""
    if a.firmware_dir == 'none':
        return []
    wanted = []
    for ending in ('.wifi', '.gpu', '.net'):
        if os.path.exists(a.initrd + ending):
            with open(a.initrd + ending) as f:
                found = [line.split()[1:3] for line in f if line.startswith('firmware ')]
            if ending == '.wifi' and a.wifi_firmware != 'all':
                chosen = a.wifi_firmware.split(',')
                found = [(family, name) for family, name in found if family in chosen]
            if ending == '.gpu' and a.amdgpu_firmware == 'none':
                found = [(family, name) for family, name in found if family != 'amdgpu']
            if ending == '.gpu' and a.nvidia_firmware == 'none':
                found = [(family, name) for family, name in found if family != 'nouveau']
            wanted += found
    return wanted


def wanted_wifi(a):
    """The firmware that the wireless drivers of the initramfs name."""
    if not os.path.exists(a.initrd + '.wifi'):
        return []
    with open(a.initrd + '.wifi') as f:
        return [line.split()[1:3] for line in f if line.startswith('firmware ')]


def firmware_found(directory, name):
    """The files of the firmware directory that answer to a name a driver
    asks for: the file itself, or its compressed form, which the kernel
    reads as well; every file of a directory for a name with a *. Intel's
    drivers ask for the newest version of a card's file that they know and
    then for older ones, down to the oldest they still work with, so for a
    version that the directory does not have yet the newest older one is
    taken."""
    def stored(path):
        return [found for found in (path, path + '.zst', path + '.xz') if os.path.isfile(found)][:1]

    if '*' in name:
        return sorted(path for path in glob.glob(os.path.join(directory, name)) if os.path.isfile(path))
    found = stored(os.path.join(directory, name))
    version = re.match(r'(iwlwifi-.*-c?)(\d+)(\.ucode)$', name)
    if not found and version:
        for older in range(int(version.group(2)) - 1, max(int(version.group(2)) - 40, 0), -1):
            found = stored(os.path.join(directory, '%s%d%s' % (version.group(1), older, version.group(3))))
            if found:
                break
    return found


def firmware(a, scratch):
    """What goes into amithlon/firmware: (source, name on the stick) pairs,
    the list of them first."""
    wanted = firmware_wanted(a)
    files, lines, missing, links, placed = [], [], [], [], {}
    # Names that differ only in upper and lower case (radeon/hawaii_mc.bin
    # and radeon/HAWAII_mc.bin, which are different files) are one name to
    # FAT. The kernel would get the wrong one, so none of them goes on under
    # its own name: each gets a number, and its name is a link (links.txt).
    spellings = {}
    for _, name in wanted:
        for path in firmware_found(a.firmware_dir, name):
            name = os.path.relpath(path, a.firmware_dir)
            spellings.setdefault(name.lower(), set()).add(name)
    for family, name in wanted:
        found = firmware_found(a.firmware_dir, name)
        if not found:
            missing.append(name)
        for path in found:
            name = os.path.relpath(path, a.firmware_dir)
            stick = 'amithlon/firmware/' + name
            if stick in [target for _, target in files] or name in [alias for alias, _ in links]:
                continue
            # A file that the collection has under several names (links)
            # goes on once; the other names are in links.txt, which /init
            # turns into links again (userspace/diskinit.c, firmware_links).
            real = os.path.realpath(path)
            if real in placed:
                links.append((name, placed[real]))
                continue
            alike = sorted(spellings[name.lower()])
            if len(alike) > 1:
                links.append((name, '%s.case%d' % (name, alike.index(name) + 1)))
                name = links[-1][1]
                stick = 'amithlon/firmware/' + name
            placed[real] = name
            with open(path, 'rb') as f:
                digest = hashlib.sha256(f.read()).hexdigest()
            files.append((path, stick))
            lines.append('%s  %s  (%s)' % (digest, name, family))
    if not wanted:
        return [], []
    text = FIRMWARE % (a.firmware_dir, ', '.join(sorted({family for family, _ in wanted})))
    text += 'SHA-256, and the file as it is named under that directory and here:\n\n' + '\n'.join(lines) + '\n'
    if links:
        text += ('\n%d more names stand for some of those files, and are in links.txt: FAT has no links, so '
                 'each file is here once, and files whose names differ only in upper and lower case have '
                 '.case1, .case2 added.\n' % len(links))
    if missing:
        text += ('\nNot there, and so not here (a card that needs one of these will say so in '
                 'log.txt):\n\n' + '\n'.join(missing) + '\n')
    if a.prebuilt:
        # What is given away has to have the files, and the makers' terms,
        # which ask to go with them. 0.1.0 to 0.1.2 were built on a machine
        # without any, and had no wireless network and no AMD or NVIDIA chip.
        if not files:
            sys.exit('%s has no firmware for the drivers in %s: name the directory of a linux-firmware '
                     'collection with --firmware-dir, or "none" for a stick without' % (a.firmware_dir, a.initrd))
        if not a.firmware_licenses:
            sys.exit('a stick to be given away with firmware needs its makers\' terms: --firmware-licenses FILE')
        if not any(family for family, _ in wanted_wifi(a)):
            sys.exit('%s has no wireless network: run "make wifi" before "make prebuilt"' % a.initrd)
    path = os.path.join(scratch, 'firmware-list')
    with open(path, 'w', newline='\r\n') as f:
        f.write(text)
    extra = [(path, 'amithlon/firmware/README.txt')]
    if a.firmware_licenses:
        extra.append((a.firmware_licenses, 'amithlon/firmware/LICENSES.txt'))
    if links:
        path = os.path.join(scratch, 'firmware-links')
        with open(path, 'w', newline='\r\n') as f:
            f.write('# NAME FILE: the firmware file NAME is FILE (mkusb.py; read by /init)\n')
            f.write(''.join('%s %s\n' % link for link in links))
        extra.append((path, 'amithlon/firmware/links.txt'))
    return extra + files, missing


def find_loader():
    for path in LOADERS:
        if os.path.exists(path):
            return path
    sys.exit('systemd-boot\'s EFI program was not found (looked for %s); install it or name '
             'one with --loader' % ', '.join(LOADERS))


def systemd_version(path):
    """The version of systemd that an EFI program of systemd-boot or
    systemd-stub comes from, as it says in its .sdmagic section; None for
    a program that does not say."""
    with open(path, 'rb') as f:
        found = re.search(rb'#### LoaderInfo: systemd-(?:boot|stub) (\d+)', f.read())
    return int(found.group(1)) if found else None


def one_file(stub, kernel, initrd, profiles, path):
    """The kernel, the initramfs and the command line of every menu entry in
    one EFI program: systemd's "unified kernel image" (UKI) with one
    "profile" for each entry. That is systemd-stub with them as sections
    behind its own: .osrel (the name in the menu), .initrd and .linux once,
    then for each entry a .profile (its ID and TITLE) followed by its
    .cmdline. systemd-boot (257 and later) shows each profile as an entry of
    its own, "Amithlon (TITLE)", and starts it by handing the stub "@N" in
    front of the options; without that, as from a firmware's own "boot from
    a file", the stub takes the first profile. `profiles` is a list of
    (id, title, options), the first one the normal start, whose title is
    none.

    Why not the plain menu entries, loader/entries/*.conf: a Dell Precision
    M4600 (BIOS A19) never showed them. systemd-boot lists that directory
    and takes the files whose name ends in ".conf" (valid_type1_filename()
    in src/boot/boot.c, systemd 262); a firmware whose FAT driver gives only
    the short 8.3 names shows amithlon.conf as AMITHL~1.CON, which does not.
    The programs in EFI/Linux are taken by their ending ".efi"
    (config_load_type2_entries()), which the 8.3 name AMITHLON.EFI keeps.
    One program with profiles rather than one for each entry, because each
    would carry its own kernel and initramfs, about 23 MB, and because
    systemd-boot sorts separate programs by their names backwards and could
    not be told the order without loader.conf.

    objcopy will not add a second section of a name that is there, so the
    profiles' sections are added under names of their own (.prof001,
    .cmd0001) and renamed in the section table afterwards. Their order in
    the table is the order they were added in, which is what the stub and
    systemd-boot go by.
    """
    sections = []
    for line in run([os.environ.get('OBJDUMP', 'objdump'), '-h', stub]).splitlines():
        fields = line.split()
        if len(fields) == 7 and fields[0].isdigit():
            sections.append((int(fields[3], 16), int(fields[2], 16)))
    if not sections:
        sys.exit('%s: objdump found no sections in it' % stub)
    align = 0x1000
    address = max(start + size for start, size in sections)
    texts = [('.osrel', 'NAME="Amithlon"\nID=amithlon\nPRETTY_NAME="Amithlon"\n')]
    for number, (ident, title, options) in enumerate(profiles):
        if '"' in (title or '') or '\n' in options:
            sys.exit('menu entry %s: a title without double quotes and options on one line, please' % ident)
        texts += [('.prof%03d' % number, 'ID=%s\n' % ident + ('TITLE="%s"\n' % title if title else '')),
                  ('.cmd%04d' % number, options)]
    parts, temporary = [], []
    for name, text in texts:
        temporary.append('%s%s' % (path, name))
        with open(temporary[-1], 'w') as f:
            f.write(text)
        parts.append((name, temporary[-1]))
        if name == '.osrel':
            # The kernel after the initramfs, as systemd's ukify puts them.
            parts += [('.initrd', initrd), ('.linux', kernel)]
    arguments = [os.environ.get('OBJCOPY', 'objcopy')]
    for name, source in parts:
        address = (address + align - 1) // align * align
        arguments += ['--add-section', '%s=%s' % (name, source),
                      '--change-section-vma', '%s=0x%x' % (name, address)]
        address += os.path.getsize(source)
    run(arguments + [stub, path + '.tmp'])
    for name in temporary:
        os.remove(name)
    # The section table: behind the PE header (its place is at 0x3c), the
    # file header of 20 bytes and the optional header, 40 bytes a section.
    with open(path + '.tmp', 'r+b') as f:
        image = bytearray(f.read(0x4000))
        header = int.from_bytes(image[0x3c:0x40], 'little')
        count = int.from_bytes(image[header + 6:header + 8], 'little')
        table = header + 24 + int.from_bytes(image[header + 20:header + 22], 'little')
        names = []
        for entry in range(table, table + 40 * count, 40):
            name = bytes(image[entry:entry + 8]).rstrip(b'\0').decode('ascii', 'replace')
            if re.fullmatch(r'\.prof\d{3}', name):
                image[entry:entry + 8] = b'.profile'
            elif re.fullmatch(r'\.cmd\d{4}', name):
                image[entry:entry + 8] = b'.cmdline'
            names.append(bytes(image[entry:entry + 8]).rstrip(b'\0').decode('ascii', 'replace'))
        expected = ['.osrel', '.initrd', '.linux'] + ['.profile', '.cmdline'] * len(profiles)
        if names[-len(expected):] != expected:
            sys.exit('%s: objcopy did not lay out the sections as expected: %s' % (path, ' '.join(names)))
        f.seek(0)
        f.write(image)
    os.replace(path + '.tmp', path)


def profiles(a):
    """The menu entries as one_file() wants them: (id, title, options), in
    the order systemd-boot showed the files loader/entries/*.conf until
    2026-10-15: amithlon.conf, the normal start, which is also the default,
    then the others by their names backwards (boot_entry_compare() in
    src/boot/boot.c: by name, the larger first). The title is the one of the
    .conf entry without "Amithlon, " in front, since systemd-boot puts
    "Amithlon (" in front of it, and with its own brackets made a comma,
    for the same reason."""
    found = {}
    for name, text in entries(a).items():
        found[name] = (re.search(r'^title +(.*)$', text, re.M).group(1),
                       re.search(r'^options +(.*)$', text, re.M).group(1))
    normal = 'amithlon.conf'
    result = [('amithlon', None, found[normal][1])]
    for name in sorted((name for name in found if name != normal), reverse=True):
        title, options = found[name]
        if title.endswith(')') and ' (' in title:
            title = title[:-1].replace(' (', ', ', 1)
        result.append((name.removeprefix('amithlon-').removesuffix('.conf'), title.removeprefix('Amithlon, '),
                       options))
    return result


def entries(a):
    """The menu entries: file name -> text, as a .conf file of systemd-boot
    has it (ENTRY; profiles() makes the menu of the stick of them)."""
    # --ip, --gateway and --dns are the kernel options of those names
    # (userspace/netinit.c), and go where --append goes.
    # --scale and --mode are amithlon.scale= and amithlon.mode= of the
    # display (userspace/supervisor/presenter.h and framebuffer.h).
    # The zone comes before --append, so that a zone given there counts.
    extra = ' '.join(['amithlon.timezone=' + zone_rule(a.timezone)] +
                     (['amithlon.rtc=local'] if a.rtc == 'local' else []) + [a.append] +
                     ['amithlon.%s=%s' % (name, value) for name, value in
                      (('ip', a.ip), ('gateway', a.gateway), ('dns', a.dns),
                       ('scale', a.scale), ('mode', a.mode)) if value]).strip()
    # The disks for the Amiga: the stick's own exchange partition, and
    # what --amiga-disk names (userspace/diskinit.c). Not in the "careful"
    # entry, which is the way back if one of them keeps the Amiga from
    # starting.
    disks = ([] if not a.exchange_size else ['partlabel=' + EXCHANGE_NAME]) + a.amiga_disk
    given = ''
    if disks:
        given = 'amithlon.disk=' + ','.join(disks)
        if a.amiga_disk_overwrite:
            given += ' amithlon.disk_overwrite=' + ','.join(a.amiga_disk_overwrite)
    careful = extra
    extra = ' '.join([given, extra]).strip()
    line = APPEND.replace(' processor.max_cstate=1', '') if a.deep_idle else APPEND
    as_left = ' '.join([line % (a.pool, a.hold, a.volume), extra]).strip()
    # The screen Linux and the Amiga get is the mode the firmware's
    # graphics output is in when the kernel starts (simpledrm). Firmware
    # leaves whatever its last user set: the owner's Lenovo gave 1920x1200
    # at some starts and 1024x768 at another (2026-10-14). The kernel's EFI
    # stub can switch it first: "auto" takes the largest mode, normally the
    # panel's own; a size takes that size. The boot menu's console-mode
    # does not help: QEMU's firmware, at least, does not change resolution
    # for it.
    screen = {'largest': 'video=efifb:auto', 'firmware': ''}.get(a.screen_mode, 'video=efifb:' + a.screen_mode)
    normal = ' '.join([as_left, screen]).strip()
    more = {}
    if screen:
        more['amithlon-screen.conf'] = ENTRY % {
            'title': 'Amithlon, the screen as the firmware left it (if the picture is wrong)',
            'options': as_left}
    return dict({
        'amithlon.conf': ENTRY % {'title': 'Amithlon', 'options': normal},
        'amithlon-verbose.conf': ENTRY % {
            'title': 'Amithlon, with all kernel messages and a long pause at the end',
            'options': normal.replace('loglevel=4', 'loglevel=7').replace(
                'amithlon.hold=%d' % a.hold, 'amithlon.hold=600')},
        'amithlon-careful.conf': ENTRY % {
            'title': 'Amithlon, careful: one processor, no frequency or graphics driver, no CD, no disks of '
                     'the PC, 64 MiB',
            'options': ' '.join([line % (64, 600, a.volume), NO_GPU_DRIVER, careful,
                                 'nosmp intel_pstate=disable amd_pstate=disable amithlon.cd=none',
                                 # Nor what amithlon/options.txt adds (userspace/diskinit.c).
                                 'amithlon.options=off']).strip()},
        'amithlon-nogpu.conf': ENTRY % {
            'title': 'Amithlon, without the graphics card\'s own driver (if the screen stays black)',
            'options': ' '.join([normal, NO_GPU_DRIVER])},
        'amithlon-keyboard1.conf': ENTRY % {
            'title': 'Amithlon, if a laptop\'s own keyboard is dead: its controller reset, no commands to it',
            'options': ' '.join([normal, KEYBOARD_GENTLE])},
        'amithlon-keyboard2.conf': ENTRY % {
            'title': 'Amithlon, if that is no help: the emulator drives that keyboard itself (nothing on USB)',
            'options': ' '.join([normal, KEYBOARD_DIRECT])},
    }, **more)


LIVE_TITLE = 'Amithlon, the CD\'s own small Workbench (to install or repair AmigaOS)'


def grub_entries(a):
    """The same menu entries for GRUB (mkgrub.menu), with the medium and
    the disks as the menu's variables, which medium.cfg sets on a disk that
    the installer made; and the entries only GRUB's menu has."""
    disks = ','.join(([] if not a.exchange_size else ['partlabel=' + EXCHANGE_NAME]) + a.amiga_disk)
    result = []
    for ident, title, options in profiles(a):
        words = []
        for word in options.split():
            if word == 'amithlon.medium=' + PARTITION_NAME:
                word = 'amithlon.medium=$medium'
            elif disks and word == 'amithlon.disk=' + disks:
                continue                # the menu adds it ($extra)
            words.append(word)
        result.append((ident, 'Amithlon' + (', ' + title if title else ''), ' '.join(words), ident != 'careful', None))
    normal = result[0][2]
    from_cd, from_disk = '[ "$installed" = no ]', '[ "$installed" = yes ]'
    if a.install_medium:
        # The CD: the installer first, and nothing can be saved on it. The
        # disk that is installed from it gets this same file.
        return ([('install', 'Install Amithlon on a disk of this PC', normal + ' amithlon.install=disk', True, from_cd),
                 ('update', 'Update the Amithlon on a disk of this PC', normal + ' amithlon.install=update', True, from_cd),
                 ('amithlon', 'Try Amithlon without installing it (nothing is kept)', normal, True, from_cd),
                 result[0][:4] + (from_disk,),
                 ('live', LIVE_TITLE, normal + ' amithlon.live', True, from_disk)] + result[1:] +
                [('settings', 'Settings of this system ...', normal + ' amithlon.install=settings', True,
                  from_disk)]), disks
    result.append(('install', 'Install Amithlon on a disk of this PC ...', normal + ' amithlon.install=disk',
                   True, from_cd))
    result.append(('update', 'Update the Amithlon on a disk of this PC ...', normal + ' amithlon.install=update',
                   True, from_cd))
    result.append(('settings', 'Settings of this system ...', normal + ' amithlon.install=settings', True, None))
    result.insert(1, ('live', LIVE_TITLE, normal + ' amithlon.live', True, from_disk))
    return result, disks


def boot_programs(a, scratch, files, texts, kernel, initrd, chain=None):
    """Adds what GRUB needs to the files of a medium: its programs, its
    menu, and the kernel and the initramfs as files of their own."""
    programs = mkgrub.build(os.path.join(scratch, 'grub'), a.grub_dir)
    entries, disks = grub_entries(a)
    files += [(os.path.join(programs, 'bootx64.efi'), 'EFI/BOOT/BOOTX64.EFI'),
              (kernel, 'amithlon/vmlinuz'), (initrd, 'amithlon/initramfs.cpio.gz')]
    texts['amithlon/grub/grub.cfg'] = mkgrub.menu(entries, PARTITION_NAME, disks, a.timeout, a.entry, chain)
    texts[BOOT_FILE] = mkgrub.BOOT_CFG
    files += install_files(a, scratch)


def install_files(a, scratch):
    """What the installer (userspace/installer.c) writes to a disk, made
    here because the PC it runs on has no tools: (source, name) pairs for
    amithlon/install/ on every medium that can install.

        boot.img, core.img   GRUB for block 0 and for CORE_SECTOR
        bootx64.efi          GRUB for UEFI, as a disk has it
        system.fat           the beginning of an empty FAT32 volume of
                             SYSTEM_MIB: all of it that is not zeros
        exchange.fat         the same of the exchange volume, EXCHANGE_MIB,
                             with the blocks that make it PC0:
        ffs.rdb, pfs3.rdb    the beginning of an Amiga disk: a partition
                             table with one partition, and the file system
        layout               the sizes, for the installer to check
    """
    programs = mkgrub.build(os.path.join(scratch, 'grub'), a.grub_dir)
    made = [(os.path.join(programs, name), name) for name in ('boot.img', 'core.img', 'bootx64.efi')]
    template = os.path.join(a.payload, 'uaefiles', 'diskfile_haage')

    def head(image, name):
        """The image up to its last block that is not zeros."""
        with open(image, 'rb') as f:
            data = f.read(16 * MIB)
        data = data.rstrip(b'\0')
        data += bytes(-len(data) % 4096)
        with open(os.path.join(scratch, name), 'wb') as f:
            f.write(data)
        made.append((os.path.join(scratch, name), name))
        os.unlink(image)

    volume = os.path.join(scratch, 'volume')
    with open(volume, 'wb') as f:
        f.truncate(SYSTEM_MIB * MIB)
    run(['mkfs.vfat', '-F', '32', '-s', '8', '-R', '32', '-n', INSTALLED_LABEL, '-S', '512', volume])
    head(volume, 'system.fat')
    with open(volume, 'wb') as f:
        f.truncate(EXCHANGE_MIB * MIB)
    mkdisk.fat_volume(volume, 0, EXCHANGE_MIB * MIB, EXCHANGE_NAME, template, None if a.prebuilt else a.fat95)
    head(volume, 'exchange.fat')
    if a.prebuilt:
        # The two partition tables come from the original boot disk: on a
        # prebuilt stick /originals makes them on the PC (prebuilt_list).
        # pfs3aio is not Amithlon's, and goes with it for that.
        if os.path.exists(mkdisk.PFS3_PROGRAM):
            made.append((mkdisk.PFS3_PROGRAM, 'pfs3aio'))
    for system, options in () if a.prebuilt else (('ffs', ['--filesystem']), ('pfs3', ['--fs', 'pfs3'])):
        if system == 'pfs3' and not os.path.exists(mkdisk.PFS3_PROGRAM):
            print('no extra/pfs3aio (getpfs3.py fetches it): the installer will not offer PFS3')
            continue
        run([sys.executable, os.path.join(HERE, 'mkdisk.py'), volume, '--size', '64', '--name', 'DH0',
             '--boot-priority', str(INSTALLED_PRIORITY), '--template', template] + options)
        head(volume, system + '.rdb')
    with open(os.path.join(scratch, 'layout'), 'w') as f:
        f.write('system=%d\nexchange=%d\ncore=%d\n' % (SYSTEM_MIB, EXCHANGE_MIB, mkgrub.CORE_SECTOR))
    made.append((os.path.join(scratch, 'layout'), 'layout'))
    return [(source, 'amithlon/install/' + name) for source, name in made]


def bios_boot_code(image, programs):
    """Block 0's code and core.img, into an image file."""
    safety.image(image)
    with open(image, 'r+b') as f:
        with open(os.path.join(programs, 'boot.img'), 'rb') as code:
            f.write(code.read())
        f.seek(mkgrub.CORE_SECTOR * 512)
        with open(os.path.join(programs, 'core.img'), 'rb') as code:
            f.write(code.read())


def payload_missing(a):
    """True when the initramfs was built without the original files
    (mkinitramfs.py --no-payload, which says so in OUTPUT.payload)."""
    record = a.initrd + '.payload'
    if not os.path.exists(record):
        return False
    with open(record) as f:
        return f.read().strip() == 'none'


def complete_initrd(a, scratch):
    """The initramfs to start: as it is, or with the payload of
    --payload behind it as a second archive (mkinitramfs.payload_archive),
    for an initramfs that was given away without it (mkkit.py). A
    prebuilt stick (--prebuilt) gets none: /originals makes it on the PC."""
    if a.prebuilt:
        if not payload_missing(a):
            sys.exit('--prebuilt: %s has the original files in it; give one made with mkinitramfs.py '
                     '--no-payload (make prebuilt)' % a.initrd)
        return a.initrd
    if not payload_missing(a):
        return a.initrd
    import mkinitramfs
    path = os.path.join(scratch, 'initramfs.cpio.gz')
    with open(a.initrd, 'rb') as f:
        data = f.read()
    with open(path, 'wb') as f:
        f.write(data + mkinitramfs.payload_archive(a.payload))
    return path


def harddisk(a):
    """An image of a whole hard disk, as the installer makes one, for
    writing to a disk with dd: --harddisk MIB. Space of the real disk
    behind it stays unused."""
    import uuid
    scratch = a.output + '.parts'
    shutil.rmtree(scratch, ignore_errors=True)
    os.makedirs(scratch)
    a.disk = a.disk or os.path.join(a.payload, 'uaefiles', 'diskfile_haage')
    a.fat95 = a.fat95 or os.path.join(a.payload, 'uaefiles', 'fat95')
    a.exchange_size, a.work_size, a.stub = 0, 0, None
    files = [(source, name) for source, name in medium_files(a, scratch)
             if not name.startswith('amithlon/install/') and name != ONE_FILE]
    amiga = a.harddisk - 1 - SYSTEM_MIB - EXCHANGE_MIB - 1
    if amiga < 256:
        sys.exit('--harddisk: at least %d MiB' % (SYSTEM_MIB + EXCHANGE_MIB + 258))
    if sum(os.path.getsize(source) for source, _ in files) > (SYSTEM_MIB - 64) * MIB:
        sys.exit('the files do not fit the disk\'s first partition of %d MiB' % SYSTEM_MIB)
    idents = [str(uuid.uuid4()) for _ in range(3)]
    config = os.path.join(scratch, 'medium.cfg')
    with open(config, 'w') as f:
        f.write("# This disk, by the identifiers of its partitions. Written by mkusb.py --harddisk.\n"
                "set medium='partuuid=%s'\nset disks='partuuid=%s,partuuid=%s'\n"
                "set extra='amithlon.boot=auto'\nset installed=yes\n" % (idents[0], idents[2], idents[1]))
    files.append((config, 'amithlon/grub/medium.cfg'))
    starts = [PARTITION_START, PARTITION_START + SYSTEM_MIB * MIB, PARTITION_START + (SYSTEM_MIB + EXCHANGE_MIB) * MIB]
    image = a.output + '.tmp'
    with open(image, 'wb') as f:
        f.truncate(a.harddisk * MIB)
    line = '%d : start=%d, size=%d, type=%s, name=%s, uuid=%s\n'
    run(['sfdisk', '--quiet', image], input='label: gpt\nfirst-lba: %d\n' % mkgrub.CORE_SECTOR +
        line % (1, starts[0] // 512, SYSTEM_MIB * 2048, 'uefi', INSTALLED_LABEL, idents[0]) +
        line % (2, starts[1] // 512, EXCHANGE_MIB * 2048, BASIC_DATA, 'AMIEXCHHD', idents[1]) +
        line % (3, starts[2] // 512, amiga * 2048, AMIGA_DISK, 'AMIGAHD', idents[2]) +
        '4 : start=%d, size=%d, type=%s, name=BIOSBOOT\n' % (mkgrub.CORE_SECTOR, mkgrub.CORE_BLOCKS, BIOS_BOOT))
    bios_boot_code(image, os.path.join(scratch, 'grub'))
    template = os.path.join(a.payload, 'uaefiles', 'diskfile_haage')
    mkdisk.fat_volume(image, starts[1], EXCHANGE_MIB * MIB, EXCHANGE_NAME, template, a.fat95)
    run(['mkfs.vfat', '-F', '32', '-s', '8', '-R', '32', '-n', INSTALLED_LABEL, '-S', '512', '--offset',
         str(starts[0] // 512), image, str(SYSTEM_MIB * 1024)])
    if a.amiga_layout == 'prepared':
        rdb = os.path.join(scratch, 'amiga.hdf')
        parts = 'DH0:%d,DH1' % INSTALLED_FIRST if amiga > INSTALLED_FIRST + 128 else 'DH0'
        run([sys.executable, os.path.join(HERE, 'mkdisk.py'), rdb, '--size', str(amiga), '--parts', parts,
             '--boot-priority', str(INSTALLED_PRIORITY), '--template', template] +
            (['--fs', 'pfs3'] if a.amiga_fs == 'pfs3' else ['--filesystem']))
        with open(rdb, 'rb') as source, open(image, 'r+b') as f:
            f.seek(starts[2])
            f.write(source.read(MIB))
    put_files(image, files)
    os.replace(image, a.output)
    shutil.rmtree(scratch, ignore_errors=True)


def put_files(image, files, directories=('EFI', 'EFI/BOOT', 'amithlon', 'amithlon/shared')):
    """Copies the files into the first partition of an image."""
    directories = list(directories)
    for _, name in files:
        parts = name.split('/')[:-1]
        directories += [path for path in ('/'.join(parts[:depth + 1]) for depth in range(len(parts)))
                        if path not in directories]
    for directory in directories:
        mtools(image, 'mmd', '::' + directory)
    for source, name in files:
        mtools(image, 'mcopy', source, '::' + name)


def medium_files(a, scratch):
    """Everything the first partition of a stick holds, and the CD below
    PCBOOT (mkiso.py): (source, name) pairs. What has to be made is made in
    the directory `scratch`."""
    if a.prebuilt:
        if a.disk or a.image or a.iso or a.fat95 or a.install_medium:
            sys.exit('--prebuilt has nothing of the original: no --disk, --image, --iso or --fat95, and no '
                     'mkiso.py')
    else:
        a.disk = a.disk or os.path.join(a.payload, 'uaefiles', 'diskfile_haage')
        a.fat95 = a.fat95 or os.path.join(a.payload, 'uaefiles', 'fat95')
    for path in (a.kernel, a.initrd) + (() if a.prebuilt else (a.disk,)):
        if not os.path.exists(path):
            sys.exit('%s is missing%s' % (path, ': run extract_payload.py' if path.startswith(a.payload) else ''))
    systemd = a.boot_loader == 'systemd'
    loader = (a.loader or find_loader()) if systemd else None

    initrd = complete_initrd(a, scratch)
    work = a.image
    if not work and a.work_size and a.prebuilt:
        # Its partition table, of the original boot disk's blocks, is
        # written by /originals: here the disk is all zeros, of the size
        # mkdisk.py makes.
        work = os.path.join(scratch, 'work.hdf')
        with open(work, 'wb') as f:
            f.truncate(a.work_size * MIB // 512 // (mkdisk.HEADS * mkdisk.SECTORS) *
                       mkdisk.HEADS * mkdisk.SECTORS * 512)
    elif not work and a.work_size:
        work = os.path.join(scratch, 'work.hdf')
        run([sys.executable, os.path.join(HERE, 'mkdisk.py'), work, '--size', str(a.work_size),
             '--name', 'DH1'])

    files = [] if a.prebuilt else [(a.disk, 'amithlon/boot.hdf')]
    if systemd:
        files.insert(0, (loader, 'EFI/BOOT/BOOTX64.EFI'))
    if work:
        files.append((work, 'amithlon/work.hdf'))
    if a.iso:
        if not os.path.isfile(a.iso):
            sys.exit('no such CD image: %s' % a.iso)
        files.append((a.iso, 'amithlon/cd.iso'))
    for value in (a.wifi_ssid, a.wifi_password, a.wifi_country):
        if '\n' in value or '\r' in value:
            sys.exit('--wifi-ssid, --wifi-password and --wifi-country are one line each')

    def quoted(value):
        """As the file wants a value that begins or ends with a space."""
        return '"%s"' % value if value != value.strip() else value
    menu = profiles(a)
    # The default entry is the first anyway, also where loader.conf cannot
    # be read (one_file()); "default" is there for --entry.
    chosen = [ident for ident, _, _ in menu] + ([] if systemd else ['install', 'update', 'settings'])
    if a.entry not in chosen:
        sys.exit('--entry: one of %s, not %s' % (', '.join(chosen), a.entry))
    default = MENU_ID + ('' if a.entry == chosen[0] else '@' + a.entry)
    texts = {'amithlon/README.txt': README,
             OPTIONS_FILE: OPTIONS + ''.join(line.strip() + '\n' for line in a.options),
             'amithlon/wifi.txt': WIFI % (quoted(a.wifi_ssid), quoted(a.wifi_password), a.wifi_country)}
    # The whole system is one EFI program, so it needs systemd's stub, and
    # systemd 257 or later for the menu entries in it ("profiles").
    # With GRUB that file is a second way to start, for UEFI only, and is
    # left out where the stub is missing.
    stub = None if a.install_medium or a.harddisk else a.stub or next((path for path in STUBS if os.path.exists(path)), None)
    if systemd:
        texts['loader/loader.conf'] = 'default %s\ntimeout %d\nconsole-mode keep\neditor yes\n' % (default, a.timeout)
    else:
        boot_programs(a, scratch, files, texts, kernel=a.kernel, initrd=initrd, chain=stub and '/' + ONE_FILE)
    if not stub and systemd:
        sys.exit('systemd-stub was not found (looked for %s); install it (systemd-boot, or '
                 'systemd-ukify on some distributions) or name one with --stub' % ', '.join(STUBS))
    for program, what in ((stub, '--stub'), (loader, '--loader')):
        if not program:
            continue
        version = systemd_version(program)
        if version is None:
            print('warning: %s does not say which systemd it is from; the menu needs 257 or later' % program)
        elif version < 257:
            sys.exit('%s is from systemd %d, and the stick\'s menu entries need 257 or later (UKI '
                     'profiles); name a newer one with %s' % (program, version, what))
    if stub:
        one_file(stub, a.kernel, initrd, menu, os.path.join(scratch, 'amithlon.efi'))
        files.append((os.path.join(scratch, 'amithlon.efi'), ONE_FILE))
    for name, text in texts.items():
        path = os.path.join(scratch, name.replace('/', '_'))
        with open(path, 'w', newline='\r\n' if name.endswith('.txt') else '\n') as f:
            f.write(text)
        files.append((path, name))
    blobs, a.firmware_missing = firmware(a, scratch)
    files += blobs
    if a.prebuilt:
        files += prebuilt_list(a, scratch, work, installs=not systemd)
    return files


PREBUILT_LIST = 'amithlon/originals.list'
# Free space on a prebuilt stick's first partition: the CD image (241 MiB),
# the update (2 MiB), the original files and the boot disk /originals
# makes from them (20 MiB), the setup (3 MiB), logs.
CD_ROOM_MIB = 400


def prebuilt_list(a, scratch, work, installs):
    """What a prebuilt stick (--prebuilt) has for /originals
    (userspace/originals.c), which makes the rest on the PC from the user's
    CD and update: (source, name) pairs.

        amithlon/setup/            the setup's parts (mksetupcd.py --recipe):
                                   this project's files, and setup.list
        amithlon/originals.list    what /originals makes on the stick, one
                                   job a line, fields separated by tabs:

      boot NAME                    the original boot disk, as NAME
      rdb NAME MIB DEVICE FS PRIORITY SHA256
                                   an Amiga partition table in the first
                                   blocks of the disk image NAME, as mkdisk.py
                                   makes it (FS none, ffs or pfs3, PRIORITY a
                                   number or none); SHA256 is that of its
                                   first 64 KiB
      rdbhead NAME MIB DEVICE FS PRIORITY SHA256
                                   the same as a file of its own, up to its
                                   last block that is not zeros, in 4 KiB
                                   (install_files: ffs.rdb, pfs3.rdb)
      bridge WHERE SECTORS SHA256  the blocks that make a FAT volume PC0:
                                   (mkdisk.fat_bridge), in the volume of
                                   the file WHERE or of the partition
                                   "partition:NAME" of the stick's disk
      exchange NAME,...            the partitions, by name, where the setup
                                   goes, as PC0:AmithlonSetup

    Each SHA256 is "-" where the stick was made without the original files
    at hand, and /originals then cannot check what it made.
    """
    import hashlib
    recipe = a.setup_recipe
    if not os.path.isfile(os.path.join(recipe, 'setup.list')):
        sys.exit('--prebuilt: no setup recipe in %s; make it with mksetupcd.py --recipe %s' % (recipe, recipe))
    files = []
    for directory, _, names in sorted(os.walk(recipe)):
        for name in sorted(names):
            path = os.path.join(directory, name)
            files.append((path, 'amithlon/setup/' + os.path.relpath(path, recipe).replace(os.sep, '/')))

    template = os.path.join(a.payload, 'uaefiles', 'diskfile_haage')
    fat95 = os.path.join(a.payload, 'uaefiles', 'fat95')
    known = os.path.isfile(template) and os.path.isfile(fat95)

    def table(size, name, options, head):
        if not known:
            return '-'
        path = os.path.join(scratch, 'reference.hdf')
        if os.path.exists(path):
            os.unlink(path)
        run([sys.executable, os.path.join(HERE, 'mkdisk.py'), path, '--size', str(size), '--name', name,
             '--template', template] + options)
        with open(path, 'rb') as f:
            data = f.read(16 * MIB)
        os.unlink(path)
        if head:
            data = data.rstrip(b'\0')
            data += bytes(-len(data) % 4096)
        else:
            data = data[:64 * 1024]
        return hashlib.sha256(data).hexdigest()

    lines = ['# What /originals makes on this stick from the original files (mkusb.py prebuilt_list).',
             'boot\tamithlon/boot.hdf']
    if work:
        lines.append('rdb\tamithlon/work.hdf\t%d\tDH1\tnone\tnone\t%s' % (a.work_size, table(a.work_size, 'DH1', [], False)))
    if installs:
        priority = ['--boot-priority', str(INSTALLED_PRIORITY)]
        lines.append('rdbhead\tamithlon/install/ffs.rdb\t64\tDH0\tffs\t%d\t%s' % (
            INSTALLED_PRIORITY, table(64, 'DH0', priority + ['--filesystem'], True)))
        if os.path.exists(mkdisk.PFS3_PROGRAM):
            lines.append('rdbhead\tamithlon/install/pfs3.rdb\t64\tDH0\tpfs3\t%d\t%s' % (
                INSTALLED_PRIORITY, table(64, 'DH0', priority + ['--fs', 'pfs3'], True)))
        sectors = EXCHANGE_MIB * MIB // 512
        lines.append('bridge\tamithlon/install/exchange.fat\t%d\t%s' % (
            sectors, mkdisk.bridge_digest(template, fat95, sectors) if known else '-'))
    if a.exchange_size:
        sectors = a.exchange_size * MIB // 512
        lines.append('bridge\tpartition:%s\t%d\t%s' % (
            EXCHANGE_NAME, sectors, mkdisk.bridge_digest(template, fat95, sectors) if known else '-'))
    lines.append('exchange\t%s,AMIEXCHHD' % EXCHANGE_NAME)
    path = os.path.join(scratch, 'originals.list')
    with open(path, 'w') as f:
        f.write('\n'.join(lines) + '\n')
    files.append((path, PREBUILT_LIST))
    return files


def build(a):
    for path in (a.output, a.output + '.tmp', a.disk, a.image, a.iso, a.kernel, a.initrd):
        if path:
            safety.image(path)
    if a.screen_mode not in ('largest', 'firmware') and not re.fullmatch(r'\d+x\d+', a.screen_mode):
        sys.exit('--screen-mode: largest, firmware or a size such as 1920x1080, not %s' % a.screen_mode)
    scratch = a.output + '.parts'
    shutil.rmtree(scratch, ignore_errors=True)
    os.makedirs(scratch)
    systemd = a.boot_loader == 'systemd'
    files = medium_files(a, scratch)

    # Room for the files, the two FATs (4 bytes a cluster, twice; a small
    # volume has clusters of 512 bytes), the log, and whatever --free adds;
    # at least what FAT32 needs.
    content = sum(os.path.getsize(source) for source, _ in files)
    size = max(content + content // 60 + (a.free + 8) * MIB, 128 * MIB)
    size = (size + MIB - 1) // MIB * MIB

    image = a.output + '.tmp'
    exchange = a.exchange_size * MIB
    with open(image, 'wb') as f:
        f.truncate(PARTITION_START + size + exchange + MIB)     # the last MiB holds the backup partition table
    # GRUB's core.img is in blocks 34 to 2047, which no stick used before:
    # the partitions that have started machines so far stay where they were.
    table = 'label: gpt\nfirst-lba: %d\n1 : start=%d, size=%d, type=uefi, name=%s\n' % (
        mkgrub.CORE_SECTOR, PARTITION_START // 512, size // 512, PARTITION_NAME)
    if not systemd:
        table += '4 : start=%d, size=%d, type=%s, name=BIOSBOOT\n' % (
            mkgrub.CORE_SECTOR, mkgrub.CORE_BLOCKS, BIOS_BOOT)
    if exchange:
        # Behind the partition the machine starts from, which stays where
        # it was on every stick that has started a machine so far.
        table += '2 : start=%d, size=%d, type=%s, name=%s\n' % (
            (PARTITION_START + size) // 512, exchange // 512, BASIC_DATA, EXCHANGE_NAME)
    run(['sfdisk', '--quiet', image], input=table)
    if not systemd:
        bios_boot_code(image, os.path.join(scratch, 'grub'))
    if exchange:
        mkdisk.fat_volume(image, PARTITION_START + size, exchange, EXCHANGE_NAME,
                          os.path.join(a.payload, 'uaefiles', 'diskfile_haage'), None if a.prebuilt else a.fat95)
        for name in sorted(os.listdir(a.exchange_files)) if a.exchange_files else []:
            run(['mcopy', '-s', '-i', '%s@@%d' % (image, PARTITION_START + size),
                 os.path.join(a.exchange_files, name), '::'], env=dict(os.environ, MTOOLS_SKIP_CHECK='1'))
    # The cluster size is given: left to itself mkfs.vfat chooses it by the
    # size of the whole image, and the firmware then does not take the
    # partition for FAT32 (mkdisk.fat32_cluster).
    run(['mkfs.vfat', '-F', '32', '-s', str(mkdisk.fat32_cluster(size // 512)), '-n', PARTITION_NAME, '-S', '512',
         '--offset', str(PARTITION_START // 512), image, str(size // 1024)])
    put_files(image, files, ['EFI', 'EFI/BOOT', 'loader', 'amithlon', 'amithlon/shared'])
    for name in sorted(os.listdir(a.shared_files)) if a.shared_files else []:
        mtools(image, 'mcopy', '-s', os.path.join(a.shared_files, name), '::amithlon/shared/')
    # FAT has no sparse files, so the zeros of an empty Amiga disk were
    # written out. Give that space back to the host where it can.
    if shutil.which('fallocate'):
        subprocess.run(['fallocate', '--dig-holes', image], capture_output=True)
    with open(image, 'rb') as f:
        os.fsync(f.fileno())
    os.replace(image, a.output)
    shutil.rmtree(scratch, ignore_errors=True)
    return size, files


def extract(image, name, path):
    """Copies a file of the image's partition out to the host, replacing
    `path` only when the whole file has arrived."""
    mtools(image, 'mcopy', '-n', '::' + name, path + '.tmp')
    os.replace(path + '.tmp', path)


def exchange_offset(image):
    """Where the exchange partition begins in a stick image, in bytes; None
    if the stick has none."""
    table = json.loads(run(['sfdisk', '--json', image]))['partitiontable']
    for partition in table['partitions']:
        if partition.get('name') == EXCHANGE_NAME:
            return partition['start'] * 512
    return None


def extract_tree(image, offset, name, directory):
    """Copies everything in a directory of a FAT volume in the image out to
    a new host directory, which replaces `directory` when all has arrived."""
    tmp = directory.rstrip('/') + '.tmp'
    shutil.rmtree(tmp, ignore_errors=True)
    os.makedirs(tmp)
    run(['mcopy', '-s', '-n', '-i', '%s@@%d' % (image, offset), '::' + name, tmp],
        env=dict(os.environ, MTOOLS_SKIP_CHECK='1'))
    inner = os.path.join(tmp, os.path.basename(name.rstrip('/'))) if name.strip('/') else tmp
    old = directory.rstrip('/') + '.old'
    shutil.rmtree(old, ignore_errors=True)
    if os.path.exists(directory):
        os.rename(directory, old)
    os.rename(inner, directory)
    shutil.rmtree(old, ignore_errors=True)
    shutil.rmtree(tmp, ignore_errors=True)


def parser():
    p = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    p.add_argument('-o', '--output', default=os.path.join(HERE, 'build', 'amithlon-usb.img'))
    p.add_argument('--initrd', default=os.path.join(HERE, 'build', 'initramfs.cpio.gz'))
    p.add_argument('--kernel', help='the kernel, a bzImage built with the EFI stub (default: the '
                                    'one "make initramfs" recorded beside the initramfs)')
    p.add_argument('--payload', default=os.path.join(HERE, 'payload'), metavar='DIRECTORY',
                   help='the original Amithlon files, as extract_payload.py wrote them (default '
                        '%(default)s): added to an initramfs built without them (mkinitramfs.py '
                        '--no-payload), and the source of the boot disk and FAT95 below')
    p.add_argument('--disk',
                   help='Amiga boot disk image (default: the 9 MB Workbench of the original CD)')
    p.add_argument('--image', help='second Amiga disk image, e.g. disk/work.hdf from boot.py')
    p.add_argument('--work-size', type=int, default=512, metavar='MIB',
                   help='without --image: size of a new, unformatted second disk (default '
                        '%(default)s; 0 for none). It takes that much of the stick')
    p.add_argument('--iso', help='CD image to put on the stick as amithlon/cd.iso')
    p.add_argument('--exchange-size', type=int, default=1024, metavar='MIB',
                   help='size of the stick\'s second partition, for exchanging files: a FAT32 volume '
                        'that other computers see and that AmigaOS has as PC0: (default %(default)s; '
                        'at least 66; 0 for none)')
    p.add_argument('--exchange-files', metavar='DIRECTORY',
                   help='files to put on the exchange partition')
    p.add_argument('--shared-files', metavar='DIRECTORY',
                   help='files to put in amithlon/shared, where the Amiga\'s PCGet finds them')
    p.add_argument('--fat95',
                   help='the FAT95 file system stored in the exchange partition for the emulator to '
                        'load (default: the one of the original CD, 2.17)')
    p.add_argument('--amiga-disk', action='append', default=[], metavar='ITEM',
                   help='give the Amiga a disk or a partition of the PC (amithlon.disk=): '
                        'serial=NUMBER or wwid=ID for a whole disk, partuuid=ID or partlabel=NAME '
                        'for one partition, with :ro behind it for read-only; may be repeated. '
                        'docs/REAL_HARDWARE.md, section 5, says what is refused and why')
    p.add_argument('--amiga-disk-overwrite', action='append', default=[], metavar='VALUE',
                   help='the NUMBER, ID or NAME of an --amiga-disk that carries something other than '
                        'an Amiga disk, to confirm that the Amiga may have and overwrite it '
                        '(amithlon.disk_overwrite=)')
    p.add_argument('--pool', type=int, default=256, metavar='MIB',
                   help='Amiga fast memory (default %(default)s)')
    p.add_argument('--volume', type=int, default=80, metavar='PERCENT',
                   help='sound volume: 100 is 0 dB, each percent less half a decibel '
                        '(default %(default)s, which is -10 dB)')
    p.add_argument('--ip', metavar='ADDRESS/BITS',
                   help='the Amiga\'s network address, e.g. 192.168.1.50/24, for a network '
                        'without a DHCP server (default: ask the DHCP server at every start)')
    p.add_argument('--gateway', metavar='ADDRESS',
                   help='the router, with --ip; or to use in place of the DHCP server\'s')
    p.add_argument('--dns', metavar='ADDRESS[,ADDRESS]',
                   help='name servers, with --ip; or to use in place of the DHCP server\'s')
    p.add_argument('--wifi-ssid', default='', metavar='NAME',
                   help='the wireless network to join, written to amithlon/wifi.txt on the '
                        'stick. Without it the file is there with nothing filled in, to be '
                        'edited on the stick')
    p.add_argument('--wifi-password', default='', metavar='TEXT',
                   help='that network\'s passphrase, written to the same file in the clear. (An '
                        'option of a command is also in the shell\'s history: editing the file '
                        'on the stick avoids that)')
    p.add_argument('--wifi-country', default='', metavar='XX',
                   help='the country the machine is in, two letters, e.g. ES: optional')
    p.add_argument('--firmware-dir', default='/usr/lib/firmware', metavar='DIR',
                   help='where the firmware files of wireless cards and graphics chips are copied from, for the '
                        'drivers in the initramfs (default %(default)s, which is where a Linux '
                        'distribution has them); "none" to copy none')
    p.add_argument('--firmware-licenses', metavar='FILE',
                   help='the makers\' terms for those files, to go beside them as LICENSES.txt: the "copyright" '
                        'file of Debian\'s firmware packages has them all. Needed with --prebuilt')
    p.add_argument('--wifi-firmware', default='all', metavar='LIST',
                   help='the driver families to copy firmware for, with commas, as in '
                        'mkinitramfs.py --wifi-drivers (default: all that the initramfs has, '
                        'about 45 MB); e.g. mt7921 for a stick that only one laptop uses')
    p.add_argument('--amdgpu-firmware', choices=['all', 'none'], default='all',
                   help='the firmware of AMD graphics chips: all of amdgpu/ (default, about 38 MB; '
                        'without its files the chip\'s driver gives no picture, and which ones a '
                        'chip needs is only known when it starts), or none, for a stick for machines '
                        'without an AMD chip (an AMD chip then keeps the firmware\'s picture)')
    p.add_argument('--nvidia-firmware', choices=['all', 'none'], default='all',
                   help='the firmware of NVIDIA graphics chips that nouveau names (default, about '
                        '70 MB, most of it NVIDIA\'s firmware for the chip\'s own processor, GSP, '
                        'without which an RTX 40 or 50 gives no picture), or none, for a stick for '
                        'machines without an NVIDIA chip (an NVIDIA chip then keeps the firmware\'s '
                        'picture)')
    p.add_argument('--scale', choices=['fit', 'integer', 'stretch'],
                   help='how an Amiga screen smaller than the monitor is enlarged: fit (the '
                        'default of the system: to the monitor\'s height or width, shapes kept), '
                        'integer (by a whole factor only, nothing smoothed, black around it) '
                        'or stretch (over the whole monitor)')
    p.add_argument('--mode', metavar='WxH',
                   help='offer AmigaOS this resolution and its whole fractions in place of '
                        'the monitor\'s own, e.g. 1600x1000; "none" to offer only the '
                        'resolutions the emulator has always had')
    p.add_argument('--timezone', metavar='ZONE',
                   help='the time zone of the Amiga\'s clock: a name of this machine\'s zone '
                        'database (Europe/Madrid), or the zone\'s rule itself '
                        '(CET-1CEST,M3.5.0,M10.5.0/3), or utc (default: the zone this machine is '
                        'set to)')
    p.add_argument('--rtc', choices=['utc', 'local'], default='utc',
                   help='what the clock chip of the PC keeps: utc (default), or local for a '
                        'machine that also runs Windows, which keeps it on local time')
    p.add_argument('--deep-idle', action='store_true',
                   help='let the processors that the emulator does not run on sleep as deeply '
                        'as they can when idle (the stick then has no processor.max_cstate=1). '
                        'Saves power on a laptop; never tried on one')
    p.add_argument('--hold', type=int, default=30, metavar='SECONDS',
                   help='how long the machine stays on after the emulator has ended (default %(default)s)')
    p.add_argument('--timeout', type=int, default=3, metavar='SECONDS',
                   help='how long the boot menu waits (default %(default)s)')
    p.add_argument('--screen-mode', default='largest', metavar='largest|firmware|WxH',
                   help='the screen mode Linux starts in, which the Amiga has as "the screen": '
                        'largest (default), the largest the firmware offers, normally the '
                        'panel\'s own (video=efifb:auto); firmware, the one the firmware left, '
                        'which can be smaller; or a size such as 1920x1080. With largest or a '
                        'size the boot menu has an entry with the firmware\'s mode as well')
    p.add_argument('--free', type=int, default=16, metavar='MIB',
                   help='free space to leave on the partition (default %(default)s)')
    p.add_argument('--append', default='', help='extra kernel command line options for every entry')
    p.add_argument('--options', action='append', default=[], metavar='OPTIONS',
                   help='options to write into amithlon/options.txt on the stick, which every start '
                        'but the careful one adds to its kernel command line; may be repeated. '
                        'Unlike --append they can be changed on the stick later')
    p.add_argument('--entry', default='amithlon', metavar='NAME',
                   help='the menu entry started by default: amithlon (the normal one, default), '
                        'verbose, careful, nogpu, keyboard1, keyboard2, screen. Where loader.conf '
                        'cannot be read, the normal one is started anyway')
    p.add_argument('--boot-loader', choices=['grub', 'systemd'], default='grub',
                   help='what starts the system: grub (default), on BIOS and UEFI machines, with '
                        'lasting settings in amithlon/boot.cfg; or systemd, the stick as it was until '
                        '2026-12-28, for UEFI only')
    p.add_argument('--harddisk', type=int, default=0, metavar='MIB',
                   help='make an image of a whole hard disk of this size in place of a stick, as the '
                        'installer makes one: at least %d' % (SYSTEM_MIB + EXCHANGE_MIB + 258))
    p.add_argument('--amiga-layout', choices=['prepared', 'hdtoolbox'], default='prepared',
                   help='--harddisk: partitions for the Amiga, to be formatted there (default), or an '
                        'empty disk for HDToolBox')
    p.add_argument('--amiga-fs', choices=['ffs', 'pfs3'], default='ffs',
                   help='--harddisk: the file system of prepared partitions (default %(default)s)')
    p.set_defaults(install_medium=False)        # mkiso.py
    p.add_argument('--prebuilt', action='store_true',
                   help='a stick with nothing of Amithlon or AmigaOS on it, to be given away: whoever has the CD '
                        'copies its image and the 1.31 update onto it, and the PC makes the rest at its first '
                        'start (/originals, prebuilt_list). Needs an initramfs without the payload')
    p.add_argument('--setup-recipe', default=os.path.join(HERE, 'build', 'setup-recipe'), metavar='DIRECTORY',
                   help='--prebuilt: the setup\'s parts, from mksetupcd.py --recipe (default %(default)s)')
    p.add_argument('--grub-dir', help='the directory with GRUB\'s i386-pc and x86_64-efi (mkgrub.py)')
    p.add_argument('--loader', help='the boot manager to install as EFI/BOOT/BOOTX64.EFI '
                                    '(default: the host\'s systemd-boot, 257 or later)')
    p.add_argument('--stub', help='systemd-stub, the EFI program that the kernel, the initramfs and '
                                  'the menu entries are put into (default: the host\'s, 257 or later)')
    return p


def main():
    a = parser().parse_args()
    safety.image(a.output)
    if not a.kernel:
        recorded = a.initrd + '.kernel'
        if not os.path.exists(recorded):
            sys.exit('%s is missing: run "make initramfs", or pass --kernel' % recorded)
        with open(recorded) as f:
            # Relative to the initramfs in a kit (mkkit.py).
            a.kernel = os.path.join(os.path.dirname(os.path.abspath(a.initrd)), f.read().strip())
    with open(a.kernel, 'rb') as f:
        if f.read(2) != b'MZ':
            sys.exit('%s is not an EFI program; the kernel must be a bzImage built with '
                     'CONFIG_EFI_STUB (make kernel), not a vmlinux' % a.kernel)
    os.makedirs(os.path.dirname(os.path.abspath(a.output)), exist_ok=True)
    for item in a.amiga_disk:
        key = item.split('=')[0]
        if key not in ('serial', 'wwid', 'partuuid', 'partlabel') or '=' not in item or ',' in item or ' ' in item:
            sys.exit('--amiga-disk %s: must be serial=, wwid=, partuuid= or partlabel=, without spaces '
                     'or commas (an underscore stands for a space)' % item)
    values = [item.split('=', 1)[1].removesuffix(':ro') for item in a.amiga_disk]
    for value in a.amiga_disk_overwrite:
        if value not in values:
            sys.exit('--amiga-disk-overwrite %s names no --amiga-disk' % value)
    if a.prebuilt and a.harddisk:
        sys.exit('--prebuilt is for a stick, not --harddisk')
    if a.prebuilt and a.free < CD_ROOM_MIB:
        # The user copies the CD image onto it, and /originals the rest.
        a.free = CD_ROOM_MIB
    if a.harddisk:
        harddisk(a)
        print('%s: %d MiB, a hard disk that starts Amithlon on a PC with a BIOS or UEFI. Nothing was written to '
              'any device. docs/HARDDISK_INSTALL.md says how to put it on a disk, all of which it takes.'
              % (a.output, a.harddisk))
        return 0
    size, files = build(a)
    print('%s: %d MiB, partition "%s" with' % (a.output, (size + (a.exchange_size + 2) * MIB) // MIB,
                                               PARTITION_NAME))
    blobs = [source for source, name in files if name.startswith('amithlon/firmware/')]
    for source, name in files:
        if not name.startswith('amithlon/firmware/'):
            print('  %-34s %9d bytes' % (name, os.path.getsize(source)) if os.path.exists(source)
                  else '  %s' % name)
    if blobs:
        print('  %-34s %9d bytes in %d files of firmware (network cards, graphics chips) from %s; the '
              'list, with checksums, is amithlon/firmware/README.txt there'
              % ('amithlon/firmware/', sum(os.path.getsize(source) for source in blobs if os.path.exists(source)),
                 len([name for _, name in files if name.startswith('amithlon/firmware/') and
                      name not in ('amithlon/firmware/README.txt', 'amithlon/firmware/links.txt')]),
                 a.firmware_dir))
        if a.firmware_missing:
            print('  %d firmware files that the drivers name are not in %s; the list says which'
                  % (len(a.firmware_missing), a.firmware_dir))
    else:
        print('  no firmware of network cards or graphics chips (%s)' % (
            '--firmware-dir none' if a.firmware_dir == 'none' else
            'the initramfs has no such drivers, or none of the families asked for'))
    if a.exchange_size:
        print('partition "%s": %d MiB for exchanging files, PC0: on the Amiga' % (EXCHANGE_NAME, a.exchange_size))
    for item in a.amiga_disk:
        print('The Amiga is given %s of the machine this stick starts%s' % (
            item, ', and may overwrite whatever is on it'
            if item.split('=', 1)[1] in a.amiga_disk_overwrite else ''))
    print('The Amiga\'s clock: time zone %s%s; the PC\'s clock chip is taken to keep %s.'
          % (zone_rule(a.timezone), '' if a.timezone else ' (this machine\'s)',
             'local time' if a.rtc == 'local' else 'UTC'))
    print('Nothing was written to any device. docs/REAL_HARDWARE.md (README.txt in a kit) says how to put it '
          'on a stick.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
