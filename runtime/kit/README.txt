Amithlon on a modern PC: the stick kit
======================================

Amithlon (Haage & Partner, 2001) started a PC straight into AmigaOS, with
its 68k emulator running on a small Linux of its own. This kit runs the
original, unmodified emulator on a current Linux kernel, from a USB stick,
on PCs of today: UEFI, USB keyboards and mice, laptop keyboards and
touchpads, today's graphics, sound and network chips.

This is a test version. Please read "What to send back" below.

The kit contains nothing of Amithlon itself. You need your own Amithlon
CD ("AmigaOS XL"), as an image file. mkstick.py takes the emulator, its
ROM and the CD's small Workbench out of that image and checks every file
against payload.sha256: only the release this port was made for is
accepted.


What you need
-------------

- A Linux computer to build the stick image on, with Python 3 and these
  programs: bsdtar (libarchive), debugfs (e2fsprogs), sfdisk (util-linux),
  mkfs.vfat (dosfstools), mcopy and mmd (mtools), objcopy and objdump
  (binutils). mkstick.py says which are missing. Nothing needs root,
  except writing the stick at the end.
- An image of your Amithlon CD, such as "AmigaOS XL.iso". Make it from
  your CD with any program that reads a whole CD into a .iso file.
- A USB stick of 4 GB or more. Everything on it will be lost. A 2 GB
  stick takes the image with --exchange-size 256, which makes the
  exchange drive 256 MB instead of 1 GB.
- The PC to test: x86-64, with UEFI or an older one with a BIOS. Secure
  Boot must be switched off in its firmware setup. (With a BIOS it has only
  been seen in a virtual machine so far.)


Build the image
---------------

    python3 mkstick.py --cd "/path/to/AmigaOS XL.iso"

This writes amithlon-usb.img here, about 2 GB with the CD image on it.
It never writes to a device. Useful additions (python3 mkusb.py --help lists all):

    --wifi-ssid NAME --wifi-password TEXT --wifi-country XX
                       join this wireless network (also editable later in
                       amithlon/wifi.txt on the stick)
    --work-size 2048   a larger second Amiga disk (DH1:), in MiB
    --timezone Europe/Madrid
                       the Amiga's time zone (default: this computer's)
    --no-cd            leave the CD image off the stick


Install it on a hard disk
-------------------------

The stick's menu has "Install Amithlon on a disk of this PC". It ERASES a
whole disk of the PC, after asking, and then the PC starts Amithlon without
the stick. A CD that does the same is made with

    python3 mkstick.py --cd "/path/to/AmigaOS XL.iso" --install-cd

(needs xorriso too). It has your copy of AmigaOS on it: give it to nobody.
This is new and has only run in virtual machines. The project's
docs/HARDDISK_INSTALL.md describes it, with what to do on the Amiga then.


Write it to the stick, and only to the stick
--------------------------------------------

This is the one step that can destroy data. A wrong device name
overwrites a disk of the computer you are sitting at.

1. With the stick unplugged, run:  lsblk -o NAME,SIZE,TRAN,RM,MODEL
2. Plug it in and run it again. The stick is the new line: TRAN says
   usb, RM says 1, size and model are the stick's.
3. Use its name under /dev/disk/by-id/ that starts with usb- and does
   not end in -partN:  ls -l /dev/disk/by-id/usb-*
4. Unmount anything the desktop mounted from it, then:

    sudo dd if=amithlon-usb.img of=/dev/disk/by-id/usb-YOUR_STICK bs=4M conv=fsync status=progress
    sync

On Windows or macOS, a tool that writes raw disk images (such as
balenaEtcher or Rufus in its "DD image" mode) does the same.


Start it
--------

Choose the stick in the PC's boot menu (F12, F11, F8 or Esc at power-on,
depending on the maker), in its "UEFI" form if it is listed twice. A menu
appears for three seconds; the first entry is the normal one, the others
are for when something does not work. A few seconds later the Workbench
of the Amithlon CD appears, with the CD as CD0:.

- Ctrl with both Windows keys resets the Amiga. F12 with R does too; F12
  with K restarts the emulator.
- The Windows keys are the Amiga keys; the Menu key is Help.
- Print Screen saves a picture of the screen in amithlon/pictures.
- Switch off with a short press of the power button: the Amiga's disks and
  the log are written to the stick, and the PC switches off.
- Nothing is written to the PC's own disks. The Amiga sees none of them
  unless you name one (see the project's docs/REAL_HARDWARE.md, section 5).

The stick's first partition (AMITHLON) can be read and changed on any
computer. amithlon/options.txt there takes more start options, one per
line, explained in the file. The second partition (AMIGAXCHG) is PC0: on
the Amiga, for exchanging files.


What to send back
-----------------

After every start, whether it worked or not, the stick has
amithlon/log.txt: everything Linux, the start-up programs and the
emulator said. Please send it, with a line on what you saw and what did
not work. It names the PC's parts, and the serial numbers of its disks,
which you may blank out.

If there is no log.txt, the start did not get that far: start the menu
entry "with all kernel messages", photograph the screen when it stops
moving, and send that.

Where to send it: an issue in the project's repository,
https://github.com/m6502/amithlon/issues, one per machine. The project's docs/TESTING.md is the
longer version of this file.


Known not to work yet
---------------------

- Touch screens and pens.
- Intel graphics chips that need Intel's GuC firmware for the screen
  (some 12th-generation and later laptops) may keep the firmware's
  picture.
- NVIDIA graphics with Linux's nouveau driver, and sound through an
  NVIDIA card's HDMI, have not been tried on a real NVIDIA card yet:
  reports are very welcome. If the screen stays black, use the menu
  entry "without the graphics card's own driver".
- An LTE modem in a laptop can look like a second wired network card.
- Sound and the network in AmigaOS need the drivers that the full setup
  installs; this kit gives the CD's own small Workbench, without them.


What is in the kit
------------------

    mkstick.py           builds the stick image (this file says how)
    extract_payload.py   takes the original files out of your CD image
    payload.sha256       what those files must be
    mkusb.py, mkiso.py, mkgrub.py, mkdisk.py, mkinitramfs.py, safety.py
                         the stick builder of the project, unchanged
    build/               the Linux kernel (bzImage) and the initramfs
                         with this project's programs and drivers, but
                         without Amithlon's files
    firmware/            firmware of network cards and graphics chips,
                         from the linux-firmware collection
    grub/                GRUB, which starts the kernel
    efi/                 systemd-boot and systemd-stub, a second way for UEFI
    extra/pfs3aio        the PFS3 file system for the Amiga. This product
                         includes software developed by Michiel Pelt.
    licenses/            the licences of all of the above
    SOURCES.txt          where the source of every part is
