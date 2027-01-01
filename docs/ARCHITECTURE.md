# How Amithlon works, and how it runs on a modern kernel

This is the entry point to the project. It explains what Amithlon was, how
the original product worked, how this project runs the unmodified original
on a current Linux kernel, and what does and does not work today.

Last revised 2026-10-12.

| Section | Contents |
| --- | --- |
| [1. What Amithlon was](#1-what-amithlon-was) | The product and its two unusual choices |
| [2. How the original worked](#2-how-the-original-worked) | The design of 2001, subsystem by subsystem |
| [3. Running the original on a modern kernel](#3-running-the-original-on-a-modern-kernel) | What this project puts underneath the unchanged emulator |
| [4. What works and what does not](#4-what-works-and-what-does-not) | The state today, and how each part of it is known |
| [5. Building and running](#5-building-and-running) | The four commands; the guide is `runtime/README.md` |
| [6. Finding your way around](#6-finding-your-way-around) | The repository and the other documents |

**How statements are marked.** The emulator's source was never published,
so much of what follows was worked out from the outside, and it matters how
each statement is known. One scheme is used throughout this document and
the topic documents it links to:

| Mark | Meaning |
| --- | --- |
| *ran* | The system was booted and the result observed, by hand or by a script, by one of the agents that built this port. |
| *read* | Taken from text that can be checked: the source in `runtime/`, the emulator's disassembly, the published kernel patch, the readme files on the original media. |
| *Codex* | Taken from the documents of the earlier investigation (see [section 6](#6-finding-your-way-around)) and not verified again. |
| *general* | General knowledge, not checked against a primary source for this document. |

A mark at the head of a section covers the section; a mark inside a
sentence covers that statement. Section 4 adds one more distinction: which
things the project's owner has seen working at the keyboard, which a test
script repeats, and which were tried once.

## 1. What Amithlon was

*Known from: general, and the names and readme files on the media.*

Amithlon let AmigaOS run on an ordinary PC. It was sold around 2001 on the
"AmigaOS XL" CD, together with a sibling product, AmigaXL, that ran on top
of the QNX operating system. The CD's Readme carries the copyright of
Haage & Partner. Bernd Meyer is named as author in the kernel sources
(`drivers/mtd/mtduae.c`) and among the authors of the last update.

A normal Amiga emulator such as UAE is a program you start from a desktop.
It emulates the whole Amiga: the 68000-family CPU ("68k") and also the
custom chips that produce Amiga graphics and sound. Amithlon made two
different choices.

**It emulated only the CPU.** There are no emulated custom chips. AmigaOS
ran the way it runs on an Amiga with expansion cards: screens through
Picasso96 (the Amiga's system for graphics cards), sound through AHI (its
system for sound cards), disks and network through device drivers.
Software that talks to the custom chips directly, which includes most
games, does not work. In exchange nothing slows the CPU down. The CPU
emulator is a just-in-time compiler (JIT) that turns 68k code into x86
code, and it is derived from UAE's JIT.

**It was the only program on the machine.** The PC boots a small Linux
kernel, and the very first program that kernel starts (`/linuxrc`, where a
normal system would start `init`) is the emulator. There is no login, no
shell and no Linux userland. The user sees the PC start and AmigaOS appear.
Linux is reduced to a hardware abstraction layer underneath the emulator.

To make the second choice fast, the Linux kernel was patched so that the
emulator could behave less like a Linux process and more like an operating
system: it owns physical memory directly, receives hardware interrupts, and
can touch PCI devices. Those patches, and the private interface they give
the emulator, are what this project had to understand and rebuild.

## 2. How the original worked

This section describes the product as it shipped. Where a detail was only
understood while making it run on a modern kernel, it is described here
all the same, because it is a fact about the original; section 3 then says
what was done about it.

### 2.1 What is on the CD

*Known from: Codex ([MEDIA_INSPECTION](MEDIA_INSPECTION.md),
[AMITHLON_ABI](AMITHLON_ABI.md),
[AMIGA_RUNTIME_CONTRACT](AMIGA_RUNTIME_CONTRACT.md)); file sizes read from
the extracted files.*

| File | What it is |
| --- | --- |
| `emubox.gz` | The Linux kernel, version 2.4.12-ac1 with the Amithlon patches. Despite the name it is not the emulator. |
| `smallird.gz`, `bigird.gz` | Initial RAM disks. They hold everything below; the small one lacks the disk image. |
| `/linuxrc` | **The emulator.** A 1.4 MB statically linked 32-bit x86 program, stripped. Its source was never published. |
| `/linuxrc.symbols` | A list of the emulator's function names and addresses. The emulator reads it at start so that add-on modules can call its functions by name. |
| `shape.rom` | The AmigaOS ROM (Kickstart 3.1, version 40.63), 512 KB. |
| `0xf00000.bin` … `0xf13000.bin`, `uaehard.img`, `uaesana.img` | Small pieces of 68k code that the emulator places in the Amiga's address space. They are the Amiga half of Amithlon: `amithlon.resource`, the disk device `amithlon.device`, the network device, clock and callback support. |
| `diskfile_haage` | A 9 MB Amiga hard-disk image holding the small Workbench that boots from CD. |
| `direct_access`, `cmdline` | Two small text files the emulator reads: a table of hardware settings (entries for interrupt lines and memory ranges) and a file that as shipped holds only the placeholder `<nada>`. What Codex established about them is in BOOT_CONFIG. |

The CD also carries the complete AmigaOS 3.9 with its installer, which an
owner ran once to install the system on a hard disk
([OS39_INSTALL](OS39_INSTALL.md)), a set of test programs, and updates.
The last update of Amithlon itself, version 1.31, is a separate archive
(`AmithlonUpdate131.lha`); it is where the newer drivers and the emulator
patches of [2.12](#212-patches-configuration-and-amithlonsetup) come from.

Only the kernel patches were published as source (they had to be, under the
GPL). The newest published version is a patch against Linux 2.4.37.9. It
touches 129 files, but only about 17 files and 2,900 lines are the Amithlon
mechanism; the rest is modified hardware drivers, logos and leftovers. See
[ARCHAEOLOGY](ARCHAEOLOGY.md) and [KERNEL_DELTA](KERNEL_DELTA.md).

### 2.2 Memory: Amiga addresses are PC addresses

*Known from: Codex ([MEMORY_MODEL](MEMORY_MODEL.md)); confirmed by running
the emulator on memory provided in two different ways (ran,
[3.3](#33-memory)).*

This is the central idea of the design. In most emulators an Amiga address
is an index into an array somewhere in the emulator's memory. In Amithlon,
for ordinary RAM, **the Amiga address, the address inside the emulator
process and the physical PC memory address are the same number.**

The kernel is told at boot to stay out of most of the machine's RAM (the
boot line's `leavepages=` says how many pages Linux keeps). The emulator
asks the kernel which physical ranges were left free, maps them through
`/dev/mem`, Linux's device for physical memory, at the identical address in
its own address space, and hands them to AmigaOS as memory. Amiga address
`0x10000000` is then process address `0x10000000` and physical address
`0x10000000`.

The consequences explain most of the rest of the design:

- The JIT can translate a 68k memory access into a plain x86 memory access
  with no translation step. This is a large part of Amithlon's speed.
- Native x86 code can be handed an Amiga pointer and use it directly.
- An Amiga driver can give a memory address to a PCI card for DMA (direct
  memory access, a card reading or writing main memory by itself), and the
  card sees the right memory.
- The emulator program itself has to live somewhere AmigaOS will never use.
  It is linked to load at `0xb8048000`, just under the kernel, and the
  kernel was patched so that other mappings also land up there.

The emulator's address space, top to bottom:

```
0xc0000000  ── Linux kernel begins (32-bit) ────────────────────────────
0xb8048000     the emulator program, its data, JIT code cache, stack
0xb0000000  ── everything Linux allocates for the process goes above here
0x50000000     PCI devices: graphics card memory and other device memory,
               moved here by the patched kernel so a 32-bit process can map it
   ...         Amiga "fast" memory = physical PC RAM at the same address
0x00f00000     Amiga ROM area (the ROM and the Amithlon 68k pieces)
0x00c00000     Amiga "slow" memory
0x00000000     Amiga "chip" memory (512 KB)
```

"Chip", "slow" and "fast" are the Amiga's names for kinds of RAM. On a real
Amiga chip memory is what the custom chips can reach; here the names only
say where in the address space a piece lies.

### 2.3 The private kernel interface

*Known from: Codex ([AMITHLON_ABI](AMITHLON_ABI.md), which gives every
structure byte by byte); read in `runtime/include/amithlon_abi.h`, which
implements it, and ran.*

The emulator talks to the patched kernel through a device, `/dev/irq31`,
plus one device per hardware interrupt (`/dev/irq0` … `/dev/irq30`). The
services are:

| Service | What the emulator asks for | Why |
| --- | --- | --- |
| Memory ranges | "Which physical page ranges did you leave free?" (up to 16) | To build the Amiga's memory, as described above. |
| Timer | "Send me signal 32 when the CPU's cycle counter reaches this value." | AmigaOS timing and task switching. See [2.11](#211-time). |
| Interrupts | "Send me signal 32+N whenever hardware interrupt N fires; I will tell you when to re-enable it." | Lets the Amiga side service real PC hardware: keyboard and mouse (interrupts 1 and 12) and PCI cards. |
| PCI | Find devices, read and write their configuration, learn where their memory is. | So AmigaOS drivers can drive PCI cards themselves. |
| Fast page fault | "If I write to this one address, do not send me a fault signal. Jump to the address stored inside the faulting instruction instead." | See below. |

The interrupt service leaves a level-triggered interrupt switched off from
the moment it fires until the emulator says "enable", which it does once it
has dealt with the device. That is what makes it safe to service hardware
from a user program.

**The fast page fault** is the oddest and most important of these. The JIT
needs a cheap way to interrupt its own generated code, for example when an
Amiga interrupt becomes pending. Checking a flag in every compiled block
would cost time on every block. Instead each block contains one instruction
that stores to a special memory page. Normally the page is writable and the
store does nothing useful. When the emulator wants to break in, it makes
that page inaccessible. The next store faults, and the patched kernel, in
place of the usual slow signal delivery, reads four bytes out of the
faulting instruction (at offset 6) and resumes the program at that address.
The instruction is ten bytes long, `movl $target, 0xb0000004` in the traces,
so the "value being stored" is really the address of the exit path.

Besides this interface the emulator relies on ordinary 32-bit Linux
behaviour of its era: the old `mmap` system call, the old signal-frame
layout, memory that is writable and executable at once, the right to use
every I/O port (`iopl(3)`), and helper threads created with `clone` that
coordinate through System V semaphores.

### 2.4 The Amiga side, and calling x86 code from 68k code

*Known from: Codex ([AMIGA_RUNTIME_CONTRACT](AMIGA_RUNTIME_CONTRACT.md));
ran, in that every driver and patch used in section 3 is loaded this way.*

AmigaOS discovers it is running under Amithlon through `amithlon.resource`
and through extra "hardware registers" that the emulator provides at Amiga
addresses `0xdff100`–`0xdff1ff`, an area a real Amiga uses for its custom
chips. They expose interrupt status, timers, the keyboard controller and a
gateway to native code.

That gateway is Amithlon's second speed trick. A 68k program can load a
file of **native x86 code** (an ELF object, by convention named `.elf`) and
call functions in it. A pointer whose lowest bit is set means "this is x86
code, not 68k code"; when the emulated CPU jumps to such an address the
emulator calls the x86 function directly with the 68k registers D0, D1 and
D2 as arguments. The x86 code can call back into 68k code (`call68k`), and
it can call the emulator's own functions by name, through the symbol list.
Because of the identity memory model, both sides share pointers unchanged.
Amithlon's own drivers are built this way: a small 68k front that AmigaOS
loads, and an x86 back end that does the work at native speed, inside the
emulator process, where it may also make Linux system calls.

### 2.5 Three ways to drive hardware

*Known from: read (the readme files shipped with the Amithlon update, under
`sources/imported/guest-contract/update/`).*

1. **AmigaOS drivers with direct access (the original way).** A 68k Amiga
   driver programs the PCI card itself through the PCI and interrupt
   services. `powerne2k.device` for NE2000 network cards is one example.
   Linux does not know the card is in use.
2. **Linux drivers behind a generic Amiga driver (added in an update).**
   Linux kernel modules are loaded from inside AmigaOS (`insmod`,
   `pciinsmod`). A generic Amiga device then uses whatever Linux drives:
   `amithlon1_net.device` sends raw Ethernet frames through any Linux
   network driver, and `amithlon.audio` plays through any Linux sound
   driver. The kernel has no TCP/IP of its own; the Amiga's TCP stack does
   all networking. The two ways exclude each other per card.
3. **Graphics always goes through Linux.** The Picasso96 driver
   (`powerfb.card`) draws into the Linux framebuffer. For nVidia, Matrox,
   Radeon and 3dfx cards the kernel's framebuffer drivers were extended
   with commands for accelerated fills and copies; any other card works
   unaccelerated through VESA.

What a driver of the first kind needs from the emulator is small (read, in
the emulator's disassembly; details in [PCI](PCI.md)): a set of functions
such as `pci_find_device` and `pci_read_conf_word`, each of which sends one
request to the kernel through `/dev/irq31`; one mapping, made once at
start, of the whole address range `0x50000000`–`0xb0000000` in which the
patched kernel had placed every card's memory; and the interrupt service of
2.3. When the Amiga is reset the emulator opens a device called
`/dev/amipci`, whose only meaning is "the Amiga's drivers are gone, take
the cards back"; a driver can leave a short list of register writes, its
"release code", for the kernel to perform on its card at that moment.

### 2.6 Starting, running and resetting

*Known from: Codex ([HISTORICAL_BOOT](HISTORICAL_BOOT.md),
[AMITHLON_ABI](AMITHLON_ABI.md)) for the boot line; read (disassembly, the
CD's Readme) and ran for the rest.*

The CD's boot loader starts the kernel with a line like

```
emubox.gz init=/linuxrc console_level=4 root=/dev/ram0 initrd=bigird.gz
          vga=769 ramdisk_size=12010 leavepages=7400 video=dovesa
```

An installed machine started the same kernel from a small DOS partition
with `loadlin`. The kernel unpacks the RAM disk and runs `/linuxrc`.

`/linuxrc` is two processes. The first forks the second, which is the
emulator proper, waits for it, and forks another one if it dies. There is
no further `execve`. The emulator maps the Amiga's memory, loads the ROM
and the 68k pieces, looks for disks, starts a few helper threads with
`clone` (for disk input and output, among other things) and begins
executing the ROM at its reset vector. It writes a log of what it does,
which the Amiga program `dumplog` can print.

An Amiga reset does not restart the emulator. The emulator stays the same
process: it ends its disk threads, gives its interrupts back to the kernel
and requests them again, opens `/dev/amipci`, and runs the ROM from its
start. The ROM's start-up code then adds the Amiga's memory again, for
which the emulator maps the low memory bank a second time on top of the
first, and scans for drives again, for which it opens the CD-ROM drive's
device a second time without closing the first. Amiga memory is not
cleared, which is what lets a program survive a reset on purpose; AmigaOS's
own ROM updates depend on that. The CD's Readme lists three key
combinations of the emulator itself: F12-R (soft reset), F12-C (hard
reset) and F12-K ("restart the emulation from scratch"). It also says that
the Windows keys are the two Amiga keys and the menu key is Help. In the
emulator itself the three keys are behind Print Screen, not F12; here
`amithlon_ps2` sends F12 as Print Screen, so they are F12 again
([RESETS](RESETS.md), "The emulator's own keys").

There is no shutdown. The machine is switched off.

### 2.7 Screen modes

*Known from: read (the emulator's disassembly) and ran.*

Nothing on the kernel command line or in the emulator's options selects an
Amiga screen mode. AmigaOS does, through Picasso96, exactly as with a
graphics card in a real Amiga: the emulator contains the board driver
behind `powerfb.card` and builds the Picasso96 mode list itself when the
card is initialised.

- It reads the fixed information of the Linux framebuffer device
  (`/dev/fb0`). If the driver reports a pan step of zero (the plain VESA
  driver, which cannot change mode after boot) it offers only the
  resolution Linux booted in. The CD's boot line has `vga=769
  video=dovesa`, which is that case at 640x480 in 256 colours. Cards with
  their own framebuffer driver (Matrox, nVidia and others) took the second
  path.
- Otherwise it walks a built-in table of eleven resolutions in 8, 16, 24
  and 32 bits and asks the driver to *test* each one (`FBIOPUT_VSCREENINFO`
  with `FB_ACTIVATE_TEST`). A mode is kept if the call succeeds and the
  resolution and pixel clock come back unchanged. 24-bit modes are always
  dropped. By default only the six modes with standard VESA timings are
  tried: 640x400, 640x480, 800x600, 1024x768, 1152x864 and 1280x1024. With
  the emulator option `vesa_defaults` set to 0 it tries all eleven, with
  timings computed from the `hsyncmin`/`hsyncmax`/`vsyncmin`/`vsyncmax`
  options.
- That table is the only source of resolutions *(read: `picasso_InitCard`
  at `0xb8130c00`)*. It lies in the emulator's data at `0xb819e710`:
  eleven entries of 52 bytes, each a resolution, the pixel clock and
  margins of a Linux framebuffer mode, a flag for "tried by default" and a
  number. The largest is 1280x1024. The mode the framebuffer is in when
  the emulator starts adds nothing, and neither do the kernel command line
  or the emulator's options, which only bound the timings. The other five
  entries are 768x576 and four of 320 pixels' width.
- AmigaOS knows each resolution by a number, the Picasso96 display ID
  `0x50031000` plus `0x10000` times the number in the table entry (640x480
  is `0x50061000`). A saved screen mode is that number and the depth.
- The modes appear in the ScreenMode preferences as `builtin: 1024x768
  16bit` and so on. Opening a screen makes the emulator set the mode for
  real (`FB_ACTIVATE_NOW`), load the palette in 8-bit modes, and move the
  start of the picture with `FBIOPAN_DISPLAY`.
- Picasso96 keeps the bitmaps of several screens in video memory at once
  and shows one by moving the picture start to it. The emulator passes that
  start as an x offset plus a y offset in rows of `xres_virtual` pixels, and
  the x offset can lie anywhere in a row. It is a linear address, not a
  position inside a larger virtual screen. Rows are `xres_virtual` pixels
  long with no padding. 16-bit pixels are RGB565 and 32-bit pixels are
  XRGB8888, both little-endian.
- The pixel format of a depth is fixed as well *(read, and ran once)*.
  Which Picasso96 formats the card has is taken from a second table in
  the emulator's data, indexed by depth (`0xb819e958` plus four times the
  depth): 16 bits are `R5G6B5PC` and 32 bits `B8G8R8A8`, the byte order of
  a PC, shown in the ScreenMode preferences as "16bit P" and "32bit B".
  What the framebuffer device answers about the place of red, green and
  blue in a pixel is not looked at. Writing the Amiga's own formats into
  that table (`R5G6B5`, `A8R8G8B8`) and swapping the bytes when the
  picture is shown was tried, because a program may only know those:
  Picasso96 then offers "16bit" and "32bit A", and text, window frames
  and the pointer have their colours, but pictures (icons, the dock) have
  red and blue exchanged. Something that draws images, in the emulator's
  own drawing code or beside it, assumes the PC's order whatever the
  table says. It was left at that and the experiment is not in the tree.
- When a mode is set, the emulator takes resolution and timings from the
  Picasso96 mode description it is handed, not from its table *(read:
  `fb_set_mode` at `0xb812f380`)*. A mode that a user defines on the
  Amiga side with Picasso96Mode would therefore reach the framebuffer
  device as it is; the update's `README.gfx` speaks of "external modes
  provided by P96Mode". That was not tried here.

The emulator finds the card's video memory by asking the framebuffer
device for its physical address and mapping that from `/dev/mem`.

### 2.8 Keyboard and mouse

*Known from: read (disassembly of the emulator and of `patch3_mouse.o`)
and ran. Details: [INPUT](INPUT.md).*

The emulator knows one kind of input hardware: the PC's PS/2 controller
(the i8042 chip) with an AT keyboard and a PS/2 mouse. It uses nothing of
Linux for them except the two interrupts.

- It reads and writes the controller's two I/O ports, `0x60` and `0x64`,
  with `in` and `out` instructions.
- At start (`init_ps2`) it enables the mouse port, sets the mouse up with
  the sequences of sample rates by which wheel mice and five-button mice
  are recognised, and switches the keyboard and mouse interrupts on. Every
  wait in that code begins by reading the data port for as long as the
  status says a byte is there. On a machine without a controller the ports
  read `0xff` and that loop never ends: the emulator hangs before the
  Amiga starts.
- It asks for interrupts 1 and 12 as signals 33 and 44. The signal handler
  re-enables the interrupt and reads the waiting byte. A mouse byte is
  collected into a packet and moves the Amiga pointer. A keyboard byte, a
  scan code, is translated into an Amiga key code and written into the
  register from which AmigaOS fetches keys (the serial register of the
  Amiga's CIA chip, which the emulator provides), raising the Amiga's
  keyboard interrupt.
- That register has room for one key. A scan code that arrives before
  AmigaOS has fetched the previous one replaces it, and the earlier key is
  lost. A real PS/2 keyboard needs about a millisecond to send a byte and
  AmigaOS fetches a key in far less, so on the machines of 2001 this did
  not show.

### 2.9 Disks and the CD-ROM

*Known from: read (the CD's Readme and guide; `runtime/userspace/diskinit.c`
and `cd_init.c`, which were written against the emulator's behaviour) and
ran.*

All disks reach AmigaOS through one Amiga device, `amithlon.device`, which
is part of the emulator. According to the CD's Readme it has several
"boards": board 0 for IDE hardware, board 1 for disk images, boards 2 and
up for SCSI controllers. The emulator finds the hardware itself:

- **Disk images** are files at fixed paths in the RAM disk. The one that
  matters is `/newdisk/uaefiles/diskfile_haage`, the 9 MB Workbench; the
  emulator also probes other names, among them `testhard`.
- **Hard disks** are found by opening Linux's disk devices (`/dev/hda` and
  so on). The emulator presents each whole disk, and each PC partition of
  type 0x76, to AmigaOS as a disk. It numbers a disk by the SCSI address
  Linux reports for it, or by the letter of its name if Linux reports none
  (`/dev/hda` is unit 0); its own handling of a disk is plain reading and
  writing of the device, and SCSI commands that Amiga software sends to a
  hard disk are answered by the emulator itself *(read, in the emulator:
  `add_disks`, `amithlon_hardbeginio`; ran)*. A file system stored in a
  disk's Amiga partition table is loaded, and every partition of that type
  on any disk then uses the newest one loaded *(ran)*.
- **The CD-ROM drives** are found the way a program found SCSI devices
  under Linux 2.4: the emulator opens the generic SCSI devices under their
  old names and sends SCSI commands to each drive itself through Linux's
  "sg" interface. In detail *(read, in the emulator: the loop over
  `possible_sgdevs` in `add_disks`, and `unit_to_index`; ran, test
  `cdmulti`)*:
  - It tries `/dev/sga`, `/dev/sgb` … `/dev/sgp`, sixteen names, in that
    order, opening each for reading and writing; one it cannot open it
    skips, and goes on with the next.
  - It asks each opened device for its SCSI address
    (`SCSI_IOCTL_GET_IDLUN`) and numbers it as a SCSI disk of
    `amithlon.device`: target + 10 × LUN + 100 × host + 10000 × channel. A
    device whose number it has seen already in this scan it drops. Then it
    asks for the type (`SG_GET_SCSI_ID`), and each device of type 5 is
    also put in a list of CD-ROM drives, up to 32 (`cdrom`, `numcdrom`).
  - Its `cdrom.device` unit N is the Nth entry of that list: the CD-ROM
    drives in the order of their names. With CD-ROM drives at `sga` and
    `sgb`, `cdrom.device` units 0 and 1 are the two; a unit beyond the
    list cannot be opened.
  - The scan is part of `amithlon_hardinit`, which runs when the Amiga
    starts and again at every reset, starting the list from nothing. A
    device that appears in between is not seen until the next reset.
  - Of `/proc/scsi/sg` its program names only `host_strs`, where it looks
    for the host adapter of `ide-scsi` (the only way an IDE CD-ROM drive
    was a SCSI device under Linux 2.4); its strings also name
    `/proc/scsi/scsi`. The lists of devices in `/proc/scsi/sg` are not in
    its strings.

  So the original took up to sixteen generic SCSI devices, and every
  CD-ROM drive among them was a unit of its own. An Amiga 4000 with a
  reader and a writer was thus matched. *(How it was found: the strings of
  the emulator name the sixteen paths, `/proc/scsi/sg/host_strs` and
  `cdrom.device`; the symbol list names `add_disks`, `possible_sgdevs`,
  `numcdrom`, `cdrom` and `unit_to_index`; the disassembly of the part of
  `add_disks` that walks `possible_sgdevs` and of `unit_to_index` and
  `device_to_unit` gives the order, the numbering, the dropping of a
  repeated address and the use of the type. Then two drives at once ran,
  as `CD0:` and `CD1:`, test `cdmulti`.)*

**No USB at all.** The kernel Amithlon published (the `.config` in
`linux_src.tar.bz2` and `new_kernel_src.tar.bz2` of the AmigaOS XL
package, Linux 2.4.12-ac1 with the Amithlon patches) has `CONFIG_USB`
switched off: no USB controllers, no USB storage, no USB keyboards to
Linux. USB sticks existed by 2001, but Amithlon could not use one, as a
disk or otherwise. A USB keyboard or mouse worked only where the PC's
firmware made it look like a PS/2 one (the emulator talks to the PS/2
controller itself, [2.8](#28-keyboard-and-mouse)). *(read: the two
`.config` files.)* This port runs a kernel with USB, so USB disks,
sticks, CD drives, keyboards and mice reach the Amiga
([3.5](#35-keyboard-and-mouse), [3.6](#36-disks-and-the-cd-rom)).

Which disk the Amiga boots from is not the emulator's decision. An Amiga
disk carries its own partition table, the Rigid Disk Block (RDB), in which
every partition has a "bootable" flag and a boot priority, and the
Kickstart ROM boots from the bootable partition with the highest priority.
The partition of the CD's disk image has priority -2.

### 2.10 Sound

*Known from: read (`README.sound` of the update, disassembly of
`amithlon.elf`) and ran. Details: [SOUND](SOUND.md).*

There is no emulated Amiga sound chip. Sound goes through AHI, and Amithlon
offered two kinds of AHI driver: 68k drivers that program one particular
sound chip directly (the first of the
[three ways](#25-three-ways-to-drive-hardware)), and, from the update,
`amithlon.audio`, which plays through whatever sound card Linux drives.
Its x86 half uses the old Linux sound interface, OSS, from inside the
emulator process: it opens `/dev/dsp0`, **maps the sound card's ring buffer
into the emulator**, and because Amiga addresses are process addresses the
68k side of AHI then mixes straight into the card's buffer. A helper
thread watches the card's position and wakes the emulator once for every
piece of the buffer the card has played.

### 2.11 Time

*Known from: read (disassembly; the published kernel patch) and ran.
Details: [MULTI_CPU](MULTI_CPU.md), [CPU_FREQUENCY_LIMIT](CPU_FREQUENCY_LIMIT.md).*

The emulator keeps time with the processor's time-stamp counter (TSC), a
64-bit register that counts up at a fixed rate and is read with the `RDTSC`
instruction. It learns the counter's rate once, at start, from the `cpu
MHz` line of `/proc/cpuinfo` (it keeps the last such line in the file),
and takes it over in hertz as a 32-bit number. A timer is a request to the
kernel: "send me signal 32 when the counter reaches this value". The kernel
of 2001 ran on one processor, so there was one counter and one `cpu MHz`
line, and no PC ran faster than the 4.29 GHz that 32 bits can hold.

*The calendar clock* (read: the disassembly, and the 616 bytes of 68k code
the emulator loads at `0xf10000`; ran: the log lines when the Amiga's clock
is set). AmigaOS has a module for the battery-backed clock chip of an
Amiga, `battclock.resource`. Amithlon's own version of it (`vmc_battclock
40.4`) reads and writes one long word at `0xdff1a4`, seconds since 1978.
The emulator answers a read with Linux's `time()`, less the eight years to
1970, and on a write calls `settimeofday()` with the Amiga's value and then
copies Linux's time, converted with `localtime()`, to the PC's clock chip
through `/dev/rtc`. AmigaOS reads the battery clock when it starts and at
every reset, and counts by itself in between; it writes it when the user
saves the time (`SetClock SAVE`, the Time preferences). So the original
ran Linux on local time, read from a clock chip kept on local time as DOS
and Windows keep it, and knew no time zones.

*Idling* (read: the disassembly; the boot menu of the original CD). When
AmigaOS has nothing to run it executes the 68k `STOP` instruction, which
halts the processor until the next interrupt. The emulator then blocks
every signal, looks once more whether an interrupt is waiting, and sleeps
in `sigsuspend()` until a signal arrives: the timer, a key, a helper
thread. That is the original's normal behaviour: an idle Amiga left the
PC's processor idle. Two words on the kernel command line, which the
emulator reads itself, change how it waits: `nosleep` makes it go round a
loop instead, there and while it measures its timer at the start; `crusoe`
only at the start. No entry of the original CD's boot menu has either.

### 2.12 Patches, configuration and AmithlonSetup

*Known from: read (the update's readme files, disassembly of the patch
objects) and ran. Details: [SETUP_AND_PATCHES](SETUP_AND_PATCHES.md).*

The emulator calls many of its internal functions through hook variables
(`handle_ps2_HOOK`, `get_config_HOOK`, …). Together with the
[gateway to x86 code](#24-the-amiga-side-and-calling-x86-code-from-68k-code)
and the symbol list this made it possible to correct the emulator after
release without replacing it: a **patch** is a small x86 object
(`patch*.o`) that is loaded into the running emulator, linked against its
symbols, and then either stores the address of a replacement function in a
hook or edits the emulator's tables. Nothing on disk is changed, so patches
are loaded again at every start. The loader is the Amiga program
`C:AmithlonC/AmithlonSetup`, the first command of the startup-sequence.
Its version 1.16, on the CD's small Workbench, has no patch loader; the
1.25 that the AmigaOS 3.9 installation brings and the 1.52 of the last
update load every file they find in `S:amithlon_patches`. The 1.31 update
carries twelve patches. They fix,
among other things, wrong results from the JIT on the Pentium 4 and later
processors, FPU inaccuracies, a Caps Lock key that did nothing and a right
Ctrl key that stuck.

The emulator's settings live in a page of memory at physical address
`0x81000` that the emulator and its helpers share; the Amiga programs
`setconfig`, `getconfig` and `dumpconfig` read and change them.

## 3. Running the original on a modern kernel

### 3.1 The approach

The emulator is used **exactly as shipped**; not one byte of `/linuxrc`, the
ROM or the Amiga disk image is changed (`runtime/payload.sha256` pins them).
What changes is everything underneath it:

- The kernel is an unpatched, current, 64-bit Linux: upstream 7.2.7, built
  from kernel.org's source with a small configuration of this project's
  own ([3.13](#313-the-guest-kernel)). It can run 32-bit programs, so
  `/linuxrc` still starts.
- Hardware is driven by the kernel's normal modern drivers.
- The private interface of [2.3](#23-the-private-kernel-interface) is
  supplied by small **kernel modules** written for this project. Nothing
  from the old patch is ported.
- Where the emulator makes requests a modern kernel will not honour, a
  **supervisor** program watches it and adjusts individual system calls.

All of it runs in a virtual machine: QEMU, a program that emulates a
whole PC, normally with KVM, the Linux facility that lets the virtual
machine's code run directly on the host's processor. That gives the
emulator a PC it can own completely and keeps experiments away from the
real machine. It has also been prepared for a real PC, started from a USB
stick, and that preparation is run in a second virtual machine that
resembles one. One real machine, a laptop, has been started with it, once
([3.14](#314-a-real-pc)).

The alternatives that were considered and rejected, including porting the
old patch forward, are in [MODERN_PORT_DESIGN](MODERN_PORT_DESIGN.md)
(Codex).

### 3.2 The pieces

*Known from: read (the source; the grouping is by what each part is for)
and ran.*

Everything that runs is in `runtime/`: about 13,600 lines of C, comments
included, in five kernel modules and nine programs, and about 4,600 lines
of Python that build, start and test it.

```
 QEMU -kernel            or   BIOS or UEFI firmware -> GRUB on the stick, CD or disk
        \                    /
         Linux 7.2.7, unpacks the initramfs and runs
           /init        disks (or the boot medium), the log
           /pciinit     loads amithlon_pci
           /soundinit   chooses and sets up a sound card
           /netinit     loads the network drivers, brings eth0 up; leaves a
                        child behind that asks for the Amiga's address (DHCP),
                        or waits for a network adapter to be plugged in
           /cdinit      CD-ROM drivers, amithlon_sg_front, /dev/sga ...
           /coreinit    display driver, input module, amithlon_compat
           /session     stays as process 1, switches the machine off when
                        its power button is pressed, and starts
              |- /cdbridge     owns the real CD-ROM drives
              `- /supervisor   starts and watches
                    |- presenter     shows the Amiga's screen (a child process)
                    `- /linuxrc      the original emulator: two processes
                                     and their helper threads
```

Each of the first seven programs does one job, says in the boot log what
it did, and starts the next.

**Kernel modules** (`runtime/kernel/`)

| Module | Role |
| --- | --- |
| `amithlon_compat` | The heart. Provides `/dev/irq31`: reports the memory ranges, implements the timer by converting the cycle-counter deadline into a kernel high-resolution timer, and implements the fast page fault. Decides where the Amiga's memory comes from and provides `/dev/amithlon_ram`, through which the emulator maps that memory and its window for PCI cards ([3.3](#33-memory)), and `/proc/amithlon_cpuinfo`, the `/proc/cpuinfo` the emulator is given ([3.9](#39-cpus-and-time)). On a time-stamp counter too fast for the emulator it answers the emulator's `RDTSC` with a scaled value. Parameters: `memory=`, `pool_mb=`, `tsc_shift=`, `tsc_user=`, `tsc_sites=`. |
| `amithlon_input_irq` | Provides `/dev/irq1` and `/dev/irq12`: forwards the keyboard and mouse interrupts to the emulator as signals 33 and 44, with the original enable/re-enable protocol. The emulator then reads the PS/2 controller itself ([3.5](#35-keyboard-and-mouse)). |
| `amithlon_ps2` | The other way of giving the emulator input, loaded in place of `amithlon_input_irq`: a PS/2 controller, keyboard and mouse modelled in software and fed from Linux's input layer, so that USB keyboards and mice work, and a laptop's own keyboard and touchpad; it turns what a touchpad reports, the places of fingers, into mouse movement (`touch.c`). Keeps the keys for volume, brightness and keyboard light, and Print Screen, from the emulator and gives them to `/hotkeys` through `/ps2-keys`. Counts what every device sent and what the emulator took, in `/proc/amithlon_ps2`. Parameters: `touch_speed=`, `touch_taps=`. |
| `amithlon_pci` | PCI cards for Amiga drivers: the PCI commands (which arrive on `/dev/irq31` and are passed on by `amithlon_compat`), `/dev/amipci`, and `/dev/irqN` for the interrupt lines of PCI cards ([3.8](#38-pci-cards-for-amiga-drivers)). Parameters: `claim=`, `line_mode=`, `trace=`. |
| `amithlon_sg_front` | The CD-ROM bridge, kernel half: the SCSI-generic devices the emulator talks to, one per CD-ROM unit ([3.6](#36-disks-and-the-cd-rom)). |

The interface the emulator uses is in `runtime/include/amithlon_abi.h`, its
PCI part in `amithlon_pci_abi.h` and the memory ranges in `memory_map.h`.
The other headers there describe what two of this project's own parts
exchange: `amithlon_sg_bridge.h` (the two halves of the CD-ROM bridge),
`amithlon_ps2.h` (the supervisor and `amithlon_ps2`) and
`amithlon_key_pace.h` (the rule by which keyboard bytes are paced).

**Stock kernel modules**, 20 of them, taken unchanged from the guest
kernel's build and loaded by the boot stages by file name
(`runtime/mkinitramfs.py` lists them): `bochs`, the driver of QEMU's
graphics card; `ata_piix`, `cdrom`, `sr_mod` and `sg` for the CD-ROM drive;
the two modules of ALSA's OSS emulation, `snd-mixer-oss` and `snd-pcm-oss`
(the sound core and the sound card drivers are built in);
the network drivers `e1000`, `8139too`, `ne2k-pci` and `virtio_net` with
the three modules they depend on; `hid-multitouch`, which makes a
touchpad report fingers; and five of the kernel's USB gadget
support, with which an image file can be made a CD-ROM drive. Everything
else the system needs is built into the kernel.

**Programs** (`runtime/userspace/`). The initramfs, the archive the kernel
unpacks into memory as its first file system, has no shell and no C
library; each program is a small static executable, and `sys.h` gives them
system calls and console output.

| Program | Source | What it does |
| --- | --- | --- |
| `init` | `diskinit.c` | Gives the emulator its disks ([3.6](#36-disks-and-the-cd-rom)), and on a real machine starts a log file on the boot medium. Leaves a child behind that flushes writes every second. Tells the kernel not to restart the machine at Ctrl-Alt-Del. |
| `installer` | `installer.c` | Not in a normal start: `init` starts it in place of the later stages when the command line has `amithlon.install=disk` (puts the system on a hard disk), `=update` (renews an installed one's files) or `=settings` (changes the settings files). Full-screen dialogs (`tui.h`), also on a serial line with `amithlon.install_tty=ttyS0`, which is how the tests use them. [HARDDISK_INSTALL](HARDDISK_INSTALL.md). |
| `pciinit` | `pci_init.c` | Loads `amithlon_pci` before any Linux driver is loaded, with the `amithlon_pci.` options of the kernel command line, so that a card named there stays with the Amiga. |
| `soundinit` | `sound_init.c` | Waits for the sound cards, chooses one output among them, switches its mixer on, and sets ALSA's OSS emulation up for the emulator on that card ([3.10](#310-sound)). Says what it found and did in the log. Does nothing harmful without a sound card. |
| `netinit` | `netinit.c` | Loads the network drivers, takes the first Ethernet interface, names it `eth0` if the kernel did not, and brings it up. Finds the address the Amiga is to use, from the network's DHCP server or from the kernel command line, and writes it to a file that the Amiga reads; a child it leaves behind does the asking, so that the boot does not wait, and renews the lease later ([3.7](#37-network)). Linux itself never has an address. If there is no network card the child waits for one, for as long as the machine runs: a USB adapter may be found late or plugged in. |
| `cdinit` | `cd_init.c` | Loads the CD-ROM drivers, picks the drives and gives each a unit (and one more for a drive plugged in later), loads `amithlon_sg_front`, and makes the drives appear where the emulator looks for them. |
| `coreinit` | `core_init.c` | Finds the graphics device (the firmware's, if the kernel was started by UEFI; otherwise it loads `bochs`), loads `amithlon_input_irq` or `amithlon_ps2` (and with the second `hid-multitouch`, for touchpads), loads `amithlon_compat`, puts the emulator's `/proc/cpuinfo` in place, and makes `/dev` read-only, so that the emulator finds exactly the device nodes that were prepared for it. |
| `session` | `session.c` | Stays as process 1. Starts `cdbridge` if there is a CD-ROM unit, then `hotkeys` and the supervisor with the address space of a 32-bit kernel (3 GB); powers the machine off when the supervisor ends, after the pause `amithlon.hold=N` asks for. Ends the session in good order when the power button is pressed or the Amiga asks ([3.14](#314-a-real-pc)). Writes the counts of the input devices and of the PS/2 interrupts into the log ([3.5](#35-keyboard-and-mouse)), and what the session costs: processor time of every process, idle time and sleep states of the processors and, on a machine that can tell, the power of the processor package and the state of the battery ([REAL_HARDWARE](REAL_HARDWARE.md#how-much-power-it-draws-the-session-lines-on-processors-and-power)). Keeps the emulator's processor out of deep sleep states, and gives the kernel the new offset when summer time begins or ends ([3.9](#39-cpus-and-time)). |
| `cdbridge` | `cd_bridge.c` | The CD-ROM bridge, userspace half. |
| `hotkeys` | `hotkeys.c` | Started by `session` beside the supervisor. Acts on the keys for volume, screen brightness and keyboard light, which `amithlon_ps2` keeps from the emulator, and logs what it finds and does ([3.5](#35-keyboard-and-mouse)); asks the presenter for a picture of the screen when Print Screen is pressed ([3.4](#34-display-and-screen-modes)). |
| `supervisor` | `supervisor/` | Starts `/linuxrc` and stays attached to it for the whole session. |

**The supervisor** uses two facilities of Linux. `ptrace` lets one process
stop another, look at its registers and memory and change them; it is what
debuggers use. A seccomp filter is a small program the kernel runs at every
system call of a process; here it does not forbid anything, it only selects
the few calls at which the emulator is stopped for the supervisor, so that
everything else runs at full speed. The supervisor never changes the
emulator's code or data, only the arguments or the result of a system call.
What it changes:

| Subject | What is changed | File in `supervisor/` | Section |
| --- | --- | --- | --- |
| Memory | Mappings of physical memory from `/dev/mem` are redirected to `/dev/amithlon_ram`; the mapping of Amiga fast memory is made executable | `memory.h` | [3.3](#33-memory) |
| Display | Every request on `/dev/fb0` is answered by the supervisor; the "video memory" is its own | `framebuffer.h`, `presenter.h` | [3.4](#34-display-and-screen-modes) |
| Keyboard and mouse | Only with `amithlon.input=bridge`: accesses to the two ports of the PS/2 controller are passed to `amithlon_ps2` | `ps2.h` | [3.5](#35-keyboard-and-mouse) |
| Time | Only on a time-stamp counter too fast for the emulator: `RDTSC` is made to fault in the emulator, for `amithlon_compat` to answer (or the supervisor itself, if the module cannot) | `tsc.h` | [3.9](#39-cpus-and-time) |
| Sound | Five requests of Amithlon's sound driver on `/dev/dsp0`: the buffer layout, the stop at the end of a sound, the question a card that cannot record does not answer, and the two volumes | `sound.h` | [3.10](#310-sound) |
| One CPU | The emulator and every thread it creates are confined to one CPU | `affinity.h` | [3.9](#39-cpus-and-time) |
| The time of day | `time()` is answered with local time, and `settimeofday()`, by which the Amiga sets its clock, is kept as a difference and not made | `clock.h` | [3.9](#39-cpus-and-time) |
| Switching off | The `reboot()` call that the Amiga's `reboot` command makes from inside the emulator is not made; `/session` is asked to end the session in good order | `power.h` | [3.14](#314-a-real-pc) |
| Threads | See below | `main.c` | |

The supervisor follows every task the emulator creates, because each of
them makes these calls, and it refuses forms of `clone` it has not been
taught: it accepts a `fork`, the emulator's own worker threads (flags
`0xb00`) and the threads of the sound and network drivers (flags `0xf00`,
which also share the file descriptor table), and ends the session on
anything else. The sound driver starts a thread per playback and kills it
afterwards, so a thread that exits does not end the session and its place
in the supervisor's table of 32 tasks is reused. Signals pass through
unchanged: the timer (32), keyboard and mouse (33, 44), the signal with
which helper threads wake the emulator (63), and the page faults the
emulator handles on its own. `main.c` has the tasks and the ptrace events,
`filter.h` the choice of system calls, `tracee.h` and `task.h` the reading
of a task's memory and mappings and the replacing of one of its system
calls.

**The fast page fault** is the least conventional part of the modules
(`kernel/amithlon_compat/fast_page_fault.c`). A modern kernel offers no
supported way for a module to take over a page fault. The module attaches,
through the kernel's function-tracing facility (ftrace), to the internal
function that handles a failed user-mode access
(`__bad_area_nosemaphore`). When the faulting task and address match the
emulator's registration it rewrites the saved instruction pointer exactly
as the old kernel did and skips the rest of the failure path. This depends
on an internal function of one kernel version. It works on 7.2.7, both as
built here from upstream source and as built by a distribution (CachyOS,
with link-time optimisation) (ran); any other kernel version has to be
checked.

Two things the supervisor once did are gone, because other parts took them
over: the fast page fault, which Codex first implemented in the supervisor
and which is now in `amithlon_compat`, and a correction of the length of
SCSI-generic requests, which `amithlon_sg_front` made unnecessary.

### 3.3 Memory

*Known from: read (`runtime/boot.py`, `runtime/include/memory_map.h`,
`runtime/kernel/amithlon_compat/memory.c`,
`runtime/userspace/supervisor/memory.h`); ran both ways.*

**What the emulator expects.** It maps fixed ranges of physical memory from
`/dev/mem`, each at the address equal to its physical address; it asks the
kernel for further ranges and maps those the same way; and it maps the
whole of `0x50000000`–`0xb0000000` at once, as the window in which PCI
cards are ([2.5](#25-three-ways-to-drive-hardware)).

| Range (Amiga address) | What it is | Where it has to be |
| --- | --- | --- |
| `0x000000`–`0x080000` | Chip memory | Fixed |
| `0x081000`, one page | The configuration page ([2.12](#212-patches-configuration-and-amithlonsetup)) | Fixed |
| `0x090000`–`0x0a0000` | A small low bank the emulator maps at start | Fixed |
| `0x100000`–`0xbf0000` | Amiga memory, the low bank | Reported by the kernel; kept where the original had it |
| `0xc00000`–`0xd80000` | Slow memory | Fixed |
| `0xf00000`–`0x1000000` | ROM area | Fixed |
| "The pool": 64 MiB at `0x10000000` in the default virtual machine | Amiga fast memory, the emulator's scratch memory and its JIT code cache | **Anywhere**: the emulator takes its position from the kernel (ran at `0x10000000` and `0x14000000`) |
| `0x50000000`–`0xb0000000` | The window for PCI cards | Fixed; contents only matter where a card is |

**What the modern side does.** A modern `/dev/mem` does not map RAM that
Linux uses, so the memory has to be set aside, and there are two ways of
doing that. `amithlon_compat` picks one when it loads: the first if the
ranges are reserved, the second if not (`amithlon.memory=reserved` or
`allocated` on the kernel command line forces one).

*Reserved*, in the default virtual machine. The kernel command line that
`boot.py` passes reserves each range of the table with a `memmap=`
option, so that Linux never puts its own data there, and the emulator gets
exactly those physical pages. This only works on a machine whose memory
map is known beforehand. The pool is 64 MiB there; that size is a setting
of this test configuration, not a limit of the design.

*Allocated*, on a real machine and in the virtual machine that stands in
for one. Nothing is reserved: a PC's firmware and the kernel itself use
the physical addresses below 16 MiB, and where free memory is differs from
machine to machine. When the module loads it takes two blocks of
physically contiguous memory from Linux, which moves its own data out of
the way where it has to.

- *The pool*, `amithlon.pool=N` MiB (default 256, between 32 and 1024): at
  physical `0x10000000` if those pages can be had, otherwise at the lowest
  place between 32 MiB and `0x50000000` where they can; if no block of the
  full size is found the size is halved, down to 32 MiB. The emulator is
  told where the pool is and maps it at its physical address, so the
  central idea of [2.2](#22-memory-amiga-addresses-are-pc-addresses) holds
  for it: a pointer into Amiga fast memory is a physical address, and DMA
  by an Amiga driver works as before.
- *The first 16 MiB of the Amiga's address space.* These addresses are
  fixed on the Amiga side, so they are backed by a block that lies
  anywhere (above 4 GiB in the runs made), and for them Amiga address and
  physical address differ. Nothing but DMA into chip memory or the low
  bank can tell.

In both cases the supervisor redirects the emulator's `/dev/mem` mappings
that need it to `/dev/amithlon_ram`, a device of `amithlon_compat` whose
file offsets are the addresses the emulator asked for: the low bank and the
PCI window always, everything else when the memory is allocated. The ranges
reported to the emulator are the same either way, with the pool where it
is. The emulator maps the low bank again at every Amiga reset, on top of
the mapping it has, and the supervisor lets that through
([3.11](#311-amiga-resets)).

**The window for PCI cards** is filled in page by page as the emulator
touches it: the page of a PCI card that no Linux driver has, where there is
one, mapped uncached; one spare page of RAM everywhere else, so that a
stray access neither faults nor reaches Linux's memory. From `/dev/mem`
the mapping only worked while no RAM lay in the range, that is with up to
1280 MiB of RAM; `boot.py --memory 4096` works now (ran).

**Executable Amiga memory.** The emulator's own start-up code switches off
the legacy "readable implies executable" behaviour of Linux, which was
harmless on a 2001 kernel that could not enforce it. A modern kernel then
refuses to execute the x86 helper code that AmigaOS loads into fast memory
([2.4](#24-the-amiga-side-and-calling-x86-code-from-68k-code)). The
supervisor adds execute permission to the emulator's mapping of the pool.

Who owns what, in the emulator's address space on this port:

```
0xc0000000  ── end of the address space a 32-bit kernel gave (session.c)
0xb8048000     the emulator, as before
0xb0000000  ── top of the window for PCI cards
0x80000000     cards the Amiga may drive are moved to here and above
0x60000000     64 MB of "video memory": the supervisor's, shared with the
               presenter; nothing is at this physical address
0x50000000  ── bottom of the window; elsewhere in it: one spare page
0x10000000     the pool: real RAM at its own physical address
0x00000000     the Amiga's first 16 MiB: reserved RAM at these addresses,
               or an allocated block that lies somewhere else
```

### 3.4 Display and screen modes

*Known from: read (`framebuffer.h` and `presenter.h` in
`runtime/userspace/supervisor/`, `core_init.c`) and ran.*

**What the emulator expects**: a Linux framebuffer device, `/dev/fb0`,
whose memory it can map by physical address and whose resolution, depth,
palette and picture start it can change ([2.7](#27-screen-modes)). A modern
graphics driver offers none of this.

**What the modern side does.** The emulator opens `/dev/fb0` itself, so a
device has to exist behind that name, but from then on the supervisor
answers every request the emulator makes on it. It behaves like a driver that can switch modes: it reports a pan step of one,
which is what makes the emulator probe its mode table, and accepts any
resolution from 320x200 to 3840x2400 in 8, 16 or 32 bits that fits the
video memory. The "video memory" is 64 MB of ordinary shared memory, which
the emulator is told lies at physical address `0x60000000` and is given
whenever it maps that. (It was 16 MB until 2026-10-13. A screen of
2560x1600 in 32 bits takes 16.4 MB and one of 3840x2160 takes 33 MB; the
window it lies in is free up to `0x80000000`; and only the pages the Amiga
writes to exist, so the size costs nothing. *Ran:* a Workbench of
3840x2160 in 32 bits.) The supervisor records resolution, depth, row length
and picture start on a page it shares with the **presenter**, a child
process that owns the real graphics device through KMS, the kernel's
interface for setting display modes (the device node `/dri-card0` in the
initramfs). About thirty times a second the presenter compares the visible
part of the emulator's memory with what it drew last and converts the rows
that have changed into a 32-bit surface.

What that surface is depends on the graphics device:

- *QEMU's card* (the `bochs` driver) takes any resolution. Whenever the
  Amiga resolution changes, the presenter replaces the surface with one of
  the new size and switches the card to it. A change of screen mode on the
  Amiga is therefore a real change of video mode: the QEMU window resizes
  with it.
- *A screen that cannot change its resolution.* Started by UEFI, the
  firmware of current PCs, the kernel has a display driver that works with every graphics card:
  `simpledrm`, on the picture the firmware left on the screen. It has one
  mode, the monitor's. The presenter then draws the Amiga's screen into a
  surface of that size, enlarged and centred, with black around what it
  does not cover (below). It tells the supervisor the size of the screen,
  and the supervisor refuses larger Amiga modes; since the emulator builds
  its mode list by asking, AmigaOS offers only modes that fit.
- *An AMD or Intel graphics chip* that the firmware's picture is on gets
  Linux's own driver for it, `amdgpu` (since 2026-10-14) or `i915` (since
  2026-10-15; both below). It has the monitor's list of modes, and the
  presenter keeps it in the one the monitor marks as its own, as with
  `simpledrm`: every Amiga screen is drawn into that, enlarged as above.
  Until then a driver with a list of modes would have been switched to
  the Amiga's resolution where the list had it; that path never ran, and
  is gone: on a laptop's panel every such switch is a moment of black,
  and the chip would enlarge the picture its own way, not as
  `amithlon.scale` says. Of several monitors the laptop's own panel (eDP,
  LVDS, DSI) is taken if it is connected, otherwise the first other
  connected one, with the display controller that already drives it.

**With the 3D parts in the image** (`make GL=1`) another program shows the
screen first: `amithlon-gl`, through the graphics chip. The presenter
described here takes over if that cannot start, and the renderer of the 3D
libraries then runs beside it as a process of its own, on the CPU. Which
chips that concerns, and the way they are used before that (OpenGL 2.1), is in
[readme_ppc.md](../readme_ppc.md#supervisor-userspacesupervisor).

`amithlon-gl` sleeps until the Amiga writes to the screen, and takes the
picture at the first write. A program without double buffering copies its
frame into the visible screen from the top down, so the picture can have a
strip of the next frame at the top until the next refresh (the demo Velocity).
`amithlon.settle=1` makes it wait until nothing new has been written for a
millisecond, about five at most (`writes_settle()`). What drawing commands or
a screen swap have made is not waited for; the pictures of the 3D renderer
are, because it writes them into the same memory. It is off by default: the
strips were seen in QEMU only, where the copy is slow, and the wait delays
each picture. *Ran it, in QEMU, 2027-01-01:* with Velocity, pictures taken
while the demo was copying fell from about 20% to 10%, and the strips at the
top from 24 in 246 pictures to 1 in 231; the wait was 2 to 3.5 ms on average,
and the frame rate the same, with Velocity and with Warp3D's gears. Such a
program tears on an Amiga too. Not tried on a real PC.

**amdgpu.** *Known from: read (the driver in Linux 7.2.7,
`drivers/acpi/video_detect.c`); ran in QEMU only as far as "it loads and
is skipped": QEMU has no AMD graphics chip, and no real machine has run it
yet.* The reason for it is the brightness of a laptop's panel: on the
owner's Lenovo (Ryzen 5 7530U) the panel's light is driven by the
graphics chip, and neither ACPI's way nor Lenovo's could change it
([REAL_HARDWARE, section 15](REAL_HARDWARE.md#15-the-keys-for-volume-brightness-and-keyboard-light)).
The kernel has `amdgpu` as a module, with its display part (`DRM_AMD_DC`)
built into it, and ten helper modules (TTM, the scheduler, the buddy
allocator, the display helpers, CEC, ...) that are modules because only it
needs them; the kernel image grows by 4 KB, the initramfs by 4.9 MB
(figures in
[REAL_HARDWARE, section 16](REAL_HARDWARE.md#16-the-amd-graphics-driver)).
`/coreinit` looks for the PCI display controller the firmware's picture
is on (below, "which chip"); if it is of vendor `0x1002`, and `amdgpu/`
is in the stick's firmware directory, it loads the
modules in the order `mkinitramfs.py` wrote into `/gpu/amdgpu` and waits up
to 15 seconds for a DRM card of `amdgpu` on that PCI device, which then replaces
`simpledrm` behind `/dri-card0`. If that card has no monitor connected
and the firmware's picture is still
there, it keeps the firmware's picture. If none comes, it takes whatever
card is left; if `amdgpu` removed the firmware's picture before it gave up, there
is none and the machine powers off with a message that names the menu
entry without the driver. `amithlon.display=firmware` skips all of it,
`amithlon.display=amdgpu` loads the driver even without a chip or its
firmware (which is how it was run in QEMU). The driver is given
`dcdebugmask=0x410`: no "panel self refresh" and no "panel replay". With
either, a laptop's panel keeps showing its last picture until the driver
sends a new one, and the presenter writes into the surface without telling
the driver, which `amdgpu` does not take from a program anyway
(`amdgpu_dirtyfb()` refuses a request that comes from user space). Options
`amdgpu.NAME=VALUE` on the kernel command line are passed to the module
after that one. The firmware, the chip makers' files, is all of
`/usr/lib/firmware/amdgpu` of the build host, 38 MB on the stick:
the driver decides which files a chip needs while it starts, and a missing
one means no picture.

**Which chip.** *Known from: read (`drivers/pci/vgaarb.c`,
`drivers/pci/pci-sysfs.c`, Linux 7.2.7) and the owner's logs.* A laptop
can have two graphics chips, and only one of them drives the panel. The
driver is loaded only for the chip whose PCI device has `boot_vga` 1 in
sysfs: the kernel's VGA arbiter gives that to the device whose memory
holds the firmware's picture, and only failing that to the one that
decodes the old VGA addresses. A display controller that is not
VGA-compatible (class `0x0380`) has no `boot_vga`; it is taken only if it
is the only display controller. `/coreinit` names every display
controller in the log, with which one it took, and waits for the card of
that PCI device (`PCI_SLOT_NAME` in its uevent), since a driver takes
every chip of its maker and the other one may come first. Until
2026-10-15 `amdgpu` was loaded for any AMD chip: on a laptop with Intel
graphics and an AMD chip beside it, it would have started the AMD chip,
found no monitor on it and gone back to the firmware's picture (harmless,
but slow); with two AMD chips it could have waited for the wrong card.
On the Dell M4600 (Intel HD 3000 and an Nvidia Quadro) the kernel chose
the Intel chip in all three logs, and the Nvidia chip, which comes later
on the bus, did not take it over, as it would have if the firmware's
picture had been in its memory: the panel is on the Intel chip there
(Optimus), so `i915` is loaded.

**i915.** *Known from: read (the driver in Linux 7.2.7); ran in QEMU
only as far as "it loads and is skipped": QEMU has no Intel graphics
chip.* The same for Intel's chips, from the GMA of 2004 to Meteor Lake
and Arrow Lake (2024); Lunar Lake and later need Linux's other Intel
driver, `xe`, which is not in the kernel. The reason is again the
brightness: on the MacBook Air there was no backlight device at all.
`i915` registers `intel_backlight` (kind "raw") for a laptop's panel, or
lets ACPI's device (`acpi_video0`, "firmware") register, as the kernel
decides in `drivers/acpi/video_detect.c` (MacBookAir7,2 is listed there
for "native"; the iMac14,1 for ACPI's, because its panel is connected as
DisplayPort). On a machine with Intel graphics ACPI's video driver does
not start until `i915` starts it (`intel_opregion_present()` in
`drivers/acpi/acpi_video.c`): that is why `acpi_backlight=video` gave
the Macs and the Dell nothing. The kernel has `i915` as a module, with
one helper of its own (`intel-gtt`) beside those of `amdgpu`; the kernel
image grows by 16 KB, the initramfs by 1.7 MB
([REAL_HARDWARE, section 17](REAL_HARDWARE.md#17-the-intel-graphics-driver)).
It needs no firmware for a picture. Its display firmware (DMC,
`i915/*_dmc*.bin`), from Skylake on, lets the display go into its power
saving states.
Without the right one the driver says so and keeps the display powered.
The firmware for the GPU's engines (GuC, HuC, GSC) is for drawing and
video. From Alder Lake P on the engines do not start without the GuC's, and
there is no 3D on the GPU then. The stick has every file `i915.ko` names
(up to 0.1.2 a stick had at most the DMC files). Panel self refresh stays as the driver
sets it: `i915` takes the presenter's `DRM_IOCTL_MODE_DIRTYFB`
(`intel_user_framebuffer_dirty()` flushes the surface for the display
and tells panel self refresh and frame buffer compression that the
picture changed). `i915.NAME=VALUE` on the kernel command line is passed
on (`i915.enable_psr=0` if a panel freezes anyway).
`amithlon.display=i915` loads it without such a chip.

The HD Audio part comes with it, and needs a word. `i915` selects
`SND_HDA_I915`, which cannot be left out. With it, the HD Audio
controller of every Intel chipset since Skylake defers its start until
`i915` is there (`sound/hda/core/i915.c` returns `-EPROBE_DEFER`), the
analogue sound with it; here `i915` comes after the sound, or not at all.
The kernel therefore has `snd_hda_core.gpu_bind=0` as a command line of
its own (`CONFIG_CMDLINE`, before the boot loader's): the controller
starts as before, without HDMI sound. On Haswell and Broadwell the HDMI
controller is a separate device that fails as it did before.

**The screen's own resolution as an Amiga screen mode.** The emulator's
table ends at 1280x1024 and has nothing a current panel has
([2.7](#27-screen-modes)), so on the first real PC every mode sat small in
the middle of a 1920x1200 panel. The table is the only source of modes,
but it is data, read anew each time Picasso96 sets the card up, and five of
its entries are never tried. The supervisor writes other resolutions over
four of those, in the emulator's memory, when the emulator asks the
framebuffer device for its current mode, which it does just before it
reads the table:

| Entry | Was | Becomes | Example: 1920x1200 | 3840x2160 |
| --- | --- | --- | --- | --- |
| 3 | 768x576 | the screen's resolution | 1920x1200 | 3840x2160 |
| 5 | 320x400 | half of it | 960x600 | 1920x1080 |
| 6 | 320x256 | a third | (640x400: in the table already) | 1280x720 |
| 7 | 320x240 | a quarter | (480x300: too small) | 960x540 |

A fraction is only added if it is a whole number of pixels, at least
640x400, and not one of the table's own six. The fractions are there
because the presenter shows them enlarged by exactly two, three or four:
they fill the screen with sharp pixels, and on a panel of 3840x2160 the
full resolution makes everything a quarter of the size it was drawn for.
The emulator then tries the entries like its own, keeps them in the depths
the supervisor accepts, and they appear in the ScreenMode preferences as
`builtin: 1920x1200` and so on *(ran: 1920x1200, 1920x1080, 1360x768 and
2560x1600 from the firmware; 3840x2160 and 1366x768 through
`amithlon.mode=`; saved and used at the next boot in 8, 16 and 32 bits)*.

This table and the pixel formats beside it are the only data of the emulator
the supervisor changes, instead of the outcome of a system call. (It also
changes its code in two places, for mistakes in the 68k compiler: one made
GCC's `FMOVEM` with an index an illegal instruction; the other lost the
carry after `ADDX`, `SUBX`, `BTST`, `BCHG`, `BCLR` and `BSET` on processors
whose `BSF` does not keep the flags, which the supervisor tries out first:
`userspace/supervisor/jit.h`.) `/linuxrc` on disk is not touched; an entry is only replaced if it holds exactly what the known
emulator has there, and otherwise the log says so and nothing is added.
The alternatives were weighed and rejected: the emulator does not take a
mode from the device's current mode or from any option; answering a probe
of one resolution with another makes it drop the entry ("Unhappy about
resolution"); a mode defined on the Amiga side with Picasso96Mode would
probably work ([2.7](#27-screen-modes)) but has to be made on every disk,
by a program that does not know the panel, and the CD's own Workbench
could not have it.

The entry's number, from which AmigaOS makes the mode's ID, is left as it
was. Entry 3 is therefore one and the same screen mode to AmigaOS on every
machine, `0x50051000`, "the screen's own resolution". A disk on which it
was saved comes up at the full resolution of whatever screen it is started
on *(test `native`: saved at 1920x1200, started on 1920x1080)*.

On QEMU's card there is no such resolution, and nothing is added.
`amithlon.mode=WxH` on the kernel command line names one, there and on a
real screen (where it must not be larger than the screen), and
`amithlon.mode=none` adds nothing anywhere. A saved mode that the machine
does not offer is not a black screen: AmigaOS opens the Workbench at
640x480 in few colours, as a window that follows the pointer over a
screen of the saved size, and the ScreenMode preferences can be used
*(test `native`, both machines; the same happened before this change with
a saved 800x600 on a screen of 640x480, ran)*.

**Enlarging a smaller screen.** The kernel option `amithlon.scale` says
how:

| | 640x480 on 1920x1200 | 1024x768 on 1920x1080 | |
| --- | --- | --- | --- |
| `fit` (default) | 1600x1200, 2.5 times | 1440x1080, 1.41 times | until it reaches the screen's edge in one direction; pixels stay square |
| `integer` | 1280x960, twice | 1024x768, once | by the largest whole factor; what there was before 2026-10-13 |
| `stretch` | 1920x1200 | 1920x1080 | over the whole screen, shapes distorted |

`fit` is the default because a picture that leaves half the panel black
was the first thing the owner said about the first real start, and because
it costs nothing where a whole factor already reaches an edge: 640x480 on
1280x1024 or on 2560x1440 comes out exactly as with `integer`.

A factor that is not a whole number cannot give every Amiga pixel the same
number of screen pixels. Repeating some more often than others ("nearest
neighbour") makes the strokes of letters uneven, which shows at once in an
8-pixel font; interpolating between neighbours ("bilinear") blurs
everything. The presenter gives each screen pixel the average of the part
of the Amiga's picture that it covers. Enlarging, that part touches at
most two Amiga pixels in each direction: a screen pixel inside an Amiga
pixel gets its colour unchanged, one across an edge a mix in proportion.
The result is sharp pixels of even weight with edges one screen pixel
soft, the same brightness as the original, and with a whole factor exactly
what `integer` gives. It is two small tables per direction (which Amiga
pixel, how much of the next) and one multiplication per screen pixel.

The pointer is part of the Amiga's picture: Picasso96 draws it into video
memory, where every screenshot of this port shows it (the emulator has
messages about a hardware pointer, for its accelerated drivers; nothing
of that kind is asked of this device). And the mouse reports movement,
not positions. So the pointer is enlarged with
everything else and is where AmigaOS thinks it is under any of the three
*(test `scale`, `native`: `drive.py` puts it at a place and finds it there
on the picture)*.

**What it costs.** `amithlon.display_cost` makes the presenter print every
ten seconds how long it spent looking for changes, drawing them and
handing them to the driver. Measured on the `hw` machine under KVM, the
host busy with other tests *(ran, once each)*:

| Amiga screen | Shown as | Nothing changing | Text scrolling in a Shell | Longest single frame |
| --- | --- | --- | --- | --- |
| 640x480, 8 bits | 1600x1200 on 1920x1200 (`fit`, 2.5 times) | 0.2% of one processor | 2 to 3% | 10 to 19 ms; 45 ms for the first, which also clears the screen |
| 1366x768, 16 bits | 1920x1079 on 1920x1080 (`fit`, 1.41 times) | 1.3% | | 38 ms, the first |
| 1920x1080, 8 bits | as it is | 1.7 to 1.9% | | 33 ms, the first |
| 1920x1200, 32 bits | as it is | 5 to 10% | 7 to 12% | 25 ms |
| 2560x1600, 32 bits | as it is | 8 to 9% | | 23 ms |
| 3840x2160, 32 bits | as it is, on QEMU's card | 13 to 17% | | 50 ms |

The figures of one row differ by a factor of two between ten-second
periods of one run, because the host was not idle; they say what order of
cost to expect, no more. The standing cost is the comparison of the whole
visible picture with the copy, thirty times a second, 9 MB at 1920x1200 in
32 bits and 33 MB at 3840x2160: it is the price of not knowing what the
emulator wrote, and it is the same whether or not anything is enlarged.
Enlarging itself is cheap, because only changed rows are drawn. The
presenter runs on another processor than the emulator
([3.9](#39-cpus-and-time)), so none of this is taken from the Amiga. What
`simpledrm` then adds on a real machine, copying the changed rows into the
firmware's framebuffer, is in these figures only as far as QEMU's
framebuffer stands for a real one.

About once a second the presenter also checks that its surface is still
what the device shows and takes the screen back if not: after an Amiga
reset the kernel's text console had it (seen with `simpledrm`).

**Pictures of the screen (Print Screen).** A press of Print Screen, or F13
on an Apple keyboard, saves two PNG files: `NNN-amiga.png`, the visible
part of the emulator's video memory at the Amiga's own resolution, and
`NNN-screen.png`, the presenter's surface at the monitor's resolution, as
the device shows it. They are for telling where a fault in the picture
comes from: in both, the Amiga drew it; only in the second, the presenter
did; in neither, it comes from after the presenter (the driver's copy to
the real screen, or the firmware's framebuffer). That was wanted for the
thin lines on the Dell's screen ([REAL_HARDWARE, 15](REAL_HARDWARE.md#15-the-keys-for-volume-brightness-and-keyboard-light)).
How it goes:

- `amithlon_ps2` keeps the key from the emulator, like the volume keys,
  and `/hotkeys` gets it ([3.5](#35-keyboard-and-mouse)). `/hotkeys` finds
  the presenter by its name, `display`, in `/proc`, and sends it `SIGUSR1`.
  `amithlon-gl`, which shows the screen in an image with the 3D parts, has
  the same name and the same code (`supervisor/picture_take.h`, through
  `gl/picture_gl.h`); its `-screen.png` is the frame the graphics chip drew,
  read back before it is shown. (In 0.1.2 and before it had neither, and
  the key did nothing but log a line.) The mouse pointer is in neither
  file when it is the graphics card's cursor.
- The presenter has that signal blocked and looks for it after each frame
  (`rt_sigtimedwait` with no wait), so a press never cuts into a frame. It
  reads the mode and palette under `display_lock`, copies the visible
  rows from video memory without the lock, as a frame does, and reads the
  mode and palette again: if they changed meanwhile, the copy is taken
  again, up to three times, so that the colours belong to the pixels. The
  Amiga picture is read straight from video memory, not from the copy by
  which the presenter finds changed rows, so neither that comparison nor
  the enlarging has a part in it. Then it copies its own surface.
- A child process writes the files and the presenter goes on drawing. The
  copies cost the picture a few milliseconds (2 to 13 ms on the virtual
  machines); the files take about a quarter of a second, nearly all of it
  `fsync`. One picture at a time: a press while one is being written is
  left out, and the log says so.
- The PNG encoder is our own (`userspace/supervisor/picture.h`, no
  library): 8-bit RGB, no filter, and deflate data in one block with the
  fixed codes of the standard. A run of bytes that repeats the pixel to
  the left or the row above becomes a back-reference, which is all it
  takes for AmigaOS screens, which are mostly flat colour: a 640x480
  Workbench is 45 kB instead of 900 kB, and the 1280x1024 screen that
  shows it enlarged twice 85 kB instead of 3.9 MB. CRC-32 and Adler-32
  are computed as the standards say. Checked against Python's `zlib` and Pillow on 8, 16 and
  32-bit pictures of several sizes, noise included.
- The files go to `amithlon/pictures` on the boot medium, numbered on
  from the highest number there, each written under a temporary name,
  synced and renamed. In the virtual machine, which has no boot medium,
  they go to the disk of shared files if `boot.py --shared` attached one.
  The log gets one line for both files, with the Amiga's mode, the
  screen's size, their sizes, how long it took and how long the picture
  stood still; or what failed (a full or read-only medium is named as
  such), and the session goes on.

*(test `picture`, both machines: Print Screen, SysRq and F13 on Linux's
PS/2 keyboard; the files are on the stick, decode, have the right sizes
and the same pixels as each other and as QEMU's own screenshot. Test
`picturedeep`: the same with the Workbench in 16 bits at 1920x1080, and in
32 bits and in 16 bits of the Amiga's byte order at 800x600, enlarged 1.6 times on the hw machine; the screen's
picture is the Amiga's as the presenter enlarges it, pixel for pixel, and
the colours are the Workbench's.)*

A 32-bit mode is not handed to the card directly, for two reasons. The
card's driver keeps its own copy of every surface and only refreshes the
screen when told to, so drawing straight into a surface would not show; and
the picture start moves around inside video memory. The 32-bit case is
still the cheap one: rows are copied unchanged.

In the boot log the supervisor prints `supervisor: screen modes added to
the emulator's: 1920x1200, 960x600` once and `supervisor: screen mode
800x600, 16 bits` for each mode the emulator sets, and the presenter prints
`display: the screen is 1920x1200 (simpledrm, unknown, 1 video modes) ...`
with the device's driver, the kind of connector (`eDP` for a laptop's
panel through `amdgpu` or `i915`; `simpledrm` does not know it) and the way it
enlarges, and
`display: graphics card switched to 800x600` when QEMU's card has followed.

### 3.5 Keyboard and mouse

*Known from: read and ran. Details, the reasons for the design and the
measurements: [INPUT](INPUT.md).*

**What the emulator expects**: a PS/2 controller at ports `0x60` and
`0x64` that it programs itself, and interrupts 1 and 12 as signals
([2.8](#28-keyboard-and-mouse)).

**What the modern side does**, in one of two ways. `boot.py --input`
chooses; on the kernel command line it is `amithlon.input=bridge` or
nothing (`amithlon.input=ps2` says the same as nothing; the last one on
the line counts).

*`ps2`, the default in the virtual machine, is the original arrangement.*
The emulator talks to the real (here: QEMU's) controller. Linux is told to
keep away from the two devices (`i8042.nokbd=1 i8042.noaux=1`) and
`amithlon_input_irq` passes on the two interrupts.

*`bridge` is for machines whose keyboard and mouse are USB devices*, which
today is nearly all of them; many have no i8042 at all. It is also the way
of a laptop's own keyboard, a PS/2 device that Linux's driver has, and of
its touchpad. Linux drives every input device with its normal drivers, and
the emulator is given a controller that exists only in software:

```
 USB keyboard, USB mouse, PS/2 devices, touchpads
        |  Linux drivers
 Linux input layer
        |  input handler: every key, button and movement
 amithlon_ps2 (kernel module): i8042 + AT keyboard + PS/2 mouse
        |  signals 33 and 44                 ^  port reads and writes
        v  through /dev/irq1, /dev/irq12     |  (ioctl on /ps2-bridge)
 emulator: in/out on ports 0x60, 0x64  --->  supervisor
           each one faults (SIGSEGV)         does the access, steps over
                                             the instruction
```

The supervisor starts the emulator with every I/O port allowed except
those two and answers the emulator's own `iopl(3)` with success without
making the call. Each access to the two ports then stops the emulator; the
supervisor recognises the instruction, performs it through the module and
resumes the emulator behind it. The module models as much of the
controller, the keyboard and a five-button wheel mouse as the emulator and
Amithlon's mouse patch use.

**Touchpads.** A laptop's touchpad is an I2C device that reports where
fingers are, not how far a mouse moved. The kernel has the drivers for it
([3.13](#313-the-guest-kernel)) and `amithlon_ps2` turns its reports into
the mouse's: one finger moves the pointer, two fingers turn the wheel, a
tap is a click, a pad that is its own button is the left or (with two
fingers on it) the right button, and a touch that begins while keys are
typed is taken for a palm. `amithlon.touchpad=mouse` leaves the driver
that asks the touchpad for fingers out, and the touchpad then stays the
mouse it starts as. Ran with QEMU's virtio touch surface in the touchpad's
place (test `touchpad`); no real touchpad and none of the I2C drivers have
run. [INPUT](INPUT.md#touchpads) has the rules. The trackpad of a MacBook
Air or Pro of 2013 to 2015 has a driver of its own, `bcm5974`, which
reports fingers the same way; it has not run either.

**The keys for the PC itself.** Volume up, down and mute, screen
brightness up and down, keyboard light on/off, up and down mean nothing to
the Amiga, and its keyboard table has no code for them: they were never
passed on. `amithlon_ps2` now gives them to `/hotkeys`, a small process
that `/session` starts beside the supervisor, through a second device,
`/ps2-keys` (minor 34; `include/amithlon_ps2.h`). `/hotkeys` steps the
main volume of the Amiga's sound card by 3 dB (the control `/soundinit`
set, Master where there is one; the code they share is
`userspace/alsa_control.h`) and switches it off and on for mute; steps the
screen's backlight in twentieths of its range (`/sys/class/backlight`,
the device of the kind "raw" first, which here can only be that of the
graphics driver `/coreinit` loaded for the screen, `amdgpu_bl0`,
`amdgpu_bl1` or `intel_backlight`; then "firmware" (with Intel graphics
only once `i915` is loaded), then "platform". It was "firmware" first
until 2026-10-14, when ACPI's device had proved useless on the Lenovo
([3.4](#34-display-and-screen-modes), amdgpu). Which of them the kernel
registers at all is decided by `acpi_backlight=`, which the stick no
longer sets: `mkusb.py`, APPEND, has the reasoning); and
the keyboard light (`/sys/class/leds/*kbd_backlight*`) off and back, and
in eighths. Every keyboard counts, a USB keyboard's "Consumer Control"
part too, also one plugged in later, because the module's input handler
sees them all. It writes `/sys` in a mount namespace of its own: `/cdinit`
mounts `/sys` read-only for the emulator, and the emulator's mount stays
so. The log gets what exists at the start, a line for every key with the
device it came from and the new level, and every failure
([REAL_HARDWARE, 15](REAL_HARDWARE.md#15-the-keys-for-volume-brightness-and-keyboard-light)).

Why this way and not the event devices (`evdev`) and a program reading
them, the usual way: the module already sees every key of every
keyboard, hot-plugged ones included, and is the one place that decides
what reaches the Amiga; `/dev` is a fixed, read-only directory here with
no program to make event device nodes as devices come and go; and the
kernel needs no event device interface for it. Test `keys` (volume keys
of a PS/2 keyboard; QEMU has no backlight).

Print Screen (Linux's `KEY_SYSRQ`, with Alt or without; `KEY_PRINT` on a
few keyboards) and F13 go the same way: `/hotkeys` asks the presenter for
a picture of the screen ([3.4](#34-display-and-screen-modes)). Before,
Print Screen did reach the emulator, as the scan codes `0xe0 0x37`, but
the emulator's default key table (the text table at `0xb8177760` that
`init_keyboard` reads, one PC code for each Amiga key) has no Amiga key
for that code, so `inject_key` sent AmigaOS nothing. Only a key map set
with Amithlon's `setconfig keyboardmap` could have given it a meaning,
and that is now lost. F13 was dropped by `amithlon_ps2`, which has no
code for it. Linux has no magic SysRq key here (`CONFIG_MAGIC_SYSRQ` is
off), so Alt-Print Screen is just Print Screen. Test `picture`.

**On real hardware**, once: a USB keyboard and a wireless mouse worked; a
laptop's own keyboard, which Linux had found and the module had taken,
gave no keys, and nobody knows why yet. The same arrangement works in
QEMU (test `laptop`). The module therefore counts what each device sends
and what the emulator takes, and `/session` puts the counts in the log,
with the count of the PS/2 interrupts and the state of the real
controller ([INPUT](INPUT.md#what-the-log-says)).

**Lost keystrokes.** Because the emulator has room for one key
([2.8](#28-keyboard-and-mouse)), two scan codes that reach it with no Amiga
execution between them lose the first. On a virtual machine that happens
whenever the machine stalls for longer than the gap between two key
events, and it did: keys were lost often enough to make scripted sessions
fail. Three things, none of them in the emulator, keep keyboard bytes
apart now: QEMU's virtual keyboard is told to keep a millisecond between
bytes as a real one does (`kbd-throttle`); `amithlon_input_irq` holds a
keyboard interrupt back until the emulator's thread has *run* for 2 ms
since it took the previous one, or is found asleep in the wait of an idle
Amiga (which has then dealt with every interrupt it had), or 30 ms have
passed; and `amithlon_ps2` paces its bytes by the same rule. The path of
a key with the default connection:

```
 key -> keyboard -> i8042 controller -> interrupt 1 -> amithlon_input_irq
     (holds it back until the emulator has run 2 ms since the last key,
      or sleeps because the Amiga is idle)
  -> signal 33 -> emulator reads port 0x60 -> scan code to Amiga key code
  -> CIA serial register (room for one) -> Amiga keyboard interrupt -> AmigaOS
```

The rule is about the opportunity to fetch a key, not about the key having
been fetched, which nothing outside the emulator can see; a machine starved
of processor time still loses keys.

**Where the code is**: `kernel/amithlon_input_irq/`, `kernel/amithlon_ps2/`
(`main.c`, `touch.c`), `include/amithlon_key_pace.h`,
`userspace/supervisor/ps2.h`, and the reports in `userspace/session.c`.

### 3.6 Disks and the CD-ROM

*Known from: read (`runtime/userspace/diskinit.c`, `cd_init.c`,
`cd_bridge.c`, `runtime/kernel/amithlon_sg_front/`, and for the limits
the kernel's `drivers/scsi/sg.c`, `drivers/ata/libata-*.c` and
`drivers/usb/storage/scsiglue.c`) and ran.*

**What the emulator expects**: disk image files and Linux disk devices at
fixed paths, and a CD-ROM drive it can find and command through the SCSI
generic interface of Linux 2.4 ([2.9](#29-disks-and-the-cd-rom)).

**Disks.** An Amiga disk is a file on the host, or, when the kernel
command line names one, a disk or partition of the machine. `init` puts
the files where the emulator looks, in one of two ways:

- In the virtual machine of `boot.py`, QEMU attaches each image as a
  virtio disk (virtio is the family of simple devices made for virtual
  machines) whose serial number says what it is for, and `init` creates
  a device node for it at the emulator's path: `boot` replaces
  `/newdisk/uaefiles/diskfile_haage`, `image` becomes
  `/newdisk/uaefiles/testhard`, and `ide` becomes `/dev/hda`, which the
  emulator finds as it found a real IDE disk. The emulator then reads and
  writes the host's file directly.
- On a real machine (`amithlon.medium=NAME` on the kernel command line)
  the images are files on the medium the machine was started from. `init`
  looks for the partition with that name, mounts it, and makes the first
  two paths links to `amithlon/boot.hdf` and `amithlon/work.hdf` on it.
  First it adds what `amithlon/options.txt` on it holds to the command
  line, behind the kernel's, and puts the result over `/proc/cmdline`
  with a bind mount, so that every later stage and the emulator read the
  options of the file without knowing of it (`options_file`; not with
  `amithlon.options=off`). The kernel's own options cannot come from
  there: it has acted on its line already. No
  other partition of any disk is opened, and `/dev` has no node for any
  disk of the machine, unless one is named:

**The boot medium and an installed disk** (since 2026-12-29). GRUB
(`mkgrub.py`) starts every medium, on a BIOS and on UEFI, with one menu
file; what differs is in `medium.cfg` beside it. The medium is named to
`init` in one of three ways: by partition name (a stick), as `partuuid=ID`
(an installed disk, so that an install medium left in the PC cannot be
taken for it), or as `iso:ID` (the CD image of `mkiso.py`: a CD-ROM or a USB
disk with the file `PCBOOT/amithlon/media-ID`, mounted for reading only, so
that the Amiga's boot disk is a copy in memory and there is no log file).

With `amithlon.boot=auto`, which an installed disk has, `init` looks into the
bootable partitions it gives the Amiga for `S/Startup-Sequence`
(`amigadisk.h`, which only reads, FFS and PFS3). If one has it, the CD's
Workbench is left out and the Amiga starts from the disk.

**The emulator's command line.** The emulator reads `/proc/cmdline` itself,
and hangs at its start, with a black screen, if that is longer than about
500 characters *(ran: 519 started, 573 did not)*. An installed disk's line
is. So the supervisor gives it a shorter one, without the options that are
not for it, in a mount namespace of its own (`supervisor/cmdline.h`, test
`longline`).

**Disks of the machine** (`amithlon.disk=`, since 2026-10-14;
[REAL_HARDWARE](REAL_HARDWARE.md), sections 5 and 13, have the rules and
the guide). `init` resolves each item from `/sys` alone, as it finds the
boot medium: a whole disk by serial number (the device's own, its USB
device's, or the SCSI serial-number page, which for SATA is the drive's)
or by world-wide identifier, a partition by the identifier or name the
kernel read from the partition table. It refuses what is ambiguous, the
boot medium, what is mounted, and whatever carries something other than
an Amiga partition table, nothing, or (a partition) FAT, unless
`amithlon.disk_overwrite=` repeats the name; for that it reads the first
68 kB. What passes becomes `/dev/hda` to `/dev/hdh`, in the order named,
and the log has a line for each with the disk's model and size and what
it carries *(test `realdisk`, on SATA, NVMe and USB)*.

Two of the emulator's system calls are changed for these disks by the
supervisor (`supervisor/disks.h`). It asks every disk for its SCSI address,
and a modern kernel answers for every SATA and USB disk and for each of
its partitions alike, so that two partitions of one disk would be one unit
to AmigaOS: a block device is made to answer "no such request", as an IDE
disk of 2001 did, and the emulator numbers it by its name. And it opens
disks for reading and writing only, taking one it cannot open for absent:
a disk given with `:ro` is read-only in the kernel (`BLKROSET`, by
`init`), and the emulator's open of it is changed to one for reading. Its
writes then fail and AmigaOS shows a write error *(test `realdisk`; ran
with a formatted disk)*.

**More than 4 GiB** works with the FastFileSystem 45.9 of AmigaOS 3.9 and
is destroyed silently by the 40.1 of the Kickstart ROM, which writes 4 GiB
too low *(ran both on a 12 GiB disk; test `bigdisk` for 45.9)*.
`mkdisk.py` therefore stores 45.9 on every disk above 4000 MiB, and makes
several partitions (`--parts`).

**A FAT volume the emulator mounts** (`mkdisk.py --exchange`, the second
partition of a stick). The emulator mounts the partitions of an Amiga
partition table and loads the file systems stored in one, and it looks for
the table in the first 16 blocks of a disk. A FAT32 volume keeps a number
of reserved sectors behind its first block that nothing reads. So the
volume carries, in those sectors, a partition table whose one partition is
the whole volume with the type of the FAT95 file system, and FAT95 itself
(from the original CD) as that type's stored file system, with the
description and the stack the emulator's own FAT mounting would give it.
Given to the emulator as a disk, the volume comes up as `PC0:` with
nothing installed on the Amiga, and stays an ordinary FAT volume to every
other system *(test `exchange`)*.

**Files through Linux** (`PCGet`, `PCPut`, `PCDir`; `amiga/pcfile.s` and
`pcfile_x86.c`): 68k commands that load an x86 file into the emulator, as
Amithlon's drivers do ([2.4](#24-the-amiga-side-and-calling-x86-code-from-68k-code)),
whose functions read and write the files of one directory, `/shared`,
with Linux system calls. `init` makes that a link to `amithlon/shared` on
the boot medium *(test `pcfiles`)*.

Without either, the boot disk is the copy inside the initramfs and what
AmigaOS writes is lost at power-off. Nothing in AmigaOS tells Linux when
to flush and the machine is simply switched off, so a child of `init`
calls `sync()` every second. `runtime/mkdisk.py` makes an empty disk image
with an RDB and one partition, by copying and adjusting the partition
table of the CD's disk image; it can also copy the newer filesystem that
image carries in its partition table, and set the boot priority.

**The CD-ROM** takes three parts, because the kernel's own SCSI-generic
driver does not serve the emulator's requests as it sends them (a 32-bit
program's request layout, used in a way the modern driver does not expect
from a 32-bit caller):

- `cdinit` loads the kernel's CD-ROM drivers and picks the drives: only
  ever devices that say they are a CD-ROM (SCSI type 5), because to a
  modern kernel every SATA disk and USB stick is a SCSI device too. It
  gives each a unit and makes the drives appear as a 2.4 kernel would
  show them: the names `/dev/sga`, `/dev/sgb` …, and in `/proc/scsi/sg`
  the file `host_strs` and lists of devices that hold these drives only
  (units below).
- `amithlon_sg_front` provides the devices behind those names, one per
  unit (`amithlon_sg_front0` …). It accepts the emulator's requests,
  copies the command, the data in either direction and the sense data
  between the emulator's memory and itself, and decides which commands
  are passed on (`judge()` in the module).
- `cdbridge` owns the real drives and carries each command out on the
  kernel's own device of the unit's drive, as an ordinary 64-bit program.

**Units** (since 2026-10-15; until then there was one drive, `/dev/sga`,
and a second drive was never used). The emulator takes every CD-ROM drive
among `/dev/sga` to `/dev/sgp`, numbers them in that order as units of
`cdrom.device`, and looks only when the Amiga starts or is reset
([2.9](#29-disks-and-the-cd-rom)). So:

- Every drive `cdinit` finds gets a unit: the drive made of the image file
  first, then the machine's own drives (SATA, IDE), then the ones on USB,
  each group by its number `sgN`. Built-in before USB keeps the order the
  same whether the kernel found the USB drive or the built-in one first,
  which on the `pc` machine depends on when `ata_piix` is loaded.
- There is one unit more than there were drives, and at least two: an
  emulator that sees no device for a unit at the start would not see it
  until a reset, so the unit for a drive plugged in later must be there.
  Until it has a drive the bridge answers it as an empty drive. With no
  drive at all there are two such units, and the first drive plugged in
  becomes `CD0:`. `amithlon.cd_units=N` (1 to 8) sets the number; with
  fewer units than drives the drives beyond the last unit are left alone.
  `amithlon.cd=none` makes no unit, and AmigaOS has no `CD0:`.
- The emulator drops a device whose SCSI address it has seen already. A
  unit with a drive answers with its drive's address; one without a drive
  with host 255 and the unit as target (`unit_identity()` in the bridge),
  a host number no machine reaches, so that no two units are ever one.
- One bridge serves all units, through one backend device; the module
  numbers the opens of all front devices together and names the unit in
  each piece of work (`amithlon_sg_bridge.h`).

A disk is never a unit: `cdinit` and the bridge take only type 5, and the
module and the bridge check the type of the opened device again *(test
`cdmulti` plugs a USB disk in while a unit is free; it is not taken)*.

**Which commands reach the drive.** The original passed on whatever the
Amiga's software sent, and that is what a CD file system, an audio player
and a program that writes discs need: the emulator hands `HD_SCSICMD`
through and knows nothing of what it carries. So does this port, since
2026-10-12, with a short list of exceptions. (Until then it passed only
the exact commands the emulator had been seen to send while it mounted
one data CD; `amithlon.cd_commands=strict` on the kernel command line
still does.) The exceptions are commands that can leave a drive useless
or changed for good, or that are not commands for the drive at all
(`denied()`):

| Command | Why it is not passed on |
| --- | --- |
| WRITE BUFFER (3Bh) | It is how a drive's firmware is replaced |
| ATA PASS-THROUGH(16) (85h) | It carries any ATA command to a drive on SATA, firmware download and the security lock among them. (A1h, which for a disk is the 12-byte form of it, is BLANK for a CD drive and goes through) |
| SECURITY PROTOCOL OUT (B5h) | It can lock a device |
| PERSISTENT RESERVE OUT (5Fh) | It leaves a reservation that outlasts a power-off. (RESERVE and RELEASE end with the power and go through) |
| SEND DIAGNOSTIC (1Dh) with a parameter list | The parameters are the manufacturer's own. Asking for the self-test alone goes through |
| SEND KEY (A3h) with key format 6 | It sets the DVD region, which a drive allows five times in its life. Other SEND KEYs go through |
| C0h to FFh | Each manufacturer's own commands. In the 1990s some of them read and played audio on SCSI drives; on a drive of today they are for its firmware and calibration |

Everything else goes through: all that reads (data, audio, subchannels,
the table of contents in any form), plays, ejects, locks the tray, sets
modes, and writes, including FORMAT UNIT, with which CD-RW and DVD+RW
discs are formatted, and the command numbers that the standards leave
free below C0h, which a drive refuses by itself. A command of the list is
answered without the drive, the way a drive answers a command it does not
have: CHECK CONDITION with the sense data "illegal request, invalid
command operation code" (5/20/00), which all software for CD drives has
had to cope with.

What makes this tolerable is that the commands can reach CD-ROM drives
only, each unit its own drive: `cdinit` and the bridge choose by SCSI
type, and both the bridge and the module ask the opened device for its
type again and refuse to go on if it is not 5.

**Data and its size.** A command can carry data to the drive as well as
from it; "to and from" in one request, which the Linux interface has for
historical reasons, is taken as the kernel's own driver takes it. One
command carries up to 1 MiB (`ASG_DATA`), in buffers that exist only
while the command does. The limit that counts is the kernel's own for the
drive, which `cdinit` prints: 128 kB for a drive on SATA or IDE, 120 kB
on USB 2, 1 MiB on USB 3 (*read*, and *ran* on QEMU's drives). A request
above either limit fails at once, is logged, and reaches the Amiga
program as an `io_Error` without a SCSI status (*test* `cdcmd`).

**Time.** The emulator gives every command an hour (3,600,000 ms; only its
probe of the drive at start has one second), and the bridge hands that on,
so a command that blanks or closes a disc is not cut short here (*ran*
for the figures, which are in the log; no command that takes long has
been run).

**Status and sense data** come back as the kernel reports them, with one
correction. When a drive on SATA or IDE refuses a command as unknown or
for a wrong field, the kernel hands back the drive's sense data with the
status "good", and the emulator goes by the status: the Amiga was told
that PLAY AUDIO had worked on a drive that cannot play (*ran*; the cause
*read* in the kernel: `scsi_check_sense()` marks such a result, and
`atapi_qc_complete()` sets the status only in a result that is still
empty). The bridge gives such a result the status CHECK CONDITION. With
that, a program on the Amiga sees a refused command as status 2 with the
drive's sense data, on SATA as on USB (*test* `cdcmd`, `cdusb`). The
emulator's `io_Error` for it is -6.

**A changed disc** needs nothing special: "not ready, no medium" and the
unit attention after a change reach the Amiga's file system, which asks
the drive every few seconds, and nothing on the Linux side asks in between
(the kernel's own CD driver is loaded but polls only where a system tells
it to, which this one does not). A tray that the Amiga's software locked
is unlocked by the bridge when the emulator closes the drive, which
includes an Amiga reset: nobody else would, until the power went (*ran*
once by hand: QEMU's drive reported "locked" after the command and "not
locked" after the reset).

**A drive that goes away** (since 2026-10-15). A USB drive with too little
power resets itself and comes back as a new USB device; a person can pull
a drive out and plug it in again. Its old `sgN` is then gone for good, and
the drive comes back under another number, the more so while the bridge
still holds the old one open (*ran*: on an iMac the drive was `sg1` and
came back as `sg3`). The bridge, `cd_bridge.c`, therefore, for each
unit:

- takes error 19 or 6 (ENODEV, ENXIO) from the drive as "the drive is
  gone". From then on it answers every command of that unit itself, as
  an empty drive does: CHECK CONDITION, "not ready, medium not present"
  (2/3A/00). Commands that were with the drive get the same answer. The
  unit's `CDn:` sees an empty drive; the other units go on.
- knows the unit's drive by what it reads in `/sys`
  (`drive_identity()`): for a USB drive the USB device's vendor and
  product numbers and serial number (the port, if it has none); for
  another drive its maker, model, revision and its path in `/sys` up to
  the SCSI host, which is the controller and port. The log says it:
  "/dev/sga: the drive is ..., known by USB 13fd:0842 serial ...". A
  drive never moves to another unit.
- looks through `/sys/class/scsi_generic` for devices of SCSI type 5
  once a second while a unit's drive is missing, and whenever the kernel
  announces a generic SCSI device (a uevent, read from a netlink socket;
  for 3 s after it, once a second, as a drive's files in `/sys` may come
  a moment later). It gives drives to units by these rules only
  (`drives_scan()`). **A unit's own drive** goes back to it, under
  whatever number, at once. **A new drive**, one that belongs to no
  unit, waits while any unit's drive has been away for less than 5 s
  (the 5 s are for a drive that resets itself, which takes some 3.5 s to
  come back, and must find its unit free); then it goes to the first
  unit whose drive is away (a person swapping drives), else to the first
  unit that never had a drive, else to none. **A drive that was there
  all along without a unit** (more drives than units) is never taken:
  with two drives and one unit, a reset of one must not move the Amiga
  to the other. Which drives were there all along is noted at a look at
  which every unit's drive is itself in `/sys` and none is missing: a
  loss is noticed only with the next command, and a drive plugged in
  meanwhile must not count as one that was there. The log names the
  rule. `/dev` is read-only and holds no node for a new drive, so the
  bridge mounts a devtmpfs at `/compat/devtmpfs` in a mount table of its
  own, which nobody else sees, and opens the node there.
- answers the unit's next command (but INQUIRY, REQUEST SENSE and REPORT
  LUNS, as a drive does) with UNIT ATTENTION, "not ready to ready change,
  medium may have changed" (6/28/00), so that the CD file system reads
  the disc again; also when a unit gets its first drive. Then commands go
  to the drive as before.
- lets the emulator's open succeed while the unit has no drive, as at an
  Amiga reset; the open used to fail and leave AmigaOS without CD0:
  until the next reset.

`cdinit` writes the two lists of devices in `/proc/scsi/sg` as copies,
with the drives of the units in their order. The emulator has not been
seen to read them ([2.9](#29-disks-and-the-cd-rom)). The bridge's
answers take the same road as the module's own (`answer_unknown()`).

A command that did not get to the drive or back (a host status, or a
driver status other than "sense data") and has no SCSI status is answered
as a failed command: CHECK CONDITION, "aborted command" (B/00/00),
nothing transferred. The emulator goes by the status and would have told
AmigaOS that such a READ had worked (*seen*: a READ in flight when the
iMac's drive reset came back with host status 7; the answer to it is
*read* in the code, not run). *Test* `cdplug`, with one unit
(`amithlon.cd_units=1`) and a second USB CD-ROM drive there throughout,
which must never be taken: QEMU's USB drive is removed and added again
while the Amiga runs (with another disc, and under a new number because a
USB disk took its old one; then at once); then swapped for a new drive,
which is taken after 5 s; then that one is removed across an Amiga reset
and comes back. CD0: lists the right disc each time. *Test* `cdmulti`,
with a unit for each: the machine's own drive and a USB drive are CD0:
and CD1:, a third drive plugged in later becomes CD2:, and CD1:'s drive is
removed and added again with another disc while CD0: is read. The rules
for a drive that is not on USB going away have not run.

**What the log says.** A command that is not passed on is in the kernel
log once, and then at its 2nd, 4th, 8th repetition and so on, with its
bytes, direction, size, the reason, and what the emulator was answered.
The first use of each command number is there too (at a level that only
`loglevel=7` puts on the screen), which shows what a program sends. The
bridge prints, at the same sparing rate, commands that the kernel refused
to take (too much data for the drive's driver) and commands that did not
complete (a time limit, a cable), and a line when the drive is gone and
when one is back, with its maker, model, `sgN` and how long it was gone.
On a stick all of it is in
`amithlon/log.txt`, whatever the log level.

**Not run:** an audio CD, writing, any real drive. QEMU's drives have no
audio and no writer. What the tests show is the road: a command with data
in either direction arrives at the drive, and the drive's answer arrives
at the Amiga program.

A machine without a drive can be given one made of a file: with
`amithlon/cd.iso` on the boot medium, the kernel's USB mass-storage gadget
presents that file as a USB CD-ROM drive on a USB controller that exists
only in software (`dummy_hcd`), and the rest works as with a real drive
(`amithlon.cd=drive`, `image` or `none` chooses).

At an Amiga reset the emulator opens each unit a second time without
closing the first; the module ends the earlier open
([3.11](#311-amiga-resets)), and the emulator counts its drives again
from `/dev/sga`, which are still the same units.

### 3.7 Network

*Known from: ran; read (disassembly of `amithlon1_net.elf`,
`runtime/userspace/netinit.c`, `runtime/amiga/Start-Network`,
`runtime/amiga/Configure-Network`). Everything about addresses was run on
QEMU's user-mode network and its DHCP server, moved to other networks than
its default; one real router has been asked, once, through a USB adapter
(real). Wireless cards have a part of their own below, run on software
radios only.*

**What the emulator expects**: nothing. The network is Amithlon's generic
route of [2.5](#25-three-ways-to-drive-hardware), unchanged, and its work
is done by x86 code that the Amiga loads into the emulator. Three things
take part:

- **Linux** drives the card. `netinit` loads the driver before the emulator
  starts (the original loaded it from AmigaOS with `pciinsmod`) and brings
  `eth0` up. Linux gets no address. The only packets it sends itself are
  the DHCP questions described below, which it asks in the Amiga's name.
  The card is the first Ethernet interface the kernel has. The Amiga's
  driver opens it by the name `eth0`, so `netinit` gives it that name if
  the kernel chose another: a USB adapter that reports a made-up hardware
  address is `usb0` to the kernel (read: `drivers/net/usb/usbnet.c`; ran:
  QEMU's adapter is one). Without udev nothing else ever renames an
  interface.
- **`amithlon1_net.device`**, a 1 KB device on the Amiga side that follows
  Sana-II, the Amiga's standard for network drivers, loads its x86 half
  from exactly `DEVS:networks/amithlon1_net.elf`. Unit N is Linux interface
  `ethN`. On open the x86 code, running inside the emulator process,
  creates a raw packet socket (`socket(AF_PACKET, SOCK_RAW, ETH_P_ALL)`
  through the i386 `socketcall`), finds the interface, binds to it, and
  starts two threads with `clone`: one blocks in `recvfrom`, one in
  `sendto`. They hand frames to the emulator's main thread through System
  V semaphores and wake it with signal 63; the main thread then copies data
  to and from the Amiga network stack's buffers. A modern kernel accepts
  all of these calls as they are. The only change needed was to teach the
  supervisor the `clone` flags of the two threads.
- **A TCP/IP stack on the Amiga.** AmigaOS 3.9 ships Genesis, whose kernel
  is AmiTCP 4. It is in `OS-Version3.9/OS3.9-Install.lha` on the CD.

The setup CD ([3.12](#312-emulator-patches-and-the-amiga-side-setup))
installs the driver, Genesis and two scripts that start the stack at every
boot. The update's own installer did nothing more for the network than
copy the two driver files into `DEVS:networks` and add `pciinsmod` to
`S:User-Startup`; there are no configuration keys.

**Who owns what on the wire** (ran: a packet capture of a session, and
`ifconfig eth0` on the Amiga). There is one hardware address, the card's,
and one IP address, the Amiga's. Every frame the capture holds was sent by
the Amiga's stack with the card's own hardware address (QEMU's
`52:54:00:12:34:56`), which `amithlon1_net.device` reports to the stack as
its own. Linux has no IP address on `eth0`, answers no ARP and no ping,
and does not route or translate: it is a wire. Linux's packet counters for
`eth0` count the Amiga's frames.

**How the Amiga gets its address** (ran, all of it, in QEMU only). Until
this was added the address was fixed in a file on the Amiga's disk, to the
10.0.2.15 of QEMU's user-mode network, and on any other network the Amiga
had none. Now it is found at every start and nothing about it is kept on
the Amiga's disk:

```
 Linux: /netinit                              Amiga
   brings eth0 up
   writes /amiga-network: "pending"
   leaves a child behind, starts /cdinit      (the emulator starts, AmigaOS boots)
     child: waits for the link
            DHCP: DISCOVER, OFFER,            S:User-Startup -> S:Start-Network
                  REQUEST, ACK                  finds the stack and the card,
            writes /amiga-network:              Run S:Configure-Network (background)
              Set netstate dhcp                   xcat /amiga-network, every second
              Set netaddress 192.168.1.23         while it says "pending"
              Set netmask 255.255.255.0           Execute it: the Set lines
              Set netgateway 192.168.1.1          writes AmiTCP:db/resolv.conf
              Set netdns1 192.168.1.1             starts the AmiTCP kernel
              ...                                 ifconfig eth0, route add default
            stays: renews the lease
```

- **Linux asks, on the Amiga's behalf.** `netinit` contains a small DHCP
  client (`runtime/userspace/netinit.c`, about 350 lines). It speaks
  through a packet socket, the same kind of socket the Amiga's driver uses,
  and builds the IP and UDP headers itself, so Linux still has no address
  and its own IP stack takes no part. It asks with the card's hardware
  address, which is the address the Amiga then sends from, so the lease is
  the Amiga's as far as the server can tell. It sends the host name
  `amithlon`, for the router's list of clients.
- **The answer reaches the Amiga through a file**, `/amiga-network` in the
  initramfs, which is a few lines of AmigaDOS. Amithlon's own `xcat` (a
  command of the update that prints a Linux file, used before only to look
  at `/proc`) fetches it and the Shell executes it. The file is replaced in
  one step, never rewritten in place.
- **The boot does not wait.** `netinit` starts the next stage at once. On
  the Amiga, `S:Start-Network` only finds the stack and the card and sets
  the Shell's path; `S:Configure-Network` does the rest in the background
  while the Workbench comes up. A card needs about two seconds to report a
  link (2.0 to 2.1 s with QEMU's e1000 in every run, 0.5 s with its
  e1000e; the DHCP exchange itself takes no measurable time there), and the answer was
  always there before AmigaOS asked for it; when it is not, the script asks
  again every second.
- **By hand**, for a network without a DHCP server, on the kernel command
  line: `amithlon.ip=192.168.1.50/24` (no DHCP then),
  `amithlon.gateway=192.168.1.1`, `amithlon.dns=192.168.1.1,9.9.9.9`. The
  last two also work with DHCP and then replace what the server says.
  `amithlon.ip=off` gives the Amiga no address. `mkusb.py --ip --gateway
  --dns` writes them into a stick's menu entries.
- **No card yet.** A USB network adapter is found by the kernel a second
  or more after it starts, which can be after `netinit` has looked, and
  it can be plugged in at any time. With no card `netinit` writes `nocard`
  into the file and its child looks again every second, for as long as
  the machine runs; when a card appears it does what it would have done
  at the start. On the Amiga, `S:Configure-Network` starts the stack with
  its loopback interface only, so that the stack's programs work, and
  asks for the file again every five seconds; when it has settings it
  writes `resolv.conf` and configures `eth0` in the running stack, which
  takes the new name servers without being restarted (ran: a name was
  resolved after an adapter was plugged into a machine that had been up
  for half a minute without one; test `usbnet`). The stack's programs are
  on the Shell's path whether or not there is a card: on the first real
  machine, which had none, `ping` was "not available".
- **Nothing found.** After `amithlon.net_wait` seconds (default 60) without
  a link, or with a link and no answer, `netinit` says which of the two in
  the log, the file says `none`, and the Amiga's stack is started with only
  its loopback interface, so that `ifconfig eth0 ADDRESS netmask MASK` in a
  Shell can still give it an address. The Workbench has long been up by
  then. With a screenshot every second, the installed Workbench of the CD
  was there 10 s after power-on with the scripts of before, and at 9 s or
  earlier with these, with a DHCP server and without one: starting the
  stack no longer holds the startup-sequence up.
- **Renewal.** The child stays for the session and asks the server to
  extend the lease when half of it is over (or when the server says), every
  minute until it is answered. It keeps no socket open in between, which
  would be handed a copy of every packet of the Amiga. Ran, by forcing a
  renewal every five seconds (`amithlon.net_renew=5`) through 20 pings and
  an Amiga reset: all answered. The Amiga's stack answers each renewal's
  acknowledgement with an ICMP "port unreachable" to the server, because
  the packet is addressed to it and it has nobody listening on the DHCP
  port; that is one stray packet per renewal and was harmless with QEMU's
  server. What the child cannot do is change the Amiga's address while it
  runs: if a server refuses a renewal or hands out another address, the log
  says so and the Amiga keeps what it has until it is started again.
- **A disk goes from machine to machine unchanged.** The only network file
  on the disk that depends on the network is `AmiTCP:db/resolv.conf`, and
  it is written anew at every start.

**A wireless card** (*ran, all of it, in QEMU, with radios that are
software: tests `wifi`, `wifibad`, `wificable`; read: the kernel's
drivers. No real wireless card has carried a frame yet. The one this was
written for is the MediaTek MT7921 of the laptop of
[3.14](#314-a-real-pc), which has no Ethernet socket.*)

To the Amiga a wireless card is the same wire. A card that has joined a
network as a station presents an Ethernet interface: whole Ethernet
frames go in and come out, and the 802.11 headers and the encryption are
the kernel's business. The one rule of such an interface is that a
station may only send frames with its own hardware address, and that is
what the Amiga does on every card: `amithlon1_net.device` takes the
card's address for its own, and Linux has none of its own to send from.
So nothing above changes: the Amiga's driver opens `eth0` with its raw
packet socket, `netinit` asks the DHCP server through the same kind of
socket, and the answer reaches the Amiga through the same file (test
`wifi`: the address came from the DHCP server behind an access point, the
Amiga pinged the gateway with 1400-byte packets and resolved a name; ARP
and the DHCP broadcasts crossed the access point both ways for that).
What is new comes before the card is a wire, and is all on the Linux side
(`runtime/userspace/netinit_wifi.h`, part of `netinit`):

- **The network's name and passphrase** are the owner's to give, in a
  text file on the stick, `amithlon/wifi.txt`: `ssid=`, `password=`, and
  optionally `country=`. `mkusb.py` puts the file on every stick with the
  two lines empty and comments that say what to write, or fills it in
  (`--wifi-ssid`, `--wifi-password`, `--wifi-country`); any computer can
  edit it. A file and not kernel options, because the kernel prints its
  command line into its messages, which are copied to `log.txt`, the file
  an owner sends when something fails. The passphrase is in `wifi.txt`
  in the clear and nowhere else: `netinit` logs the network's name and
  what happened, never the passphrase (test `wifi` searches the whole log
  for it), and the copy it hands to `wpa_supplicant` is in memory and
  deleted as soon as that has read it.
- **The driver** is a module, loaded only when its card is on the PCI
  bus. `mkinitramfs.py` reads from each driver module which cards it
  drives, which modules it depends on and which firmware files it may ask
  for, and writes that as a table into the image (`/wifi/drivers`);
  `netinit` compares it with the kernel's list of PCI cards. `cfg80211`
  and `mac80211`, the kernel's wireless layers, are modules too and come
  in the same way, so a machine without a wireless card loads none of it.
  Eight families are in the image
  ([3.13](#313-the-guest-kernel) has the list); none has met its card.
- **The card's firmware** is a file of the card's maker that the driver
  hands to the card. These files are neither in git nor in the
  initramfs: `mkusb.py` copies those the drivers name from the build
  host's `/usr/lib/firmware` to `amithlon/firmware/` on the stick, with a
  list of what it took and each file's SHA-256, and the stick's kernel
  command line points the kernel's firmware loader there
  (`firmware_class.path=/medium/amithlon/firmware`). The loader reads the
  files as distributions store them, plain or compressed with zstd or xz.
  A card whose file is missing is one copy away from working: the kernel
  names the file in the log, and it goes into that directory from any
  Linux. For the MT7921 the driver asks for
  `mediatek/WIFI_MT7961_patch_mcu_1_2_hdr.bin` and
  `mediatek/WIFI_RAM_CODE_MT7961_1.bin` (read:
  `drivers/net/wireless/mediatek/mt76/mt792x.h`); both are on a stick
  built on this host, under those names with `.zst` added (ran:
  `mkusb.py`, then a listing of the image).
- **Joining the network** is done by `wpa_supplicant`, the program every
  Linux distribution uses for it, built from pinned source as one static
  program (`runtime/wifi-build/build.sh`: wpa_supplicant 2.12, with libnl
  3.12.0 for the kernel's wireless interface and OpenSSL 3.5.9 for the
  elliptic-curve arithmetic of WPA3, all three on musl 1.2.6; 3.7 MB,
  1.5 MB compressed). It
  scans, authenticates, does the key exchange of WPA2 or WPA3 (whichever
  the access point offers, with the one passphrase; an open network if
  the file has no passphrase), and joins again when the connection is
  lost. A process of `netinit` stays beside it for the session, the
  *keeper*: it starts it, listens on its control socket and writes what
  happens to the log in plain words, and starts it again if it ever ends.
- **Its C library is musl**, built by the same script from pinned source
  for any x86-64 processor. A static program carries its C library's code
  in it, and the rest of the image has none to share (its programs are
  built `-nostdlib`). Until 2026-10-15 `wpa_supplicant` was linked with
  the build host's static glibc. On CachyOS, where it is built, that
  library is compiled for processors of 2013 and later (x86-64-v3), and
  its start-up code, which runs before `main` and asks the processor
  nothing, has AVX2 instructions. On a Dell Precision M4600 (Sandy
  Bridge, 2011: AVX, no AVX2) the program died of one at once, three
  times, and there was no Wi-Fi
  ([REAL_HARDWARE, section 15](REAL_HARDWARE.md#15-the-keys-for-volume-brightness-and-keyboard-light)). With musl the program
  no longer depends on what the host's C library is or was compiled for,
  and it is smaller (3.7 MB where it was 4.9). OpenSSL keeps its code for
  newer processors: it asks the processor before it uses it.
  The tests `wifi`, `wifibad` and `wificable` now run on QEMU's Westmere
  processor (2010, no AVX). Under KVM a processor model only changes what
  the processor reports: the old program ran fine on QEMU's Sandy Bridge,
  because the host's processor still carried out the AVX2 instructions.
  Without AVX in the model the guest kernel never switches on the AVX
  registers, and every AVX or AVX2 instruction then traps, as on the
  laptop. The old program ended with signal 4 three times there, as on
  the laptop; the new one passes. The tests fail if `wpa_supplicant` ends
  of a signal.
- **Cable or wireless.** A cable wins. If a wired card has a link when
  `netinit` runs, or gets one within five seconds, it is the Amiga's
  network as before and the wireless card is left alone. With no wired
  card, or one without a link, the wireless card is renamed `eth0`, the
  only name the Amiga's driver opens (a wired card that had the name is
  set aside as `cable0`), and the network is joined (test `wificable`,
  both ways). The choice is made once for a session, before the Amiga
  opens the interface. `amithlon.wifi=off` leaves wireless cards alone.
- **The boot does not wait for any of it**, and no failure stops the
  Amiga. The choice, the joining and DHCP happen in the child that
  `netinit` leaves behind. If the network has not been joined after
  `amithlon.net_wait` seconds, the log says so and the Amiga is told
  `nocard`, which to its script means "not yet": the TCP/IP stack starts
  on its loopback interface and takes the address whenever the network is
  joined, as it does for a USB adapter that is plugged in late. A wrong
  passphrase and a network that is not there each end that way, with a
  line that says which (test `wifibad`; for the second the line lists the
  networks that are in reach). An access point that was switched off for
  ten seconds was lost and joined again 17 s later without anything
  being done, the Amiga kept its address, and its pings were answered
  again (test `wifi`, on a WPA3 network).

What the log says, from the `wifi` test:

```
netinit: Wi-Fi: the kernel calls the wireless card wlan0; it is now eth0, the name the Amiga's driver opens
netinit: eth0 is up (driver mac80211_hwsim, card hwsim0, hardware address 02:00:00:00:00:00)
netinit: Wi-Fi: looking for the network "Rig Net"
netinit: Wi-Fi: joined "Rig Net" after 7 s: access point 02:00:00:00:01:00, 2437 MHz, signal -30 dBm, security WPA2-PSK, cipher CCMP
netinit: DHCP after 6717 ms (server 192.168.82.2, lease 86400 s): the Amiga gets 192.168.82.15/24, gateway 192.168.82.2, name server 192.168.82.3
```

Three things about radio that a cable does not have:

- *Which channels.* Each country allows its own, and the rules are a
  small signed database (`regulatory.db`, from the build host's
  `wireless-regdb` package, copied into the image with its signature;
  the kernel checks it against the keys in its source). Until a country
  is known the card keeps to what is allowed everywhere: 2.4 GHz channels
  1 to 11, 5 GHz channels only where an access point is heard first, no
  6 GHz (read: `net/wireless/reg.c`). The country comes from the access
  point, which announces it as a rule, or from `country=` in the file.
  (Ran: the kernel loads the two keys and accepts the database. None of
  the rules can be seen at work between software radios.)
- *Power saving* is off (`CFG80211_DEFAULT_PS` is not set): a card that
  sleeps between the access point's beacons delays every packet for the
  Amiga by up to a tenth of a second (read; not measurable in QEMU). A
  driver may still let its card doze by itself; the MediaTek one does,
  after a short idle time (read: `pm.enable` in its `init.c`), and what
  that costs is for the laptop to show.
- *The radio switch* of a laptop. The kernel knows when a card's radio is
  switched off by it (`RFKILL`), `netinit` says so in the log in plain
  words, and `wpa_supplicant` waits for it to be switched on. The laptop
  makers' drivers that can change the switch from software are not in
  the kernel (read; no such switch in QEMU).

**The test rig** (`runtime/userspace/wifi_rig.c`, in the test image of
`make rig` only). No virtual machine can be given a real wireless card.
The kernel's own stand-in is `mac80211_hwsim`: radios that exist in
software and hear each other, and that are to everything above them what
a real card's driver is. The rig makes two. One is the machine's card,
which `netinit` finds as it would a real one. On the other runs
`hostapd`, an access point, built from the same source as
`wpa_supplicant`, with the network name, passphrase and security that the
test asks for; a bridge joins it to the virtual machine's network card,
so that QEMU's DHCP server, gateway and name server are behind the
wireless network and the Amiga is tested end to end. What this cannot
show is everything below `mac80211`: a real driver, its firmware being
loaded, a real radio's range, channels and regulatory rules, power
saving, and access points other than `hostapd`.

Why this way and not another:

| Alternative | Why not |
| --- | --- |
| The Amiga's stack asks for itself | What is installed cannot. `AmiTCP:bin/bootpconfig` (1.17, of 1996) speaks BOOTP, the predecessor, which QEMU answers but a home router need not (assumed); the only mention of DHCP in the whole of Genesis is a "dhcp subprocess" inside its graphical dial program, which works from that program's saved provider settings (read: the strings of the binaries). Nothing a script could run. |
| Linux takes the address and translates for the Amiga (NAT) | Needs the kernel's packet filter and a second, internal network between the two, where now there is one wire; the Amiga could no longer be reached from the network. |
| The kernel's own `ip=dhcp` | Gives the address to Linux, which would then answer on the wire for an address the Amiga uses; the kernel waits for it during boot; the drivers that are modules load too late for it. |
| An address typed into a file on the Amiga's disk | That was the state before: right for one network only, and wrong again when the disk moves. |
| A WPA2 key exchange written for this project, in the style of its other programs | It would be nl80211 over netlink, the four-way handshake, PBKDF2, HMAC-SHA1 and AES key wrap: some 2000 lines of security code with one user and no reviewer, and WPA3 (a password-authenticated key exchange on an elliptic curve) on top if it is to join a current router. `wpa_supplicant` is that code with twenty years of other people's attention on it. The cost is 1.5 MB in the image and a build of four third-party sources, pinned by checksum. |
| `wpa_supplicant` linked with the build host's static glibc | What it was until 2026-10-15. The program then has whatever instructions the host's library was compiled for, and some of that code runs before anything can ask the processor. On CachyOS it had AVX2, and a Dell Precision M4600 of 2011 could not run it. It also needs a static glibc on the host, which some distributions do not ship. |
| Building glibc from source for plain x86-64, in place of musl | Possible, but glibc is not meant to be linked statically: it warns at link time about functions that load shared libraries, and its build is far larger than musl's (the whole of `build.sh` with musl takes under a minute on ten cores). musl is made for static programs; Alpine Linux builds `wpa_supplicant`, libnl and OpenSSL on it. |
| `iwd` in place of `wpa_supplicant` | Smaller and without OpenSSL, but it is told what to do over D-Bus, a message service the initramfs would then need as well, and takes its ciphers from the kernel through a socket interface (AF_ALG) with a dozen more algorithms built in. (Assumed, from what is generally known of it; neither read nor built here.) |
| The build host's own `wpa_supplicant` binary | Dynamically linked against libraries the initramfs does not have, and a different program on every host. |
| `wpa_supplicant` with its own small crypto code, without OpenSSL | That code has no elliptic curves (read: only its OpenSSL and wolfSSL back ends have them, and its Makefile requires them for WPA3), so a network that is WPA3 only, which is what 6 GHz requires and what routers are moving to, could not be joined. It would make the program smaller, by how much was not measured: it was not built that way. |
| The cards' firmware in the initramfs | The initramfs is loaded into memory whole and for good. The files for the eight driver families are 34 MB compressed on this host; one card needs two or three of them. On the stick they cost nothing until a driver asks, and a missing one can be added by copying a file. The price: the drivers must be modules, loaded after the stick is mounted. |
| The network's name and passphrase as kernel options | The kernel logs its command line, and the log is what gets sent around. Menu entries are also the wrong place to type a passphrase with spaces in it. |

Limits, all *read* from the code and not met in a run: only `eth0` is
used, the first card the kernel finds, also when the cable is in a second
one (the log names both); no check that the address is free before it is
used; no IPv6; one DHCP exchange per start, so a cable plugged in after
`amithlon.net_wait` is over means a restart; and an adapter that is
pulled out and plugged in again is a new interface to Linux, which the
Amiga's driver, holding the old one, does not follow. Of wireless
networks: one network, named in the file (no list to choose from, and no
way yet to name it from the Amiga); WPA2 and WPA3 with a passphrase, or
none, but no WPA-Enterprise (user name and certificate, as companies and
universities have it) and no network that wants a web page filled in
first; the card moves to another access point of the same network only
when it has lost the one it has; cable or wireless is decided once for a
session; wireless cards on USB have no driver; no Bluetooth.

The network also works the original way, with the Amiga's own
`powerne2k.device` driving an NE2000 card that Linux leaves alone
([3.8](#38-pci-cards-for-amiga-drivers)); `Start-Network` picks whichever
card the machine was started with. Linux cannot ask for an address on a
card it does not drive, and says so in the file (`nocard`); the Amiga then
uses the addresses of QEMU's user-mode network, the only place such a
machine has been, unless `amithlon.ip=` gives others, which are then in
the file beside `nocard` (ran: the `pci` test for the first, and once by
hand for the second, with 192.168.79.60 on a QEMU network moved there).

The network needs an emulator patch on any modern CPU: without
`patch1_p4.o` the JIT computes checksums wrongly and every packet longer
than about a hundred bytes is dropped
([3.12](#312-emulator-patches-and-the-amiga-side-setup)).

### 3.8 PCI cards for Amiga drivers

*Known from: read (the emulator's disassembly; `drivers/char/irq.c` and
`drivers/pci/pci.c` of the published patch; `runtime/kernel/amithlon_pci/`)
and ran. Details, the differences from the original, what was verified and
what DMA would take on other machines: [PCI](PCI.md).*

**What the emulator expects**: the PCI commands on `/dev/irq31`, the
cards' memory inside its window, `/dev/irqN` for a card's interrupt line,
and `/dev/amipci` ([2.5](#25-three-ways-to-drive-hardware)).

**What the modern side does.** The module `amithlon_pci` supplies all four.

- *Who has a card.* A card belongs to a Linux driver or to the Amiga, never
  both. Anyone may look at any card. The first command that changes a card
  takes it for the Amiga: the module binds itself to the card in the place
  of a driver, so that no Linux driver can bind afterwards. If a Linux
  driver already has the card, the command fails and nothing is written.
  A Linux driver loaded at boot would win that race, so
  `amithlon_pci.claim=VENDOR:DEVICE` on the kernel command line keeps a
  card for the Amiga from the start; `pciinit` loads the module with it
  before the stages that load Linux drivers run.
- *Card memory.* The firmware of QEMU's default machine puts card memory
  just below 4 GiB, out of a 32-bit process's reach. The module moves the
  memory regions of cards that no Linux driver has to
  `0x80000000`–`0xb0000000` by rewriting their base address registers (the
  registers of a card that say where its memory is). The emulator's window
  shows those pages ([3.3](#33-memory)).
- *Interrupts.* PCI interrupt lines are shared between cards. The original
  switched the whole line off at the interrupt controller until the
  emulator had dealt with the card. Here the interrupt is switched off at
  the card where the card can do that (a feature of PCI 2.3), so that the
  line stays open for the cards Linux drives; older cards are handled the
  original way.
- *At an Amiga reset* every card is silenced with the release code its
  driver left, stopped from starting transfers, and given back.

DMA needed nothing: an Amiga pointer into fast memory is a physical
address, and without an IOMMU (hardware that translates the addresses a
card uses) that is what a card puts on the bus. The guest kernel is built
without IOMMU support.

`boot.py --ne2k` adds an NE2000 card and keeps it for the Amiga.

### 3.9 CPUs and time

*Known from: read (disassembly; `runtime/kernel/amithlon_compat/main.c`,
`cpuinfo.c` and `tsc.c`; `runtime/userspace/supervisor/affinity.h`,
`tsc.h` and `clock.h`) and ran with 1, 2 and 4 virtual CPUs; the calendar
clock and the idle emulator ran in QEMU only (test `clock`; measurements
in MULTI_CPU), not yet on the real machine. Details and measurements:
[MULTI_CPU](MULTI_CPU.md); the 32-bit limit and its remedy:
[CPU_FREQUENCY_LIMIT](CPU_FREQUENCY_LIMIT.md).*

**What the emulator expects**: one processor, one time-stamp counter, its
rate on the last `cpu MHz` line of `/proc/cpuinfo`, and a kernel that
compares timer deadlines with that counter ([2.11](#211-time)).

**What the modern side does.**

- *The timer.* `amithlon_compat` turns a deadline into a kernel
  high-resolution timer. A deadline is a value the emulator read from the
  counter of whichever CPU it was on, so the module accepts one only when
  the counters are known to be comparable: there is one CPU, or the kernel
  considers the counters of all CPUs synchronised, or the calling task can
  run on one CPU only. Otherwise the request fails and the kernel log says
  why.
- *One CPU for the emulator.* The supervisor confines the emulator, and
  with it every thread the emulator creates, to one CPU (number 0, or
  `amithlon_cpu=N`; `amithlon_cpu=any` switches this off for experiments).
  The emulator's threads share memory and the program was compiled for one
  CPU, where threads can only interleave between instructions; and it makes
  the timer independent of whether the counters agree. Linux uses the
  other CPUs for the presenter, the CD-ROM bridge, sound, network and its
  own work. No measurable cost was found.
- *The rate.* A modern `/proc/cpuinfo` has a block per CPU, and its `cpu
  MHz` is the frequency a core is running at just now, not the rate of the
  counter. `amithlon_compat` provides `/proc/amithlon_cpuinfo`, with one
  processor and the rate the kernel measured for the counter (the number
  the module converts deadlines back with), and `coreinit` mounts it over
  `/proc/cpuinfo`.
- *The calendar clock: local time for the Amiga.* Linux keeps UTC, set at
  boot from the PC's clock chip, which keeps UTC too unless Windows set
  it. AmigaOS shows what it is given ([2.11](#211-time)). The supervisor
  therefore answers the emulator's `time()` itself
  (`supervisor/clock.h`): Linux's time moved to a time zone. The zone
  travels as one line, the rule that is the last line of every file of
  the zone database (`CET-1CEST,M3.5.0,M10.5.0/3`: an hour ahead of UTC,
  summer time from the last Sunday of March to the last of October), on
  the kernel command line as `amithlon.timezone=`; `mkusb.py` and
  `boot.py` take it from the machine that builds, and
  `userspace/timezone.h` works out the offset for any moment without a C
  library or zone files (compared with the zone database for every zone:
  test `clock`). Three other ways were weighed. Running Linux on local
  time, as the original did, is the least code, but every other part of
  the system would then have a clock that is wrong by the zone and jumps
  with summer time. The kernel's own zone setting (`settimeofday()` with
  a zone) changes nothing for the emulator: `time()` does not look at it.
  A zone file for the emulator's C library does nothing either: the
  emulator converts to local time only on the way to `/dev/rtc`.
  - *Summer time.* An Amiga that is running when the clocks change keeps
    counting and is an hour off until its next reset or start, when it
    reads the new time. It is not moved: AmigaOS reads its battery clock
    only then, a real Amiga behaves the same, and a clock that jumps
    under running programs is worse than one that is an hour off.
  - *The Amiga sets its clock.* The emulator's `settimeofday()` is not
    made. The supervisor keeps the difference between what the Amiga
    asked for and the PC's clock, and adds it to every later answer: the
    Amiga keeps its time through resets, until the PC is switched off.
    Linux's clock is not changed, and the PC's clock chip cannot be: the
    kernel has no `/dev/rtc` (the emulator then logs `Could not access
    /dev/rtc` and goes on: read) and does not write the chip itself. That
    was so before as well; what changed is that the Amiga's
    `settimeofday()` used to set Linux's clock. Another
    operating system may own that chip.
  - *A clock chip on local time* (a PC that also runs Windows):
    `amithlon.rtc=local`, and `/init` moves Linux's clock back by the
    zone before anything else runs (`userspace/local_clock.h`).
  - *File times.* `/init` also tells the kernel the zone's offset, which
    the FAT file system of the boot medium uses for its file times: they
    are local time, as every other system reads them. `/session` renews
    the offset when summer time begins or ends.
  - The virtual machines have a clock chip on UTC like a real PC
    (`boot.py --rtc local` for the other kind) and are given the host's
    zone, so the Amiga in a window shows the host's time. Until
    2026-10-13 their chip ran on local time, which hid that a real PC
    showed the Amiga UTC.

- *Idling: the emulator sleeps when the Amiga has nothing to run.* The
  command line that `boot.py` and the stick pass has `crusoe`
  ([2.11](#211-time)), and an idle Workbench takes a few percent of one
  processor (measured: [MULTI_CPU](MULTI_CPU.md#an-idle-amiga)). Until
  2026-10-13 it had `nosleep`, inherited from the experiments this port
  grew out of, and the emulator took a whole processor whatever the Amiga
  did. `nosleep` had been added for one reason: at its start the emulator
  asks for a timer signal a few microseconds ahead and then waits for it
  without looking whether it is already there, ten times. The kernel of
  2001 sent that signal from its next timer interrupt; a
  high-resolution timer can deliver it before the wait begins, and the
  emulator then waits for ever. `crusoe` cures exactly that and leaves
  the sleeping alone. One part of the modern side had come to depend on
  the spinning: the rule that paces keyboard bytes by the running time of
  the emulator's thread, which now also accepts a thread that is asleep
  in the idle wait ([3.5](#35-keyboard-and-mouse)). Adding the word
  `nosleep` to the command line brings the old behaviour back.

- *A counter too fast for the emulator.* A rate above 4294.967 MHz cannot
  be told to the emulator, which takes it over in 32 bits; the Amiga's
  clock and timers would run several times too fast, and some current
  desktop processors are above that. On such a counter, and only there,
  the emulator is shown another one: the real counter shifted right by
  one bit, at half the rate. The supervisor makes `RDTSC` fault in the
  emulator's tasks (`prctl(PR_SET_TSC)`), `amithlon_compat` answers the
  fault inside the kernel with the shifted value (an ftrace hook on
  `fixup_vdso_exception()`, tied to the kernel version like the fast page
  fault's), reports the halved rate in its `cpuinfo`, and reads timer
  deadlines as values of the shifted counter. If the hook does not
  attach, the supervisor answers the faults itself, more slowly. In a
  virtual machine on a processor with TSC scaling, `boot.py` has KVM give
  the guest a counter at half the host's rate instead. Tested with the
  scaling forced on a 3 GHz counter (the Amiga's clock keeps time, the
  regression passes; a read costs 3 µs more, at about a thousand reads a
  second); **never run on a counter that is above the limit.**
  [CPU_FREQUENCY_LIMIT](CPU_FREQUENCY_LIMIT.md).

### 3.10 Sound

*Known from: read (disassembly of `amithlon.elf`; `sound/pci/intel8x0.c`,
`sound/hda/` and `sound/core/oss/` of the kernel) and ran, in QEMU.
Details, measurements and what remains wrong:
[SOUND](SOUND.md).*

**What the emulator expects**: nothing; the sound driver is x86 code loaded
by AmigaOS ([2.10](#210-sound)). The driver expects an OSS sound device,
`/dev/dsp0`, whose buffer it can map.

**What the modern side does.** No bridge had to be written. The kernel
still provides OSS through emulation modules of ALSA, its current sound
system. The card drivers are built into the kernel: HD Audio with the
codec drivers of real machines, USB sound, the Xonar cards, and the AC97
card QEMU has by default. `soundinit` waits for the cards, chooses one
output (a real machine has several: the codec of the mainboard, the HDMI
outputs of the graphics card, a USB headset), switches that card's mixer
on, which nothing else would do, loads the OSS emulation for that output
and switches it to "direct" mode for the emulator, without which the
driver's mapping of the buffer is refused. `amithlon.sound=` and
`amithlon.volume=` on the kernel command line override the choice and set
the volume.

```
 Amiga program -> ahi.device -> amithlon.audio (68k) -> mixes into
   the card's ring buffer, mapped into the emulator from /dev/dsp0
   (snd-pcm-oss, direct mode) -> the card's driver (snd-hda-intel,
   snd-usb-audio, snd-intel8x0...) -> the card -> loudspeakers, or
   QEMU's audio backend and the host's sound

 helper thread of amithlon.elf: polls the card's position, and for each
   fragment played sends signal 63 -> emulator -> Amiga interrupt ->
   AHI fills the next fragment
```

Three things were adjusted for quality. The buffer is 8 fragments of 1024
bytes (46 ms) and not the 3 fragments the driver asks for, which neither
suit the AC97 card's driver nor QEMU; the supervisor drops the driver's request
so that this layout applies. The driver stops the card a whole buffer
before the card has played the end of a sound; the supervisor holds that
request back until the card has played what was written. And the setup CD
replaces the `ahi.device` of the CD's Workbench, which drops a sample at
every buffer, with version 6.7 if the archive that has it is at hand.

Two more things were needed for cards other than QEMU's AC97. The driver
gives up on a card that cannot record (an HDMI output, many USB devices),
because of one question ALSA's emulation refuses to answer for such a
card; the supervisor answers it. And the driver sets the card's volume to
full each time it opens it; with `amithlon.volume=` the supervisor keeps
those requests from the card and the volume is the one `soundinit` set.

**What has run where.** All of it has run on QEMU's sound cards: AC97,
HD Audio with QEMU's three simple codecs on both of its controllers, and
its USB sound device. One real sound card has played, the Realtek ALC257
of a laptop: `soundinit` chose its analog output over the HDMI outputs of
a second card, found Master off and at 0 and set it to -9.75 dB, and the
owner's word for what came out of the speakers is "perfect" (real, one
start, by ear). What QEMU's HD
Audio cannot show (the controls of a real codec, sockets that report,
HDMI) is listed in [SOUND](SOUND.md), and what to look at when a real
machine is silent in [REAL_HARDWARE](REAL_HARDWARE.md).

### 3.11 Amiga resets

*Known from: read and ran. Details: [RESETS](RESETS.md).*

**What the emulator expects**: that the things it does again at a reset
work a second time ([2.6](#26-starting-running-and-resetting)): mapping the
low memory bank on top of itself, opening the CD-ROM drive again, and
requesting its interrupts again.

On this port all three failed at first, and in a way that hid the fault.
The supervisor refused the second mapping of the low bank; the emulator
aborted; its parent process started a new emulator, which booted the Amiga
from cold. So every reset looked like a reset but was a crash and a cold
start, and whatever was meant to survive the reset was lost: the "ROM
Update" of AmigaOS 3.9's BoingBag 2, which SetPatch loads into memory
before resetting into it, was loaded again and again for ever.

**What the modern side does now.**

- The supervisor lets the low bank be mapped again when what is in the way
  is the low bank itself at its own address, as the kernel would
  (`supervisor/memory.h`).
- `amithlon_sg_front` ends the earlier open of a CD-ROM unit when the
  same process opens it again.
- `amithlon_input_irq` and `amithlon_ps2` look for a byte that arrived
  while the interrupts were given back (usually the release of the keys
  that caused the reset) and begin with the interrupt for it; otherwise
  the controller raises no further interrupt and keyboard and mouse are
  dead.

The supervisor also prints `a task of the emulator was ended by signal N`
when one dies of anything but the emulator's own `SIGKILL`, so that a
crash which the parent process papers over shows in the log. The
emulator handles most faults itself, so every `SIGSEGV`, `SIGBUS`,
`SIGILL` and `SIGFPE` it is given is only noted (`fault_note`); when the
task then dies of that signal, the line adds the address of the last
fault, its `si_code` and the instruction that made it: `... ended by
signal 11: the last fault it was given was at the address 0xfffff010
(code 1), by the instruction at 0x103d33b8`. An instruction below
`0x10000000` is the emulator's own program; one in Amiga memory belongs to
x86 code that AmigaOS loaded (an ELF object, a driver). *Measured
(2026-10-25, QEMU):* the CD's `elftest` with an `elftest.elf` whose
`test1` writes to `0xfffff010` gave that line, and the emulator started
again by itself: a fault in loaded x86 code ends the emulator.

### 3.12 Emulator patches and the Amiga-side setup

*Known from: read (disassembly of the patch objects, the update's readme
files, `runtime/mksetupcd.py`, `runtime/amiga/install`) and ran. Details,
all twelve patches one by one, and what is installed where:
[SETUP_AND_PATCHES](SETUP_AND_PATCHES.md).*

The CD's small Workbench knows nothing of the Amithlon update: its
`AmithlonSetup` is version 1.16, which has no patch loader, and it has no
generic sound or network driver. An installed AmigaOS 3.9 has
`AmithlonSetup` 1.25 and five patches of 2001. `runtime/mksetupcd.py`
builds one CD image from the original media, and `execute CD0:install` on
it does everything once, on either kind of boot disk:

- **Patches.** `AmithlonSetup` 1.52 and nine of the update's twelve
  patches. The three left out are for FAT partitions, ZIP drives and the
  parallel port. Two of the nine are known to be needed here:
  `patch1_p4.o`, without which compiled 68k code that uses `ADDX`, `SUBX`
  or the bit instructions can compute wrong results on a modern processor
  (found through the network, whose checksums failed), and
  `patch3_mouse.o`, without which Caps Lock does nothing.
  `patch1_right_ctrl.o` cures a right Ctrl key that sticks.
- **Sound.** Amithlon's AHI driver, AHI preferences that select it, the
  `AUDIO:` handler, a test tone, and `ahi.device` 6.7 if available.
- **Network.** `amithlon1_net.device`, Genesis, and the scripts
  `S:Start-Network`, which `S:User-Startup` runs at every start, and
  `S:Configure-Network`, which the first starts in the background and
  which takes the address of the day from the Linux side
  ([3.7](#37-network)). **A disk set up before 2026-10-12 has only the
  first script, in a version with QEMU's address written into it: it works
  as before in QEMU and has no network anywhere else, until `install` is
  run on it once more.**

On an installed AmigaOS 3.9 everything goes onto the system disk. The
CD's Workbench has under 1 MB free, so there the TCP/IP stack and the tone
go to a second disk, which must be formatted as the volume `Work`.

The original mechanism is used unchanged: the patches are loaded by
Amithlon's own loader as the first command of the startup-sequence, and
`dumplog` shows each one announcing itself.

### 3.13 The guest kernel

*Known from: ran (built it; every test of section 4 runs on it); read
(`runtime/kernel-build/`).*

The guest does not run the host's kernel. `runtime/kernel-build/build.sh`
downloads Linux 7.2.7 from kernel.org, checks it against a SHA-256 kept in
the script (and, with `build.sh signature`, against the release's PGP
signature), and builds it with the configuration in
`runtime/kernel-build/amithlon.config`. That file is applied on top of
`allnoconfig`, the kernel's "everything off" starting point, so it lists
everything the system needs and says why: 326 options, against the several
thousand a distribution switches on. The result is a 7.2 MB `bzImage` and
77 modules. The second half of the file is for real hardware
([3.14](#314-a-real-pc)): the EFI stub, the firmware's framebuffer, x2APIC
and MSI, USB storage, AHCI, NVMe, FAT, contiguous allocation, processor
frequency drivers, the sound cards and four network drivers. The last 44
options were added after the first start on a real machine, a laptop
(2026-10-13), and made the image 0.3 MB larger: the drivers of USB
network adapters (ASIX, Realtek, the CDC classes, RNDIS); the embedded
controller of a laptop and the power button; and what a laptop's touchpad
needs, which is the I2C controller of AMD and Intel chipsets, the GPIO
controllers of AMD chipsets and of twelve Intel generations, HID over I2C
and the multi-touch driver. Power management was still left out (it came
on 2026-10-25, [3.14](#314-a-real-pc)). The last
52 are for wireless network cards ([3.7](#37-network)) and made the image
0.2 MB larger and the modules 50 more: the kernel's two wireless layers
and the drivers of eight families of cards, all as modules that are
loaded only for a card that is there (MediaTek MT7921/MT7922 and MT7925;
Intel `iwlwifi` with its three halves; Realtek `rtw88` and `rtw89`;
Qualcomm Atheros `ath9k`, `ath10k`, `ath11k`), and, built in, the
ciphers of WPA2 and WPA3, the radio switch, compressed firmware files,
Unix sockets for `wpa_supplicant`, and what it takes to check the
signature of the regulatory database. Compressed, the drivers of all
eight families add 2.7 MB to the initramfs (the MT7921 alone: 0.2 MB, and
1.0 MB for the two layers every one of them needs), which with
`wpa_supplicant` is now 11.2 MB where it was 5.5; `make initramfs
WIFI_DRIVERS=mt7921` builds one of 8.7 MB. Two more modules,
`mac80211_hwsim` and the bridge, are built for the test image only. The
last 16, of 2026-10-14, are for a laptop's keys
([3.5](#35-keyboard-and-mouse)) and two machines of the owner's, all built
in: the backlight class, ACPI's video driver (with WMI), the Lenovo IdeaPad
driver, `hid-apple`, the Apple SMC (with the hardware monitoring class),
`apple-gmux` and `apple_bl`; the trackpad of the MacBooks of 2013 to 2015
(`bcm5974`); and Broadcom's Tigon3 Ethernet (`tg3`), which the iMac of 2013
has. They made the `bzImage` 124 KiB larger (7,025,664 to 7,152,640
bytes); the initramfs grew by 8 KB, for `/hotkeys`.

Things the configuration taught about what the system really depends on,
each found by leaving it out:

- The emulator opens `/dev/fb0` itself before the supervisor takes over its
  framebuffer requests, so the kernel's fbdev emulation has to be there.
- The supervisor answers those requests by writing into the emulator's
  memory with `process_vm_writev`, a system call that is optional
  (`CROSS_MEMORY_ATTACH`).
- The Amiga's clock is right only because the kernel sets its own from the
  PC clock at boot (`RTC_HCTOSYS`); under KVM it would otherwise start
  from the hypervisor's clock, and on a real machine in 1970.
- The embedded controller of a laptop (`ACPI_EC`) has been an option of
  its own since Linux 6.14, and a configuration that starts from nothing
  does not have it. Nothing in QEMU misses it. The first real machine ran
  without it.
- The kernel build uses the calculator `bc` in two places, this host has
  none, and the stand-in the build puts in its place
  (`kernel-build/bc-timeconst.py`) knew only the first. The second is the
  table of object identifiers that the kernel's certificate parser looks
  names up in; its generator does not check whether `bc` worked, and with
  the stand-in it wrote a table with a zero in place of every number. No
  certificate could be read, and nothing said so for as long as nothing
  needed one. The signature on the regulatory database of wireless cards
  was the first thing that did (`Problem loading in-kernel X.509
  certificate (-65)`). The stand-in now does both. A host with `bc`
  installed never had the fault.
- `ETHTOOL_NETLINK` is on only to make helper code built-in that
  `virtio_net` needs and no boot stage loads. `DRM_SIMPLEDRM` was first
  switched on for the same kind of reason (helper code for `bochs`); it
  has since become the display driver of a machine started by UEFI.

Building the same source twice gives bit-identical `bzImage`, `vmlinux` and
modules on the same machine. The compiler is not pinned: the build uses
whatever clang is installed (22.1.8 here), and nothing has been built with
gcc. `make KERNEL=host` still builds the modules for the kernel the host is
running and boots that instead.

### 3.14 A real PC

*Known from: ran, in QEMU; and one start on one real machine, a Lenovo
laptop, on 2026-10-13 (real). The user's guide, the test results, that
start's result and the list of what only a real machine can show:
[REAL_HARDWARE](REAL_HARDWARE.md).*

What was specific to QEMU's default PC, and what was added beside it:

| Was | Now also |
| --- | --- |
| QEMU hands the kernel over (`-kernel`) | `runtime/mkusb.py` builds the image of a USB stick: one FAT32 EFI system partition with a boot manager (systemd-boot) and one EFI program, `EFI/Linux/AMITHLON.EFI`: systemd-stub with the kernel, the initramfs and the command line of each menu entry (a unified kernel image with one profile for each). UEFI firmware starts it. More options are a text file on the stick, `amithlon/options.txt`, which `/init` adds to the command line ([REAL_HARDWARE](REAL_HARDWARE.md), section 2). |
| `memmap=` reservations at fixed physical addresses | Memory allocated when `amithlon_compat` loads ([3.3](#33-memory)) |
| The emulator's window for PCI cards mapped from `/dev/mem`, which fails with RAM in the range | Mapped through `/dev/amithlon_ram`, page by page |
| The `bochs` graphics driver, loaded by name | The firmware's framebuffer through `simpledrm`; the presenter enlarges and centres ([3.4](#34-display-and-screen-modes)). For the AMD or Intel graphics chip the firmware's picture is on, its own driver, `amdgpu` with its firmware from the stick (works on the Lenovo) or `i915` (not yet run on a real machine) |
| Disks: virtio, told apart by serial number | Image files on the boot medium, found by the partition's name ([3.6](#36-disks-and-the-cd-rom)) |
| The CD-ROM drive: the first SCSI generic device, on PIIX IDE | Every device of SCSI type CD-ROM, each a unit of its own, never another kind; or an ISO file on the medium; units waiting for a drive plugged in later; or none |
| Keyboard and mouse: PS/2 | `amithlon.input=bridge` on the stick ([3.5](#35-keyboard-and-mouse)): USB devices, a laptop's own keyboard, its touchpad |
| The log: the serial port | Also a file on the medium, with all kernel messages, and the screen; the machine stays on for a while when the emulator has ended |
| A machine that is switched off by closing a window | The power button, pressed briefly: the kernel's small power button driver signals process 1, and `/session` gives AmigaOS two seconds, stops everything, syncs, unmounts the boot medium and powers off. The Amiga's `reboot powerdown` and `reboot` of the Amithlon update end the same way (the supervisor catches the emulator's `reboot()` call). Writes are still flushed every second, for the machine that is just cut off. |
| A network card that is there when Linux starts | Also a USB network adapter, found late or plugged in while the Amiga runs ([3.7](#37-network)) |
| A network cable | Also a wireless network, named with its passphrase in a text file on the stick; the card's driver is loaded for the card that is there and its firmware read from the stick ([3.7](#37-network)). Run on software radios only |

The machine that stands in for a real one is `boot.py --machine hw`: QEMU's
q35 with UEFI firmware (OVMF), 4 GiB, the stick as a USB mass-storage
device on xHCI, a USB keyboard and mouse, no PS/2 controller, the CD-ROM
drive on AHCI, no virtio device, and nothing passed to the kernel from
outside. `regress.py --machine hw` runs the tests of section 4 on it.
(`--input bridge-ps2` gives it a PS/2 keyboard and mouse in place of the
USB ones, as a laptop has.)

**The one real start** (real; [REAL_HARDWARE, section
11](REAL_HARDWARE.md#11-the-first-real-start-a-lenovo-laptop-2026-10-13)).
On a Lenovo laptop with a Ryzen 5 7530U the stick started and the
Workbench came up; sound was "perfect" on its Realtek codec, the first
real sound card; a USB keyboard and mouse worked; every screen mode
offered worked on the 1920x1200 panel; the Amiga's clock was exact over
five minutes, although the firmware had left the cores' time-stamp
counters out of step and Linux had given the counter up for itself (the
emulator stays on one core). The laptop's own keyboard and touchpad gave
nothing, there was no network because the laptop has no Ethernet socket,
and the power button did nothing. The power button, USB network adapters,
the touchpad's drivers and conversion, and the diagnostics for the
keyboard were added the same day and have run in QEMU only; why the
keyboard was dead is not known ([3.5](#35-keyboard-and-mouse)).

Switching off and power management: until 2026-10-25 the kernel was
built without `CONFIG_PM`, because its configuration starts from
`allnoconfig` and nothing asked for it; gma500 does not work without it
(BUGS_TO_REPORT, 5), so it is on now, with the
HD Audio driver's power saving still off (`SND_HDA_POWER_SAVE_DEFAULT=0`),
and `amithlon.pm=off` keeps every device awake
([REAL_HARDWARE](REAL_HARDWARE.md#power-management-on-or-off)). ACPI's
power-off does not depend on it (read: `drivers/acpi/sleep.c` is built for
`ACPI_SYSTEM_POWER_STATES_SUPPORT`; ran: both virtual machines go off).
The lid of a laptop has no driver, and with no suspend in the kernel
(`SUSPEND` stays off) nothing could react to it.

Known not to work on a real PC: sound over HDMI or DisplayPort (it needs
the graphics card's own driver; with `amdgpu` an AMD chip now has one,
and nobody has tried whether its HDMI sound comes; Intel's HDMI sound is
switched off on purpose, [3.4](#34-display-and-screen-modes), i915), machines
that can only boot the BIOS way. (A processor above the 4.29 GHz limit is
provided for, [3.9](#39-cpus-and-time), but none has run it.) The network
takes its address from the network it finds ([3.7](#37-network)), which
was run against QEMU's DHCP server on several networks and against no real
router but one, once; the kernel has drivers for the wired cards of
current mainboards, for USB network adapters, and for the wireless cards
of eight families, none of which has met its card.

## 4. What works and what does not

Everything here is in QEMU 11.1.1 on an x86-64 Linux host, with the image
built from `runtime/` and the guest kernel 7.2.7, except what is marked
**real**: on 2026-10-13 the owner started the system once on one real PC,
a laptop ([3.14](#314-a-real-pc)).

### 4.1 How each thing is known

| Word | Meaning |
| --- | --- |
| **owner** | The project's owner has done it at the keyboard, in the QEMU window, and seen it work. |
| **test** | `runtime/regress.py` repeats it at every run: thirty-five tests, about an hour, named in the table below (the thirty-fifth, `keys`, of 2026-10-14, was run with `boot`, `typing`, `laptop`, `touchpad`, `sound` and `power` on both machines, not in a whole run). The whole run passed on the tree of 2026-10-13 before the three tests of wireless networks were added (two virtual CPUs; `scale` is for the `hw` machine and skipped on the default one); with them, on a busy host, four tests failed in the full run for want of time and passed when repeated. The whole run of all thirty-four on the tree of 2026-10-14 (`38fd7b6`) passed on the default machine, and on the `hw` machine but for `wifi`, where a kernel message had cut into the log line the test reads ([REAL_HARDWARE, section 6](REAL_HARDWARE.md#6-what-was-tested-and-where)). The tests check results that a stale file cannot fake: text AmigaOS wrote to a disk image, the size of a screenshot, the recorded sound. |
| **real** | The owner saw it on the one real machine, a Lenovo laptop, in the one start of 2026-10-13, with the stick built from the tree of the day before. |
| **by hand** | An agent that built the part ran it, typically once, and described the result in the linked document. Nothing repeats it. |
| **Codex** | Reported by the earlier investigation, with its own document, and not run again. |

The owner's confirmation covers: boot to Workbench; switching screen modes
and a saved mode surviving a reboot; running programs from the CD;
formatting the work disk and using it across reboots; sound playing
through AHI; the network, with a ping to an Internet host by name; and the
installed AmigaOS 3.9 disk booting and working. Everything else is known
from scripts or from the agents that built it.

### 4.2 What works

| Area | What works | Known from |
| --- | --- | --- |
| Boot | The unchanged emulator boots to the Workbench of the CD, about four seconds after power-on under KVM | owner; test `boot`, `log` |
| | The same under QEMU's software CPU (`--accel tcg`), in about two minutes | by hand |
| Keyboard and mouse | PS/2 path: pointer, clicks, typing in a Shell; typed lines arrive complete even when a key's two scan codes arrive together | owner (implied: everything the owner did was done with them); test `cd`, `typing` |
| | USB keyboard and mouse through `amithlon_ps2`, on a machine with no PS/2 controller | test `usb`; all tests on the `hw` machine; **real** (a keyboard and a wireless mouse, plugged in while the Amiga ran) |
| | A PS/2 keyboard and mouse that Linux's own drivers have, through `amithlon_ps2`: what a laptop's internal keyboard is. Ctrl-Alt-Del does not restart the PC | test `laptop` |
| | A touch surface as the mouse: a finger moves the pointer to the pixel, taps click, two fingers turn the wheel (QEMU's virtio touch surface in the place of a touchpad) | test `touchpad` |
| | The volume keys of a PS/2 keyboard, as a laptop's: down, up and mute change the sound card's main volume by 3 dB a press (AC97 on pc, HD Audio on hw), each reported in the log with the keyboard it came from; a Shell line typed around them arrives intact, so nothing of them reaches the Amiga. The report at the start says there is no backlight and no keyboard light. The brightness and keyboard light keys, and the drivers that give a laptop a backlight and a keyboard light, have not run: QEMU has neither | test `keys` |
| CD-ROM | `CD0:` mounts; directories are listed and programs run from the CD | owner; test `cd` |
| | Whole files read from the CD and compared byte for byte | Codex (GUEST_CD_CHUNK_FILE_PROBE_EXPERIMENT) |
| | SCSI commands of an Amiga program reach the drive and their results come back right: READ(12), a table of contents of another size, 64 kB in one command, raw sectors with READ CD, all compared with the image; the drive's refusal of PLAY AUDIO, with its sense data | test `cdcmd`, `cdusb` |
| | Commands with data for the drive: a MODE SELECT that the drive accepts, one it refuses because a byte of the data was changed, 64 kB sent with WRITE and answered "write protected" (QEMU's USB drive) | test `cdusb` |
| | The disc ejected by a command from the Amiga, another put in, `CD0:` showing the new one | test `cdcmd`, `cdusb` |
| | A USB drive pulled out and plugged in again while the Amiga runs: "no disc" meanwhile, the same drive taken back under a new `sgN` and a second drive never taken, a newly plugged drive taken after 5 s, `CD0:` showing the disc, also across an Amiga reset | test `cdplug` |
| | The commands that are never passed on (WRITE BUFFER, a manufacturer's command) answered as an unknown command and in the log with the reason; too much data refused cleanly; `amithlon.cd_commands=strict` passing only the old list | test `cdcmd`, `cdstrict` |
| | PlayCD, the audio CD player of AmigaOS 3.9, starts on the drive (its MODE SELECT and READ SUB-CHANNEL reach it) and its eject button opens the tray. There was no audio disc to play | by hand, once |
| Disks | The boot disk keeps what is written to it, also when the machine is killed four seconds later | test `disks`; by hand |
| Switching off | The power button: the machine switches itself off in good order; a line the Amiga wrote in the moment before is on its disk, and the boot medium is unmounted. The Amiga's `reboot powerdown` and `reboot` do the same and restart. The button ends the pause after a failed start | test `power` |
| | A second disk (1 GiB by default; first tried with a 254 MB image) is formatted from AmigaOS and used across power-offs | owner; test `disks` |
| | Creating, reading and deleting files on the Amiga RAM disk | Codex (WORKBENCH_FILESYSTEM_EXPERIMENT) |
| | A disk the emulator finds as IDE drive `/dev/hda` (298 MB): formatted, written, intact after a reboot | by hand |
| | Disks of the machine, on SATA, NVMe and USB: none reaches the Amiga unless named; a named disk, and a named partition of a GPT disk, read and written in the right blocks; one given read-only cannot be written; ambiguous names, disks with a PC's partitions and the boot medium refused | test `realdisk` |
| | A 12 GiB disk: partitions beyond 4 GiB, one of 5.5 GiB, formatted and written with FastFileSystem 45.9, every record where it belongs | test `bigdisk` |
| | An MBR disk's partition of type 0x76 with an Amiga partition table in it; HDToolBox of AmigaOS 3.9 lists the given disks | by hand, once each |
| Exchanging files | A FAT32 volume as `PC0:` with nothing installed: long names, 5 MB there and back, a drawer made by the Amiga | test `exchange` |
| | `PCGet`, `PCPut`, `PCDir` on a directory of the boot medium | test `pcfiles` |
| Screen modes | Picking a mode in the ScreenMode preferences; "Use" switches a running Workbench; "Save" survives a reboot | owner; test `display` (800x600 in 16 bits) |
| | The screen's own resolution as an Amiga screen mode, on a screen that cannot change it: offered, saved and used at the next boot at 1920x1200 in 32 bits, 1920x1080 in 8 and 1360x768 in 16; a mode named with `amithlon.mode=` on QEMU's card. A disk with it saved comes up at another screen's resolution, and at 640x480 where the mode does not exist | test `native` (both machines) |
| | 2560x1600 in 32 bits from the firmware's screen; 3840x2160 in 32 bits on QEMU's card with 64 MB; 1366x768 in 16 bits shown on a screen of 1920x1080 | by hand, once each |
| | A smaller Amiga screen enlarged to the screen's height or width, by a whole factor only, or stretched (`amithlon.scale=`), with the pointer where AmigaOS has it | test `scale`, `display` on the `hw` machine |
| | 1024x768 in 16 bits, 1280x1024 in 32 bits, and a live switch from 640x480/8 to 800x600/32; colours right in all | by hand |
| Emulator patches | Nine patches load at every start; with them Caps Lock and right Ctrl work and long network packets arrive | test `os39` (the log lines), `net`; by hand ([SETUP_AND_PATCHES](SETUP_AND_PATCHES.md)) |
| Sound | A tone played through AHI arrives in QEMU's recording at the right frequencies on the right channels: on AC97, on HD Audio, and on a USB sound device that plays at 48000 Hz only | test `sound`, `hda`, `usbsound`, `os39` |
| | On a real sound card, the Realtek ALC257 of a laptop, through its speakers: "perfect", with MP3 playback and several videos at once | **real** |
| | With two sound cards, the one named on the kernel command line is used, at the volume given there; a card that cannot record plays | test `hda` |
| | On QEMU's HD Audio a 30 s test signal comes back sample for sample, with no piece repeated, skipped or out of place, except for its first 6 ms and its end (below) | by hand ([SOUND](SOUND.md)) |
| | Sound plays through a QEMU audio backend. **The owner's verdict after the quality work: still "not clean" in QEMU; to be judged on real hardware.** | owner |
| | A 30 s test signal comes back sample for sample except for its first 12 ms and last 11 ms (needs `ahi.device` 6.7) | by hand ([SOUND](SOUND.md)) |
| Network | The stack starts at boot; `ping` of an Internet host by name | owner (with the fixed address of before); test `net` (if the host resolves names) |
| | 1400-byte pings to the gateway with no loss | test `net`, `os39` |
| | The address, router and name server come from the network's DHCP server at every start: on QEMU's network moved to 192.168.76.0/24 and 192.168.78.0/24, and on its default | test `net`, `os39`; `mkos39.py`'s own check for the default |
| | Address, router and name servers from the kernel command line | test `static` |
| | No DHCP server: the Amiga starts as quickly, the log says what happened, the stack runs without an address | test `nodhcp` |
| | A USB network adapter as the only card, called `usb0` by the kernel: there at the start, and plugged in when the Amiga had been up without a card, with `ping` usable before. Address by DHCP, ping of the gateway and a name resolved each time | test `usbnet` |
| | A wireless card (a software radio; no real one yet) joins the WPA2 network named in `amithlon/wifi.txt`, and a WPA3 one: address by DHCP from behind the access point, ping of the gateway with 1400-byte packets, a name resolved, the passphrase nowhere in the log. The access point switched off for ten seconds: joined again, pings answered again | test `wifi` |
| | A passphrase that is not accepted, and a network that is not there: the Amiga starts all the same, the log says which it is, the stack runs on its loopback interface and goes on asking | test `wifibad` |
| | A cable beside the wireless card: used if it has a link, set aside after five seconds if not | test `wificable` |
| | A link that only comes when the Workbench is already in use (QEMU's `set_link`; the DHCP answer came 25 s after `netinit` had started): the Amiga gets its address then, by itself. A lease renewed every 5 s through 20 pings and an Amiga reset. An address by hand for the Amiga's own NE2000 card | by hand, once each |
| | A TCP connection that printed a line of text sent by the host; packet capture showing the Amiga's ARP, ICMP, TCP and DNS frames | by hand |
| AmigaOS 3.9 on a hard disk | `mkos39.py` installs it with the CD's own installer; the disk boots on its own, with screen modes, `CD0:` and a work disk | owner (the resulting system); the script checks every disk it makes; eleven complete runs in a row produced one ([OS39_INSTALL](OS39_INSTALL.md)) |
| | The setup CD on that system: patches, network and sound with no second disk | test `os39` |
| | BoingBag 2 (Workbench 45.3) | by hand |
| PCI cards for Amiga drivers | The CD's `pciscan` lists the cards; `powerne2k.device` drives an NE2000 card with its interrupt and pings; 68k and x86 code use a second card's registers; that card copies to and from Amiga memory by DMA; release code runs at a reset | test `pci` |
| Amiga resets | `ColdReboot()` and Ctrl-Amiga-Amiga: the Amiga comes back with CD, keyboard and mouse, in the same emulator process | test `reset` |
| | The reset into the ROM Update of BoingBag 2 (Kickstart 45.57 afterwards) | by hand, once ([RESETS](RESETS.md)) |
| Several CPUs | The whole test with 1, 2 and 4 virtual CPUs; 2 is the default | by hand (`regress.py --cpus N`) |
| The Amiga's clock | Shows local time, made of a clock chip on UTC and the time zone's rule: New York's and Auckland's time to within the seconds of typing; this host's on a chip that keeps local time (`amithlon.rtc=local`). The rule of every zone of the host's zone database gives the offset the database gives (17710 moments in 596 zones; Morocco's two, which follow a table, left out) | test `clock` |
| | A time the Amiga saves to its battery clock is loaded from it again; Linux's clock is not changed by it | test `clock` |
| | File times on the boot medium are local time of that zone | test `clock` on the hw machine |
| | Advanced 301 s while the host counted 301.5 s (five minutes under KVM, read to the second) | by hand, before the emulator slept when idle; a minute at every run since: test `counter` |
| An idle Amiga | The emulator sleeps: an idle Workbench takes about half a percent of one processor in the guest and 2 to 4% of one on the host for each virtual CPU, where it took a whole processor | measured, in QEMU ([MULTI_CPU](MULTI_CPU.md#an-idle-amiga)) |
| | Exact over five minutes by stopwatch on a real processor (Ryzen 5 7530U, counter at 2.0 GHz) whose cores' counters the firmware had left out of step | **real** |
| | The same with the emulator shown a time-stamp counter at half the real rate, which is the remedy for a counter above 4.29 GHz, forced on: 334 s in 333.6 s, and a minute at every run | by hand; test `counter` ([CPU_FREQUENCY_LIMIT](CPU_FREQUENCY_LIMIT.md)) |
| x86 code loaded by AmigaOS | Loading, calling in both directions, callbacks into AmigaOS | Codex (GUEST_NATIVE_EXEC_EXPERIMENT, NATIVE_STACK_BUFFER_REFERENCE_EXPERIMENT); used by every driver and patch above |
| The stand-in for a real PC | Started by UEFI firmware from a stick image, with allocated memory, a fixed-resolution screen and USB input | by hand: `regress.py --machine hw` ([REAL_HARDWARE](REAL_HARDWARE.md) has the result of each test) |
| A real PC | A Lenovo laptop started from the stick to the Workbench, with allocated memory and the firmware's 1920x1200 picture; every screen mode offered worked, 1024x768 in 32 bits among them | **real**, one start ([REAL_HARDWARE, section 11](REAL_HARDWARE.md#11-the-first-real-start-a-lenovo-laptop-2026-10-13)) |

### 4.3 Known to be wrong or limited

- **Sound is not clean.** That is the owner's judgement by ear, in QEMU.
  The measurements account for some of it: the first 12 ms of every sound
  are missing, which is the original driver's way of starting together
  with QEMU's way of taking sound; every sound is 46 ms late; the Amiga
  stands still for up to 46 ms when a sound ends; a busy host makes the
  buffer repeat. What a real audio backend on the host adds was not
  measured, and whether the rest is QEMU's emulated card or this port can
  only be settled on real hardware. The image now has the drivers for
  that (HD Audio, USB), run so far on QEMU's emulations of them only.
  [SOUND](SOUND.md).
- **Keys are still lost when the virtual machine is starved of processor
  time.** The pacing rule cannot know whether AmigaOS fetched a key.
  [INPUT](INPUT.md) has the figures.
- **A processor whose counter runs faster than 4.29 GHz** is provided
  for: the emulator is shown the counter at half its rate. That was
  tested by forcing it on a 3 GHz counter. No counter above the limit was
  to be had, real or virtual, so the case it is for has never run.
  [CPU_FREQUENCY_LIMIT](CPU_FREQUENCY_LIMIT.md).
- **Network.** Only the `e1000` card has carried traffic through the
  Linux route on the default machine (`e1000e` on the `hw` machine); the
  other drivers are in the image untested. Only the first card Linux finds
  is used. The address is found once per start: it cannot change while
  the Amiga runs, and a cable plugged in more than a minute after the
  start means a restart. Wireless: one network, WPA2 or WPA3 with a
  passphrase, no real card tried ([3.7](#37-network)). A disk set up before
  2026-10-12 keeps QEMU's fixed address until the setup CD's `install` is
  run on it again ([3.7](#37-network)).
- **The CD-ROM path has never played an audio CD or written a disc.** It
  passes the commands for both since 2026-10-12, but QEMU's drives can do
  neither, so only the road was tested, not the journey. One command
  carries what the kernel's driver for the drive carries, 120 or 128 kB
  on most drives; a program that insists on more fails, and the log says
  so. Only the first CD-ROM drive found is used. The bridge process polls
  once a millisecond where it could wait.
  ([3.6](#36-disks-and-the-cd-rom))
- **A laptop's own keyboard gave no keys on the one real machine**, and
  the cause is not known. The same path works in QEMU; the kernel has
  since gained the laptop's embedded controller driver and the log the
  counts that will tell ([3.5](#35-keyboard-and-mouse)).
- **Touchpads** have drivers and a conversion to mouse movement since
  2026-10-13, and no real one has been tried; the first real machine's
  did nothing with the image of before. A touch screen works as a
  touchpad. **Tablets**, which report one position, are not supported by
  the input bridge.
- **The power button of a real machine** switched off in good order on a
  Lenovo IdeaPad (AMD) and a Dell Precision M4600. On an ASUS TUF Dash F15
  (Intel, 2022) a press never arrived: such laptops report the button to
  Intel's HID event device, whose driver makes it a key. The kernel has
  that driver (and intel-vbtn) since 2026-10-19, and amithlon_ps2 turns
  the key into the same signal; with it the ASUS switches off in good
  order.
- **PCI:** only legacy interrupt lines (no MSI); cards behind a PCI bridge
  and machines with RAM where the emulator's window is cannot have their
  memory moved into reach; with an IOMMU switched on, DMA would fault.
  [PCI](PCI.md).
- **The fast page fault is tied to kernel internals.** Another kernel
  version has to be checked before it is used; the version is pinned.
- **The supervisor ends the session** if the emulator creates a task in a
  way it has not been taught. One of the patches left out of the setup,
  `patch1_zip.o`, starts threads of its own; it was never run.
- **Two tests are skipped on the `hw` machine:** `os39`, whose setup runs
  on the default machine and whose checks read lines of the serial log
  that the `hw` machine's start does not write (the enlarged picture, the
  reason until 2026-10-13, is no longer one: `drive.py` allows for it),
  and `usb`, which has nothing to add there because that machine's only
  keyboard and mouse are USB devices. One is skipped on the default
  machine: `scale`, because QEMU's card is switched to the Amiga's
  resolution and nothing is enlarged.
- **The display on a fixed screen costs processor time that grows with
  the picture**, 5 to 10% of one processor for a still Workbench of
  1920x1200 in 32 bits and about 15% at 3840x2160
  ([3.4](#34-display-and-screen-modes)); and the Amiga-order pixel
  formats ("32bit A") cannot be had ([2.7](#27-screen-modes)).
- **On a real PC:** no sound over HDMI or DisplayPort and none from the
  amplifier chips some recent laptops have beside their codec; no BIOS
  boot.
  [REAL_HARDWARE](REAL_HARDWARE.md).

### 4.4 Never tried

- **Any real PC but one**, and that one once, for some minutes, with the
  image of 2026-10-12. Nothing made after it has been on real hardware:
  the power button, the laptop keyboard's diagnostics and the embedded
  controller's driver, everything for touchpads, USB network adapters.
  (A second start has since answered for most of these:
  [REAL_HARDWARE, section 12](REAL_HARDWARE.md#12-the-second-real-start-the-same-laptop-2026-10-13).)
  Never on any real machine: a wireless card, of any of the eight
  families the kernel has drivers for, with its firmware and a real
  access point; a wired card inside a machine; a CD-ROM drive; a PCI
  card for an Amiga driver; a processor above the 4.29 GHz limit.
- **Long sessions and real applications.** Nobody has used the system for
  an hour, and no application beyond the Workbench's own programs, the
  CD's test programs, the installer and the TCP/IP tools has been run.
- **Emulator patches:** the two FPU patches and the shift patch are loaded
  but no program that needs them was run; the mouse wheel; whether the
  Pentium 4 test fires under QEMU's software CPU.
- **Screen modes** other than the ones named above: 640x400 and 1152x864,
  the emulator's option `vesa_defaults` 0 (which would now try the one
  entry of 320x200 that is left and whatever the supervisor put in the
  others), modes defined with Picasso96Mode, dragging screens, and screens
  larger than the display. The added modes were only looked at as a
  Workbench with a Shell: no program that opens its own screen, no
  second screen of that size in video memory. A screen whose resolution
  is larger than 3840x2400, and the enlarged picture on a screen larger
  than 2560x1600, which QEMU's firmware does not offer. The frame rate
  was measured only at 640x480 (30 frames a second) and at 800x600 in 16
  bits (27 to 30); for the larger screens there is the presenter's own
  time per frame ([3.4](#34-display-and-screen-modes)), on a busy host.
- **Network:** anything longer than a minute, a large transfer, a card
  other than `e1000`/`e1000e` and the NE2000. A real router's DHCP server,
  a lease running out for real (QEMU's lasts a day), a server that refuses
  a renewal, two network cards.
- **Sound:** any real sound card but one laptop's (4.2); recording,
  system beeps, a second sound card for the Amiga. A rate other
  than 44100 Hz was only heard to play (QEMU's USB device, 48000 Hz), not
  measured.
- **Input:** a real mouse's wheel and extra buttons, keyboard LEDs, any
  real touchpad, a touchpad's own button.
- **PCI:** a real card, any Amiga PCI driver other than
  `powerne2k.device`, an Amiga driver that uses DMA, sustained traffic.
- **Resets:** the reset `setconfig
  rebootifchanged` makes, a reset while sound plays or the CD is read.
- **Disks:** any real disk given to the Amiga; partitioning with
  HDToolBox (it lists the disks); more than 12 GiB; data more than 4 GiB
  into a partition; the exchange
  volume after another operating system has written to it, or on a real
  stick larger than 256 MiB (1 GiB ran in QEMU).
- **CD-ROM:** any real drive; an audio CD, played or read; writing,
  blanking or formatting a disc; a DVD; a disc with several sessions; a
  command that takes minutes; a machine with two drives.
- **The clock and the idle emulator on a real PC.** Local time, a clock
  chip on local time, the time zone across a real change of summer time
  (the rule is tested, the night itself was not waited for), and what the
  sleeping emulator does to a laptop's power, fan, sound and keyboard:
  all of it has run in QEMU only. The deep sleep states of
  `mkusb.py --deep-idle` and the `powersave` governor have not run
  anywhere: a virtual machine has neither.
- **Clock accuracy** beyond the one-second reading above. Codex measured
  waits that were up to 0.7% long under QEMU's software CPU without
  finding a cause
  (LONG_NATIVE_TIMING_EXPERIMENT).
- **Other kernel versions, another compiler.**

## 5. Building and running

See [runtime/README.md](../runtime/README.md). In short:

```sh
cd runtime
python3 extract_payload.py   # once: the original files, from the AmigaOS XL media
make kernel       # once: download and build the guest kernel (about 3 minutes)
make wifi         # once, optional: wpa_supplicant, for wireless network cards
make              # programs and kernel modules
make initramfs    # needs the original files in runtime/payload/
python3 boot.py   # opens a window; add --shots 15 for a headless run
python3 regress.py   # the test of section 4
```

## 6. Finding your way around

| Path | Contents |
| --- | --- |
| `runtime/` | **The working system**: sources, build, launcher and tests. Start here. [runtime/README.md](../runtime/README.md) is its guide. |
| `docs/` | This file, the topic documents below, and ten documents of the Codex investigation. |
| `AmigaOS XL/` | The original media, which you supply. Not in git. |

The investigation that came before `runtime/` left about 230 more
documents, its experiment code and its records; they are not published.
Where a document here names one of them, the name is kept without a link.

**Topic documents**, written with the modern port. Each says at its top
what it covers and what state the subject is in.

| Document | Subject |
| --- | --- |
| [INPUT](INPUT.md) | Keyboard and mouse: how the emulator drives them, the bridge for USB devices, lost keystrokes |
| [PCI](PCI.md) | PCI cards for Amiga drivers: the module, differences from the original, DMA |
| [MULTI_CPU](MULTI_CPU.md) | Several CPUs: the timer, confining the emulator, measurements |
| [CPU_FREQUENCY_LIMIT](CPU_FREQUENCY_LIMIT.md) | The 4.29 GHz limit on the counter's rate, and the scaled counter that gets round it |
| [SOUND](SOUND.md) | Sound: the driver, the buffer, what was measured, what remains |
| [RESETS](RESETS.md) | Amiga resets: how the emulator resets, what went wrong, the fixes |
| [SETUP_AND_PATCHES](SETUP_AND_PATCHES.md) | The twelve emulator patches and the setup CD |
| [OS39_INSTALL](OS39_INSTALL.md) | Installing AmigaOS 3.9 on a hard disk image |
| [REAL_HARDWARE](REAL_HARDWARE.md) | Starting it on a real PC from a USB stick |
| [TESTING](TESTING.md) | For testers: a stick from the kit and your own CD, what to expect, what to send back |
| [IMPROVEMENTS_OVER_ORIGINAL](IMPROVEMENTS_OVER_ORIGINAL.md) | This port against the Amithlon of 2001: what it has more, what is the same, what it lacks, and what each side of the comparison rests on |
| [CHANGES_SINCE_HANDOVER](CHANGES_SINCE_HANDOVER.md) | What was done after the Codex investigation was taken over |

**The Codex documents worth reading first**:
[AMITHLON_ABI](AMITHLON_ABI.md) (the kernel interface in full detail),
[MEMORY_MODEL](MEMORY_MODEL.md) (the address spaces and why they coincide),
[AMIGA_RUNTIME_CONTRACT](AMIGA_RUNTIME_CONTRACT.md) (the Amiga side and the
native-code gateway), [KERNEL_DELTA](KERNEL_DELTA.md) and
[ARCHAEOLOGY](ARCHAEOLOGY.md) (what the original kernel patch contains),
and [MODERN_PORT_DESIGN](MODERN_PORT_DESIGN.md) (why the modern port is
built the way it is).
