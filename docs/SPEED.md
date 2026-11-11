# How fast the Amiga is: C:Speed

`C:Speed` is a small 68k program ([runtime/amiga/speed.s](../runtime/amiga/speed.s))
that measures the Amiga the same way on every machine, so that machines,
kernels and settings can be compared. The setup CD builds it and its
`install` puts it in `C:` (since 2026-10-16; on a disk set up before, run
`install` again).

## Running it

In an Amiga Shell:

```
Speed                 the CPU, the FPU, memory and the screen
Speed Work:           the same, and 8 MB written to Work: and read back
Speed Work: NOSAVE    the same, without saving a file on the PC side
```

It takes about ten seconds. What it prints:

```
Speed of Amithlon, 2026-10-17 14:05
machine          Dell Inc. Precision M4600
processor        Intel(R) Core(TM) i7-2760QM CPU @ 2.40GHz
integer           1171.9 million loops a second
floating point     444.1 million loops a second
fast memory       6627.6 MB a second copied
chip memory       6348.4 MB a second copied
screen fill       3153.5 million pixels a second
screen scroll     3815.1 million pixels a second
text              2175.0 thousand characters a second
disk write         365.3 MB a second, 8 MB to Work:Speed.tmp
disk read          789.3 MB a second
saved            amithlon/shared/speed-Dell-Precision-M4600-2026-10-17-1405.txt
```

(The machine lines here are an example of the form; the numbers are
QEMU's.)

**Everything it prints is saved on the stick as well** (since
2026-10-17), as a file in `amithlon/shared`, named after the machine and
the Amiga's date and time, so one stick can go from machine to machine
and come back with a file from each. The names come from Linux: the
firmware's maker, model and version (DMI) and the processor of
`/proc/cpuinfo`, which `/init` reads at the start, writes to the log
(`init: machine ...`) and leaves in `/machine` for `Speed`. The
file is written the way `PCPut` writes one, through Linux's own FAT
driver, and is on the stick when `Speed` ends. In QEMU it lands on the
disk of shared files (`boot.py --shared`); without one, `Speed` says
`not saved` and nothing else changes. Without Amithlon, or with a
`pcfile.elf` older than 2026-10-17 in `C:AmithlonC`, it prints only the
numbers. Like `PCPut`, each run keeps a few kB of Amiga memory in use
until the next start (the loaded x86 half); `NOSAVE` loads nothing.

## What each line measures

| Line | The work | What it shows |
|---|---|---|
| integer | a loop of five integer instructions (add, eor, rol, addq, subq) and a branch | the emulator's JIT on plain code |
| floating point | a loop of one FPU multiplication and one addition (`x = x * 0.999 + 0.001`) and the same counter | the JIT's FPU code (the update's `compemu_fpp` patch) |
| fast memory | 128 kB copied with `move.l` from one block to another, both fast memory | memory as AmigaOS programs mostly see it |
| chip memory | the same in chip memory | the low 2 MB, mapped by the emulator from `/dev/mem` |
| screen fill | `RectFill` of a borderless window of 320x200 on the Workbench screen, in one of four pens in turn | drawing by `graphics.library` and the screen's driver into the picture |
| screen scroll | `ScrollRaster` of the same window by one line up: the rest is moved (a blit) and one line filled | moving parts of the picture, as scrolling text and windows do |
| text | `Text` of 40 characters in the screen's font, at one of 128 heights in turn | what a Shell or an editor does most |
| disk write / read | 64 blocks of 128 kB written to `DIR/Speed.tmp` with `Write()`, closed, opened again and read with `Read()`; the file is then deleted | the whole path: FastFileSystem, the emulator's disk, Linux. Opening and closing are counted |

Each measurement runs its work 16 times, then 4 times as often, and so
on, until one run takes at least half a second; that run counts. The time
comes from AmigaOS's own clock (`timer.device`, `GetSysTime`), which the
tests `clock` and `counter` check against the host's. MB is 1,000,000
bytes. Nothing else is stopped while it runs: what Workbench and the
network do in that time counts against it, as it would for any program.

## Limits

- The disk numbers are mostly Linux's page cache: 8 MB written is in the
  PC's memory long before it is on the disk (the emulator's writes reach
  the image within about a second, after `Speed` has finished). They show
  what the Amiga gets, not what the disk can do.
- The memory copy fits in the processor's cache (256 kB), so it measures
  the JIT's copy loop more than the memory itself.
- The screen lines measure drawing into the picture's memory, by
  AmigaOS's own code for this screen, not how fast the picture then
  reaches the monitor (`amithlon.display_cost` writes that cost to the
  log). The window is drawn in for real: pictures taken while it ran show
  the stripes of the fill and the lines of text. Fill and scroll count
  64,000 pixels each time, whatever the depth of the screen; a deeper
  screen moves more bytes for the same number.
- Not compared with the original Amithlon on its own kernel, nor with
  WinUAE or a real 68060.

## The test, and the numbers so far

`python3 regress.py speed` installs the setup CD on the CD's Workbench
with a work disk, runs `Speed Work:` and checks that every line is there
with a number above 0, and that the same lines, under the time, the
machine (`QEMU ...`) and the processor, were saved as one file
`speed-QEMU-...-date-time.txt` on the PC side. It does not judge the numbers: each run adds a line
to `runtime/build/speed-history.txt` with the date, the machine, the
number of CPUs, KVM or not and the host's processor, to compare later.

The first runs, 2026-10-16, on this project's host (Intel Core i7-6950X,
3.0 GHz, KVM), with the host busy with other work:

| Machine | integer (M loops/s) | FPU (M loops/s) | fast (MB/s) | chip (MB/s) | write (MB/s) | read (MB/s) |
|---|---|---|---|---|---|---|
| pc, 2 CPUs | 1019.6 | 398.7 | 6063.7 | 6042.5 | 419.6 | 773.0 |
| pc, 2 CPUs | 1051.6 | 466.9 | 7170.1 | 6784.2 | 416.2 | 1044.2 |
| hw, 4 CPUs | 1200.4 | 412.6 | 5906.2 | 6705.3 | 262.3 | 1030.1 |

With the screen lines, added the same day (pc, 2 CPUs, the CD's Workbench
at 640x480 in 8 bits): fill 3153.5 and scroll 3815.1 million pixels a
second, text 2175.0 thousand characters a second, the other numbers as
above (integer 1170.4, FPU 445.8, fast 7151.6, chip 6558.5, write 413.1,
read 962.3).

From one run to the next the same machine varies by 10 to 20 % on this
host; compare several runs, not one. About one loop of the integer test
for every three cycles of the host means that the JIT turns the five 68k
instructions into about as many x86 instructions, which run side by side.
Chip memory is as fast as fast memory: both are ordinary RAM of the PC.

On real machines: not run yet. The files that `Speed` leaves in
`amithlon/shared` on the stick belong here, one line for each machine.
