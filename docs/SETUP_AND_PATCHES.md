# Emulator patches and the Amiga-side setup

Amithlon's emulator was corrected after its release by small pieces of x86
code that are loaded into it at every start. This document describes that
mechanism, goes through the twelve patches of the last update one by one,
and describes the setup CD with which this project installs them, together
with the sound and network drivers, on the Amiga's boot disk. It is the
detail behind the section "Emulator patches and the Amiga-side setup" of
[ARCHITECTURE](ARCHITECTURE.md#312-emulator-patches-and-the-amiga-side-setup).

**State, 2026-10-11:** the setup works on both kinds of boot disk (the
CD's small Workbench and an installed AmigaOS 3.9). The tests `sound`,
`net`, `pci` and `os39` of `runtime/regress.py` run it at every run and
check its result. Nine patches are loaded; two of them are known to be
needed on this port, and for three (the two FPU patches and the shift
patch) no program that needs them was run.

Statements are marked as in ARCHITECTURE: *ran*, *read* (here: the
disassembly of the patch objects and of the emulator, and the readme files
of the update), *assumed*. Everything was run on 2026-10-11 unless a line
says otherwise.

## What a patch is

The Amithlon 1.31 update carries twelve files named
`patch*.o` in `s/amithlon_patches`. Each is a small x86 object, loaded into
the running emulator by the mechanism that lets 68k code load and call x86
code ([ARCHITECTURE, The Amiga side, and calling x86 code from 68k code](ARCHITECTURE.md#24-the-amiga-side-and-calling-x86-code-from-68k-code))
and linked against the
emulator's own symbol list (`/linuxrc.symbols`). Its `install` function
then either stores the address of a replacement in one of the emulator's
hook variables (`handle_ps2_HOOK`, `get_config_HOOK`, ... the emulator
calls many of its internal functions through such a variable) or edits the
emulator's tables directly. Nothing on disk is changed, so patches have to
be loaded again at every start.

## How they are loaded, and why `S:amithlon_patches` used to do nothing

The first command of the startup-sequence is `C:AmithlonC/AmithlonSetup`.
The one on the CD's boot disk is version 1.16 of 3 October 2001, 1868
bytes, and contains no patch loader at all. The loader came with the
update: its `AmithlonSetup` is version 1.52 of 28 July 2003, 4584 bytes,
and loads every file it finds in `S:amithlon_patches` before anything else
has run. A directory of patches next to the old program is simply never
looked at. Control run: with version 1.16 and all nine patches in
`S:amithlon_patches`, the emulator's log has no "Installing" line and
1400-byte pings are all lost. So the original mechanism is used unchanged:
the setup CD replaces `AmithlonSetup` (the old one is kept as
`AmithlonSetup.orig`) and fills the directory. `amithlon_patcher`, the
stand-alone loader of the update, which an earlier network CD of this
project used to load one patch, is no longer involved; using both would
install every patch twice.

## The twelve patches

"Loaded" in the last column means that the setup CD installs it. JIT is the
emulator's just-in-time compiler from 68k to x86 code; FPU is the 68k's
floating-point unit, which the emulator emulates twice, once in its
interpreter and once in the JIT.

| Patch | What its readme says | What the code does (read it) | Here |
| --- | --- | --- | --- |
| `patch1_p4.o` | Works around a peculiarity of the Pentium 4; without it "strange behaviour (like checksum errors)" | Runs `BSF` with every combination of four flags and three operands. If any flag other than zero changes, clears the JIT's entries for `ADDX`, `SUBX` and the bit instructions so they are interpreted. | **Loaded, needed.** The test fires on the host CPU under KVM (log: "Applying P4 fix"). 1400-byte ping: 0% loss with it, 100% loss with the other eight patches loaded and this one removed. |
| `patch1_shifting.o` | The JIT gave wrong results for "utterly silly" shifts such as `LSR D0,D0` | No test. Clears the JIT's entries for the 192 register-count shift and rotate opcodes whose count register is the data register. | **Loaded.** A fault of the compiler, not of a CPU, so it applies to any machine. Behaviour not tested. |
| `patch2_vec.o` | The handler behind the JIT's direct memory accesses misjudged the length of some x86 instructions, "a SEGV at the wrong time will crash Amithlon"; version 2 makes PGP 2.6.3 work. Replaces `patch1_vec.o`. | Replaces the emulator's `SIGSEGV` handler with `signal()`, puts it back after every Amiga reset, and takes over the keyboard hook for the emulator's own key combinations. | **Loaded.** The nine faults of a normal boot all happen in the ROM's start-up code, before any patch is loaded. To exercise the new handler a CIA register was read from compiled code, `rx "say c2x(import('00bfe001'x,1))"`: it printed `C0`, the log shows "fault address is 00bfe001 ... Handled one access!" after the patch's own "Installing" line, and the system ran on. The supervisor forwards `SIGSEGV` as before. The crashes it fixes were not reproduced. |
| `patch1_fpp.o` | Fixes inaccuracies of the FPU emulation (brush mapping in Imagine 5.0) | No test. Replaces fifteen functions of the interpreter's FPU. | **Loaded.** Boots and runs; no FPU program was run. |
| `patch4_compemu_fpp.o` | The same for the JIT's FPU: `FMOVEM`, comparisons, a rounding error. Replaces versions 1 to 3 and `patch1_fucomi.o`. | No test. Replaces ten functions of the JIT's FPU compiler. | **Loaded.** Boots and runs; no FPU program was run. |
| `patch1_timer.o` | Random crashes if Amithlon's user timers generate interrupts | A copy of the emulator's `da_maybe_reenable` with one added line: it skips table entries 32 to 35, which are timers and have no interrupt device. | **Loaded, harmless.** Same `ioctl` (0x6903) on the same devices as the original, which `amithlon_input_irq` already serves. |
| `patch1_setconfig.o` | `setconfig` crashed after several thousand calls; adds clean-up of the keymap table | Replaces `put_config`, `get_config`, `get_next_key` and `add_keybinding`. Reading a setting opens `/dev/mem` and maps the configuration page at `0x81000` exactly as the original does, and then closes the descriptor, which the original leaks. | **Loaded, harmless.** The original path already runs in every boot on this port. |
| `patch1_right_ctrl.o` | Right Ctrl never sent a release, so Ctrl stayed down | One call: adds a key binding for the release code `E0 9D`. | **Loaded, needed.** Before: after right Ctrl the next keys arrive as control characters. After: normal. |
| `patch3_mouse.o` | Wheel mice (wheel as cursor keys), extra buttons, and the Caps Lock problem of 1.0.1. Replaces versions 1 and 2. | Replaces the PS/2 handler `handle_ps2`; reads the settings `setleds` and `wheelcount` (neither is set here) and adds eight key bindings. | **Loaded, needed for Caps Lock.** Before: Caps Lock does nothing. After: it works. Pointer, buttons and keyboard work with it under `drive.py`. The wheel was not tried. |
| `patch1_msdos.o` | (Still left out: the exchange volume of [REAL_HARDWARE](REAL_HARDWARE.md), section 14, is mounted without it.) Repairs FAT partition support; needs a reboot; has caused problems in some configurations | Writes a new `/newdisk/uaefiles/uaehard.img`, the 68k image of the disk device, to be picked up at the next reset. | **Not loaded.** There are no FAT partitions, and it would swap the disk device this port boots from. Not run. |
| `patch1_zip.o` | ZIP and LS-120 drives as removable media; "the things it does are *not* nice" | Kills the emulator's disk threads and its flusher and starts new ones with `clone`. | **Not loaded.** No such drives; the supervisor only lets known kinds of thread through. Not run. |
| `patch1_parport.o` | Emulates the Amiga parallel port on the PC port at `$378` | Checks whether it is already installed, then hooks the CIA registers and writes to I/O ports `0x378`-`0x37a`. | **Not loaded.** Nothing to print on. Not run. |

The update's own installer copied all twelve and then asked whether to
remove the last three and, on machines that were not a Pentium 4, the
first. The nine loaded here are what an updated Amithlon on a Pentium 4
ran.

![Emulator log and key test after a plain boot](images/setup-patches.png)

The picture is from a plain boot after the setup: `dumplog` (on the boot
disk) prints the emulator's log, in which eight patches announce
themselves (`patch1_right_ctrl.o` logs nothing), then "Applying P4 fix",
then the key test: `abc`, Caps Lock, `def`, Caps Lock, `ghi`, right Ctrl,
`jkl`, Return. On the untouched boot disk the same keys give
`abcdefghi` and no output, because `jkl` and Return arrive as control
characters ([picture](images/setup-keys-before.png)).

To drop a patch, delete its file from `S:amithlon_patches` and restart.

**The patch that matters most.** `patch1_p4.o` was found through the
network. With the network driver in place, small packets worked and
everything longer than about a hundred bytes was silently dropped by the
Amiga's TCP/IP stack, even on its loopback interface with no driver
involved. The cause is in the emulator's JIT, not in the network path:
the stack's checksum routine is built on the 68k instruction `ADDX`, and
the JIT's code for it gives wrong results on a processor whose `BSF`
instruction changes flags other than the zero flag. The patch's readme
names the Pentium 4; the processor of the development machine does it too
(the log says "Applying P4 fix" under KVM, which runs guest code on the
real processor). The patch tests for that behaviour and, if it finds it,
removes the JIT's handlers for `ADDX`, `SUBX`, `BTST`, `BCHG`, `BCLR` and
`BSET`, so that the emulator interprets them. This matters beyond
networking: **without the patch, 68k programs that use these instructions
can compute wrong results on this port.**

## The setup CD

`runtime/mksetupcd.py` builds one CD image from the
original media, and `execute CD0:install` on it does everything once:

| Where | What | Why there |
| --- | --- | --- |
| Boot disk, `C:AmithlonC` | `AmithlonSetup` 1.52; `xcat` and `xcat.elf` | Run from the startup-sequence. |
| Boot disk, `S:amithlon_patches` | The nine patches, 80 KB | Where `AmithlonSetup` looks. |
| Boot disk, `DEVS:`, `L:`, `ENVARC:Sys` | The AHI driver, its mode file, `ahi.prefs`, the `AUDIO:` handler and, if `BoingBags3&4.lha` is at hand, `ahi.device` 6.7 ([SOUND](SOUND.md)) | Fixed places. |
| Boot disk, `C:` and `C:AmithlonC` | `PCGet`, `PCPut`, `PCDir`, and their x86 half `pcfile.elf`: this project's own, built by `mksetupcd.py` from `amiga/pcfile.s` and `amiga/pcfile_x86.c` (needs `vasmm68k_mot` and `gcc -m32`; without them the CD is made without the three) | They copy files from and to `amithlon/shared` on the stick ([REAL_HARDWARE](REAL_HARDWARE.md), section 14). The commands look for the `.elf` beside themselves and in `C:AmithlonC`. |
| Boot disk, `DEVS:Networks` | `amithlon1_net.device` and `.elf` | The device loads its x86 half from exactly this path. |
| Boot disk, `S:` | `Start-Network` and `Configure-Network`, and three lines in `S:User-Startup` that run the first | The startup-sequence runs `S:User-Startup` before Workbench loads. |
| CD's Workbench: `Work:AmiTCP`. Installed 3.9: `SYS:Internet/Genesis` | Genesis (the TCP/IP stack of AmigaOS 3.9) complete, 1.8 MB, with this project's `db/interfaces` and `db/resolv.conf` | Below. |
| CD's Workbench: `Work:tone.aiff`. Installed 3.9: `SYS:tone.aiff` | The 3 s test tone, 0.5 MB | The same. |

## One script, two kinds of boot disk

`install` asks which volume `SYS:`
is. If it is `amithlon_hd`, the CD's Workbench, the stack and the tone go
to the work disk, because that boot disk has 823 KB free and the stack
does not fit. Any other boot disk is taken to be an installed system with
room, and everything goes onto it: an installed AmigaOS 3.9 then needs no
second disk for its network. The place is `SYS:Internet/Genesis` because
that is where the installer of AmigaOS 3.9 itself puts Genesis if asked to
(*read:* `OS3.9Install`, procedure `P-select-destination-directory`; it
then adds `assign AmiTCP:` to `S:User-Startup`, which here `Start-Network`
does). `Start-Network` looks in `SYS:Internet/Genesis` first and then in
`Work:AmiTCP`, and at `Work:` only if that name exists.

What AmigaOS 3.9 has already installed, and what `install` does about it
*(ran it on a system made by `mkos39.py --boingbag2`; the versions are
that system's. On one without BoingBag 2 only the whole procedure was run,
which passed)*:

| AmigaOS 3.9 has | `install` |
| --- | --- |
| `AmithlonSetup` 1.25, which does load patches | Replaces it with 1.52; the old one is kept as `AmithlonSetup.orig`. |
| Five patches of 2001: `patch1_compemu_fpp`, `patch1_right_ctrl`, `patch1_shifting`, `patch1_vec`, `patch2_mouse` | Copies the nine, and deletes the three that `patch4_compemu_fpp`, `patch2_vec` and `patch3_mouse` replace (and their other old versions, should they be there). Without that both versions of a fix are loaded: the first try left twelve files in the directory. The update's own installer empties the directory first; this one leaves files it does not know alone. |
| `ahi.device` 5.19 | Replaced by 6.7 if the CD has it; kept as `ahi.device.orig`. |
| `L:AHI-Handler`, and `AUDIO` in `Storage/DOSDrivers` | The handler is left alone; the mount file is copied to `DEVS:DOSDrivers` so that `AUDIO:` exists at every start. |
| No `ENVARC:Sys/ahi.prefs` | Written (an existing one would be kept as `ahi.prefs.orig`). |
| `S:User-Startup` with a commented-out block about ViNCEd | The three lines are appended. |
| No name `Work:` at all | Not needed. On this system `If EXISTS Work:...` brings up a requester, which is why `Start-Network` asks for the name first. |

### The first try on AmigaOS 3.9 left a system that did not start

The
old script refused to run without a volume `Work`; with one, it printed
"Done", and the next start stopped at a bare `AmigaDOS` window saying
`AmithlonSetup: file is not executable`. The CD filesystem of AmigaOS 3.9
turns the mode of a file on the CD into Amiga protection bits, the setup
CD had been made with mode 0644, and `Copy` keeps the bits, so the new
`AmithlonSetup`, `xcat` and every program of the stack arrived without
the "executable" bit. The CD's small Workbench does not do this, which is
why it had never shown. `mksetupcd.py` now makes the CD with mode 0755,
and `install` sets the bits itself as well.

## The CD's Workbench and its work disk

On the CD's Workbench the boot disk goes from 823 KB free to 638 KB
free, or to 555 KB with the newer `ahi.device` and the copy of the old one. Patches and drivers,
which the machine needs in order to start correctly, are on the boot disk;
the work disk holds what is used once it is up, so a missing work disk
costs the network and the test tone and nothing else.

The work disk is addressed as the volume `Work:`, not as the device `DH1:`.
The CD's startup-sequence has `Assign Work: SYS:`. With a volume named Work
mounted at the start, `Work:` reaches that volume; without one it is
another name for the boot disk. Asking for `Work:AmiTCP` therefore never
brings up a requester, whereas touching `DH1:` on an unformatted disk does
("Not a DOS disk"). `install` checks before it copies anything that `Work:`
is not the boot disk, and stops with instructions if it is. A disk renamed
with `relabel DH1: Work` is only reached as `Work:` after a restart (until
then `install` still refuses); a disk formatted in the same session was
reached at once in the one run where that was tried. `Start-Network` starts
the stack only if it finds it (in `SYS:Internet/Genesis` or `Work:AmiTCP`)
and Linux has an interface `eth0` (it reads `/proc/net/dev` with `xcat`,
Amithlon's tool for reading Linux files from the Amiga) or, failing that,
an NE2000 card is on the PCI bus for the Amiga's own driver
(`/proc/bus/pci/devices`, see [PCI](PCI.md)); otherwise it does nothing.
It then starts `S:Configure-Network` in the background, which fetches the
address, netmask, router and name servers of this start from the Linux
side (the file `/amiga-network`, again with `xcat`), writes
`db/resolv.conf`, starts the stack and configures the interface. The Linux
side has them from the network's DHCP server or from the kernel command
line; [ARCHITECTURE 3.7](ARCHITECTURE.md#37-network) has the whole path.
Nothing about the address is kept on the Amiga's disk. (Until 2026-10-12
`Start-Network` gave the interface the fixed address 10.0.2.15 of QEMU's
user-mode network. A disk set up then keeps doing that until the two
scripts are copied to it again, or `install` is run once more:
[runtime/README.md, 4.10](../runtime/README.md#410-the-network-address).)

Two things about AmigaDOS scripts that this cost a failed run each to
learn (ran): a variable name must not contain an underscore, because
`$net_state` is read as the variable `net` followed by text; and after an
`Execute` inside a script, `Skip ... BACK` no longer finds a label that
came before it ("Skip failed returncode 10"), which is why
`Configure-Network` executes the settings only after its waiting loop.

## Verified

From a fresh copy of the boot disk and a new work disk: format
`DH1:` as `Work`; `execute CD0:install` from the setup CD; restart with the
AmigaOS XL CD and `--net --sound wav,path=...`. Then, with no further
step: the log lines above; `ping -c 3 -s 1400 10.0.2.2` with 0% loss;
`ping -c 3 example.com` resolved and answered
([picture](images/setup-network.png)); `copy Work:tone.aiff AUDIO:`
recorded as 3.01 s of 440.1 Hz left and 880.1 Hz right. The same disks
without `--net` and `--sound`, with no work disk, and with an unformatted
work disk each reach Workbench with no requester and no AmiTCP process;
`install` with no work disk, an unformatted one or one named `Test`
prints its message and leaves the boot disk untouched; a second `install`
changes nothing. Without a sound card `copy Work:tone.aiff AUDIO:` ends
with "Can't open AUDIO: for output".

Use the first `dumplog` after a start to look for the patches: a second
one in the same session printed only what had been logged since the first.
