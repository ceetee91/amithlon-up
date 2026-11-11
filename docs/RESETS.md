# Amiga resets

How the Amithlon emulator resets the Amiga, what went wrong with that on
the modern kernel, and how it was fixed. It is the detail behind the
section "Amiga resets" of
[ARCHITECTURE](ARCHITECTURE.md#311-amiga-resets).

**State, 2026-10-11:** resets work. The `reset` test of
`runtime/regress.py` repeats `ColdReboot()` and Ctrl-Amiga-Amiga on the
CD's Workbench at every run; the other cases below were run by hand, once
each, by the agent that made the fixes.

Statements are marked as in ARCHITECTURE: *ran*, *read*, *assumed*.
Everything here was run on 2026-10-11 unless it says otherwise.

## Three kinds of reset

AmigaOS can be reset in three ways that matter here: Ctrl-Amiga-Amiga on the
keyboard, a program calling `ColdReboot()`, and SetPatch loading the "ROM
Update" of BoingBag 2 and resetting into it. Until this was looked at, the
first two appeared to work and the third hung with "Reboot in progress.
Phase 5 (emulator crash?)" on the screen. None of the three worked.

## How the emulator resets

*(Read, in the emulator's disassembly, and ran.)* `/linuxrc` is two processes: the first forks
the second, which is the emulator proper, waits for it, and forks another
one if it dies. There is no `execve` after the first. In a reset the
emulator stays the same process: it ends its disk threads, gives the
interrupts back and requests them again, opens `/dev/amipci`, and runs the
ROM from its start; the ROM's start-up code then adds the Amiga's memory
again, for which the emulator maps the low bank a second time on top of
the first, and scans for drives again, for which it opens the CD-ROM
drive's generic SCSI device a second time without closing the first.
Amiga memory is not cleared, which is what lets a program survive a reset
on purpose.

## What went wrong here

In the order in which fixing one uncovered the next:

1. *The supervisor refused the second mapping of the low bank.* It only
   let a `MAP_FIXED` mapping of `/dev/amithlon_ram` through if nothing was
   mapped there (`supervisor: refused a mapping of low memory at 0x100000
   (error 16)`). The emulator answered with `Abort in line 3347 of file
   direct_access.c`, its parent started a new emulator, and that one
   booted the Amiga from cold. So every reset was really a crash and a
   cold start: one "Starting standalone UAE-JIT" in the log per reset.
   That is where "Phase 5 (emulator crash?)" came from, and why the ROM
   Update never arrived: SetPatch loads it into memory, resets, the cold
   start forgets it, SetPatch loads it again. Eight emulator starts in 70
   seconds in the run that was counted. Now the supervisor lets the
   mapping through when what is in the way is the low bank itself at its
   own address (`runtime/userspace/supervisor/memory.h`), as the kernel
   would.
2. *The CD-ROM drive was gone after a reset.* `amithlon_sg_front` allows
   one open at a time and answered the emulator's second open with
   `EBUSY`. AmigaOS came up without `CD0:`, and the CD's Workbench, which
   needs its CD, in a 640x256 screen with a requester. Now an open by the
   process that already has the device ends the earlier open and waits
   until the bridge has closed the real drive.
3. *Keyboard and mouse were dead after a reset.* Between giving the
   interrupts back and requesting them again, a byte arrives: usually the
   release of the keys that caused the reset. Its interrupt goes nowhere,
   and the PS/2 controller raises no other until that byte is read.
   `amithlon_input_irq` now looks at the controller's status when an
   interrupt is requested and, if a byte is waiting, begins with the
   interrupt for it (it logged "a byte was waiting" at every reset that
   was made); `amithlon_ps2` does the same with its model of the controller.
   An interrupt controller of 2001 would have kept the request pending;
   that this is why the original needed nothing of the kind is *assumed*.

## Verified afterwards

On the CD's Workbench: `ColdReboot()` twice and
Ctrl-Amiga-Amiga once in one session, with the PS/2 devices and with the
USB bridge; each time the Workbench comes back with the CD, a Shell opens
and types, the log has one "Starting standalone UAE-JIT" and no abort. On
an installed AmigaOS 3.9 after the setup of
[SETUP_AND_PATCHES](SETUP_AND_PATCHES.md), with network and sound:
Ctrl-Amiga-Amiga, then a 1400-byte ping with 0% loss and the test tone
recorded again. The PCI test ([PCI](PCI.md)) passes with its reset in
between. On the virtual machine that stands in for a real PC, where input
comes through `amithlon_ps2`: a keyboard reset on a set-up AmigaOS 3.9,
then the Shell opened with the mouse and a line typed, in the same
emulator process; and `regress.py --machine hw reset`. (Before the fixes
were merged into the real-hardware work, a reset on that machine left
input through `amithlon_ps2` dead when the setup's patches were loaded,
and letting the second low-bank mapping through on its own made the reset
hang; both went away with the three fixes together.) And
the ROM Update: on a system with BoingBag 2, `DEVS:AmigaOS ROM
Update.BB39-2` renamed to `DEVS:AmigaOS ROM Update` and the Amiga reset;
SetPatch resets once more, and the system comes up with `exec.library`
45.20 where it had 40.10, and `version full` says Kickstart 45.57. That
was one run; nothing else was done with the updated ROM modules.

The supervisor prints `a task of the emulator was ended by signal N` when
one dies of anything but the emulator's own `SIGKILL`, so a crash that the
parent process papers over shows in the log. When it died of a fault, the
line also says at which address and by which instruction
([ARCHITECTURE](ARCHITECTURE.md#311-amiga-resets) has an example).

## The emulator's own keys

The CD's Readme lists F12-R (soft reset), F12-C (hard reset) and F12-K
("restart the emulation from scratch"). In this emulator they are not
behind F12 but behind **Print Screen** (*read*: the disassembly of
`eavesdrop_fn`, which sees every byte from the keyboard before the Amiga
does). It notes 0xe0 0x37 and 0xe0 0xb7, Print Screen down and up, and
while the key is down it swallows every other key and acts on these:

| Key | What it does |
| --- | --- |
| R | "Now releasing PCI thingies", "Now closing intfds", then a reset of the Amiga in the same emulator |
| C | gives the PCI cards back, `fb_reboot(3)`, stops its threads and exits with 1: the parent starts a new emulator |
| K | the same with `fb_reboot(6)` and exit code 2 |
| Q | quits the emulator |
| S | `sync()`, "Disks synced!" |
| D | a dump of the screen |
| M, N | `trymount`, `tryunmount` |
| 1 to 0 | raises Amiga interrupt 1 to 10 (`INTREQ`), "Sent %08x" |
| I, O | change a word of the configuration |
| F11 | toggles a flag of the emulator's |

Ctrl with both Windows keys, Ctrl-Amiga-Amiga, goes through the same
function and resets the Amiga directly.

Here Print Screen is the key for a picture of the screen
(`amithlon_ps2`, `/hotkeys`), and it never reached the emulator. Since
2026-10-20 `amithlon_ps2` sends **F12** to the emulator as Print Screen,
so the keys are the Readme's again: F12-R, F12-C, F12-K (and the others
above, not tried). An Amiga keyboard has no F12, and the emulator did
nothing with it. Keys are no longer queued while no emulator has the
keyboard's interrupt: after F12-K the new emulator otherwise got the
releases of F12 and K first and lost the next key typed. *Test* `f12`
(hw): F12-R adds a reset in the running emulator, F12-K starts a second
one, and a Shell line typed after it arrives whole. With
`amithlon_input_irq` (the pc machine, no `amithlon.input=bridge`) the
emulator reads the PC's own bytes and the keys are Print Screen-R, -C and
-K; that was *run* once in QEMU, each came back to the Workbench.

**F12 held after F12-R (fixed 2026-10-30).** A tester found that after
F12-R the Workbench took no typing, and every R, C or K reset the Amiga
again, on laptops and on desktops with USB keyboards. In F12-R the
emulator gives the keyboard's interrupt back and asks for it again within
the same process, and a person lets go of the keys in between. Those
releases were dropped with everything else typed while no emulator had the
interrupt. The emulator's own note that Print Screen is down survives the
reset, so for it F12 stayed held: it swallowed every key and acted on R, C
and K. Now `amithlon_ps2` remembers which keys the emulator was told went
down. The release of such a key, let go of while the emulator cannot be
told, is kept, and sent when the interrupt is asked for again by the same
process, or when the keyboard is switched on again. A new process (F12-C,
F12-K) holds nothing and is sent nothing, as before (`keyboard_owed()`).
In QEMU the emulator had the interrupt back 0.25 s after it took the R;
F12-R let go of within that, as people do, lost both releases. *Test*
`f12_held` (hw): F12 and R let go of after 0.15 s, then a K alone, which
with F12 taken for held starts the emulator again. Without the fix it
failed (two starts of the emulator, three resets); with it, the
releases are kept and taken by the emulator 0.03 s after they were made,
and the K is only a K (8 bytes taken from the keyboard in all).

## Not tried

The reset that `setconfig rebootifchanged` makes when a
setting changes (reason 4 in the emulator's list), the emulator's
"Keyboard freezing reset", and a reset while sound is playing or the CD is
being read.
