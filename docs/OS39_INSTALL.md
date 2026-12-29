# AmigaOS 3.9 on a hard disk

The CD boots a small Workbench from a 9 MB disk image. An Amithlon owner
used that only once: to install the full AmigaOS 3.9 from the same CD onto a
hard disk, which the machine booted from afterwards. This document says how
that worked, and how `runtime/mkos39.py` does it here.

**State, 2026-10-11:** works. `python3 mkos39.py` produces a bootable
AmigaOS 3.9 disk, set up with patches, sound and network, in five and a
half minutes, and checks the result itself; the project's owner has booted
and used such a disk. The `os39` test of `runtime/regress.py` runs the
setup step on an installed disk at every run. Section 6 lists what was not
tried.

On a PC's own hard disk: [HARDDISK_INSTALL](HARDDISK_INSTALL.md).

Each statement is marked with where it comes from, as in
[ARCHITECTURE](ARCHITECTURE.md): *(ran it)* means it was done on
2026-10-11 with the image built from `runtime/`, under KVM, by the agent
that wrote the script ("I" below); *(read)* means it is from the files
named; anything else is said to be an assumption.

## 1. How the original installation worked

**The steps** *(read: the Readme on the CD, `AmigaOS XL/Guide`, the
"Automated Installer" Readme)*:

1. On the PC side, a small DOS partition that starts Linux with `loadlin`,
   and a partition of type 0x76 for the Amiga. The emulator presents each
   such partition, and each whole disk, to AmigaOS as a hard disk through
   `amithlon.device`. None of this exists here: QEMU starts the kernel
   directly, and a disk is a file.
2. Start from the CD, or with the large initial RAM disk (`bigird.gz`). That
   one contains the 9 MB image `diskfile_haage`, which the emulator presents
   as a disk too. Its partition `HDH0:` (volume `amithlon_hd`) is bootable
   with priority -2, and nothing else is, so the Amiga boots from it.
3. In that Workbench: partition the hard disk with HDToolBox, **not marked
   bootable**, restart, format the partitions.
4. Run `OS-Version3.9/Installation` on the CD.
5. Back in HDToolBox, tick "Bootable" for the system partition, restart.
   The Amiga now boots from the hard disk, with `amithlon_hd` still showing.
6. On the PC side, switch to the small RAM disk (`smallird.gz`), which has
   the emulator and ROM but no disk image. `amithlon_hd` is gone for good.
7. Install the updates: AOSXL-Update1, BoingBag 2, the Amithlon update.

**How the boot device is chosen.** Nothing in the emulator chooses it. Every
partition carries a "bootable" flag and a boot priority in the disk's
partition table, and the Kickstart ROM boots from the bootable partition
with the highest priority. *(Ran it, both directions:)* with the CD's
Workbench (priority -2) and an installed disk at priority 0 attached
together, the installed system starts; with a disk at priority 0 that is
not formatted, the machine stops at start with a requester "Not a DOS disk
in device DH0", which is why step 3 says not to mark it bootable yet. The
CD's Readme adds that holding both mouse buttons at start gives the ROM's
early startup menu, where a boot device can be picked by hand; I did not
try that.

**What the installer does** *(read: `Installation`, `Installation.rexx` and
the script `OS3.9Install` inside `OS3.9-Install.lha`; ran it)*.
`Installation` is a three-line script that starts an ARexx program. That
asks where to unpack the 25 MB archive `OS3.9-Install.lha`: on a disk with
40 MB free, which it finds itself, or in the RAM disk. It unpacks 3,219
files (38 MB) and starts the standard Amiga Installer on the script inside.
The script offers three things; the first is the full system, labelled
"OS3.9 including BB 3.9-1 and OS XL software including Update 1". For that
it asks for the licence to be accepted, the target partition, languages,
printer drivers, keymaps and whether to copy the backdrop pictures, and then
copies, in this order:

| From the archive | What it is |
| --- | --- |
| `Workbench3.9/` (18 MB) | AmigaOS 3.9 itself |
| `Extras/Libs`, `Extras/Backdrops` | three libraries; the pictures |
| `Locale/`, printer drivers, keymaps | as selected |
| `AmigaOSXL/` | what both emulators of the AmigaOS XL package share: the `Startup-Sequence`, Picasso96 with the `powerfb` monitor and card driver, AHI, CacheCDFS, HDToolBox, AMPlifier, PlayCD |
| `AmigaXL/` | files for the QNX-hosted emulator, unused under Amithlon |
| `AMIthlon/` | files for Amithlon, below |

It ends by running FixFonts and adding a commented-out block about the
ViNCEd console to `S:User-Startup`. There are no emergency-disk steps: this
is not the installer of the retail 3.9 CD but a cut-down one for AmigaOS XL.
Afterwards the ARexx program deletes what it unpacked, but leaves the empty
directory `OS3.9-Install` on the disk it used.

**The Amithlon-specific parts of the installed system** *(read: the
archive)*:

- `S:Startup-Sequence` is one file for both emulators. `RunEnvCheck
  AMITHLON` decides. For Amithlon it adds `C:AmithlonC` to the path, runs
  `Setconfig rebootifchanged`, `AmithlonSetup` and `Amithlon_key`, and later
  mounts `DEVS:DOSDrivers/AMIthlon/`, which holds `CD0`. Lines that change
  the emulator's configuration (video timing, JIT cache size, asynchronous
  I/O) are there commented out.
- `C:AmithlonC/`: `AmithlonSetup`, `setconfig`, `getconfig`, `dumpconfig`,
  `pciscan`, `dumplog` and a dozen more.
- `S:amithlon_patches/`: five emulator patches. `AmithlonSetup` loads them
  at every start. *(Ran it: the boot log of the installed system shows all
  five files being opened, `patch1_compemu_fpp.o`, `patch1_right_ctrl.o`,
  `patch1_shifting.o`, `patch1_vec.o` and `patch2_mouse.o`, and three of
  them announcing themselves: "Installing compemu_fpp Patch 1", "Installing
  JIT Shift Patch 1", "Installing Wheel Mouse Patch 2". Whether the other
  two apply silently or decline, I do not know. The later work on the
  patches found that `patch1_right_ctrl.o` logs nothing when it installs;
  `patch1_vec.o`, which the newer set replaces, was not looked at.)* The
  CD's small Workbench loads none. This is the place where the `patch1_p4.o`
  that the network needs ([SETUP_AND_PATCHES](SETUP_AND_PATCHES.md)) belongs
  on an installed system; the setup step of `mkos39.py` puts it there, with
  the rest of the newer set (section 4).
- `DEVS:Monitors/powerfb`, `LIBS:Picasso96/powerfb.card`: the Picasso96
  driver for the emulator's display. The same files as on the CD's
  Workbench.
- `DEVS:`: `ps2.device`, `powercom.device`, `powerpar.device`,
  `Networks/powerne2k.device`, AHI drivers for two sound chips of 2001.
  `LIBS:powerpci.library`, `vmcresource.library`.
- `amithlon.device` itself is not on the disk. It is one of the 68k pieces
  the emulator places in the Amiga's address space (`uaehard.img`).

**The filesystem.** The ROM is Kickstart 3.1 and its FastFileSystem is
version 40. The CD's boot image carries FastFileSystem 45.9 of AmigaOS 3.9
in its partition table, which makes the ROM load that one for the image's
partition. *(Ran it:)* a disk made with `mkdisk.py --filesystem` gets a copy
of those 55 blocks, and `version DH0:` on it answers `filesystem 45.9`;
the work disk made without the option answers `filesystem 40.1` in the same
session. `mkos39.py` uses the option. What I have **not** tried is what the
newer version is for: partitions over 4 GiB (`mkdisk.py` still refuses to
make a disk over 4000 MiB). Long file names are, as far as I remember, not
in 45.9 at all but only in the 45.13 that BoingBag 2 brings, and need a
differently formatted partition; untested.

## 2. The design here

**The installed disk is given to the emulator as its boot image**:
`boot.py --disk disk/os39.hdf`. In that position it replaces
`diskfile_haage`, so the CD's Workbench is not in the machine at all and
there is nothing else to boot from. This is the equivalent of step 6 above
without building a second initramfs: `--no-disk` would not do it, because
it means "use the copy of `diskfile_haage` inside the initramfs".

The disk is an ordinary Amiga disk image with a partition table, and its
partition is bootable with priority 0, so the other arrangement works as
well *(ran it)*: `boot.py --disk LIVE.hdf --ide disk/os39.hdf` starts the
installed system and shows `amithlon_hd` beside it, which is step 5. The
emulator limits neither size nor role of the boot image: 512 MiB was used.

**The installation is done by the Amiga, driven from outside.**
`mkos39.py` starts the machine and plays the user through QEMU's monitor
socket: it formats the partition in a Shell and clicks through the CD's own
installer. No file is written into the image from the host; the only host
side changes are the partition table that `mkdisk.py` writes before and the
bootable flag it sets after. Writing an Amiga filesystem from the host would
have meant either a tool that is not on this machine or writing one, and the
installer has logic (FixFonts, the choice of files) that would have had to
be imitated.

The script takes the installer's defaults: English, the American keymap, no
printer drivers, backdrops copied. Files for other languages and keymaps
are therefore not on the disk. Installing them means adding clicks to
`INSTALL` in `mkos39.py`, or running the installer's third choice, "Add new
Languages", by hand later.

**Acting as a user is not reliable, so every action is checked.** Key and
button events get lost on the way into AmigaOS: a few in a thousand, in
bursts of up to about a third of a second *(ran it: typing 340 characters
lost 5 of them; slowing down lowers the rate but one run still lost a
letter at a tenth of a second per event)*. A command line with a letter
missing can do anything, so `drive.py` now has steps that check their own
effect on the screen: `line` types a command twice into the cleared input
line and only presses RETURN when both attempts look identical; `at` moves
the pointer and looks for it at the target; `press` clicks again if the
picture does not change; `open` double-clicks until a window opens;
`settle` waits for the picture to stop changing where the old scripts
waited a fixed time. The cause of the lost keys was found and fixed later
([INPUT](INPUT.md), "Lost keystrokes"); the checks stayed, and section 6
says how often they still act.

## 3. Running it

```sh
cd runtime
python3 mkos39.py                  # disk/os39.hdf: AmigaOS 3.9, patches, sound, network
python3 mkos39.py --boingbag2      # the same, with BoingBag 2
python3 mkos39.py --no-setup       # AmigaOS 3.9 as its installer leaves it
python3 boot.py --net --sound sdl  # boots disk/os39.hdf when it exists
```

It needs the built runtime, the payload, the CD image and KVM; for the
setup what `mksetupcd.py` needs (`bsdtar`, `xorriso`, the Amithlon update
archive next to the CD image, and `7z` for the newer `ahi.device`); with
`--boingbag2` also `Update/BB3.9-2.lha`. Measured, each figure the same
to within two seconds over the runs of section 6: five and a half minutes
(332 s) for the default, eight (476 s) with BoingBag 2, four (234 to 258 s)
with `--no-setup`. Screenshots of every stage go to `build/os39/`, and if
a step fails the script stops there and says which.

The stages are described at the top of `mkos39.py`. The last one starts
a copy of the new disk with no other disk attached, opens a Shell in it and
has `version` write its answer to the disk; the script then finds that text
in the copy's image. So "it boots from its own disk and its Shell works" is
checked on every run, not just once by me. After the setup the copy is
started with a network card and a sound card, and the check also wants
the eight lines that the nine patches write to the emulator's log, "3
packets received" from a ping of the gateway with 1400-byte packets, and
the 440/880 Hz tone in the recording. A disk that fails any of it is not
handed over.

`mkos39.py --base DISK -o NEW` leaves the installation out and works on a
copy of a disk made earlier: `python3 mkos39.py --base disk/os39.hdf -o
disk/os39-ready.hdf` runs the setup on a copy of a disk that has none (two
and a half minutes). `regress.py os39` uses it the same way.

`boot.py` boots `disk/os39.hdf` if that file exists, and says so; `--live`
gets the CD's Workbench (`disk/boot.hdf`) back and `--disk` names any other
image. `drive.py` and the scripts built on it do not do this: their steps
depend on what is on the screen, so they keep the CD's Workbench as the
default.

**Result** *(ran it)*: `version full` answers `Kickstart 40.63, Workbench
45.2`; 64 MiB of the 512 are used. Screenshots, taken on a disk made with
`--boingbag2`: [versions](images/os39-version.png),
[disks, with the CD and a work disk](images/os39-info.png),
[ScreenMode preferences](images/os39-screenmode.png). The Workbench itself
is in `build/os39/11-own-workbench.png` after every run; it is not kept in
git because most of it is the backdrop picture from the CD.

On the installed system I checked: the Workbench comes up with the CD
mounted as `AmigaOS XL`; a second disk attached with `--image` appears as
`DH1:`, was formatted and written to; ScreenMode lists the same `builtin:`
modes as on the CD's Workbench, and 800x600 in 16 and in 32 bits were each
saved and came up after a restart.

## 4. Patches, sound and network

The last step before the check starts the new system with the setup CD in
the drive (`mksetupcd.py` makes it into the output directory) and types
`execute CD0:install`. It is the same CD and the same script as for the
CD's Workbench; what the script does differently on an installed system,
what it found there and why the first attempt left a system that did not
start, is in [SETUP_AND_PATCHES](SETUP_AND_PATCHES.md). In short: the nine patches of the Amithlon
1.31 update replace the five of 2001, `AmithlonSetup` 1.52 replaces 1.25,
`ahi.device` 6.7 replaces 5.19, Amithlon's AHI driver and network driver
are added, and Genesis goes to `SYS:Internet/Genesis`, where the installer
of AmigaOS 3.9 would put it, and is started from `S:User-Startup`. No
second disk is needed. *(Ran it:)* the system then starts with `ping
example.com` and `copy SYS:tone.aiff AUDIO:` working, also with no network
card or sound card in the machine (nothing is started, nothing asks), and
a second `install` changes nothing that I could see in the directory
listings.

## 5. BoingBag 2

`mkos39.py --boingbag2` installs the second update for AmigaOS 3.9. Its
installer updates the system it runs on and insists on the AmigaOS XL (or
3.9) CD being in the drive, and the only way into this machine is the CD
drive. So the script makes a CD image holding the archive, starts the new
system once with it to copy the archive to `SYS:T`, then starts it again
with the original CD, unpacks the archive to the RAM disk with `xadUnFile`
and runs the installer as "Novice User", which asks nothing further.

*(Ran it:)* afterwards `version full` answers `Workbench 45.3`, `C:SetPatch`
is 44.38 and `L:FastFileSystem` is 45.13. The partition itself still runs
filesystem 45.9, the one in the partition table.

**The "AmigaOS ROM Update" of BoingBag 2 is left off, and can be switched
on.** The installer's own default is not to activate it, and "Novice User"
takes the default; the file stays in `DEVS:` as `AmigaOS ROM
Update.BB39-2`. The 2016 guide says to answer yes. To activate it by hand,
the way the installer would:

```
rename "DEVS:AmigaOS ROM Update.BB39-2" "DEVS:AmigaOS ROM Update"
```

and reset the Amiga. At the next start SetPatch loads it and resets once
more, which is how a ROM update works. This used to hang at "Reboot in
progress. Phase 5 (emulator crash?)", because no Amiga reset worked on
this port: each one crashed the emulator, and the fresh emulator that took
its place had forgotten the update, so SetPatch loaded it and reset again,
for ever. [RESETS](RESETS.md) has the cause and the three fixes. *(Ran it,
once, after them:)* the system comes up with `exec.library` 45.20 in place
of 40.10 and reports Kickstart 45.57. I did nothing more with it, which is
why the script still leaves it off.

## 6. Not done, not tried

- BoingBag 1 is part of what the CD installs. The other archives in
  `AmigaOS XL/Update/` are not installed: `AOSXL-Update1` is likewise
  already in the CD's installer according to its own label, which I did not
  verify file by file; `AmithlonUpdate131` belongs to the setup CD for
  sound, network and emulator patches; `BoingBags3&4` is an unofficial
  later collection.
- Languages and keymaps other than the defaults; printer drivers.
- The other two choices of the installer (Internet software, further
  languages).
- Disks over 4 GiB, more than one partition per disk, HDToolBox.
- The early startup menu.
- Using the installed system for any length of time, or running real
  applications on it. Each scripted session was a few minutes.
- The script on the virtual machine that stands in for a real PC
  (`--machine hw`): its pointer checks do not allow for the enlarged
  picture.
- **How often a run fails.** While the script was being written, three of
  seven complete runs failed. After the lost keystrokes were fixed
  ([INPUT](INPUT.md)) I made eleven complete runs, one after the other,
  each from an empty disk: four of the installation alone (what
  `--no-setup` does now), five of the default with the setup, two with
  `--boingbag2` and the setup. All eleven produced a disk that passed its
  check. The steps that check themselves acted in one of the eleven: five
  typed lines were typed again, four of them the same line, the first one
  typed into the Shell of a system that had just started for the first
  time. In the other ten nothing was repeated: no line, no click, no
  pointer movement, no double-click. Whether those five were lost keys or
  the screen still changing under the comparison I do not know; the run
  was made before I had a way to tell, and it did not happen again.

  The checks are still there. Eleven runs do not show that they are not
  needed, only that they are rarely used, and they are also what stops a
  run with a message when the screen is not what the script expects (it
  did, while this was written: "could not put the pointer at 285,440" on
  a system whose startup-sequence had stopped). A run that types a
  command with a letter missing can do anything; a run that takes ten
  seconds longer cannot.
