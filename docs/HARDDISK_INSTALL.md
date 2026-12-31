# Amithlon on the PC's own hard disk

In 2001 a small DOS partition started Linux with `loadlin`, and a second
partition was the Amiga's disk. This is today's way to the same thing: a
CD **or** a USB stick starts an installer, the installer sets up a whole
disk, and from then on the PC starts AmigaOS by itself.

**State, 2026-12-29:** everything here was seen in QEMU only, with virtual
disks, on a BIOS (SeaBIOS) and on UEFI (OVMF). **Nobody has installed it on
a real PC yet.** Section 8 says what was tested.

## 1. What you need

- A PC with a 64-bit x86 processor, with a BIOS or with UEFI. Switch
  Secure Boot off.
- A disk in it of at least 4 GB that may be **erased completely**: SATA,
  IDE, NVMe or USB, with blocks of 512 bytes. Installing beside Windows or
  Linux is not possible yet. If the PC has disks you need, take them out
  or unplug them for the installation.
- The image of your AmigaOS XL CD, and a Linux computer to build on.
- One medium: a CD, a DVD, or a USB stick. Not two.

## 2. Make the install medium

After the build ([runtime/README.md](../runtime/README.md)), in `runtime/`:

```sh
python3 getpfs3.py                       # once: the PFS3 file system; without it only FFS is offered
python3 mkiso.py --iso "AmigaOS XL.iso"  # writes build/amithlon-install.iso
```

From a kit: `python3 mkstick.py --cd "AmigaOS XL.iso" --install-cd`.

The result is your AmigaOS XL CD with all its files, and beside them
`PCBOOT` (what the PC starts) and `AmithlonSetup` (the emulator patches,
sound and network for the Amiga; `--no-setup` leaves it out, and so does the
kit). `mkiso.py` says whether it fits a CD of 700 MB. The graphics chips'
firmware is the largest part; `--amdgpu-firmware none` leaves AMD's out.

**It contains your copy of AmigaOS. Do not give it to anyone.**

Burn it to a disc as an image, or write it to a USB stick as it is, with the
care of [REAL_HARDWARE](REAL_HARDWARE.md), section 3.

The stick of `mkusb.py` has the same installer in its menu. Build it with
`--iso`, or the installed disk has no `CD0:` to install AmigaOS from. Unlike
the CD image it also keeps what you change when you use Amithlon from it.

## 3. Install

Start the PC from the medium. The menu's first entries:

- **Install Amithlon on a disk of this PC**
- **Try Amithlon without installing it** (nothing is kept)

The installer uses the arrow keys, Enter, and Esc to go back:

| Screen | What it asks |
| --- | --- |
| Keyboard | The layout for typing into the installer's fields |
| Disk | Which disk. Those that cannot be used are grey, with the reason; the medium itself is never offered |
| The Amiga's disk | Prepared with FFS, prepared with PFS3, or empty for HDToolBox (section 4) |
| Size | The size of `DH0:`, if it is prepared |
| Options | Memory, time zone, screen, wireless network, and more. Everything has a value that works |
| Is this right? | What will be erased and made. **Nothing is written before you type `DELETE` here** |

Then it writes, reads everything back and compares it, and says when it is
done. Take the medium out and press Enter.

If the power fails in between, the disk does not start; install again.

What the disk then has:

| Partition | Content |
| --- | --- |
| `AMITHLONHD`, 2 GiB, FAT32 | The boot menu, Linux, the settings, the log, and a copy of the CD, which the Amiga has as `CD0:` |
| `AMIEXCHHD`, 1 GiB, FAT32 | `PC0:` on the Amiga, for exchanging files with other systems |
| `AMIGAHD`, the rest | The Amiga's hard disk. The Amiga cannot reach anything outside it but `PC0:` |
| `BIOSBOOT`, 1 MB | GRUB, for a BIOS |

## 4. The Amiga's disk: three ways

- **Prepared, FFS** (the default): `DH0:` for the system, `DH1:` for the
  rest, with FastFileSystem 45.9 stored in the partition table.
- **Prepared, PFS3**: the same with `pfs3aio` 3.1. It does not need a long
  validation after a crash. Partitions are at most 100 GiB; a larger disk
  gets `DH2:` and so on.
- **Empty, for HDToolBox**, as in 2001. You partition it on the Amiga.

## 5. Install AmigaOS 3.9

The PC now starts the CD's small Workbench from the disk.

1. *Only with the empty disk:* open a Shell and start

   ```
   SYS:Tools/HDToolBox amithlon.device
   ```

   Choose the first drive in the list (address 0, the size of the Amiga's
   part; address 1 is `PC0:`, leave it alone), "Install Drive", then
   "Partition Drive". It proposes three partitions, `QDH0:` to `QDH2:`; use
   the names you gave in what follows. Do **not** make a partition bootable
   yet. Save, exit, and restart. For partitions beyond 4 GiB store
   FastFileSystem 45 on the disk ([REAL_HARDWARE](REAL_HARDWARE.md), section 13).
2. Format, in a Shell:

   ```
   format drive DH0: name System quick ffs intl noicons     (FFS)
   format drive DH0: name System quick noicons              (PFS3)
   ```

   and the others the same way, with names of their own.
3. Start the CD's installer and choose the full installation, to `System:`:

   ```
   cd "CD0:OS-Version3.9"
   execute Installation
   ```

4. *Only with the empty disk:* make the system partition bootable in
   HDToolBox.
5. Switch off (the power button) and on again. AmigaOS 3.9 starts from
   `DH0:`. There is nothing to change over: at each start Linux looks
   whether a bootable partition has an AmigaOS (`S/Startup-Sequence`, on FFS
   or PFS3), and then leaves the CD's Workbench out.
6. For the patches, sound and network, in the new system:
   `execute CD0:AmithlonSetup/install`, then restart.

With another file system than these two, Linux cannot look. The CD's
Workbench then stays, and the partition with the higher boot priority
starts, as in 2001. "Amiga starts from: always the hard disk" in the
settings ends that.

## 6. Settings and the boot menu

The PC starts by itself: the menu waits three seconds and asks nothing.

- **Settings of this system** in the menu opens the installer's options
  screen for the installed disk.
- The same settings are text files on the first partition, in `amithlon/`:

  | File | For |
  | --- | --- |
  | `boot.cfg` | How long the menu waits, what starts by itself, the screen's resolution, options of Linux itself |
  | `options.txt` | Options of Amithlon (`amithlon.NAME=VALUE`) |
  | `wifi.txt` | The wireless network |

- `e` in the menu changes the options for one start.
- The entry **careful** uses none of these files. It is the way back if a
  setting keeps the system from starting.
- **The CD's own small Workbench** starts that in place of the installed
  AmigaOS, to repair it.

## 6a. Updating

**Update the Amithlon on a disk of this PC** in the menu of a newer CD or stick
([readme-inst.md](../readme-inst.md#updating) has the steps). `update_all()` in
`runtime/userspace/installer.c`:

1. It looks into every FAT partition of every disk and offers those with our
   files on them (`amithlon/vmlinuz`, `amithlon/initramfs.cpio.gz`, and
   `grub/grub.cfg` or `options.txt`). Names, order and number of the partitions
   do not matter, so a disk that its owner divided is found too. It shows
   the version from `amithlon/version.txt`, or from `log.txt` on disks made before
   0.1.2.
2. It compares the medium's files with the disk's and copies those that differ to
   `amithlon/update.new/`, mounts the partition anew and reads them back. Up to
   here a failure or a power cut leaves the disk as it was.
3. It renames them into place: first everything else, then the start image, the
   kernel and the UEFI program. A power cut in this moment can leave a kernel
   without its modules; the update can be done again.
4. It compares GRUB's code for the BIOS (440 bytes of block 0, and the partition
   `BIOSBOOT`) and writes it if it differs. Another boot loader is left alone:
   block 0 has to be ours and our files on partition 1, where our GRUB looks for
   them. The same goes for `EFI/BOOT/BOOTX64.EFI`. The last screen says so.

To find our files it reads the first blocks of all partitions, and mounts FAT
ones read-only. It writes only to the partition chosen and, in step 4, to GRUB's
code. It never writes the partition table.

Never replaced if they exist: `options.txt`, `boot.cfg`, `wifi.txt`, `boot.hdf`,
`update.lha`, `grub/medium.cfg`. `cd.iso` is replaced only by an install CD of
`mkiso.py`, which has a newer `AmithlonSetup` in it. If a prebuilt stick brings
new files for the setup, the file `amithlon/setup/renew` tells `/originals` to
make `PC0:AmithlonSetup` again at the next start.

An older Warp3D.library or powerpc.library on the Amiga works with the new
programs, as far as tested, until `AmithlonSetup/install` renews it.

## 7. Without the installer: a disk image

```sh
python3 mkusb.py --harddisk 60000 --iso "AmigaOS XL.iso" -o build/disk.img
```

makes the same disk as a file of that many MiB (which takes little space),
to be written with `dd` to a disk of at least that size. Space behind it
stays unused. `--amiga-fs pfs3` and `--amiga-layout hdtoolbox` choose as in
section 4.

## 8. What was tested, and what was not

All in QEMU, by `runtime/regress.py --machine hw`:

| Test | What it shows |
| --- | --- |
| `install1` to `install6` | Installing from the stick, the disc and the CD image on a stick, on BIOS and UEFI, with FFS, PFS3 and the empty disk; two other disks in the PC stay as they were; the disk starts without the medium. Installed under one kind of firmware, it also starts under the other |
| `iso` | All files of the AmigaOS XL CD are unchanged in the new image, but for its old boot catalogue; it starts the Workbench without installing |
| `os39ffs`, `os39pfs` | Format, install AmigaOS 3.9 from the disk's own `CD0:`, and a start from power-on that nobody touches, into AmigaOS 3.9. With PFS3 also `CD0:AmithlonSetup/install` |
| `hdtoolbox` | HDToolBox partitions the empty disk with its default setup; after a restart a partition is formatted and used; nothing outside the Amiga's part changes |
| `tui` | Every dialog, Esc from each, wrong words in place of `DELETE`: nothing is written |
| `installabort` | The power is cut while files are copied; installing again works |
| `update1`, `update2` | Updating from the stick and the disc, on BIOS and UEFI, a disk with other, made-up old files: the Amiga's part, `PC0:`, the partition table, the settings and another disk are byte for byte the same; the disk starts under both kinds of firmware |
| `updatebyhand` | Updating a disk divided by hand: seven partitions without our names, ours the third, the Amiga's system and programs on one, another boot loader; all outside our partition is byte for byte the same, and it starts |
| `updateabort` | The power is cut while the update copies: the old files are all in place; updating again works |
| `prebuiltupdate` | Installed from an older prebuilt stick (`--old-stick`), updated by the new one without the CD on it |
| `bootcfg` | Options from `boot.cfg` and from the settings screen; a broken file does not stop the start |
| `harddisk` | The image of section 7 |
| `bigffs`, `bigpfs` | Files more than 4 GiB from the start of an FFS partition, and on a PFS3 partition beyond 4 GiB |

**Not tested:**

- Any real PC, disk, CD drive or BIOS. Older BIOSes differ, above all in
  starting from USB. If the CD image does not start from a stick, try the
  stick of `mkusb.py`, or a disc.
- 3D on older graphics chips: the `radeon` driver was added for Radeon HD
  2000 to 6000 and has not run on a card.
- Installing AmigaOS on a disk partitioned with HDToolBox, and adding a file
  system in HDToolBox. Partitioning and formatting were tested, no more.
- A disk larger than 12 GiB.
- Disks with blocks of 4096 bytes: the installer refuses them.
