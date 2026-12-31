# Installing Amithlon on a PC's hard disk

You make one CD or USB stick, start the PC from it, and answer a few
questions. After that the PC starts AmigaOS from its own disk, without the
CD or stick and without asking anything. It is made for PCs with an old BIOS
and for PCs with UEFI.

> **So far this has only been run in QEMU, with virtual disks. Nobody has
> installed it on a real PC yet.** Use a PC and a disk with nothing on them
> that you need.

[What you need](#what-you-need) ·
[Step 1: make the CD or stick](#step-1-make-the-cd-or-stick) ·
[Step 2: install on the PC](#step-2-install-on-the-pc) ·
[Step 3: install AmigaOS](#step-3-install-amigaos) ·
[Updating](#updating) ·
[Changing settings](#changing-settings) ·
[If something goes wrong](#if-something-goes-wrong) ·
[How it works](#how-it-works)

## What you need

- **The PC:** a 64-bit Intel or AMD processor. If it has UEFI, switch
  Secure Boot off in its setup.
- **A disk in it, 4 GB or larger, that may be erased completely.** SATA, IDE,
  NVMe or USB. It cannot be shared with Windows or Linux. Disks with
  4096-byte blocks do not work; the installer says so.
- **Your own AmigaOS XL CD**, as an image file (`AmigaOS XL.iso`). Nothing of
  AmigaOS or Amithlon is in this repository.
- **A Linux computer** to make the CD or stick on.
- **One blank CD or DVD, or one USB stick.** You do not need both.

## Step 1: make the CD or stick

**1.1 Build Amithlon.** This is needed once. The programs it takes are listed in
[runtime/README.md, section 1](runtime/README.md#1-requirements).

```sh
cd runtime
python3 extract_payload.py --cd "/path/to/AmigaOS XL.iso"
make kernel
make wifi          # only if you want wireless networks
make
make initramfs
```

**1.2 Make the install image.** This also needs `xorriso`, `mtools`,
`dosfstools`, and GRUB for both kinds of PC (on Debian the packages
`grub-pc-bin` and `grub-efi-amd64-bin`, on Arch `grub`).

```sh
python3 getpfs3.py       # once: downloads the PFS3 file system
python3 mkiso.py --iso "/path/to/AmigaOS XL.iso" --update "/path/to/AmithlonUpdate131.lha"
```

The result is `build/amithlon-install.iso`. The script says whether it fits on
a 700 MB CD or needs a DVD or a stick.

- The update archive is for the Amiga's patches, sound and network. Making them
  takes a few more tools (`mksetupcd.py` in
  [section 5.5](runtime/README.md#55-what-each-script-needs)). Without the
  archive or the tools, use `--no-setup` in place of `--update ...`; then skip
  step 3.5.
- **The image contains your copy of AmigaOS. Do not give it to anyone.**

**1.3 Put it on a CD or on a stick.**

- *CD or DVD:* burn the file as a disc image, not as a file on a data disc.
- *USB stick:* everything on the stick is lost. Find its name by running
  `ls -l /dev/disk/by-id/usb-*` before and after plugging it in, then:

  ```sh
  sudo dd if=build/amithlon-install.iso of=/dev/disk/by-id/usb-YOUR_STICK bs=4M conv=fsync status=progress
  ```

  Take the name **without** `-part1` at the end. **A wrong name here erases
  another disk.** [REAL_HARDWARE, section 3](docs/REAL_HARDWARE.md#3-write-it-to-the-stick-and-only-to-the-stick)
  explains how to be sure.

## Step 2: install on the PC

1. Unplug any disks in the PC that you want to keep.
2. Start the PC from the CD or stick. Most PCs have a key for choosing what to
   start from, often F12, F11, F8 or Esc.
3. In the menu choose **Install Amithlon on a disk of this PC**. It is also what
   starts if you wait. *Try Amithlon without installing it* changes nothing on
   the PC.
4. Answer the questions. Arrow keys move, Enter chooses, Esc goes back.

   | Question | If you are not sure |
   | --- | --- |
   | Keyboard | Your keyboard, for typing in the installer |
   | Disk | Check the model and the size: **all of this disk is erased** |
   | The Amiga's disk | "Prepared, Fast File System" ([the choices](#ffs-pfs3-or-hdtoolbox)) |
   | Size of `DH0:` | Leave it as it is |
   | Options | "Continue"; you can change them later |
   | Is this right? | Read it, then type `DELETE` in capital letters |

   Until you type `DELETE`, nothing is written.
5. When it says **Finished**, take the CD or stick out and press Enter.

The PC now starts a small Workbench from its own disk. The contents of your
AmigaOS XL CD are there as `CD0:`, so you no longer need the CD.

### FFS, PFS3 or HDToolBox

| Choice | What it means |
| --- | --- |
| Prepared, FFS | The file system of AmigaOS 3.9. The partitions are made; you only format them |
| Prepared, PFS3 | The same, with a file system that needs no long check after a crash |
| Empty | You make the partitions yourself in HDToolBox, as in 2001. More work |

## Step 3: install AmigaOS

These steps are for a **prepared** disk. For an empty one, follow
[HARDDISK_INSTALL, section 5](docs/HARDDISK_INSTALL.md#5-install-amigaos-39).

1. Open a Shell.
2. Format the partitions with the lines for your choice.

   FFS:

   ```
   format drive DH0: name System quick ffs intl noicons
   format drive DH1: name Work quick ffs intl noicons
   ```

   PFS3:

   ```
   format drive DH0: name System quick noicons
   format drive DH1: name Work quick noicons
   ```

   If you gave all the space to `DH0:`, there is no `DH1:`. A large PFS3 disk
   also has `DH2:` and so on; format them the same way.
3. Start the AmigaOS installer:

   ```
   cd "CD0:OS-Version3.9"
   execute Installation
   ```

   Choose the full installation, and `System:` as the place for it.
4. Switch the PC off with its power button, then on again. **AmigaOS 3.9 now
   starts by itself, now and every time.**
5. For the patches, sound and network, open a Shell in the new system, then
   restart afterwards:

   ```
   execute CD0:AmithlonSetup/install
   ```

## Updating

A newer CD or stick of Amithlon brings an installed disk up to date. The Amiga's
partitions are not touched, and AmigaOS does not have to be installed again.

1. Make the new CD or stick, or write the new
   [prebuilt stick](docs/PREBUILT.md). The prebuilt one does not need your CD's
   files on it for this: the disk has them.
2. Start the PC from it and choose **Update the Amithlon on a disk of this PC**.
3. Choose the disk. Below the list you see which version it has. The list has every
   disk with Amithlon's files on one of its partitions. It does not matter who
   divided the disk, or how many partitions the Amiga has.
4. Read what will be replaced and what is kept, and press Enter.
5. When it says **Finished**, take the CD or stick out and press Enter.
6. The sound, network, Warp3D and PowerPC files *inside* AmigaOS are still the old
   ones, because they are in the Amiga's partitions. To renew them, open a Shell in
   AmigaOS, type the line that the updater showed you, and restart:

   ```
   execute PC0:AmithlonSetup/install        (from a prebuilt stick)
   execute CD0:AmithlonSetup/install        (from an install CD)
   ```

| Replaced | Kept |
| --- | --- |
| Linux and its drivers, the programs around the emulator, firmware, the boot menu, GRUB | All of the Amiga's partitions, `PC0:` with your files, `boot.cfg`, `options.txt`, `wifi.txt`, pictures, logs, the CD's small Workbench, the copy of your CD (an install CD replaces that one) |

After an update from a prebuilt stick, the next start makes the drawer
`PC0:AmithlonSetup` again. Do not keep files of your own in that drawer.

If the power fails during an update, do the update again.

## Changing settings

You do not have to change anything. The boot menu waits three seconds and then
starts AmigaOS.

- **On the PC:** choose **Settings of this system** in the boot menu. It has
  the Amiga's memory, time zone, screen, wireless network, the menu's waiting
  time, and extra options for Amithlon and for Linux.
- **For one start only:** press `e` in the boot menu and edit the line.
- **As text files:** they are on the disk's first partition, in `amithlon/`.

  | File | What is in it |
  | --- | --- |
  | `boot.cfg` | The menu's waiting time, what starts by itself, screen resolution, Linux options |
  | `options.txt` | Amithlon's own options, `amithlon.NAME=VALUE` |
  | `wifi.txt` | The wireless network |

## If something goes wrong

| What you see | What to do |
| --- | --- |
| The PC does not start from the stick | Switch Secure Boot off. On an older PC try a CD, or a stick made with `python3 mkusb.py --iso "/path/to/AmigaOS XL.iso"`, which has the same installer |
| Your disk is grey in the list | The reason is beside it: too small, for example |
| The PC does not start from the disk after installing | Choose the disk in the PC's own start menu or setup |
| The power failed while installing | Start from the CD or stick and install again |
| The power failed while updating | Start from the CD or stick and update again; the Amiga's partitions are safe |
| The picture is wrong or black | Try the menu entries for the screen or without the graphics driver |
| It stopped starting after you changed a setting | Choose the entry **careful**, which ignores your settings files; then correct the setting |
| The installed AmigaOS does not start | Choose the entry for the CD's own small Workbench, and repair it from there |

## How it works

In 2001 the PC started DOS from a small first partition, `loadlin` started Linux
from there, and the second partition was the Amiga's disk. The idea is the same
today, with GRUB in place of DOS and `loadlin`:

```
PC (BIOS or UEFI) -> GRUB -> Linux -> the original Amithlon emulator -> AmigaOS
```

**One disk for both kinds of PC.** The installer puts on it both GRUB for a BIOS
and GRUB for UEFI, with the same menu.

**The disk** has these partitions:

| Partition | Size | What it is for |
| --- | --- | --- |
| `AMITHLONHD` | 2 GiB | The boot menu, Linux, the settings, and the copy of your CD (`CD0:`) |
| `AMIEXCHHD` | 1 GiB | `PC0:` on the Amiga, for exchanging files with Windows, macOS or Linux |
| `AMIGAHD` | The rest | The Amiga's hard disk, with an Amiga partition table of its own inside |
| `BIOSBOOT` | 1 MB | GRUB's program for a BIOS |

The Amiga gets only its own part and `PC0:`. Nothing you do in HDToolBox can
reach the partition that the PC starts from.

**What the Amiga starts from.** At each start Linux looks whether a bootable
Amiga partition (FFS or PFS3) has an AmigaOS on it. If so, that starts. If not,
the CD's small Workbench does, so that you can install one.

**If installing is interrupted.** The part that makes the disk start is written
last, after everything was read back and compared. A half-finished disk
does not start; you install again.

**More:** [docs/HARDDISK_INSTALL.md](docs/HARDDISK_INSTALL.md) has the details,
how to make a ready disk image without the installer, and the lists of what was
tested and what was not.
