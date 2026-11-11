# The Amiberry stick

A stick that starts like Amithlon's, with the same kernel, start-up programs
and drivers, but runs [Amiberry](https://github.com/BlitterStudio/amiberry)
(a current UAE, GPL-3.0) in place of Amithlon's emulator. It is the free
companion of the original: what Amithlon's emulator cannot be changed to
do, a UAE can, and nothing of it but the Kickstart ROM and AmigaOS comes
from the CD.

## What runs

- The kernel, `/init` and every stage up to `/session` are Amithlon's
  (`make initramfs`). The Amiberry root goes after that initramfs in the
  same file; the kernel unpacks both, so `/supervisor` is this directory's
  `launcher.c`.
- The launcher mounts a `devtmpfs` on `/dev`, loads `evdev` (SDL reads the
  keyboard and mouse there), switches `amithlon_ps2`'s touchpad pointer on
  (SDL takes touchpads for touch screens, [INPUT](../../docs/INPUT.md)),
  and starts `amiberry -G` with the options of `amiberry.args` and those
  of what the stick has: `amithlon/work.hdf` as DH1:, the exchange
  partition (mounted by Linux) as PC0:, `amithlon/cd.iso` as CD0: (UAE
  reads the ISO itself), the network (Linux takes the address `/netinit`
  asked for, and the Amiga's programs use Linux's TCP/IP through UAE's
  `bsdsocket.library`), and the time zone. `launcher.c` has the details.
- SDL3 3.4.18 draws through KMSDRM, with Mesa: the GPU's own driver where
  Linux has one (radeonsi, iris, nouveau), otherwise llvmpipe. Amiberry
  8.4.2 plays through ALSA. Two patches: `sdl3-kmsdrm-without-udev.patch`
  (without udev, SDL's evdev code does not start, and SDL 3.4.18 then
  crashes when KMSDRM sets its VT callbacks) and
  `amiberry-bsdsocket-hostent.patch` (on Linux, Amiberry's
  `bsdsocket.library` copied a host into Amiga memory it had never
  allocated, so no name was ever found).
- The Amiga: an A1200 with a 68040 and FPU, 128 MB of Zorro III memory,
  uaegfx (UAE's Picasso96 card) with 32 MB, and Amithlon's Kickstart
  (`shape.rom`, 40.63 changed by Haage & Partner). Its disk is a copy of
  the AmigaOS 3.9 disk set up for Amithlon, changed for UAE
  (`mkamiberry.py`, `uae_disk`): Amithlon's own drivers put aside, uaegfx
  for the screen, AHI through Paula with the CD's `paula.audio`.

## Making it

```sh
make initramfs                     # Amithlon's, if not made already
pip install amitools               # xdftool, for the Amiga disk
python3 amiberry/mkamiberry.py --stick
```

This takes `disk/os39-ready.hdf` (`mkos39.py`) and `payload/` (the CD's
files), and builds in a container (podman, Arch Linux) so that every
library on the stick is built for generic x86-64: this machine's packages
may need AVX, which an Atom D2550 does not have. It writes
`build/amiberry-usb.img`; `--help` lists the rest, and options after `--`
go to `mkusb.py`.

The image holds the Kickstart ROM and AmigaOS 3.9: it is for one's own
machines, never to be given away.

## What is not there yet

[TODO](../../docs/TODO.md) has the list.
