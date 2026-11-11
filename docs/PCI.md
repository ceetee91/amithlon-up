# PCI cards for Amiga drivers

This document describes Amithlon's original way of using hardware, in which
an AmigaOS driver finds a PCI card, programs its registers and takes its
interrupt while Linux has nothing to do with the card, and how the kernel
module `amithlon_pci` provides it on a modern kernel. It is the detail
behind the section "PCI cards for Amiga drivers" of
[ARCHITECTURE](ARCHITECTURE.md#38-pci-cards-for-amiga-drivers).

**State, 2026-10-11:** works in QEMU, with two emulated cards, and is
repeated by the `pci` test of `runtime/regress.py`. One Amiga driver has
been run (`powerne2k.device`, on an NE2000 card). No real card and no real
machine has been tried.

Statements are marked as in ARCHITECTURE: *ran* (booted and observed),
*read* (from source or disassembly), *assumed*. Everything here was run on
2026-10-11 unless a line says otherwise. The emulator's side is from its
disassembly; the original kernel's side is from `drivers/char/irq.c` and
`drivers/pci/pci.c` of the published Amithlon kernel patch.

Terms used below. A PCI card describes itself in a small *configuration
space* of registers. Among them are the *base address registers* (BARs),
which say where in the machine's address space the card's own memory or I/O
ports are; the firmware or the operating system writes those addresses. A
card that can read and write main memory by itself, without the processor,
does *DMA* (direct memory access) and is a *bus master* while it does. An
*IOMMU* is hardware that translates the addresses a card uses for DMA, so
that the operating system can restrict what a card reaches.

## What the emulator does, and what it needs

Three things, all small:

- *PCI commands.* Its functions `pci_find_device`, `pci_read_conf_word`,
  `pci_get_base_start` and so on (24 of them, which `powerpci.library`
  and the test programs look up by name) each fill in one structure and
  send it with one ioctl, `UAE_PCI_OP`, on `/dev/irq31`. At start and at
  every Amiga reset it opens `/dev/amipci`, whose only meaning is "the
  Amiga's drivers are gone, take the cards back".
- *Card memory.* In `memory_init` it maps the whole range
  `0x50000000`-`0xb0000000` from `/dev/mem` at the same addresses, once,
  before AmigaOS runs. It never maps a card individually and has no idea
  where cards are. A driver reads and writes the address the kernel
  reported, and that works if the card happens to be in the range. This
  is why the original kernel moved every card there. (The mapping already
  succeeded on this port; there was just nothing in it.)
- *Interrupts.* When Amiga code writes to the register for PC interrupt N
  (`0xdff100`+N), the emulator opens `/dev/irqN` and asks for signal 32+N,
  exactly as for keyboard and mouse.

I/O ports need nothing: the emulator has `iopl(3)`.

## The module

`amithlon_pci` (`runtime/kernel/amithlon_pci/`, five source
files of about 1,500 lines) supplies all three. The interface is in
`runtime/include/amithlon_pci_abi.h`. `amithlon_compat` still owns
`/dev/irq31` and passes the PCI ioctl on; without `amithlon_pci` it
answers "not implemented" as before.

## Who has a card

A card belongs to a Linux driver or to the Amiga, never
both. Anyone may look: searching, reading configuration space, and asking
for regions, interrupt and name work on every card. The first command that
changes a card (enable, request, a configuration write, a power state)
takes it for the Amiga, and so does asking for its interrupt line. Taking
means that the module binds itself to the card in the place of a driver,
through the kernel's `driver_override` mechanism, so no Linux driver can
bind afterwards. If a Linux driver already has the card, taking fails, the
command reports failure and nothing is written. On an Amiga reset
(`/dev/amipci`) every card is silenced with the "release code" its driver
left, stopped from starting transfers (bus mastering off), and given back.

A Linux driver that is loaded at boot would win that race, so there is a
way to keep a card for the Amiga from the start. The kernel option
`amithlon_pci.claim=10ec:8029` (vendor:device, several separated by
commas) is read by the boot stage `/pciinit`, which loads the module
with it before the stages that load Linux drivers run. `boot.py --ne2k`
adds an NE2000 card and that option; without the option Linux's `ne2k-pci`
takes the card and the Amiga sees it through `amithlon1_net.device` as
`eth0` instead.

## Where card memory is

The firmware of QEMU's default machine puts card memory just below
4 GiB, where a 32-bit process cannot have it at its own address. The module
moves the memory regions of cards that no Linux driver has to
`0x80000000`-`0xb0000000`: for cards named with `claim=` when it loads, for
the rest when the emulator sends its first PCI command, so the addresses a
program is shown do not change later. It allocates the new place in the
kernel's resource tree and rewrites the base address register. Cards that
Linux drives are left where they are: a Linux driver could no longer map
its card under the emulator's mapping, and the Amiga may not use them
anyway. The lower part of the emulator's range is avoided because the
supervisor's invented video memory sits at `0x60000000`
([ARCHITECTURE, Display and screen modes](ARCHITECTURE.md#34-display-and-screen-modes)),
on top of a piece of the emulator's mapping; a compile-time check in the supervisor
keeps the two apart. Reserving a card's memory regions for the Amiga driver
(`request_mem_region`) is deliberately not done: a modern kernel removes a
reserved region from every `/dev/mem` mapping (*read*, `revoke_iomem`; not
tried), and when this was written that mapping was how the Amiga reached
the card. The emulator's window is now mapped through `/dev/amithlon_ram`
instead (next paragraph), which `revoke_iomem` does not touch; reserving
the regions was not reconsidered. A card's I/O port regions are reserved
under the driver's name.

The emulator's mapping of the whole range is supplied by `amithlon_compat`,
not by this module: the supervisor redirects the emulator's `/dev/mem`
mapping of `0x50000000`-`0xb0000000` to `/dev/amithlon_ram`, and that
device fills the range in page by page as the emulator touches it. A page
that belongs to a memory region of a card which no Linux driver has is
that page of the card, mapped uncached; every other page is one spare page
of RAM. See [ARCHITECTURE, Memory](ARCHITECTURE.md#33-memory).

## Interrupts

`/dev/irqN` for the lines of PCI cards has the protocol of
the other interrupt devices: a signal per interrupt, and the interrupt
stays off until the emulator says "enable". What "off" means is where this
port differs. PCI lines are shared; in this virtual machine every card is
on line 10 or 11, with the disks Linux drives. The original switched the
whole line off at the interrupt controller until the emulator came back,
and woke the Amiga for every interrupt of every card on the line. Here the
handler first asks the Amiga's cards whether one of them raised the
interrupt (the status bit of PCI 2.3) and, if so, switches the interrupt
off at those cards with the "interrupt disable" bit of the command
register; the line stays open for the others. That bit is hidden from the
Amiga driver's configuration reads and preserved across its writes. A card
without the bit (older than PCI 2.3, which includes the real cards of
2001) is handled the original way; `amithlon_pci.line_mode=1` forces that
for testing. Only legacy interrupt lines are supported. A card that can
only signal with MSI would need the module to allocate a vector for it and
present it as an invented line number below 31 in the "get info" command;
nothing of that exists.

## Where it differs from the original on purpose

| | Original (Linux 2.4.12) | Here |
| --- | --- | --- |
| Handle | The kernel address of `struct pci_dev`, used as a pointer when it came back | `0x5043` in the upper half, bus and slot/function below; looked up again for every command. A wrong handle is answered like a card that is not there (outputs zero, `result` -ENODEV). |
| Cards of Linux drivers | Could be written to like any other | Read-only for the Amiga |
| Request | Reserved all regions of the card | Binds the module to the card; reserves its I/O port regions only |
| Card memory | All cards moved into `0x50000000`-`0xb0000000` at boot | Only cards without a Linux driver, into `0x80000000`-`0xb0000000` |
| "Get base" flags | Linux 2.4's resource flags | The same bits rebuilt: base register bits in the low four, `0x100` I/O, `0x200` memory, `0x1000` prefetchable. Regions above 4 GiB and the expansion ROM are reported as absent. |
| "Get name" | From the kernel's table of card names | Always `PCI device vvvv:dddd`, which was 2.4's text for a card it did not know |
| Release code | Copied without its end marker, run with interrupts off, no checks | At most 1024 bytes, each access checked against the card's region; "wait" sleeps; afterwards bus mastering is switched off |
| Interrupt off | At the interrupt controller | At the card if it can (above) |
| `/dev/irqN` | Any interrupt number | Lines 3-11 and 13-30, and only if a PCI card is on the line, so the emulator's attempts on the serial and parallel port lines at every start fail as before |
| Power state, disable | Passed to the kernel | Power states D0-D3; "disable" switches bus mastering off, which is what it did in 2.4 |

Only PCI domain 0 is shown.

## What was verified

`python3 regress.py pci` repeats all of this but the `line_mode` run, the
thirty pings and the name lookup. Everything was run by the agent that
built the module; the project's owner has not tried PCI access at the
keyboard.

- *Enumeration.* The CD's `pciscan` lists every function of the virtual
  machine with the right identification, regions and interrupt
  ([picture](images/pci-scan.png)).
- *A real driver.* With `boot.py --ne2k`, `powerne2k.device` 1.6, which
  has been on the CD's boot disk all along with `powerpci.library` 1.72,
  takes the card: the kernel log shows its request under the name
  "powerne2k", with release code, and interrupt 10 or 11 going to the
  Amiga. Genesis runs on it as interface `ne0` and pings the gateway
  ([picture](images/pci-ne2k.png); the `pci` test captures the exchange
  on QEMU's side and counts the echo replies in it). Thirty pings with 1400-byte packets: 0%
  loss, 12 ms on average against 2 ms for 64-byte pings (presumably the
  driver moving each packet through the card's data port piece by piece;
  not measured); then a name lookup and a ping answered from the
  Internet. `S:Start-Network` from the setup CD brings
  the interface up at boot. After Ctrl-Amiga-Amiga the release code runs,
  the card is given back, and the restarted Amiga takes it again and
  pings. With `line_mode=1`, one run: five 1400-byte pings, the name
  lookup and the Internet ping, and the reset.
- *Card memory.* QEMU's `edu` device has only memory-mapped registers.
  Its region is moved from `0xfea00000` to `0x80000000`. A 68k program (a
  dozen instructions, kept assembled in `regress.py`) reads its
  identification register there and writes and reads back another; so
  does x86 code loaded by AmigaOS (`runtime/amiga/pcitest_x86.c`, loaded
  with the CD's `elftest`), which finds the card with the emulator's PCI
  functions as a driver would. The release code that this test leaves is
  a write to a memory register, and after a reset the register holds what
  it wrote ([picture](images/pci-edu.png)).
- *DMA.* The same x86 code allocates two blocks with `AllocMem`, sets the
  card's bus-master bit through a configuration write, and has the card
  copy 4096 bytes out of one block and back into the other, giving it the
  Amiga pointers unchanged (`0x103960a8` and `0x103970a8` in one run).
  All 4096 bytes came back.

## DMA: why it works, and what it would take elsewhere

Nothing was implemented for DMA. It works for the reason it worked
originally: Amiga fast memory is physical memory mapped at its own address
([ARCHITECTURE, Memory: Amiga addresses are PC addresses](ARCHITECTURE.md#22-memory-amiga-addresses-are-pc-addresses)),
so an Amiga pointer is a physical address, and without an IOMMU a physical
address is what a card puts on the bus. That holds for both ways in which
this port provides the memory: reserved at boot, and allocated when
`amithlon_compat` loads (*ran* both: the DMA test passes on the default
virtual machine and on the one that stands in for a real PC). The limits:

- *The first 16 MiB.* When Amiga memory is allocated, which is the case
  on a real machine, chip memory and the rest of the Amiga's first 16 MiB
  are backed by a block that lies somewhere else in physical memory. An
  Amiga pointer below 16 MiB is then not a physical address, and a card
  told to transfer to it would write into whatever the PC has at that
  address. The blocks the DMA test got from `AllocMem` were in the pool
  each time; which memory AmigaOS hands out first was not looked into,
  and DMA below 16 MiB was not tried.

- *An IOMMU.* The guest kernel is built without IOMMU support and QEMU has
  none by default. On a machine where the kernel translates DMA (Intel
  VT-d or AMD-Vi switched on, the usual state of a current PC), a card
  bound to `amithlon_pci` has no mappings and its transfers would fault.
  Either the kernel runs with pass-through as the default
  (`iommu.passthrough=1`), or the module gives each card it takes a domain
  of its own that maps the Amiga's memory ranges, and only those, at their
  own addresses (`iommu_paging_domain_alloc`, `iommu_map`,
  `iommu_attach_device`). The second would be better than the original: a
  wrong pointer in an Amiga driver could then no longer make a card
  overwrite Linux. Neither was tried.
- *Addresses above 4 GiB* do not arise: the pool always lies below
  `0x50000000`.
- *When the driver disappears.* A card that keeps transferring into memory
  AmigaOS has reused after a reset would corrupt it. The module switches
  bus mastering off at the reset and when a card is given back; the
  original left that to the release code.
- *No Amiga driver that uses DMA was run.* The update's
  `openpci_8139.device` would be one (with `-device rtl8139`); it needs
  `openpci.library`, which was not looked at.

## Not done, not tried

- Real hardware. On QEMU's q35 machine with UEFI firmware
  (`regress.py --machine hw pci`) the test passes too, with two
  differences. That firmware puts card memory at `0x80000000` and above
  by itself, so nothing has to be moved. The test runs in full there too, including the
  second script after the Amiga reset. Cards
  behind a PCI-to-PCI bridge stay where the bridge's range is, usually
  out of the Amiga's reach. A machine with 3 GiB of RAM or more below
  4 GiB has RAM where the window is, and a card's memory cannot be moved
  there at all; the way out would be to show the Amiga addresses in the
  window that are not the card's real ones (the window is filled in by
  `amithlon_compat` page by page, so it could map them anywhere).
  Not done.
- The cache type of the emulator's mapping: card memory in the window is
  mapped uncached, which is right for registers and slow for a
  frame buffer. Not measured.
- Once the emulator has that mapping, a Linux driver probably cannot map
  a card that was moved into the range, so a card given back at a reset
  would be of no use to a Linux driver loaded afterwards. Nothing loads
  drivers that late on this port.
- Sustained traffic: the longest exchange through `powerne2k.device` was
  thirty 1400-byte pings in half a minute. No TCP transfer was made.
- `pcilist` and `powerpciscan` from the driver archives, and any Amiga
  PCI driver other than `powerne2k.device`.
- Interrupts of the `edu` card (the test does not hook one), and two
  Amiga-driven cards sharing a line.
