# The prebuilt stick

A stick image that can be given away as it is: nothing of Amithlon or
AmigaOS is on it. Whoever has the AmigaOS XL CD copies two files onto it,
and the PC makes everything else from them the first time the stick starts.

## For the user

1. Write `amithlon-prebuilt.img.xz` (about 280 MiB; the stick image is 2.4 GiB,
   mostly empty) to a USB stick of 4 GB or more. balenaEtcher, Raspberry Pi
   Imager, GNOME Disks and Rufus write it as it is; elsewhere
   `xz -dc amithlon-prebuilt.img.xz | dd of=/dev/sdX bs=4M` (docs/REAL_HARDWARE.md). Its first partition, `AMITHLON`, is a FAT volume that every
   computer can write to.
2. Copy onto that partition, at its top level or in `amithlon/`:
   - the CD image, under any name ending in `.iso` (`AmigaOS XL.iso`);
   - the Amithlon 1.31 update, `AmithlonUpdate131.lha`.

   Instead of the image, the CD itself can be in a drive of the PC at the
   first start. It is then copied to the stick (250 MB).
3. Start the PC from the stick. The first start takes about a minute
   longer: it says what it makes, line by line. After that the stick is
   like one made by `mkusb.py`. The CD is CD0:, the Amiga's boot disk is
   `amithlon/boot.hdf`, and PC0: holds the drawer `AmithlonSetup`. On an
   installed AmigaOS 3.9, `execute PC0:AmithlonSetup/install` installs the
   Amithlon drivers and patches, and our Warp3D, MiniGL, powerpc.library
   and ppc.library.

Without the CD the stick says what it is missing and switches the PC off
after a minute. Without the update everything but `AmithlonSetup` is made,
and it is made at the next start that finds the update.

## What the PC makes, and how it knows it is right

`/originals` (runtime/userspace/originals.c) runs at every start, before
the emulator, and makes only what is not there yet:

| made | from | checked against |
|---|---|---|
| `amithlon/payload/` (the emulator and its files) | `isolinux/bigird.gz` on the CD: gzip, then ext2 | `payload.sha256`, in the initramfs. The 52 known damaged bytes of `diskfile_haage` are set right first (extract_payload.py) |
| `amithlon/cd.iso` | the `.iso` renamed, or the drive copied | it has `isolinux/bigird.gz` |
| `amithlon/update.lha` | the update renamed | it has `AmithlonUpdate/InstallData.lha` |
| `amithlon/boot.hdf` | the payload's `diskfile_haage` | the payload digest |
| the tables of `work.hdf`, `install/ffs.rdb`, `install/pfs3.rdb` | mkdisk.py's tables, ported to C | SHA-256s that mkusb.py wrote into `amithlon/originals.list` when it made the stick |
| the FAT95 blocks of PC0: (the stick's 2nd partition, `install/exchange.fat`) | mkdisk.fat_bridge, ported | as above; written only into reserved sectors that are still zeros |
| PC0:`AmithlonSetup` | `amithlon/setup/files` (ours) and `setup.list`: each other file is a member of the update, of its `InstallData.lha`, of the CD or of its `OS3.9-Install.lha`, with its size, its SHA-256 and the edits (offset, length, new bytes, all of them ours) that mksetupcd.py makes | the size and SHA-256 of the result |

If anything does not match, nothing is written and the line says so. The
readers (gzip, ext2, ISO 9660 with Rock Ridge and Joliet, LHA -lh0- to
-lh7-, SHA-256) are in runtime/userspace/originals/, with their tests in
runtime/tests/originals/.

An installed hard disk gets `payload/`, `setup/`, `originals.list` and
`update.lha` with the rest of `amithlon/`. Its first start makes
`AmithlonSetup` on its own exchange partition.

An installed disk is updated by a newer prebuilt stick, as it was downloaded:
**Update the Amithlon on a disk of this PC** in its menu. The CD and the update
need not be on the stick, since the disk has them
([readme-inst.md](../readme-inst.md#updating)).

## Building it

In the build VM, with the payload extracted and the CD and the update at hand
(the recipe needs them, to note what the PC is to take from them):

```sh
make GL=1 PPC=1 prebuilt SETUP_OPTIONS='--iso "/path/AmigaOS XL.iso" --update /path/AmithlonUpdate131.lha'
```

Run `make wifi` first (on a host that is not x86: `CROSS=x86_64-linux-gnu-
make wifi`), or the stick has no wireless network.
`FIRMWARE=DIR` names the directory of `regulatory.db` and `regulatory.db.p7s`
(the wireless-regdb package; Debian's `-upstream` ones, as the kernel checks
their signature). Without them wireless cards keep to the channels that are
allowed everywhere.

Use `PREBUILT_OPTIONS` to pass options to mkusb.py, for example
`--grub-dir` and `--stub`. Two are needed: `--firmware-dir`, a
linux-firmware collection (Debian's `firmware-*` packages, unpacked into one
directory, will do), and `--firmware-licenses`, one file with the terms of
what goes on. That is the `copyright` file of those packages with
`wifi-build/work/out/LICENSES` after it. mkusb.py stops without them, as the
sticks up to 0.1.2 had no firmware and no wireless network, so an AMD or
NVIDIA chip was not used. The result is `build/amithlon-prebuilt.img` and
the file to give away, `build/amithlon-prebuilt.img.xz`, with its SHA-256 in
`amithlon-prebuilt.img.xz.sha256`.

PCGet, PCPut, PCDir and Speed need `vasmm68k_mot`. Its source is no longer
offered for download (its author sends it by email), but the release binaries
are: `vasmm68k_mot_linux.tar.gz` from sun.hasenbraten.de/vasm (x86-64; the
build VM runs it through qemu-user). The x86 half of the PC commands needs an
x86 gcc: on a host that is not x86, set `X86_CC=x86_64-linux-gnu-gcc
X86_LD=x86_64-linux-gnu-ld`. Without them the setup has everything else.
Before giving it away:

```sh
tests/originals/prebuilt.sh build/amithlon-prebuilt.img "/path/AmigaOS XL.iso" /path/AmithlonUpdate131.lha
python3 regress.py --machine hw --iso "/path/AmigaOS XL.iso" --update /path/AmithlonUpdate131.lha prebuilt
```

`prebuilt.sh` unpacks the stick's partitions and its initramfs. It looks
with `leakscan` for any run of 4 KB or more from the CD, the update, the
payload or the setup files made from them. Shorter runs do turn up, and are
not ours to worry about: glibc's tables, which the original `linuxrc` has
too (up to 1.7 KB); licence texts; and Amiga relocation tables of rising
numbers. `regress.py prebuilt` copies the two files onto a copy of the
stick with mtools. It starts it twice: the first start makes everything,
the second makes nothing. Both reach the Workbench.

Not on the stick: the demos and games we test with, and their libraries
and datatypes.
