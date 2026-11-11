# This port against the original Amithlon

What this port can do that the Amithlon of 2001 could not, what is merely
the same, and what the original had that this port lacks. It is a
comparison, not a description of either: how the original worked is
section 2 of [ARCHITECTURE](ARCHITECTURE.md#2-how-the-original-worked),
how the port works is section 3, and what the port is known to do is
section 4.

**State, 2026-10-13:** written from the tree at commit `0d71025`; the
CD-ROM parts were rewritten later the same day (2026-10-12), when the
port began to pass on every SCSI command as the original did, and the
parts about real hardware on 2026-10-13, after the first start on a real
PC. On the tree of that day `runtime/regress.py` passed 25 of its 26 tests on
the default virtual machine (`scale` has nothing to do there) and 24 on
the `hw` machine, with `usb` and `os39` skipped there by design; with the
three tests of wireless networks, added later that day, 28 of 29 and 27
of 29 have passed, though not in a single run: the host was busy, and
five tests that failed in the full runs passed when repeated
([REAL_HARDWARE, section 6](REAL_HARDWARE.md#6-what-was-tested-and-where)).
The disk parts were rewritten on 2026-10-14, when disks of the machine and
the exchange of files were added, with four more tests. With `clock`
that makes 34; in one run on the tree of that day (`38fd7b6`) 33 passed
on the default machine and 31 on the `hw` machine, where `wifi` failed on
a garbled log line and passed when repeated.
The two sides of the comparison are not known equally well. **The original
ran on real PCs for years; this port has run in QEMU, and once, for some
minutes, on one real PC**: a Lenovo laptop, started by the owner on
2026-10-13 ([REAL_HARDWARE, section
11](REAL_HARDWARE.md#11-the-first-real-start-a-lenovo-laptop-2026-10-13)).
It started from the stick; sound, a USB keyboard and mouse, the screen
modes and the clock worked; the laptop's own keyboard, its touchpad and
its power button did nothing, and it had no network card the port could
use. What is marked *real* below is from that start. Every other "more"
in the port's column is a capability seen in a virtual machine, not a
track record, and that includes everything done about those failures.

The short version:

- **More than the original:** it runs on an unpatched current kernel, on
  machines with several processor cores, with USB keyboards and mice, from
  a USB stick on UEFI firmware, with the sound and network hardware of
  current PCs, with a network address taken from the network, and with a
  provision for processors faster than the emulator can be told. It comes
  with tools the original never had: a test that boots and uses the
  machine, a scripted installation of AmigaOS 3.9, one setup CD.
- **Less than the original:** no accelerated graphics drivers, no real
  disks or partitions, no floppy, no serial or parallel ports, no BIOS
  boot, and none of the direct Amiga drivers except one network driver
  has been run. Sound was "not clean" by the owner's ear in QEMU, and
  "perfect" on the one real sound card it has played on. The
  CD-ROM drive takes every command again, as in the original, but no
  audio CD has been played and no disc written: there was no drive to try
  it on.
- **The same:** everything the emulator does itself, because it is the
  same file, byte for byte.

## How statements are marked

The scheme of [ARCHITECTURE](ARCHITECTURE.md) is used, with one mark
added for this document's needs:

| Mark | Meaning |
| --- | --- |
| *ran* | Booted and observed by an agent that built the port, in QEMU. |
| *real* | Seen by the owner on the one real PC, a Lenovo laptop, in the one start of 2026-10-13, or read from that start's log. |
| *test* `name` | Repeated by that test of `runtime/regress.py` at every run. |
| *read* | Taken from text that can be checked. For the original the sources are named below and cited by their short name. |
| *Codex* | From the documents of the earlier investigation, not verified again. |
| *general* | General knowledge, not checked against anything in this repository. |
| *vendor* | A claim the makers printed about their own product. It was read (the file is named), and it was not tested by anyone here. |

**What "the original" means.** Three things carry the name, and the
columns below say which is meant:

| Short name | What | When |
| --- | --- | --- |
| **1.0** | Amithlon as on the AmigaOS XL CD: kernel 2.4.12-ac1, the emulator, the drivers the AmigaOS 3.9 installation brings | October 2001 |
| **updated** | The same emulator with Bernd Meyer's "updated kernel" (2.4.19-pre4) and his contribution packs, collected in the Amithlon update 1.31: Linux modules loaded from AmigaOS, the generic sound, network and serial drivers, the newer graphics driver, the patches | 2002-2003 |
| **community** | Later kernels by users ("Kernel 3" on 2.4.19-pre4, "Kernel 4" on 2.4.37.9 of 2010) with their driver collections, and Amiga-side software of others that ran on Amithlon | to 2010 and after |

This port runs the emulator of **1.0** with the Amiga-side drivers and
patches of **updated**.

**Sources for the original**, all read for this document on 2026-10-12.
Paths under `sources/imported/`, `sources/downloads/` and `AmigaOS XL/`
are not in git ([ARCHITECTURE, section 6](ARCHITECTURE.md#6-finding-your-way-around)).

| Short name | File | What it is evidence for |
| --- | --- | --- |
| *config 2001* | `.config` of `sources/imported/linux_src/linux-2.4.12ac1-amithlon/` | What the kernel of 1.0 was built with. The tree is the archive `AMIthlon/Extras/linux_src.tar.bz2` of the CD (same SHA-256 as `sources/downloads/linux_src.tar.bz2`, compared). The file is dated 17 October 2001 and its build counter stands at 363; the CD's kernel says `2.4.12-ac1 ... #365 Wed Oct 17 12:37:35 EST 2001` (strings of the unpacked `emubox.gz`, `sources/imported/qemu-boot-media/kernel-uncompressed.bin`), and that binary holds the messages of the same framebuffer, IDE and SCSI drivers. Two builds lie between the two, so identity of every option is likely, not proven. |
| *config 2002* | `.config` of `sources/imported/new_kernel_src/new_kernel_src/` (2.4.19-pre4) | The updated kernel. |
| *config K4* | `.config` of `sources/imported/kernel4-release/linux-2.4.37.9-amithlon/` | Kernel 4. |
| *CD Readme* | `AMIthlon/Readme.txt` on the CD (copy: `sources/imported/guest-contract/iso/Readme.txt`) | Keys, `amithlon.device`. |
| *boot menu* | `isolinux/isolinux.cfg` on the CD (copy: `evidence/amigaos-xl/isolinux.cfg`) | How the CD started the kernel. |
| *product page*, *FAQ* | `AmigaOS XL/product-amithlon-main-e.html` and `product-faq-main-e.html` on the CD | The vendor's list of features. Marked *vendor*. |
| *update readmes* | `sources/imported/guest-contract/update/data/InstallData/readme/` (`README.gfx`, `.sound`, `.network`, `.serial`, `.insmod`, `.msdos`, `.utilities`, `.mousepatch`, `.contrib1` to `.contrib3b`, `AOSXL_Update.Readme`) | What the updates added, in their author's words. |
| *pci_modules* | `sources/imported/amigaos-xl-bootpartition/pci_modules` | The Linux modules of the contribution pack, by name. |
| *Drivers4* | `sources/imported/Drivers4/Drivers4/` (readme and 127 files) | The modules that go with Kernel 4. |
| *guide* | `evidence/AmithlonInstallGuide2016-Pt1.txt`, `AmigaOS XL/Automated Installer/Readme.txt` | How users installed and ran it, as late as 2016. |
| *emulator* | Strings and disassembly of `runtime/payload/linuxrc` | What the emulator itself looks for. |
| *kernel patch* | [KERNEL_DELTA](KERNEL_DELTA.md), [ARCHAEOLOGY](ARCHAEOLOGY.md) (Codex) | What the published patch changes. |

## Summary

"Compared" is the port against the original: **more**, **same**,
**less**, or **other** where the two do different things that do not
order. The last column is about the port's side only.

| Area | Original Amithlon | This port | Compared | How well the port's side is verified |
| --- | --- | --- | --- | --- |
| [Kernel](#the-kernel-underneath) | Linux 2.4.12-ac1, 32-bit, with the Amithlon patch; later 2.4.19-pre4 and 2.4.37.9, each patched again | Linux 7.2.7, 64-bit, from kernel.org, unpatched; the private interface comes from five modules and a supervisor program | more | *ran*, every test; one kernel version, one compiler |
| [Starting the machine](#starting-the-machine) | BIOS: from the CD (isolinux), or from a DOS partition with `loadlin` | UEFI: from a USB stick; or QEMU hands the kernel over. No BIOS boot, no CD boot | other | *ran* in QEMU with OVMF firmware; *real*: one laptop's firmware started the stick |
| [Processor cores](#processors) | One. The kernel was built for one processor | Runs on a multiprocessor kernel; the emulator stays on one core, Linux uses the others | more | *ran* with 1, 2 and 4 virtual CPUs; *real*: one start on a processor with 12 |
| [Counter faster than 4.29 GHz](#processors) | Amiga clock and timers run several times too fast | The emulator is shown the counter at half its rate | more | *test* `counter`, with the scaling forced on a 3 GHz counter. **Never run on a counter above the limit** |
| Time of day | Linux ran on local time, read from a clock chip kept on local time; no time zones. Setting the Amiga's clock set Linux's and the chip | Linux and the chip on UTC (or the chip on local time, by an option); the Amiga is given local time by the zone's rule, summer time included. Setting the Amiga's clock lasts until the PC is switched off and leaves the chip alone | other | *test* `clock`, in QEMU. **Not yet on a real PC** |
| An idle Amiga | The emulator sleeps until the next interrupt | The same, since 2026-10-13 (until then it was told not to, and took a whole processor) | same | *ran* in QEMU, measured ([MULTI_CPU](MULTI_CPU.md#an-idle-amiga)). **Not yet on a real PC** |
| [JIT faults on newer processors](#processors) | Cured by `patch1_p4.o` of the contribution packs, installed by hand | The same patch, installed by the setup CD | same | *test* `net`, `os39` |
| [Memory](#memory) | Physical RAM handed over by a patched kernel at boot; "about 1 Gigabyte" at most (*vendor*) | The same identity for fast memory, from a stock kernel: reserved on the command line or allocated at start; 256 MiB by default on a real machine, 1024 at most | same | *ran* both ways, in QEMU |
| [Display](#display) | Native framebuffer drivers with hardware acceleration for nVidia and Matrox; any other card through VESA at one resolution chosen at boot (later: switchable) | Any card the firmware can show a picture on; the monitor's own resolution as an Amiga mode (up to 3840x2400) beside the old six, in 8, 16 and 32 bits; smaller screens enlarged to fill the monitor. No acceleration at all | other | *test* `display`, `native`, `scale` (QEMU's card and the `hw` machine); one real laptop, before the monitor's own resolution was offered |
| [Keyboard and mouse](#keyboard-and-mouse) | PS/2 keyboard and mouse only; serial mice through an Amiga driver | PS/2 as before, and USB keyboards and mice through a PS/2 controller made in software; a laptop's touchpad as a mouse; the keys for volume, screen brightness and keyboard light act on the PC | more | *test* `typing`, `usb`, `laptop`, `touchpad`, `keys` (the volume keys only), and every test on the `hw` machine. *Real*: a USB keyboard and a wireless mouse worked. **A laptop's own PS/2 keyboard gave no keys** (cause unknown; works in QEMU), and no real touchpad has worked |
| [Lost keystrokes](#keyboard-and-mouse) | Not seen on the machines of 2001 (the emulator has room for one key) | Keyboard bytes are kept apart by the modules | same | *test* `typing`; still lost when the virtual machine is starved |
| [Sound](#sound) | 1.0: Amiga drivers for two chips (SB128, AC97 on VIA). Updated: any card with a Linux module, 23 of them, loaded by hand | The updated route on current hardware: HD Audio, USB sound, AC97; the output chosen and switched on automatically; a volume option | more | *test* `sound`, `hda`, `usbsound`, on QEMU's emulated cards. "Not clean" by ear in QEMU. *Real*: "perfect" on one laptop's Realtek codec, the only real card so far |
| [Network](#network) | 1.0: NE2000 PCI cards. Updated: any card with a Linux module, 26 of them. Address typed into the Amiga's TCP/IP stack | The same two routes with current drivers, USB network adapters among them, also plugged in while the Amiga runs; wireless networks (WPA2, WPA3) through the same route; the address from DHCP, asked for by the Linux side, or from the command line | more | *test* `net`, `static`, `nodhcp`, `usbnet`, `wifi`, `wifibad`, `wificable`, `pci`. QEMU's `e1000`/`e1000e`, USB adapter, NE2000 and DHCP server, and radios made of software. *Real*: one USB adapter on one router, once. **No real wireless card** |
| [Amiga drivers on PCI cards](#amiga-drivers-on-pci-cards) | The product's way of driving hardware: any card, any interrupt line, all card memory in reach | The same interface from a module; restricted on purpose and by the address space of machines with much RAM | less | *test* `pci`: one real driver (`powerne2k.device`) and a test card, in QEMU |
| [Hard disks](#disks-cd-rom-and-other-drives) | Real IDE, SCSI and (Kernel 4) SATA disks, Amiga disks moved over from an Amiga, partitions of type 0x76, FAT partitions | Image files; and any disk or single partition on SATA, NVMe or USB that is named for it, also read-only. No other disk of the machine is touched. One FAT volume for exchange | same, safer | *test* `disks`, `realdisk`, `bigdisk`, `exchange`; no real disk yet |
| [CD-ROM](#disks-cd-rom-and-other-drives) | The drive as a SCSI device with every command: data, audio, burning (*vendor*) | The same: every command with its data in either direction, except seven kinds that could harm a drive (firmware download and the like), which are refused and logged. Also an ISO file presented as a drive | same by design; audio and burning never run | *test* `cd`, `cdcmd`, `cdusb`, `cdstrict`, on QEMU's drives, which have no audio and no writer. ISO as a drive *ran* on the `hw` machine. Several drives at once, each its own unit, one plugged in later included (*test* `cdmulti`). **No real drive** |
| [Floppy, ZIP, scanners](#disks-cd-rom-and-other-drives) | Floppy driver in the kernel and in the emulator; ZIP by patch; scanners through SCSI (*vendor*) | None | less | not there |
| [Serial and parallel ports](#ports-and-other-hardware) | Amiga drivers for both, and a generic serial driver | None can work: their interrupts are not passed on | less | *read* |
| [USB devices for AmigaOS](#ports-and-other-hardware) | 1.0: none. Community: the Poseidon stack with an Amithlon controller driver | USB is Linux's, for keyboard, mouse, sound and the boot stick. AmigaOS sees no USB | other | *ran* for the Linux side only |
| [Amiga resets](#resets-and-switching-off) | Reset inside the running emulator | The same, after three fixes | same | *test* `reset` |
| [Switching off](#resets-and-switching-off) | The power switch; with the update, `reboot` and `reboot powerdown` from the Amiga, which cut the power or restart at once | The power button ends the session in good order: AmigaOS gets two seconds, then the disks are written and the medium unmounted. The same two commands, ending the same way | more | *test* `power`, in QEMU. *Real*: the button did nothing on the one laptop, before any of this existed; not tried since |
| [Emulator patches](#patches-and-setup) | Twelve, copied by hand or by the update's installer | Nine of the twelve, by one script | same | *test* `os39`, `net` |
| [Tooling](#tooling-the-original-never-had) | An installer script for the update; test programs with source | Regression test, scripted OS 3.9 installation, setup CD, stick builder, disk maker, a script that acts as the user | more | used at every run |

## The kernel underneath

**Original.** A Linux 2.4 kernel with the Amithlon patch built in. The
patch is the product's foundation: it sets RAM aside for the emulator at
boot, moves every PCI card's memory into a window a 32-bit process can
map, puts the process's own mappings high, adds the fast page fault and
adds `/dev/irqN` with its timer, interrupt and PCI services
(*kernel patch*; [ARCHITECTURE 2.3](ARCHITECTURE.md#23-the-private-kernel-interface)).
Only the kernel source was published. The patch had to be carried forward
by hand to each new kernel: 2.4.12-ac1 (1.0), 2.4.19-pre4 (updated and
Kernel 3), 2.4.37.9 (Kernel 4, 2010), where it touches 129 files (*Codex*,
[ARCHAEOLOGY](ARCHAEOLOGY.md)). It never left the 2.4 series.

The kernel of 1.0 was small in a way that is easy to forget (*config
2001*): no networking at all (`CONFIG_NET` off), no sound, no USB, no
serial driver, no input layer, no CD-ROM block driver and no ISO 9660
file system (a CD-ROM drive was reached through `ide-scsi` and the SCSI
generic driver), one processor, no high memory. It had disk controllers
(IDE with six chipset drivers, thirty SCSI host adapter drivers, the
floppy) and eight framebuffer drivers. Everything else was the Amiga's
business. The updated kernel added loadable network, sound and serial
drivers and the packet socket (*config 2002*), still without a TCP/IP
stack of its own (`CONFIG_INET` off in all three configurations).

**This port.** Linux 7.2.7 from kernel.org, checked against a pinned
SHA-256 and built with a configuration of 209 options that gives a reason
for each (*read*: `runtime/kernel-build/`; *ran*). **Nothing of the old
patch is ported.** Where each kernel-side function of the original went:

| Function of the patched kernel | Here | Where |
| --- | --- | --- |
| RAM set aside at boot (`leavepages=`), reported through `/dev/irq31` | A stock `memmap=` reservation, or memory allocated when the module loads | module `amithlon_compat` |
| The emulator maps that RAM from `/dev/mem` | Redirected to a device of the module, because a modern `/dev/mem` refuses RAM | supervisor, `amithlon_compat` |
| Timer signal at a counter value | A kernel high-resolution timer | `amithlon_compat` |
| Fast page fault, in the kernel's fault handler | An ftrace hook on one internal function | `amithlon_compat` |
| Keyboard and mouse interrupts as signals | The same protocol | module `amithlon_input_irq`, or `amithlon_ps2` |
| PCI commands, card interrupts, `/dev/amipci`, cards moved into the window | The same commands; only cards without a Linux driver are moved | module `amithlon_pci` |
| Framebuffer drivers changed for Picasso96 | Every request on `/dev/fb0` answered in user space | supervisor and its presenter |
| `sg` and `ide-scsi` changed for the emulator's CD access | A front device and a bridge program | module `amithlon_sg_front`, `cdbridge` |
| Old 32-bit behaviour the emulator relies on | Individual system calls adjusted from outside | supervisor |

Details: [ARCHITECTURE 3.2](ARCHITECTURE.md#32-the-pieces).

**What that buys.** The drivers of a current kernel, which is where most
of the rows above come from. **What it costs.** The fast page fault and
the scaled counter hang on internal functions of one kernel version
(*read*; it works on 7.2.7 as built here and as built by one distribution,
*ran*). Another version has to be checked before it is used; the original's
patch had the same problem in a heavier form. And the supervisor stops the
emulator at chosen system calls, which the original never did. No
measurement compares the speed of the two; the documents of this port
hold none.

## Starting the machine

**Original** (*boot menu*, *guide*, *CD Readme*). The CD boots through
isolinux, on BIOS firmware, with a default and nine named entries that
differ in the VESA mode, the log level and the RAM disk. An installed
machine started the same kernel from a small DOS partition with
`loadlin`; a FreeDOS boot floppy of the community set that up (*guide*).
UEFI did not exist on PCs (*general*).

**This port** (*read*: `runtime/mkusb.py`, `runtime/boot.py`; *ran*).
`mkusb.py` builds the image of a USB stick with an EFI system partition,
a boot manager, the kernel and the initramfs; the kernel command line is a
text file on it. In a virtual machine QEMU hands the kernel over directly,
and the Workbench is there about four seconds after power-on under KVM.

- More: starts on machines that have no BIOS compatibility, which is
  current PCs (*general*); nothing is installed on the machine and its
  disks are not opened ([REAL_HARDWARE](REAL_HARDWARE.md), section 5).
- Less: **no BIOS boot**, and the system cannot be started from a CD.
- Not an improvement, though it may look like one: the original also
  boots in QEMU. Codex booted the original kernel and emulator from the CD
  image under QEMU with BIOS firmware, to a Workbench with a working mouse
  and Shell and without a usable `CD0:` (*Codex*,
  [HISTORICAL_BOOT](HISTORICAL_BOOT.md)).
- Verified: started by OVMF, QEMU's UEFI firmware, from the stick image as
  a USB device (*ran*; `regress.py --machine hw`), and by the firmware of
  one Lenovo laptop from a real stick (*real*). No other real firmware.

## Processors

**One processor, then and now.** All three original kernels were built
without multiprocessor support (`CONFIG_SMP` off in *config 2001*, *2002*
and *K4*), so a second core, where a later PC had one, stood idle. The
emulator itself is written for one processor (*read*: disassembly,
[MULTI_CPU](MULTI_CPU.md)). Here the kernel is a multiprocessor kernel:
the emulator and its threads are confined to one core, and the presenter,
the CD-ROM bridge, sound, network and Linux's own work run on the others
(*ran* with 1, 2 and 4 virtual CPUs). The Amiga still has exactly one
core's worth of processor. What a real machine's counters can get wrong
is the last section of [MULTI_CPU](MULTI_CPU.md). One has been tried, and
it had exactly that fault: its firmware had left the counters of its
cores far out of step, and Linux stopped using the counter as its own
clock. The Amiga's clock, which lives on one core, was exact over five
minutes by stopwatch (*real*).

**The 4.29 GHz limit.** The emulator takes the rate of the processor's
time-stamp counter over in hertz, in 32 bits (*read*: disassembly). No PC
of its time was near that (*general*). On a current desktop processor
above it, the original would run the Amiga's clock and timers several
times too fast, and nothing in the original can change that. This port
shows the emulator the counter shifted right by one bit on such a
machine, and scales everything that ties the counter to real time
([CPU_FREQUENCY_LIMIT](CPU_FREQUENCY_LIMIT.md)). Verified with the
scaling forced on a 3 GHz counter: the Amiga's clock keeps time and the
tests pass (*test* `counter`). **No counter above the limit was to be
had, real or virtual, so the case this is for has never run.**

**Faults of the JIT on newer processors.** The emulator of 2001 computes
some results wrongly on the Pentium 4 and everything after it; the
original's own cure is `patch1_p4.o` from the second contribution pack
(*update readmes*: `README.contrib2`, "P4s may exhibit strange behaviour
(like checksum errors)"). The port uses that patch unchanged, and adds
nothing of its own. It is the same on both sides; what differs is that
the setup CD installs it without being asked, because on this port the
network does not work without it (*test* `net`;
[SETUP_AND_PATCHES](SETUP_AND_PATCHES.md)).

**Which processors.** The vendor asked for a Pentium II or Athlon of 500
MHz or more (*vendor*: *FAQ* 7). The port needs a 64-bit x86 processor
(*read*: the kernel configuration). A PC old enough for the original and
too old for the port exists; nobody here has one in mind.

## Memory

The central idea is the same on both sides: Amiga fast memory is PC RAM
at its own physical address
([ARCHITECTURE 2.2](ARCHITECTURE.md#22-memory-amiga-addresses-are-pc-addresses)).

**Original.** The patched kernel kept `leavepages=` pages for Linux
(7,400 pages, 29 MB, on the CD's boot line; *boot menu*) and reported the
rest to the emulator. "The CPU-emulation needs about 16-32 MB memory; the
rest is available to the AmigaOS directly. A maximum of about 1 Gigabyte
of RAM can be used" (*vendor*: *FAQ* 21). The kernels were built without
high memory (*config 2001*, *2002*, *K4*), which caps what such a kernel
manages at a little under 1 GB (*general*).

**This port** ([ARCHITECTURE 3.3](ARCHITECTURE.md#33-memory); *ran* both
ways). In the default virtual machine the ranges are reserved on the
kernel command line and the pool is 64 MiB, a setting of the test
machine. On a real machine nothing can be reserved beforehand, so the
module takes physically contiguous memory when it loads: 256 MiB by
default, between 32 and 1024 with `amithlon.pool=`, halved until a block
is found.

- More: no kernel patch; works on a machine whose memory map is not known
  beforehand; RAM above the window for PCI cards no longer breaks the
  emulator's mappings (`boot.py --memory 4096`, *ran*).
- Not more: the Amiga gets no more memory than before. 1024 MiB is the
  ceiling here and about 1 GB was the ceiling there.
- Less, in one corner: with allocated memory the Amiga's first 16 MiB are
  not at their own physical addresses, so DMA by an Amiga driver into chip
  memory or the low bank would go wrong. With the original it went right.
  No driver that does this was run on either.
- Not tried: a pool larger than 512 MiB (256 and 512 *ran*, on the `hw`
  machine); a real machine, where a contiguous block may be harder to
  find than in a fresh virtual one.

## Display

This is the area where the two differ most, and where the original was
better at what it did.

**Original.**

- *Native drivers.* The kernel of 1.0 has eight framebuffer drivers built
  in: nVidia (`rivafb`), Matrox, ATI Mach64, Rage 128 and Radeon, Cirrus,
  SiS and VESA (*config 2001*; the messages of all eight are in the CD's
  kernel). "Picasso96 nVIDIA and Matrox drivers with Hardware
  acceleration" (*vendor*: *product page*); "With their own Picasso96
  drivers, all resolutions and colour depths offered by the card can be
  used" (*vendor*: *FAQ* 1). The published patch has the commands behind
  that: fills, copies, lines, template blits and a hardware pointer in the
  nVidia driver, fills and copies in the Matrox driver, and in the tree of
  2.4.37.9 also fills, copies and lines for Radeon and copies for 3dfx
  (*Codex*, [KERNEL_DELTA](KERNEL_DELTA.md)). The newer `powerfb.card`
  of the third contribution pack added "better block blits on both, line
  drawing on nVidia" and several monitors and cards for Matrox (*update
  readmes*: `README.gfx`).
- *VESA for everything else.* One resolution, chosen at boot with `vga=`
  on the kernel command line; the CD's menu offers 640x480, 800x600,
  1024x768 and 1280x1024, each in 256 colours (*boot menu*; *FAQ* 1 names
  the first three). The newer driver with `vesa.elf` then switched
  resolution and depth at run time "on most cards supported only through
  the VESA driver", through the card's VESA BIOS, with the updated kernel
  (*update readmes*: `README.contrib3`, `README.gfx`).

**This port** ([ARCHITECTURE 3.4](ARCHITECTURE.md#34-display-and-screen-modes)).
The emulator's Picasso96 driver draws into 64 MB of ordinary memory that
the supervisor passes off as a framebuffer; a separate process copies the
changed rows to the real display about thirty times a second, through the
kernel's mode-setting interface. On QEMU's card a change of Amiga screen
mode is a real change of video mode. On a machine started by UEFI the
screen keeps the firmware's resolution; the supervisor adds that
resolution to the emulator's table of screen modes, and a smaller Amiga
screen is enlarged until it reaches the screen's edge.

- More: **any graphics card works that the firmware can show a picture
  on**, with no driver for it, and the Amiga gets the emulator's six
  resolutions that fit the screen in 8, 16 and 32 bits, switchable while
  it runs. The original gave an unsupported card one mode in 256 colours
  until the third contribution pack.
- More: **the monitor's own resolution, whatever it is.** The emulator's
  table of modes ends at 1280x1024 (*read*; what the newer driver's
  `vesa.elf` took from a card's BIOS beyond that was not looked at). Here
  the panel's
  resolution is put into the table when the emulator starts (1920x1200,
  2560x1600, 3840x2160; up to 3840x2400), with its half, third and
  quarter, which are shown enlarged by exactly that factor (*test*
  `native`; 3840x2160 in 32 bits *ran* once on QEMU's card).
- Different: **a smaller screen fills the monitor.** The original
  switched the card to 640x480 and the monitor or the panel's own scaler
  made of it what it did. Here the card stays in the panel's resolution
  and the picture is enlarged to the panel's height or width, by a filter that
  keeps pixels sharp and of even weight where the factor is not whole, or
  by a whole factor only, or stretched, as a boot option says (*test*
  `scale`).
- Less: **no hardware acceleration of any kind.** None of the drawing
  commands of the patched drivers is offered (*read*:
  `runtime/userspace/supervisor/framebuffer.h` answers the six standard
  framebuffer requests and no others), so Picasso96 draws everything in
  software, and every changed row is copied once more. The monitor is
  never switched to another video mode on a real machine: a mode larger
  than the firmware's is refused, a smaller one is enlarged by the
  processor. No second monitor, where the newer Matrox driver had several.
  There is no native graphics driver in the image.
- Measured: 30 frames a second at 640x480 and 27 to 30 at 800x600 in 16
  bits, in QEMU (*ran*). Larger and 32-bit screens were not measured, and
  nothing was measured against the original.
- Verified: switching and saving modes (*test* `display`, and by the
  owner at the keyboard); the enlarged picture on the `hw` machine
  (*ran*). On one laptop's own panel, 1920x1200 through the firmware's
  picture, every mode that was offered worked, 1024x768 in 32 bits among
  them, and several videos played at once without slowing down (*real*).
  No other graphics card, no external monitor.

## Keyboard and mouse

**Original.** The emulator drives the PC's PS/2 controller itself, with
`in` and `out` on ports `0x60` and `0x64`, and knows no other input
hardware (*read*: disassembly; [INPUT](INPUT.md)). The kernel has no
input layer and no USB (*config 2001*, *2002*, *K4*). On a machine
without that controller the emulator hangs before the Amiga starts
(*read*: disassembly). A USB keyboard worked where the BIOS imitated a
PS/2 one (*general*).
"Direct support for PS2 mice with up to 5 keys and 2 wheels" and for
serial mice (*vendor*: *product page*); the wheel and the extra buttons
came with the mouse patch (*update readmes*: `README.mousepatch`).

**This port.** Two ways ([INPUT](INPUT.md)). The default in the virtual
machine is the original arrangement. With `amithlon.input=bridge` Linux
drives every keyboard and mouse with its own drivers, and the module
`amithlon_ps2` gives the emulator a PS/2 controller, keyboard and
five-button wheel mouse that exist only in software.

- More: **USB keyboards and mice, and machines with no PS/2 controller
  at all**, which the original cannot start on. Anything else Linux's
  input layer drives as a keyboard or a relative pointer comes with it
  (*read*). **A laptop's touchpad**, which reports the places of fingers
  and which no PS/2 driver could ever have served, is turned into the
  emulator's mouse: movement, taps, the wheel with two fingers (*test*
  `touchpad`, on QEMU's touch surface; the kernel drivers a real
  touchpad needs are in the image and have never run).
- Same: the wheel, extra buttons and Caps Lock still come from Amithlon's
  own `patch3_mouse.o`. The wheel and the extra buttons were never tried
  here.
- Less: serial mice (no serial ports, below). Tablets do not work
  through the bridge; a touch screen only as a touchpad.
- Verified: *test* `typing` (PS/2), `usb` (USB devices with QEMU's PS/2
  controller removed), `laptop` (QEMU's PS/2 devices with Linux's drivers
  in charge of them), and every test on the `hw` machine, which has
  nothing but USB input. On the one real machine a USB keyboard and the
  receiver of a wireless mouse, plugged in while the Amiga ran, worked
  "perfectly" (*real*).
- **Worse than the original on the one real machine, as things stood
  then:** the laptop's own keyboard, a PS/2 keyboard that the original
  would have driven directly, gave the Amiga no keys through the bridge
  (*real*). Linux had found the keyboard and the bridge had taken it;
  why nothing arrived is not known, and the arrangement works in QEMU.
  The stick now has an entry that drives such a keyboard the original's
  way. The laptop's touchpad did nothing either, which the original
  could not have helped.

**Lost keystrokes** are a fault of the emulator that this port had to
work round, not an improvement on a working original. The emulator has
room for one key; a real PS/2 keyboard is slow enough that 2001 never
noticed (*read*: disassembly; *general* for the keyboard's speed). In a
virtual machine keys were lost often enough to break scripted sessions.
The modules now hold a keyboard byte back until the emulator has run for
2 ms since the previous one (*test* `typing`). Keys are still lost when
the virtual machine is starved of processor time.

## Sound

**Original.**

- *1.0:* 68k AHI drivers that program one chip each through Amithlon's
  PCI services: "AHI drivers for Soundblaster PCI 128 and common onboard
  AC97 Codecs" (*vendor*: *product page*); the files are `sb128.audio`
  and `viaac97.audio` (*read*: the installed system,
  [SOUND](SOUND.md)). The kernel had no sound support at all (*config
  2001*).
- *Updated:* `amithlon.audio`, which plays through whatever card a Linux
  module drives (*update readmes*: `README.sound`, `README.contrib3b`).
  The modules are **ALSA drivers with ALSA's OSS emulation**, "compiled
  from ALSA sources": the sound entries of *pci_modules* load
  `snd-pcm-oss.o` and `snd-mixer-oss.o` beside the card's driver. There are 23 card
  drivers in it, for the PCI sound chips of the time (Ensoniq, Sound
  Blaster Live, Intel and VIA AC97, Yamaha, Trident, C-Media, ESS and
  others). The user loaded them from the startup-sequence with
  `pciinsmod`. Kernel 4 added more of the same kind (*Drivers4*). None of
  them drives HD Audio or a USB sound device (*read*: the file names in
  *pci_modules* and *Drivers4*).
- The readme's own caveats: mono modes "might or might not work", the
  volume scales "might not match reality".

**This port** ([SOUND](SOUND.md)). The updated route, unchanged on the
Amiga side: the same `amithlon.audio` and `amithlon.elf`, on the same
kind of Linux interface, ALSA's OSS emulation. What is new is underneath
and around it.

- More: drivers for **HD Audio** with the codecs of current mainboards
  and laptops, **USB sound devices**, and AC97; nothing to load by hand.
  A boot stage that **chooses one output** among the several a current
  machine has, switches its mixer on (ALSA starts every control of a
  card muted; Amithlon's driver only sets a volume), and says what it did
  in the log. `amithlon.sound=` to overrule the choice,
  `amithlon.volume=` to set a volume the driver cannot undo. A card that
  cannot record plays (the driver gave up on such cards). Sounds play to
  their end.
- Less: the two direct drivers of 1.0 were never tried here. No sound
  over HDMI or DisplayPort, none from the amplifier chips of some recent
  laptops ([REAL_HARDWARE](REAL_HARDWARE.md), section 9). Only the first
  of the driver's four cards.
- Verified: a tone arrives at the right frequencies on the right channels
  on QEMU's AC97, HD Audio and USB sound device (*test* `sound`, `hda`,
  `usbsound`); a 30 s test signal comes back sample for sample except for
  its first milliseconds and its end (*ran*). All of that on QEMU's
  emulated cards. **One real sound card has played:** the Realtek ALC257
  of a laptop, through its speakers, chosen and switched on by the boot
  stage; the owner's word for it is "perfect", with MP3 playback and with
  several videos at once (*real*, one start, by ear; nothing was measured).
- **The owner's verdict was that the sound is "not clean" in QEMU**, after
  the quality work. The measurements account for part of it
  ([SOUND](SOUND.md)); whether the rest was QEMU or this port could only be
  settled on real hardware, and on the one real card it was not heard. How clean the original sounded on its
  hardware is not known here.

## Network

**Original.**

- *1.0:* `powerne2k.device`, an Amiga driver for NE2000-compatible PCI
  cards; "more network drivers in preparation" (*vendor*: *product page*,
  *FAQ* 5). The kernel had no networking (*config 2001*).
- *Updated:* `amithlon1_net.device`, which sends and receives raw
  Ethernet frames through any Linux network driver, several cards as
  units 0, 1, 2 (*update readmes*: `README.network`). *pci_modules* names
  26 network drivers for the cards of the time (3Com, Intel EEPro100,
  Realtek 8139, Tulip, VIA Rhine, SiS 900, a few gigabit cards); Kernel 4
  added Intel e1000, Realtek 8169, nForce, Marvell and Broadcom
  (*Drivers4*). "Multicasting is not currently supported."
- *The address* was the Amiga TCP/IP stack's business: the user typed it
  into Miami, Genesis or AmiTCP, or the stack asked for it if it could
  (*general*). The Linux side had no IP at all (`CONFIG_INET` off).

**This port** ([ARCHITECTURE 3.7](ARCHITECTURE.md#37-network)). Both
routes work: the generic one on `e1000`, and the direct one with the
original `powerne2k.device` on an NE2000 card.

- More: the wired cards of current mainboards (Intel `e1000e`, `igb`,
  `igc`, Realtek `r8169`) besides `e1000`, `8139too`, `ne2k-pci` and
  `virtio_net` (*read*: the kernel configuration); loaded at boot without
  `pciinsmod`. **The address, router and name server come from the
  network's DHCP server at every start**, asked for by the Linux side in
  the Amiga's name and handed to the Amiga's stack through a file, so a
  disk goes from one network to another unchanged; or from the kernel
  command line. The stack that AmigaOS 3.9 ships, Genesis, cannot use
  DHCP from a script (*read*: the strings of its binaries), so with that
  stack this is something the original could not do. Other stacks of the
  time could ask for themselves (*general*), so it is not something
  Amithlon as such could not do.
  **USB network adapters** (ASIX, Realtek and the standard classes), for
  a machine without an Ethernet socket, taken also when they are plugged
  in while the Amiga runs; the original's kernels had no USB at all.
  **Wireless networks**, for the same machine without a cable: the
  drivers of eight families of wireless cards (MediaTek, Intel, Realtek,
  Qualcomm Atheros), each loaded for its card with firmware read from
  the stick; `wpa_supplicant` joins the WPA2 or WPA3 network that a text
  file on the stick names, and the card is then the same wire to the
  Amiga's unchanged driver as any other, because a wireless station
  carries Ethernet frames and sends with its own hardware address, which
  is what that driver does. The original had no wireless cards
  (*pci_modules*, *Drivers4*), and its kernel of 2001 could not have
  joined a WPA network, a standard of 2003.
- Same: the driver, its threads, the TCP/IP stack; Linux is a wire and
  has no address.
- Less: only the first card Linux finds is used, where the original
  driver had units.
- Verified: *test* `net` (DHCP on a QEMU network moved to
  192.168.76.0/24, 1400-byte pings, a name resolved), `static`, `nodhcp`,
  `usbnet` (QEMU's USB adapter, at the start and plugged in later), `pci`
  (the NE2000 route). **Only QEMU's `e1000`, `e1000e` and USB adapter have
  carried traffic through the Linux route in QEMU, and only QEMU's DHCP
  server has been asked there.** *Test* `wifi`, `wifibad`, `wificable`:
  a wireless card that is a software radio of the kernel
  (`mac80211_hwsim`) joins a WPA2 and a WPA3 network of an access point
  that is `hostapd` on a second one, gets the Amiga's address from
  QEMU's DHCP server behind it, and the Amiga pings and resolves through
  it; a wrong passphrase, a missing network, an access point that goes
  away and comes back, and a cable beside the card. **No real wireless
  card has been used**: no driver of the eight families has run, and no
  firmware file has been loaded. On the one real machine, whose only
  card is a wireless one, the network has worked once, through a USB
  adapter on a real router (*real*:
  [REAL_HARDWARE, section 12](REAL_HARDWARE.md#12-the-second-real-start-the-same-laptop-2026-10-13)).
  Nothing longer than a few minutes.

## Amiga drivers on PCI cards

**Original.** This was the product's own way of driving hardware, and
what the vendor's feature list consists of: an AmigaOS driver finds a PCI
card, programs it and takes its interrupt while Linux knows nothing of
the card ([ARCHITECTURE 2.5](ARCHITECTURE.md#25-three-ways-to-drive-hardware)).
The patched kernel moved the memory of every card into the emulator's
reach at boot and passed on any interrupt line. Drivers written for it:
the NE2000 network driver, the two sound drivers, serial and parallel
port drivers, ISDN cards, a TV card example (`bt848`), and later those of
others, OpenPCI's RTL8139 driver and Martin Blom's Sound Blaster Live
driver among them (*vendor*: *product page*; *update readmes*:
`README.insmod`; *CD*: the test programs).

**This port.** The module `amithlon_pci` supplies the same commands
([PCI](PCI.md)). Verified by *test* `pci`: `powerne2k.device` drives an
NE2000 card with its interrupt and pings; 68k and x86 code use a second
card's registers; that card copies to and from Amiga memory by DMA;
release code runs at a reset. All in QEMU, with two emulated cards.

- More: a card belongs either to a Linux driver or to the Amiga and the
  module enforces it, where the original let the Amiga write to a card
  Linux was driving. A shared interrupt line stays open for the cards
  Linux drives. Release code is bounded and checked.
- Less, and it matters on real machines: card memory is only in reach if
  it lies in, or can be moved into, `0x80000000`-`0xb0000000`, which a
  machine with 3 GiB of RAM or more below 4 GiB does not allow; cards
  behind a PCI bridge cannot be moved; only legacy interrupt lines, no
  MSI; an IOMMU would break DMA. The interrupt lines of the serial and
  parallel ports are not passed on.
- Not tried: any real card; any Amiga driver but `powerne2k.device`.
  **The original's whole catalogue of direct drivers, bar one, is
  unverified here.**

## Disks, CD-ROM and other drives

**Original** (*CD Readme*; *emulator*; *config 2001*; *vendor*: *product
page*). All drives reach AmigaOS through `amithlon.device`: board 0 for
IDE, board 1 for disk images, boards 2 and up for SCSI controllers. The
emulator opens `/dev/hda` to `hdh`, `/dev/sda` to `sdk`, `/dev/sga` to
`sgp` and `/dev/fd0`.

- Real hard disks on IDE and on some thirty kinds of SCSI controller;
  SATA with Kernel 4, where the *guide* calls SATA CD-ROM drives "hit or
  miss".
- "Amiga Harddisks (IDE or SCSI) can be connected and booted" (*vendor*).
  Each PC partition of type 0x76 is an Amiga hard disk of its own
  (*guide*).
- FAT partitions through FAT95, with `patch1_msdos.o` (*update readmes*:
  `README.msdos`).
- The CD-ROM drive as a SCSI device that takes any command: "CD-Writers
  (MasterISO, BurnIT can be used directly)", scanners (*vendor*).
- ZIP and LS-120 drives with `patch1_zip.o`, "highly experimental"
  (*update readmes*: `README.contrib2`).
- A floppy driver in the kernel and a `floppy.device` in the emulator
  (*config 2001*; *emulator*). How well PC floppies worked is not
  established here.
- `amithlon.device` supports NSD and TD64, the two Amiga conventions for
  disks above 4 GB (*CD Readme*).

**This port** ([ARCHITECTURE 3.6](ARCHITECTURE.md#36-disks-and-the-cd-rom)).

- By default an Amiga disk is an **image file**: attached by QEMU, or lying on the
  USB stick as `amithlon/boot.hdf` and `amithlon/work.hdf`. Up to three
  in the virtual machine (boot, work, and one the emulator finds as
  `/dev/hda`), two on a stick. `mkdisk.py` makes empty ones. Writes are
  flushed every second, because the machine is simply switched off; the
  boot disk keeps what was written when the machine is killed four
  seconds later (*test* `disks`).
- **No disk of the machine is offered to the Amiga unless it is named**
  (`amithlon.disk=`, since 2026-10-14; [REAL_HARDWARE](REAL_HARDWARE.md),
  sections 5 and 13). The original gave AmigaOS every disk it found; here
  it is a disk or one partition, by serial number or partition
  identifier, on SATA, NVMe or USB, for writing or for reading only, and
  what carries another system's data takes a second option (*test*
  `realdisk`). An Amiga hard disk moved over, a partition of type 0x76
  (*ran*), a spare SSD: possible, and **not tried on a real disk**. A
  single partition can be given as if it were a disk, GPT disks included,
  which the original could not: it then cannot reach the rest of the
  disk. No SCSI controllers' own devices, no ZIP drive, no floppy.
- **More than 4 GiB** (*test* `bigdisk`: 12 GiB): correct with the
  FastFileSystem 45.9 that the boot disks carry; the Kickstart's 40.1
  overwrites data there without an error (*ran*), as it would have on the
  original.
- **FAT**: not the original's mounting of every DOS partition (its patch
  is not installed), but one volume made for it, the stick's second
  partition, which comes up as `PC0:` with FAT95 loaded from the volume
  itself (*test* `exchange`); and `PCGet`/`PCPut`, which let Linux read
  and write a directory of the stick (*test* `pcfiles`).
- **The CD-ROM drive takes every command the Amiga's software sends**, as
  the original's did, with data in either direction and up to 1 MiB a
  command (in practice the 120 or 128 kB that the kernel carries to a
  drive on USB 2 or SATA; *read*). Seven kinds of command are held back
  because they can ruin a drive or change it for good: WRITE BUFFER, ATA
  pass-through, SECURITY PROTOCOL OUT, PERSISTENT RESERVE OUT, SEND
  DIAGNOSTIC with parameters, the SEND KEY that sets the DVD region, and
  the manufacturers' own commands C0h to FFh. The last is a difference
  that can be felt: a program of the 1990s that reads audio from a SCSI
  drive with its maker's own command (D8h on Plextor and others) is
  refused, where the original passed it on; the standard READ CD is not.
  Each refusal is in the log with its reason
  ([ARCHITECTURE 3.6](ARCHITECTURE.md#36-disks-and-the-cd-rom) has the
  list and the reasons). `amithlon.cd_commands=strict` passes only what
  reading a data CD takes, which is all the port passed before.
- What that is known to do (*test* `cdcmd`, `cdusb`, on QEMU's IDE, AHCI
  and USB drives): an Amiga program's READ(12), READ CD and other reads
  return the image's bytes; a MODE SELECT's data reaches the drive; a
  WRITE of 64 kB is answered "write protected" by a drive that cannot
  write; PLAY AUDIO is answered "no such command" by a drive that cannot
  play, and the Amiga program sees that answer; a disc is ejected by a
  command and changed, and `CD0:` shows the new one. AmigaOS 3.9's audio
  player starts and its eject button works (*ran* once by hand). **What
  it is not known to do is the point of it: play or read an audio CD,
  write a disc.** QEMU has no drive for either, and no real drive was at
  hand. No scanners: only a device that says it is a CD-ROM drive is ever
  given to the emulator.
- Better than the original in one respect (*ran*): a drive on SATA that
  refuses a command is reported to AmigaOS as having refused it. The
  current kernel reports such a refusal with a status of "good", which
  the emulator believes; the bridge corrects it.
- New: a machine without a drive can be given an ISO file as one.
- **Several drives, as in the original** (since 2026-10-15): the
  original's emulator takes every CD-ROM drive among `/dev/sga` to
  `/dev/sgp` as a unit of its own (`cdrom.device` 0, 1, ...; *read* in
  the emulator, [ARCHITECTURE 2.9](ARCHITECTURE.md#29-disks-and-the-cd-rom)).
  Until that date this port gave it one drive and ignored a second. Now
  each drive is a unit, the built-in one first. More than the original:
  a drive plugged in while the Amiga runs becomes a unit too (one is kept
  free for it; the original, under a kernel without USB, could only see
  drives at its start or reset); a drive that goes away and comes back
  returns to its own unit; a disk is never offered as one (the original
  put every SCSI device it opened on `amithlon.device`). Less: up to
  eight units, not sixteen; `CD1:` is mounted only after the setup CD's
  `install`, and `CD2:` and up by hand (*test* `cdmulti`, in QEMU; no
  real machine yet).
- Convenience the original lacked, of a different kind: a disk is a file
  that can be copied, kept and moved between machines, and
  `mkos39.py` produces a complete AmigaOS 3.9 disk with one command.
- Not tried: partitioning with HDToolBox (it lists the disks, *ran*),
  more than 12 GiB.

## Ports and other hardware

**Original.** "Direct support for seriel interfaces with 16Cx50 Uarts",
"for parallel interfaces with SPP/EPP/ECP", ISDN cards with Siemens and
Cologne chips (*vendor*: *product page*); the files `powercom.device`
and `powerpar.device` are on the installed system (*read*:
[OS39_INSTALL](OS39_INSTALL.md)). The update added a generic serial
driver on Linux's (`amithlon1_com.device`), a patch that maps the Amiga's
own parallel port onto the PC's, a `beep` through the PC speaker and a
`reboot` command (*update readmes*). Modems, fax and printers followed
from the ports (*vendor*: *FAQ* 3, 4, 6, 10). Paula's interrupt
behaviour is emulated so that programs written for it run without sound
(*vendor*: *FAQ* 2).

**This port.** None of these has been tried, and the two port drivers
cannot work as things are: `amithlon_pci` passes on only interrupt lines
with a PCI card on them, so the emulator's requests for the serial and
parallel port lines fail (*read*: [PCI](PCI.md)). The first serial port
carries the kernel's log. `amithlon1_com.device` is not on the setup CD.
The parallel-port patch is one of the three left out.

**USB for AmigaOS.** The kernels of the original had no USB (*config
2001*, *2002*, *K4*). Users later ran the Poseidon USB stack on Amithlon
with a controller driver of the ArakAttack package, for memory sticks and
more (*guide*, and the `startup-sequence` kept in
`sources/imported/amigaos-xl-bootpartition/`). Here Linux owns the USB
controllers, for keyboard, mouse, sound and the stick, and AmigaOS sees
no USB device. A controller could in principle be kept for the Amiga
with `amithlon_pci.claim=`; nobody has tried, and on most machines the
keyboard would go with it.

## Resets and switching off

**Resets** are the same on both sides now, and were worse here until
2026-10-11: every Amiga reset crashed the emulator, whose parent started
a new one from cold, and nobody had noticed ([RESETS](RESETS.md)). After
three fixes the Amiga resets inside the running emulator as it did in
2001, keeps its memory, and loads the ROM Update of BoingBag 2 (*test*
`reset` for `ColdReboot()` and Ctrl-Amiga-Amiga; the ROM Update *ran*
once). The emulator's own key combinations of the CD's Readme, F12-R,
-C and -K, work: in this emulator they sit behind Print Screen, and
`amithlon_ps2` sends F12 as that key (*test* `f12`, [RESETS](RESETS.md)).

**Switching off.** AmigaOS has no shutdown on either side. On the
original the machine was switched off, and the update's `reboot` and
`reboot powerdown` commands (*update readmes*: `README.utilities`; the
second needs the updated kernel) restarted it or cut its power at once:
the program's x86 half makes Linux's `reboot()` call and nothing else
(*read*: the disassembly of `reboot.elf`). Here the PC's power button,
pressed briefly, ends the session in good order: AmigaOS runs on for two
seconds, in which its file systems write what they hold, then everything
is stopped, the Amiga's disks and the log are written out, the boot
medium is unmounted and the machine powers off. The two commands are on
the setup CD now (`C:AmithlonC/reboot`) and end the same way, because the
supervisor does not let the emulator's `reboot()` call through as it is:
made as it is, it would cut the power under a FAT file system with the
Amiga's disks on it. That is more than the original did (*test* `power`,
on both virtual machines). On the one real machine the power button did
nothing (*real*), with the image of before; whether the kernel sees that
laptop's button is not known. Ctrl-Alt-Del, which restarted the PC at
once wherever Linux drove the keyboard (*ran*), no longer does (*test*
`laptop`).

## Patches and setup

**Original.** Corrections to the emulator are x86 objects loaded into it
at every start by `AmithlonSetup` from `S:amithlon_patches`. They came in
four archives over two years, "partly unsorted ... without installer
scripts", some replacing others, until the update 1.31 collected twelve
of them with an installer (*update readmes*: `AmithlonUpdate.readme`,
`README.contrib1`).

**This port** ([SETUP_AND_PATCHES](SETUP_AND_PATCHES.md)). The same
mechanism and the same files. `mksetupcd.py` builds one CD from the
original media and `execute CD0:install` installs nine of the twelve
patches, the sound driver, the network driver and the TCP/IP stack, on
either kind of boot disk. The three left out are for FAT partitions, ZIP
drives and the parallel port, none of which this port has. It is
equivalent, with less to get wrong. Two of the nine are known to be
needed here; for the two FPU patches and the shift patch no program that
needs them was run.

## Tooling the original never had

The original was a product: a CD, an update archive with an installer
script, and test programs with their source. This is a project, and most
of what follows exists because nobody can be asked.

| Tool | What it does | Nearest thing in the original |
| --- | --- | --- |
| `regress.py` | Boots the machine and uses it: 35 tests, about an hour, on two virtual machines | none |
| `drive.py` | Acts as the Amiga's user through QEMU: mouse, keyboard, screenshots, and a check of each action on the screen | none |
| `mkos39.py` | Installs AmigaOS 3.9 from the CD with the CD's own installer, sets it up, and checks the result: five and a half minutes, one command | An afternoon by hand; the *guide* is two PDF files |
| `mksetupcd.py` | One CD with patches, sound and network for either boot disk | The update's installer script |
| `mkusb.py` | The image of a bootable stick | A DOS boot floppy with a batch file (*guide*) |
| `mkdisk.py` | An empty Amiga disk image | HDToolBox on a real disk |
| `extract_payload.py` | Takes the proprietary files from the original media, checked by SHA-256 | none |
| `soundtest.py`, `wavcheck.py` | Compare what was played with what was recorded, sample by sample | none |
| A log | The boot stages, the supervisor and the kernel write one log to the serial port, to the screen and to a file on the stick | `dumplog` on the Amiga; the kernel's messages on the screen with `console_level=` |
| A kernel built from a pinned source with a reasoned configuration | Bit-identical on the same machine | A source tree with the author's `.config` |

`regress.py` uses `drive.py`, `mksetupcd.py`, `mkdisk.py`, `mkos39.py`
and, on the `hw` machine, `mkusb.py`, so those are exercised at every
run. A stick written by `mkusb.py` has started one real PC (*real*).

## What the original had that this port does not

In one place, most important first. "Not tried" means the code path
exists and nobody has run it; "not there" means it cannot work as things
are.

1. **A record on real hardware.** Sold, installed and used on real PCs
   from 2001, with a user community that kept it going for fifteen years
   (*guide*). This port has started on one real PC, once (*real*), and
   on that one a laptop's own keyboard, which the original would have
   driven, gave no keys.
2. **Accelerated graphics drivers** for nVidia and Matrox (and, in later
   kernels, Radeon and 3dfx), the monitor driven at the Amiga's own
   resolution, several monitors on Matrox. Not there.
3. **Real disks that have been seen to work.** Amiga hard disks and
   partitions can be given to the Amiga since 2026-10-14, in QEMU; none
   has been tried on a real machine. Not there: every FAT partition of
   the PC mounted by itself, ZIP drives, the floppy, devices on SCSI
   controllers.
4. **A CD-ROM path that is known to play audio and write discs.** The
   path is there since 2026-10-12, and every command but a short list of
   harmful ones is passed on, with data in either direction. Not tried:
   no drive that can play or write was available, real or virtual. Still
   not there: the manufacturers' own commands (C0h to FFh), which some
   software of the 1990s used on SCSI drives, and scanners.
5. **Serial and parallel ports**, and with them modems, serial mice and
   printers on the parallel port. Not there.
6. **Its catalogue of direct Amiga drivers**: the two sound drivers, ISDN,
   the TV card example, the RTL8139 and Sound Blaster Live drivers of
   others. Not tried, and on a real machine with much RAM a card's memory
   may be out of reach.
7. **BIOS boot**, and starting from a CD. Not there.
8. **USB devices inside AmigaOS** (community, with Poseidon). Not tried.
9. **Several network cards** as units of the generic driver. Only the
   first is set up.
10. **Sound that satisfied its users**, as far as is known. Here it is
    "not clean" by ear, in QEMU.
11. **Small things:** the PC speaker `beep`, `p96changer`:
    not tried; the F12 keys work (2026-10-20). (`reboot` and `reboot powerdown` are there since
    2026-10-13.) The emulator patches for FAT,
    ZIP and the parallel port: left out.
12. **Speed on its own terms.** The original's kernel did nothing but
    serve the emulator. Here a supervisor stops the emulator at chosen
    system calls, the display is copied a second time, and the fast page
    fault goes through a tracing hook. Nothing has been measured against
    the original, so whether this costs anything a user would notice is
    not known.

## Unchanged

These are the same because the emulator, the ROM and the Amiga-side
files are the same bytes (`runtime/payload.sha256` pins them). Nothing
here was improved, and nothing here could be without replacing the
emulator.

- **The CPU emulation**: the 68k JIT derived from UAE's, its FPU, its
  faults, and the patches that correct them; "a 68040 CPU/FPU" in the
  vendor's words (*vendor*: *product page*).
- **No custom chips.** Software that talks to the Amiga's hardware
  directly, most games among it, does not run, as it did not in 2001.
- **One processor for the Amiga.**
- **Picasso96 and AHI** as the only way to the screen and to sound;
  `powerfb.card` and the board driver inside the emulator; the mode table
  of eleven resolutions; no 24-bit modes.
- **The gateway to native x86 code** and everything built on it: drivers
  with an x86 half, `call68k`, the symbol list, the patch mechanism.
- **`amithlon.device`**, its boards and units, NSD and TD64, the Rigid
  Disk Block deciding what boots.
- **Kickstart 3.1 (40.63)** and the AmigaOS 3.9 of the CD, with BoingBag
  2 if it is installed.
- **The limits of the emulator**: room for one key, a counter rate held
  in 32 bits, memory in at most 16 ranges, a PS/2 controller as its only
  input hardware. The port works round the first two and the last; it
  removes none of them.
- **No shutdown of AmigaOS.** What ends in good order now is the Linux
  side; AmigaOS is given a moment and then stopped.
- **The licence.** The emulator, the ROM and AmigaOS are proprietary and
  not in this repository; the original media are needed, as they were
  then.
