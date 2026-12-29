# runtime: Amithlon on a modern kernel

Everything needed to boot the original, unmodified Amithlon emulator on a
current Linux kernel inside QEMU, and to build a USB stick meant to start it
on a real PC. This file is the practical guide: how to build it, run it and
do the usual things with it. How it works is explained in
[docs/ARCHITECTURE.md](../docs/ARCHITECTURE.md), which also says what is
known to work and what is not. How the result compares with the Amithlon
of 2001 is in
[docs/IMPROVEMENTS_OVER_ORIGINAL.md](../docs/IMPROVEMENTS_OVER_ORIGINAL.md).

Contents: [1. Requirements](#1-requirements) ·
[2. Build](#2-build) · [3. Run](#3-run) ·
[4. Common tasks](#4-common-tasks) · [5. Reference](#5-reference) ·
[6. Where this came from](#6-where-this-came-from)

All commands are run in this directory.

## 1. Requirements

- An x86-64 Linux host with KVM (hardware virtualisation; `/dev/kvm` must
  be usable by you). Which kernel the host runs does not matter: the guest
  gets its own. Without KVM the machine still runs, on QEMU's software
  CPU, but takes about two minutes to reach the Workbench where KVM takes
  seconds, and the scripted installation of AmigaOS 3.9 is not expected
  to work (its waits are then far too short; the script warns).
- To build: `gcc`, binutils, `clang`/LLVM with `lld` (the kernel and the
  modules are built with `LLVM=1`), `make`, `flex`, `bison`, `perl`, libelf,
  `curl`, `xz`, `python3`. For wireless network cards, which are optional
  ([4.12](#412-a-wireless-network)): also `pkg-config` and the kernel's
  headers for programs (`/usr/include/linux`; `linux-api-headers`,
  `linux-libc-dev` or `kernel-headers`, depending on the distribution),
  and for a stick the `linux-firmware` and `wireless-regdb` packages,
  whose files are copied. The C library of `wpa_supplicant` is musl,
  which `make wifi` builds itself.
- To run: `qemu-system-x86_64`.
- The original AmigaOS XL media. `boot.py` and the other scripts look for
  them in `../AmigaOS XL/` (`AmigaOS XL.iso`, `AmithlonSys.rar`, and for the
  setup `Update/AmithlonUpdate131.lha`); `--iso` and `--archive` name other
  places. Nothing proprietary is in this repository.
- Further tools for single tasks; [5.5](#55-what-each-script-needs) has the
  list.

Nothing is installed on or loaded into the host, and nothing needs root.
The kernel modules are only ever loaded inside the virtual machine.

## 2. Build

```sh
python3 extract_payload.py   # once: payload/, the original files
make kernel                  # once: the guest kernel, into kernel-build/work/
make wifi                    # once, optional: wpa_supplicant, into wifi-build/work/
make                         # the programs and kernel modules, into build/
make initramfs               # build/initramfs.cpio.gz
```

**The payload.** `payload/` holds the proprietary files of the emulator. It
is not in git. `extract_payload.py` reads them out of the initial RAM disk
(`bigird.gz`) on the CD image (`--cd`) or inside `AmithlonSys.rar`
(`--archive`; without either it looks for these in `../AmigaOS XL/`) and
checks each against `payload.sha256`. Some images of the CD have one bit
wrong in `bigird.gz` (`gzip -t` on `isolinux/bigird.gz` shows it), which
spoils 52 bytes of the Workbench disk; the script sets exactly those
right and then checks as for any other copy.

```
payload/linuxrc              the emulator
payload/linuxrc.symbols      its symbol list
payload/direct_access        hardware settings read by the emulator
payload/cmdline              a placeholder file the emulator expects
payload/uaefiles/            ROM, the Amiga-side 68k pieces, the boot disk
```

**The kernel.** `make kernel` downloads Linux 7.2.7 from kernel.org
(153 MB), checks it against a SHA-256 kept in the script, and builds it:
about three minutes on ten cores, and 2.3 GB under `kernel-build/work/`, of
which 1.8 GB is the unpacked source. `JOBS=4 make kernel` limits the number
of parallel jobs. More in [5.3](#53-the-guest-kernel).

**Wireless.** `make wifi` downloads and builds `wpa_supplicant`, the
program that joins a wireless network, and what it is built from; with it
`make initramfs` adds it and the wireless card drivers to the image.
Without it everything else builds and runs as before, and the image has
no wireless network. [4.12](#412-a-wireless-network).

**The image.** `make` builds the nine programs and five kernel modules
(and `wifirig`, a test's helper); `make initramfs` packs them, the stock
kernel modules they load and the payload into one archive, which is all
the guest runs: 11.2 MB with the wireless part, 5.5 MB without. `make
clean` removes `build/` and leaves the kernel and `wpa_supplicant`.

## 3. Run

```sh
python3 boot.py              # a window; AmigaOS appears in a few seconds
```

`boot.py` starts QEMU with the kernel, the initramfs, the AmigaOS XL CD in
the CD-ROM drive and two Amiga disks (below). About four seconds later the
Workbench is on the screen, 640x480 in 256 colours.

- **The window** is QEMU's SDL window (its GTK window cannot capture the
  mouse properly on Wayland; `--display gtk` selects it all the same).
  Click in the window to give it the mouse; Ctrl+Alt+G takes it back.
- **Keys.** The two Windows keys are the Amiga keys. (The CD's Readme
  adds that the menu key is Help; not tried here.)
- **Switching off.** AmigaOS has no shutdown: close the window. What
  AmigaOS writes reaches the disk images within about a second. The
  machine's power button (in `drive.py` the step `powerbutton`; in QEMU's
  monitor `system_powerdown`) switches it off in good order, and with the
  setup of 4.3 so does `PowerOff` in an Amiga Shell; `RestartPC` restarts
  the PC, which ends QEMU as `boot.py` starts it. (They are scripts that
  give the update's `C:AmithlonC/reboot` the stack it asks for. Since
  2026-10-16 `install` also puts `Stack 20000` in `S:Shell-Startup` when
  it sets none, so the command works as typed too.)
- **Resetting the Amiga.** Ctrl-Amiga-Amiga (Ctrl with both Windows keys)
  works, and so does a program's `ColdReboot()`. So do the emulator's own
  keys of the CD's Readme: F12-R resets the Amiga, F12-C and F12-K start
  the emulator again (with `amithlon.input=bridge`, the stick's default;
  without it they are Print Screen-R, -C, -K; docs/RESETS.md).
- **Without KVM** `boot.py` falls back to QEMU's software CPU (`--accel
  tcg`), which takes about two minutes to reach the Workbench.
- **Headless.** `python3 boot.py --shots 15,30` opens no window, saves
  `build/run/screen-015.png` and `screen-030.png` at those seconds after
  power-on and stops. The serial log of every run is
  `build/run/serial.log` (`--out DIR` for another place): one line from
  each boot stage, the supervisor's lines, and everything the emulator
  prints. `--append loglevel=7` adds the kernel's messages.
- **Processors.** The machine has two virtual CPUs; `--cpus N` gives it
  another number. The emulator and its threads always run on one of them.

## 4. Common tasks

### 4.1 The first boot: the CD's Workbench

What comes up first is the small Workbench that the original CD boots
into. Its 9 MB disk is `disk/boot.hdf`, created on first use as a copy of
the original image from the payload. Whatever AmigaOS writes is kept.
Delete the file to start again from the original.

- `--disk FILE` uses another image as boot disk.
- `--no-disk` boots from a throwaway copy in memory.
- `--live` boots this Workbench even when an installed AmigaOS 3.9 exists
  (next section); without it `boot.py` prefers the installed system, and
  says on standard error which disk it took.

This Workbench has under 1 MB free, no patches, no sound driver and no
network. It is the starting point for the next two sections.

### 4.2 A full AmigaOS 3.9 on a hard disk

The CD also holds the complete AmigaOS 3.9 and its installer, which an
Amithlon owner ran once to set the machine up on a hard disk. `mkos39.py`
does that:

```sh
python3 mkos39.py                       # five and a half minutes; writes disk/os39.hdf
python3 boot.py --net --sound sdl       # boots it
```

That one command gives a system that is ready: AmigaOS 3.9, then the setup
of [4.3](#43-setting-up-the-amiga-side-patches-sound-network) run on it
(emulator patches, sound, network), then a check that it starts from its
own disk, loads the patches, pings and plays a tone.

| Option | Effect |
| --- | --- |
| `--boingbag2` | Also installs the BoingBag 2 update from `../AmigaOS XL/Update/BB3.9-2.lha` (Workbench 45.3; eight minutes) |
| `--no-setup` | Leaves the setup out: AmigaOS 3.9 as its installer leaves it (four minutes) |
| `--base DISK -o NEW` | Does not install: runs the setup on a copy of a disk installed earlier |
| `--size MIB` | Size of the disk (default 512) |
| `-o FILE` | The disk to create (default `disk/os39.hdf`) |

The script starts the machine from the CD's Workbench, formats the new
partition as `System:` and runs the CD's own installer, answering its
questions with the mouse; then it marks the partition bootable and starts
a copy of the disk on its own to check that it comes up. Screenshots of
every stage are left in `build/os39/`. By running it you
accept the AmigaOS 3.9 licence the installer shows; the script presses
"Accept". If a run stops with a message, start it again.

What you get is AmigaOS 3.9 with BoingBag 1 and the AmigaOS XL additions
(Workbench 45.2), in English with the American keymap; Locale and Input in
`Prefs` change that. The TCP/IP stack is in `SYS:Internet/Genesis` and the
test tone is `SYS:tone.aiff`; no second disk is needed. How the
installation works, and what was not tried:
[docs/OS39_INSTALL.md](../docs/OS39_INSTALL.md).

### 4.3 Setting up the Amiga side: patches, sound, network

The Workbench on the CD's boot disk knows nothing of the Amithlon update,
and an installed AmigaOS 3.9 has only its first patches. One CD image, run
once, adds what this port needs. `mkos39.py` does this by itself for the
system it installs. By hand, for the CD's Workbench or for a system
installed with `--no-setup`:

```sh
python3 mksetupcd.py                       # writes build/setup.iso
python3 boot.py --iso build/setup.iso      # add --live for the CD's Workbench
#   in an Amiga Shell:   execute CD0:install
python3 boot.py --net --sound sdl          # from now on, with the normal CD
```

On an installed system everything goes onto the system disk. **On the
CD's Workbench**, whose disk is too small for the TCP/IP stack, the stack
and the test tone go to the second disk, which must first be formatted as
a volume named `Work` ([4.4](#44-disks)); `install` checks, and copies
nothing if there is none. Running it a second time is harmless. After the
restart, with nothing more to type:

- **Emulator patches** are loaded as the first step of every start. They
  fix faults of the emulator itself, among them wrong results from
  compiled 68k code on any modern CPU, a Caps Lock key that does nothing
  and a right Ctrl key that sticks. `dumplog >T:log` followed by
  `search T:log Installing` lists them (use the first `dumplog` after a
  start; a later one only prints what is new).
- **Sound** plays through AHI: `copy SYS:tone.aiff AUDIO:`
  (`Work:tone.aiff` on the CD's Workbench) plays a 3 s tone, 440 Hz left
  and 880 Hz right. `--sound BACKEND` adds the sound card on a QEMU audio
  backend: `sdl`, `pipewire`, or `wav,path=FILE` to record instead.
  Without `--sound` there is no card and `AUDIO:` cannot be opened.
  `--sound-card MODEL` chooses the card: `ac97` (the default here),
  `hda`, `hda-output`, `hda-micro` and `ich9-hda` for HD Audio as real PCs
  have it (`ich9-hda` is the default of `--machine hw`), `usb` for a USB
  sound device. The lines beginning `soundinit:` in `serial.log` say which
  card and output was chosen and how its mixer was set.
- **The network** is up a moment after the Workbench: `ping example.com`,
  and `ftp`, `telnet`, `finger` and the other programs of `AmiTCP:bin` are
  in the path. `--net` adds the card (an e1000, driven by Linux). Without
  `--net` (or `--ne2k`, [4.7](#47-a-pci-card-for-the-amiga)) the network
  is not started. The address is not on the Amiga's disk:
  [4.10](#410-the-network-address) says where it comes from.

In each of these cases, and on the CD's Workbench without its work disk,
the machine starts as usual and asks nothing.

`mksetupcd.py` says whether it found `BoingBags3&4.lha` (the last,
unofficial update of AmigaOS 3.9) next to the Amithlon update. If it did,
`install` replaces the system's `ahi.device` with version 6.7 from that
archive, because the older one drops a sample at every buffer a player
hands over, which ticks in a steady tone; `--ahi none` leaves that out.
Two tools look at recordings: `python3 wavcheck.py FILE.wav` reports level
and dominant frequency, and `soundtest.py` makes a longer test signal and
compares a recording of it with the original, sample by sample.

What is installed where and what each patch does:
[docs/SETUP_AND_PATCHES.md](../docs/SETUP_AND_PATCHES.md). Sound in
detail, including what is still wrong with it:
[docs/SOUND.md](../docs/SOUND.md).

### 4.4 Disks

`boot.py` attaches a second disk, `disk/work.hdf`, created on first use:
1 GiB with one partition, `DH1:`. The file is sparse, so it only takes
host space as AmigaOS fills it. It starts unformatted and shows up on
Workbench as "DH1:Uninitialized". Format it once, from the Workbench menu
(Icons > Format Disk) or in a Shell:

```
format drive DH1: name Work quick ffs intl
```

Keep the name `Work` if you use the CD's Workbench: the setup installs to
the volume of that name. A disk formatted under another name does not have
to be formatted again: `relabel DH1: Work`, restart, and run `install`.

| Option of `boot.py` | Effect |
| --- | --- |
| `--image FILE` | Another image as the second disk |
| `--no-image` | No second disk |
| `--ide FILE` | A further disk, which the emulator finds as IDE drive `/dev/hda`, the way it found a real hard disk |
| `--exchange DIRECTORY` | The files of a host directory as the FAT volume `PC0:` on the Amiga, and back into the directory when QEMU ends |
| `--shared DIRECTORY` | The same for the directory that `PCGet` and `PCPut` work on (after the setup CD's install) |

`python3 mkdisk.py FILE --size MIB --name DH2` makes further empty disks,
from 8 MiB to 2 TiB, with several partitions if asked
(`--parts DH2:2048,DH3:8192,DH4`). A disk larger than 4000 MiB gets the
FastFileSystem 45.9 stored on it: the one in the Kickstart ROM overwrites
data beyond 4 GiB ([REAL_HARDWARE](../docs/REAL_HARDWARE.md), section 13).
`python3 mkdisk.py FILE --size 256 --exchange` makes a FAT32 volume that
the emulator mounts as `PC0:` (section 14 there).

A disk or partition of the machine itself reaches the Amiga only when the
kernel command line names it, `amithlon.disk=serial=...` and the like;
in QEMU, attach a disk with `--qemu` and name its serial number, as
`regress.py` does in `machine_disks()`. Sections 5 and 13 of
[REAL_HARDWARE](../docs/REAL_HARDWARE.md) are the reference.

A new disk is not bootable. `--boot-priority N` makes
its partition bootable, and `python3 mkdisk.py FILE --update
--boot-priority N` changes that on an existing image (`--update` alone
makes it non-bootable again). The Kickstart ROM boots from the bootable
partition with the highest priority; the CD's Workbench has -2 and the
disk `mkos39.py` makes has 0, so an installed disk attached as `--ide` or
`--image` next to the CD's Workbench still starts, with the CD's Workbench
as an extra volume `amithlon_hd`. A bootable partition that is not
formatted stops the machine at start with "Not a DOS disk", which is why
new disks are not bootable.

### 4.5 Screen modes

Workbench starts at 640x480 in 256 colours. To change that, run
`SYS:Prefs/ScreenMode` on the Amiga and pick one of the `builtin:` modes:
640x400, 640x480, 800x600, 1024x768, 1152x864 or 1280x1024, each in 8, 16
or 32 bits. "Use" switches at once; "Save" keeps the mode on the boot disk
for the next start. The QEMU window follows the Amiga's resolution.

Those six are all the emulator knows. Others are added by the supervisor
([docs/ARCHITECTURE.md 3.4](../docs/ARCHITECTURE.md#34-display-and-screen-modes)):

- On a screen with one resolution of its own (a real PC, `--machine hw`):
  that resolution, e.g. `builtin: 1920x1200`, and its half, third and
  quarter where they are whole and at least 640x400 (`builtin: 960x600`),
  which fill the screen with sharp pixels. Modes larger than the screen
  are not offered.
- On QEMU's card, which takes any resolution, only on request:
  `python3 boot.py --append amithlon.mode=1920x1080` adds that mode and
  its fractions. More than 2560x1440 needs a card with more memory:
  `--qemu=-vga --qemu=none --qemu=-device --qemu=VGA,vgamem_mb=64`.

A screen smaller than a fixed screen is enlarged to its height or width;
`amithlon.scale=integer` or `stretch` chooses otherwise
([section 6](#6-boot-options)).

### 4.6 Keyboard and mouse

By default the emulator drives QEMU's PS/2 keyboard and mouse itself, as
it drove the real ones in 2001. `python3 boot.py --input bridge` gives the
machine a USB keyboard and a USB mouse instead; Linux drives them and the
module `amithlon_ps2` presents them to the emulator as the PS/2 devices it
expects. To take the PS/2 controller out of the machine altogether, as on
a modern PC without one:

```sh
python3 boot.py --input bridge --qemu=-machine --qemu=pc,i8042=off
```

`--input bridge-ps2` is a laptop's arrangement: the PS/2 keyboard and
mouse, driven by Linux's own drivers and presented through the same
module, and no USB devices. A touchpad is presented as the emulator's
mouse too; QEMU has none, but its touch surface stands in for one:

```sh
python3 boot.py --input bridge-ps2 --qemu=-device --qemu=virtio-multitouch-pci
```

(`drive.py` has the steps `glide`, `touchat`, `tap` and `dtap` for it; a
mouse cannot act as a finger.) USB tablets, which report one position, are
not supported: with `--qemu` use `usb-mouse`, not `usb-tablet`. All of
this, and why keys could get lost: [docs/INPUT.md](../docs/INPUT.md).

### 4.7 A PCI card for the Amiga

Amithlon's own way to use hardware was to let an Amiga driver find a PCI
card, program it and take its interrupt, with no Linux driver involved.

```sh
python3 boot.py --ne2k        # an NE2000 card that Linux leaves alone
```

After the setup of 4.3 the network then comes up through the Amiga's own
`powerne2k.device`, which is on the CD's boot disk, as interface `ne0`
(same address, same programs). Use `--ne2k` in place of `--net`. In an
Amiga Shell, `CD0:AMIthlon/Extras/Testprogs/pciscan` from the AmigaOS XL
CD lists the machine's PCI cards.

A card belongs to Linux or to the Amiga. For any other card, add it with
`--qemu=-device --qemu=NAME` and, if Linux has a driver in the image that
would take it, keep it for the Amiga with `--append
amithlon_pci.claim=VENDOR:DEVICE` (hexadecimal, several separated by
commas). `--append 'loglevel=7 amithlon_pci.trace=1'` logs every PCI
command to `serial.log`. Details: [docs/PCI.md](../docs/PCI.md).

### 4.8 Testing

```sh
python3 regress.py               # every test, about fifty minutes
python3 regress.py boot cd       # the named tests only
python3 regress.py --cpus 4      # every boot with that many virtual CPUs
python3 regress.py --machine hw  # on the machine of 4.9
python3 regress.py --append amithlon.tsc_shift=1   # every boot with that kernel option
```

`regress.py` boots the image headless, several times, and uses it the way
a person would. Run it after any change to a program or module: there is
no other check that they still do what the emulator needs. It prints one
line a test (`PASS`, `FAIL` or `SKIP`) and leaves screenshots and serial
logs in `build/regress/<test>/`.

| Test | What it does |
| --- | --- |
| `boot` | The Workbench comes up at 640x480 |
| `cd` | Opens a Shell with the mouse, types `dir cd0:`, finds the listing on the boot disk |
| `cdcmd` | An Amiga program sends the drive SCSI commands that mounting a CD does not take, and the results are compared with the image: READ(12), another READ TOC, 64 kB in one read, raw sectors with READ CD. PLAY AUDIO must come back refused by the drive, WRITE BUFFER and a manufacturer's command must not be passed on and be in the log, too much data must fail cleanly. Then the disc is ejected by a command and changed, and `CD0:` must show the new one ([4.11](#411-the-cd-rom-drive)) |
| `cdusb` | The same on a USB CD-ROM drive, whose QEMU model takes commands with data: a MODE SELECT it accepts, one it refuses because a byte was changed, 64 kB sent with WRITE |
| `cdplug` | Two USB CD-ROM drives and one unit (`amithlon.cd_units=1`). The one in use is pulled out and plugged in again while the Amiga runs, as a drive with too little power resets itself: while it is out an Amiga program is answered "no disc" and the other drive is not taken; plugged in with another disc, the same drive is taken back, `CD0:` lists the disc and it is read. Then out and in at once; swapped for a new drive, which is taken after 5 s; and out during an Amiga reset. `CD0:` lists the right disc each time, and the log names the rule that chose the drive |
| `cdmulti` | Several drives at once: the machine's own drive and a USB drive are `CD0:` and `CD1:`, both listed and read; a third drive plugged in later becomes `CD2:` and a USB disk plugged in before it does not; `CD1:`'s drive is pulled out (no disc there, `CD0:` goes on) and plugged in again with another disc ([4.11](#411-the-cd-rom-drive)) |
| `cdstrict` | With `amithlon.cd_commands=strict` the CD is listed as ever, and READ(12) is refused and in the log |
| `typing` | Types lines into the Shell and checks that every character arrived, also when a key's press and release come at the same instant |
| `usb` | The same on a machine with only a USB keyboard and mouse |
| `laptop` | The same on a machine whose only keyboard and mouse are PS/2 devices that Linux drives, as a laptop's internal keyboard is (`--input bridge-ps2`); the log must count the keys and the keyboard's interrupts, and Ctrl-Alt-Del must not restart the PC. On `--machine hw` also with the emulator driving that controller itself, started from the stick |
| `disks` | Formats the second disk; reads files back from both disks after a power-off |
| `display` | Saves an 800x600 16-bit mode and boots into it |
| `native` | The screen's own resolution as an Amiga screen mode. With `--machine hw`: on screens of 1920x1200, 1920x1080 and 1360x768 it is chosen in the ScreenMode preferences in 32, 8 and 16 bits, saved, and the next boot fills the screen with it; that disk then comes up at 1920x1080 on such a screen, and at 640x480 on a screen for which no mode is added. On the default machine: the same with `amithlon.mode=1920x1080` |
| `scale` | `--machine hw` only: a 640x480 Workbench on a screen of 1920x1200 is shown as 1600x1200, as 1280x960 with `amithlon.scale=integer` and over the whole screen with `stretch`, and the pointer is where it was put |
| `sound` | Runs the setup CD's install, then finds the test tone in QEMU's recording. On the machine's default sound card: AC97, or HD Audio with `--machine hw` |
| `hda` | The same tone on HD Audio as the second of two sound cards, chosen and set to a volume on the kernel command line, with a codec that cannot record |
| `usbsound` | The same tone on a USB sound device, which plays at 48000 Hz only |
| `net` | After the same install, on a network that is not QEMU's default (192.168.76.0/24): the address comes from the DHCP server, the network is up at boot, pings the gateway with 1400-byte packets and resolves a name (the last only if the host can) |
| `static` | The same with address, router and name servers from the kernel command line |
| `nodhcp` | A network card with nobody behind it: the Shell is in use while Linux still asks, the log says that no DHCP server answered, the stack runs without an address |
| `usbnet` | A USB network adapter as the only card, which the kernel calls `usb0`: there at the start, and plugged in when the Amiga has been up without a card (where `ping` must already work, on the stack's own interface). Each time the address comes by DHCP and the gateway answers |
| `wifi` | A wireless card made of software, with an access point in front of the machine's network card (the image of `make rig`, [4.12](#412-a-wireless-network)). The network's name and passphrase, each with a space in it, are in `amithlon/wifi.txt`. WPA2: the network is joined, the address comes from the DHCP server behind the access point, the Amiga pings the gateway with 1400-byte packets and resolves a name, and the passphrase is nowhere in the log. WPA3: the same, then the access point is switched off for ten seconds; the log must tell of the loss and the return, and the pings must be answered again |
| `wifibad` | A passphrase the access point does not accept, and a network name that is not there (it differs in its capitals): each time the Amiga starts and its Shell is used, the log says what is wrong, for the second also which networks are in reach, and the Amiga's stack runs on its loopback interface and goes on asking |
| `wificable` | A cable beside the wireless card: with a link it is used and the wireless card left alone; without one the wired card is set aside after five seconds and the wireless network joined |
| `touchpad` | A touch surface (QEMU's `virtio-multitouch`): a finger brings the pointer to the Shell's icon, two taps open the Shell, and two fingers moved upwards turn the wheel, which fetches the last command back |
| `keys` | A laptop's volume keys on Linux's PS/2 keyboard (`--input bridge-ps2`), pressed in the middle of a Shell line: three times down, once up, mute twice. `/hotkeys` must report each with the keyboard and the sound card's new main volume, the line must arrive as typed, and the six keys must be counted at the end. The report at the start must say that there is no backlight and no keyboard light, which QEMU does not have |
| `power` | The power button, pressed in the moment after the Amiga wrote a line: the machine switches itself off, the line is on the disk, and on `--machine hw` the stick's file system is marked as closed. Then `C:AmithlonC/reboot powerdown` and `C:AmithlonC/reboot` from the Amiga. And the button during the pause after a start that failed |
| `pci` | After the same install: `pciscan`, the Amiga's NE2000 driver, a second card's registers from 68k and x86 code, DMA, and an Amiga reset in between |
| `reset` | Resets the Amiga from a program and from the keyboard; each time it must come back with CD, keyboard and mouse, in the same emulator process |
| `counter` | The Amiga's clock against the host's for a minute, with the emulator shown a time-stamp counter at half the real rate (`amithlon.tsc_shift=1`); then with the kernel told that its counter runs at 4.7 GHz, where the halving must come on by itself and the clock be slow by exactly that lie ([docs/CPU_FREQUENCY_LIMIT.md](../docs/CPU_FREQUENCY_LIMIT.md)) |
| `clock` | The Amiga shows local time: the zone rules of `userspace/timezone.h` against the host's zone database; the Amiga's `date` against New York's and Auckland's time with the clock chip on UTC, and against this host's with the chip on local time; a time saved to the Amiga's battery clock and loaded again; on the hw machine the date of `log.txt` on the stick |
| `log` | The serial log of the `boot` test is short and every boot stage reported |
| `os39` | Runs the setup CD on an installed AmigaOS 3.9 and checks patches, network and sound there |

`os39` needs an installed system, which takes five minutes to make, so it
keeps one in `build/cache/` and is skipped while there is none. `python3
regress.py os39` installs it once (and again only when the CD or the
installer steps of `mkos39.py` change); from then on the test is part of
every run and takes three and a half minutes. The three `wifi` tests are
skipped while there is no `build/initramfs-wifirig.cpio.gz` (`make wifi`,
then `make rig`).

`drive.py` is the scripted user underneath: it boots headless and carries
out steps given on the command line.

```sh
python3 drive.py wait:14 shell 'type:dir cd0:' key:ret wait:4 shot:listing
```

That opens a Shell, types a command and saves `build/run/listing.png`.
`python3 drive.py --help` lists the options, which are `boot.py`'s; the
steps (`wait`, `settle`, `shot`, `at`, `click`, `open`, `type`, `line`,
`key`, `chord`, `monitor`, `plug`, `powerbutton`, `off`, `glide`, `tap`,
`shell` and others) are described at the top of
`drive.py`. Unlike `boot.py`, it boots the CD's Workbench unless `--disk`
says otherwise, because its `shell` step depends on what is on the screen.

### 4.9 A USB stick for a real PC, and the machine that stands in for one

**Ten real PCs have been started with this** by 2026-10-22.
[docs/REAL_HARDWARE.md](../docs/REAL_HARDWARE.md) has what each of them
did (sections 11 to 23), what to expect, and what to look at when
something does not work. Read it before trying, in particular how to
write the image to a stick without hitting the wrong disk.

```sh
# build/amithlon-usb.img, with an installed AmigaOS 3.9 and the work disk:
python3 mkusb.py --disk disk/os39.hdf --image disk/work.hdf
# or with the CD's small Workbench, which wants its CD:
python3 mkusb.py --iso "../AmigaOS XL/AmigaOS XL.iso"
# try the image in QEMU:
python3 boot.py --machine hw --cd none --stick build/amithlon-usb.img
```

`mkiso.py --iso "AmigaOS XL.iso"` builds the image of a CD, or of a stick, that
installs the system on a PC's hard disk; `mkusb.py --harddisk MIB` builds such a
disk as a file ([HARDDISK_INSTALL](../docs/HARDDISK_INSTALL.md)). Both need GRUB's
modules for `i386-pc` and `x86_64-efi` (`mkgrub.py`), as the stick does.

`mkusb.py` builds the image of a stick that a BIOS or UEFI firmware can start: one
FAT32 partition with a boot manager (the host's systemd-boot), one EFI
program with the kernel, the initramfs and every menu entry's options
(`EFI/Linux/AMITHLON.EFI`), `amithlon/options.txt` for more options, and
the Amiga's disks as files. It never writes to a
device. Without `--disk` the boot disk is the CD's 9 MB Workbench; without
`--image` a new, unformatted second disk of `--work-size` MiB (default
512) is made; `--iso FILE` puts a CD image on the stick, which the system
then presents to AmigaOS as its CD-ROM drive. A second partition,
`AMIGAXCHG` (`--exchange-size MIB`, default 256, 0 for none), is for
exchanging files: a FAT32 volume on other computers, `PC0:` on the Amiga.
`--amiga-disk ITEM` puts `amithlon.disk=` on the stick's options line,
which gives the Amiga a disk or partition of the PC the stick starts.
The stick is given the time
zone of the machine that builds it, so that the Amiga shows local time on
a PC whose clock keeps UTC (`--timezone ZONE` for another, `--rtc local`
for a PC whose clock keeps local time, as with Windows on it).

`boot.py --machine hw` is the nearest QEMU comes to a current PC: the q35
machine with UEFI firmware (OVMF, which must be installed on the host),
the stick as a USB mass-storage device on an xHCI controller, a USB
keyboard and mouse and no PS/2 controller, the CD-ROM drive on AHCI, 4 GiB
of RAM, no virtio device, and a screen whose resolution cannot be changed
(`--screen WxH`, default 1280x1024; the firmware takes up to 2560x1600),
on which the Amiga's picture is shown enlarged and centred, and whose
resolution is offered as an Amiga screen mode ([4.5](#45-screen-modes)).
QEMU shows a width that is not a multiple of 8, such as 1366, askew: use
1360.

- With `--stick FILE` it starts that image as it is.
- Without, it builds a stick in the output directory from `--disk` and
  `--image`, exactly as the default machine would attach them, and copies
  the two disks back out when QEMU ends, together with the log the system
  keeps on the stick (`log.txt`).
- `--cd drive` (the default) puts the ISO in a drive on AHCI, `--cd usb`
  in a USB drive, `--cd image` puts it on the stick as a file, `--cd none`
  leaves it out. (`--cd usb` and `--cd none` work on the default machine
  too.)
- `--input bridge-ps2` gives it a PS/2 keyboard and mouse in place of the
  USB ones, with Linux's drivers, as a laptop has; `--input ps2` the same
  devices with the emulator driving them, which is what the stick's last
  menu entry does. `--ide` does not apply to this machine.

QEMU's firmware now and then fails to start the stick or takes half a
minute over it; the headless modes (`--shots`, `drive.py`, `regress.py`)
notice and switch the machine on again.

### 4.10 The network address

The Amiga gets its address, its router and its name servers from the
network it is on, at every start, with nothing to set up: the Linux side
asks the network's DHCP server and hands the answer to the Amiga
([docs/ARCHITECTURE.md, 3.7](../docs/ARCHITECTURE.md#37-network), has how).
In QEMU that server is QEMU's own and the answer is 10.0.2.15, as it
always was; on a home network it is the router's. The same disk works in
both.

**A network adapter on USB** is taken like a card inside the machine,
whenever it appears: when the kernel finds it late, and when it is
plugged in while the Amiga runs (`netinit` then says `that network card
appeared N s after this stage looked for one`). The Amiga's script has
the TCP/IP stack running without a card meanwhile, so `ping` and the
other programs are there in any case, and picks the settings up within
five seconds of their arrival.

**A disk set up before 2026-10-13** has scripts that do not wait for a
card that comes late and do not put `ping` on the Shell's path when there
is none, and has no `reboot` command; one **set up before 2026-10-12**
also has the address 10.0.2.15 written into its `S:Start-Network`. Such a
disk keeps working in QEMU. To bring it up to date, once:

```sh
python3 mksetupcd.py
python3 boot.py --iso build/setup.iso
#   in an Amiga Shell:   copy CD0:S/Start-Network S:
#                        copy CD0:S/Configure-Network S:
#                        copy CD0:C/reboot#? C:AmithlonC
#                        protect C:AmithlonC/reboot rwed
```

(`boot.py` takes `disk/os39.hdf` if there is one; `--disk FILE` names
another. A stick is then built from that disk again, 4.9.)

`execute CD0:install` does the same and everything else of the setup
again, which is harmless, except that it puts the setup's AHI sound
preferences and the stack's own files (`AmiTCP:db`) back in place of any
you have changed.

What happened is in the log (`serial.log`, or `log.txt` on a stick), in
the lines that begin `netinit:`, for example

```
netinit: eth0 is up (driver e1000, card 0000:00:03.0, hardware address 52:54:00:12:34:56)
netinit: DHCP after 2041 ms (server 10.0.2.2, lease 86400 s): the Amiga gets 10.0.2.15/24, gateway 10.0.2.2, name server 10.0.2.3
```

and on the Amiga in `T:Network-Settings` (`type T:Network-Settings`), which
is what it was given, or a line saying why it was given nothing.

For a network without a DHCP server, or to overrule it, on the kernel
command line (`boot.py --append '...'`; `mkusb.py --ip --gateway --dns`;
or the options line of a stick's menu entry):

| Option | Meaning |
| --- | --- |
| `amithlon.ip=192.168.1.50/24` | This address; `/24` is the length of the network part (the default; `/255.255.255.0` means the same). DHCP is not asked |
| `amithlon.gateway=192.168.1.1` | The router. With DHCP: in place of the server's |
| `amithlon.dns=192.168.1.1,9.9.9.9` | Up to three name servers. With DHCP: in place of the server's |
| `amithlon.ip=off` | No address |

If there is no cable or no DHCP server answers, the Amiga starts as
quickly as ever; a minute later (`amithlon.net_wait=N` seconds) the log
says which of the two it was, and the TCP/IP stack runs without an
address. `ifconfig eth0 192.168.1.50 netmask 255.255.255.0` and `route add
default 192.168.1.1` in a Shell then set one by hand for that session.

`boot.py --subnet 192.168.76.0/24` moves QEMU's user-mode network, DHCP
server and all, to another network, which is how all of this was tested.
One real router has been asked since, once, through a USB adapter on the
laptop ([docs/REAL_HARDWARE.md](../docs/REAL_HARDWARE.md), section 12).

A machine without a cable: [4.12](#412-a-wireless-network).

### 4.11 The CD-ROM drive

AmigaOS has the drive as `cdrom.device`, unit 0, and its programs send it
SCSI commands themselves (`HD_SCSICMD`): the CD file system, the audio
player, programs that write discs.

**Several drives** (since 2026-10-15). Each drive gets a unit of its own:
the drive made of `amithlon/cd.iso`, if there is one, is unit 0, then the
machine's own drives (SATA, IDE), then the ones on USB. `CD0:` is unit 0,
`CD1:` unit 1 and so on. The emulator only looks for drives when the
Amiga starts or is reset, so there is always one unit more than there
were drives at the start, and at least two: a drive plugged in later
takes that free unit (or the unit of a drive that has been pulled out for
5 s), and is an empty drive until then. A drive that is pulled out and
plugged in again comes back to its own unit. The log says which drive is
which unit:

```
cdinit: CD-ROM drive ready as /dev/sga: TSSTcorp DVD+-RW TS-U633J, sg1; one command carries up to 128 kB
cdinit: 2 CD-ROM units for AmigaOS, cdrom.device units 0 to 1 (/dev/sga to /dev/sgb): 1 with a drive, 1 waiting for one plugged in later
cdbridge: /dev/sgb: a drive plugged in is taken: Slimtype eSAU108 2, sg3, USB ...; AmigaOS has it as cdrom.device unit 1
```

(The first two lines as a laptop with a built-in drive would print them,
the third when a USB drive is plugged in; the USB numbers are left out
here.)

AmigaOS mounts only `CD0:` by itself. The setup CD's `install` adds `CD1:`
(on AmigaOS 3.9 it is the file in `SYS:Storage/DOSDrivers/AMIthlon`, which
the installer of 2001 left there); `CD2:` and `CD3:` are in
`Storage/DOSDrivers` on the setup CD, and AmigaOS 3.9 has them in the same
place as `CD1:`, to mount by hand (`Mount DEVS:DOSDrivers/CD2` after
copying it there). `amithlon.cd_units=N` sets the number of units (1 to
8); with fewer units than drives, the drives beyond the last unit are left
alone. A `CD1:` that is mounted while there is no unit 1 brings a requester
at every start.

What happens to a command on the Linux side
([docs/ARCHITECTURE.md, 3.6](../docs/ARCHITECTURE.md#36-disks-and-the-cd-rom)):

- **Every command is passed to the drive**, with its data in either
  direction, except a short list that could leave a drive useless or
  changed for good: WRITE BUFFER (3Bh, firmware), ATA PASS-THROUGH (85h),
  SECURITY PROTOCOL OUT (B5h), PERSISTENT RESERVE OUT (5Fh), SEND
  DIAGNOSTIC with parameters (1Dh), the SEND KEY that sets the DVD region
  (A3h), and the manufacturers' own commands (C0h to FFh). A program that
  sends one of these is answered as a drive that does not know the command
  answers (CHECK CONDITION, sense 5/20/00).
- **One command carries up to 1 MiB of data**, less if the kernel's driver
  for the drive carries less: 128 kB on SATA and IDE, 120 kB on USB 2,
  1 MiB on USB 3. `cdinit` prints the drive's figure at every start. A
  command that asks for more fails (`io_Error` is set, no SCSI status).
- **The time a command may take** is what the emulator asks for, an hour.
- **Whatever is not passed on is in the kernel log** with the command
  bytes, direction, size and reason, in a line with `not passed to the
  drive`; `cdbridge:` lines tell of commands that the kernel or the drive
  did not take. The log file on a stick has them always; `serial.log` has
  the kernel's lines with `--append loglevel=5` (7 also shows the first
  use of each command, which is a way to see what a program sends).
- **`amithlon.cd_commands=strict`** on the kernel command line goes back to
  passing only the few commands that mounting and reading a data CD takes;
  everything else then fails, and is logged.

To change the disc of a running machine, tell QEMU (in `drive.py`:
`'monitor:change cd /path/other.iso'`, `'monitor:eject -f cd'`); the Amiga
notices within a few seconds, as with a real drive.

`amiga/scsicmd.s` is a small Amiga program that sends one command and
prints the result, for trying a drive by hand; `regress.py` uses it:

```
scsicmd cdrom.device 0 120000002400 READ 36          ; INQUIRY
scsicmd cdrom.device 0 1b0000000200                  ; eject
scsicmd cdrom.device 0 55100000000000001800 WRITE 00000000000000000e0e0000000000000000000000000000
```

**Not run, for want of a drive that can do it**: playing or reading an
audio CD, and writing a disc. QEMU's drives have neither. What was run is
that the commands for them arrive at the drive and the drive's refusal
arrives at the Amiga program.

### 4.12 A wireless network

*No real wireless card has joined a network with this yet. Everything
here was run in QEMU on radios that are software (tests `wifi`,
`wifibad`, `wificable`); what a real card adds, and what to look at, is in
[docs/REAL_HARDWARE.md](../docs/REAL_HARDWARE.md), sections 8 and 10.
How it works: [docs/ARCHITECTURE.md, 3.7](../docs/ARCHITECTURE.md#37-network).*

A machine with a wireless card and no cable joins the network that the
file `amithlon/wifi.txt` on the stick names:

```
ssid=The network's name
password=its passphrase
country=ES
```

`mkusb.py --wifi-ssid NAME --wifi-password TEXT [--wifi-country XX]`
writes it; without those options the file is on the stick with the lines
empty and comments that say what goes where, to be filled in with any
editor on any computer. `country=` is optional. The passphrase stands in
that file in the clear, for whoever has the stick; it is not written to
the log. WPA2 and WPA3 networks with a passphrase are joined, and open
ones (no `password=`); not the networks of companies and universities
that want a user name. A cable with a link is always used first.

Three things have to be on the stick for it, and `mkusb.py` puts them
there:

| What | Where it comes from | Without it |
| --- | --- | --- |
| `wpa_supplicant`, the program that joins the network, in the initramfs | `make wifi` builds it from pinned source (`wifi-build/build.sh`: wpa_supplicant 2.12, libnl 3.12.0, OpenSSL 3.5.9, on the C library musl 1.2.6; 60 MB of downloads, about a minute on ten cores, 360 MB under `wifi-build/work/`). It needs the kernel's headers for programs (`/usr/include/linux`), not the host's C library | `make initramfs` says `this image is without wireless network` and builds the image as before; `netinit` says so too if it finds a wireless card |
| The card's driver, in the initramfs | `make kernel` builds the drivers of eight families as modules; `make initramfs` packs them with a table of which card needs which. `make initramfs WIFI_DRIVERS=mt7921,iwlwifi` packs only those (`python3 mkinitramfs.py --help` lists the names) | A card of another family is not noticed at all |
| The card's firmware, in `amithlon/firmware/` on the stick | `mkusb.py` copies the files that those drivers name from the build host's `/usr/lib/firmware` (`--firmware-dir DIR` for another place, `none` for no files; `--wifi-firmware mt7921` for one family only), 34 MB for all eight on this host, with a `README.txt` that lists each file and its SHA-256. They are the card makers' files, redistributable and not free software; they are never in git | The driver finds its card and cannot start it; the kernel names the file in the log (`Direct firmware load for ... failed`). Copy it into that directory from `/lib/firmware` of any Linux |

The regulatory database (which channels each country allows) is taken
from the same directory by `make initramfs` (`FIRMWARE=DIR`): the two
files `regulatory.db` and `regulatory.db.p7s` of the `wireless-regdb`
package. `build/initramfs.cpio.gz.wifi` records what went into an image:
the checksum of `wpa_supplicant`, the versions and checksums of its
sources, the database's, and the firmware files its drivers name.

What happened is in the log, in the lines that begin `netinit: Wi-Fi:`.
From the `wifi` test:

```
netinit: Wi-Fi: looking for the network "Rig Net"
netinit: Wi-Fi: joined "Rig Net" after 7 s: access point 02:00:00:00:01:00, 2437 MHz, signal -30 dBm, security WPA2-PSK, cipher CCMP
netinit: DHCP after 6717 ms (server 192.168.82.2, lease 86400 s): the Amiga gets 192.168.82.15/24, gateway 192.168.82.2, name server 192.168.82.3
```

`amithlon.wifi=off` on the kernel command line leaves wireless cards
alone.

**Testing it** takes a wireless card, which no virtual machine has. `make
rig` builds a second image, `build/initramfs-wifirig.cpio.gz`, that also
holds the kernel's software radios (`mac80211_hwsim`), an access point
(`hostapd`, built by `make wifi` beside `wpa_supplicant`), a bridge and a
program, `/wifirig`, that sets them up when the kernel command line asks
for it: one radio is the machine's card, the other an access point with
the virtual machine's network card behind it
(`userspace/wifi_rig.c` has the options). The three tests use it, and are
skipped while that image is not built. By hand:

```sh
make wifi && make rig
python3 boot.py --initrd build/initramfs-wifirig.cpio.gz --net \
    --wifi-ssid 'Rig Net' --wifi-password 'correct horse battery' \
    --append 'amithlon.wifi_rig=wpa2 amithlon.wifi_rig_ssid=Rig+Net amithlon.wifi_rig_password=correct+horse+battery'
```

None of the rig is in the image that `make initramfs` builds and that
goes on a stick.

### 4.13 The stick kit, for testers

Others can make a stick with their own CD and without building anything:

```sh
make kit                          # build/amithlon-kit-DATE.tar.gz, 150 MB
make kit KIT_OPTIONS='--check "../AmigaOS XL/AmigaOS XL.iso"'   # and try it
```

The kit holds the kernel, an initramfs without the payload
(`mkinitramfs.py --no-payload`, `build/initramfs-open.cpio.gz`), the
firmware files its drivers may ask for, systemd-boot and systemd-stub,
the stick scripts, the licences and `SOURCES.txt`, which says where the
source of each part is (`KIT_OPTIONS=--project URL` puts the project's
address in it). `mkkit.py` refuses to write it if any file in it, or in
its initramfs, is one of the original files. The tester runs
`mkstick.py --cd IMAGE`: `extract_payload.py` takes the original files
from the image, and `mkusb.py` adds them to the initramfs as a second
archive behind the first, which the kernel unpacks into the same root
(`complete_initrd()`; an initramfs says it lacks them in
`OUTPUT.payload`). `--check` does exactly that with an unpacked copy of
the kit and compares the stick's initramfs, file by file, with
`build/initramfs.cpio.gz`. The kit's own instructions are
`kit/README.txt`; the longer version for testers is
[docs/TESTING.md](../docs/TESTING.md).

## 5. Reference

### 5.1 Options of boot.py

`drive.py`, `mkos39.py` and `regress.py` build on `boot.py`; the first two
take the same options. `python3 boot.py --help` has the full text.

| Option | Meaning |
| --- | --- |
| `--iso FILE` | The CD in the drive (default `../AmigaOS XL/AmigaOS XL.iso`) |
| `--disk FILE`, `--no-disk`, `--live` | The Amiga boot disk ([4.1](#41-the-first-boot-the-cds-workbench)) |
| `--image FILE`, `--no-image`, `--ide FILE` | Further disks ([4.4](#44-disks)) |
| `--exchange DIR`, `--shared DIR` | Files for the Amiga: as the volume `PC0:`, and for `PCGet`/`PCPut` ([4.4](#44-disks)) |
| `--sound BACKEND` | A sound card on that QEMU audio backend |
| `--sound-card MODEL` | Which card: `ac97` (default), `hda`, `hda-output`, `hda-micro`, `ich9-hda` (default of `--machine hw`), `usb`; `none` for cards given with `--qemu` |
| `--net` | A network card on QEMU's user-mode network, driven by Linux (e1000; e1000e on `--machine hw`) |
| `--subnet NET/BITS` | That network is this one, not 10.0.2.0/24: QEMU is its gateway at .2, its name server at .3, and its DHCP server hands out .15 ([4.10](#410-the-network-address)) |
| `--ne2k` | An NE2000 card left to the Amiga |
| `--wifi-ssid NAME`, `--wifi-password TEXT` | What `amithlon/wifi.txt` says, for the test image with a wireless card of software ([4.12](#412-a-wireless-network)) |
| `--input ps2`/`bridge`/`bridge-ps2` | Keyboard and mouse ([4.6](#46-keyboard-and-mouse)) |
| `--cpus N` | Virtual CPUs (default 2) |
| `--memory MIB` | RAM of the machine (default 512; 4096 for `--machine hw`). Amiga memory does not grow with it on the default machine. |
| `--accel kvm`/`tcg` | KVM, or QEMU's software CPU |
| `--tsc-hz auto`/`host`/`HZ` | With KVM, the rate of the guest's time-stamp counter. `auto` (default): the host's, or half of it if the host's is more than the emulator can hold (4.29 GHz) and the processor can scale a guest's counter. `HZ`: that rate, on such a processor |
| `--cd drive`/`usb`/`image`/`none` | The CD-ROM drive: the machine's own (IDE; AHCI on `--machine hw`), a USB drive, the ISO as a file on the stick (`hw` only), or none ([4.11](#411-the-cd-rom-drive)) |
| `--machine pc`/`hw`, `--stick`, `--keep-stick`, `--screen`, `--entry`, `--stick-options` | The second machine ([4.9](#49-a-usb-stick-for-a-real-pc-and-the-machine-that-stands-in-for-one)) |
| `--timezone ZONE` | The time zone of the Amiga's clock: a name (`Europe/Madrid`), a rule (`CET-1CEST,M3.5.0,M10.5.0/3`) or `utc`. Default: this machine's, so the Amiga shows this machine's time |
| `--rtc utc`/`local` | What the machine's clock chip keeps: UTC (default), as a real PC's does, or this machine's local time, as on a PC that also runs Windows (the guest is told: `amithlon.rtc=local`) |
| `--append TEXT` | More kernel command line options (next table); may be repeated |
| `--qemu ARG` | One more QEMU argument; repeat for each |
| `--shots S,S,...` | Headless, with screenshots at those seconds |
| `--display NAME` | QEMU's window backend (default `sdl`) |
| `--out DIR` | Where `serial.log` and screenshots go (default `build/run`) |
| `--kernel FILE`, `--initrd FILE` | Another kernel or initramfs |

### 5.2 Kernel command line options

These are read by the boot stages and modules of this project. On the
default machine pass them with `--append`; on a stick they are built
into `EFI/Linux/AMITHLON.EFI`, and more can be written into
`amithlon/options.txt` there (or given with `e` in the boot menu;
docs/REAL_HARDWARE.md, section 2).

| Option | Meaning |
| --- | --- |
| `amithlon.input=bridge` | Keyboard and mouse through Linux. Without it (or with `amithlon.input=ps2`; the last one on the line counts), `i8042.nokbd=1 i8042.noaux=1` must be there so that Linux leaves the controller to the emulator (`boot.py` adds one or the other) |
| `amithlon.touchpad=mouse` | With `amithlon.input=bridge`: do not load `hid-multitouch`, so that a touchpad stays the plain mouse it starts as |
| `acpi_backlight=video` | The kernel's own option, on a stick's line: the firmware's backlight (ACPI video) becomes the device the brightness keys set; without a graphics driver there is none otherwise. `acpi_backlight=vendor` or `=apple_gmux` after it for a Mac on which that does not work |
| `hid_apple.fnmode=2` | The kernel's own option, on a stick's line: on a Mac's keyboard F1 to F12 are function keys, Fn with them gives brightness, keyboard light and volume. `=1` for the other way round |
| `amithlon.touchpad_speed=N`, `amithlon.touchpad_taps=off` | Pointer speed of a touchpad in percent (default 100); a tap is no click |
| `psmouse.proto=imps` | The kernel's own option, on a stick's line and added by `boot.py` with `--input bridge`: a PS/2 touchpad stays a wheel mouse |
| `amithlon.power_button=off` | `/session` ignores the power button |
| `amithlon.disk=ITEM[,ITEM...]` | Give the Amiga a disk or a partition of the machine, as `/dev/hda` and so on (units 0 to 7 of `amithlon.device`): `serial=S` or `wwid=W` for a whole disk, `partuuid=U` or `partlabel=N` for a partition, `:ro` behind it for read-only. Without the option the Amiga has no disk of the machine. `/init` logs what it gave and what it refused ([REAL_HARDWARE](../docs/REAL_HARDWARE.md), sections 5 and 13) |
| `amithlon.disk_overwrite=VALUE[,...]` | The S, W, U or N of an item that carries something other than an Amiga disk, an empty one or (a partition) FAT: hand it over all the same |
| `amithlon.disk_wait=N` | Seconds to wait for the named disks (default 10) |
| `amithlon.timezone=RULE` | The time zone of the Amiga's clock, as the one-line rule that ends every file of the zone database (`CET-1CEST,M3.5.0,M10.5.0/3`). `boot.py` and `mkusb.py` put it there (`--timezone`). Without it the Amiga shows UTC |
| `amithlon.rtc=local` | The PC's clock chip keeps local time: `/init` moves Linux's clock to UTC by the zone |
| `nosleep` | Read by the emulator itself: never sleep when the Amiga is idle, but go round a loop, as this port did until 2026-10-13. (`crusoe`, which the command line has, is the emulator's too: wait in a loop only while it measures its timer at the start) |
| `amithlon.power_report=N` | Every N seconds, `/session`'s lines on processor time, idle processors and power in the log (they are written at the start, after 30 s, after 5 min and at the end anyway) |
| `amithlon.pm=off` | No device is put to sleep: `/session` writes `on` to every device's `power/control` that says `auto`, and USB devices plugged in later stay awake too (`usbcore`'s `autosuspend=-1`). To measure what runtime power management costs or saves; the reports then say how many devices were kept awake instead of which were asleep |
| `amithlon_cpu=N` / `any` | The CPU the emulator runs on (default 0); `any` does not confine it |
| `amithlon.tsc_shift=N` | Show the emulator the time-stamp counter shifted right by N bits, by trapping its `RDTSC`. Without the option that is done only on a counter too fast for the emulator, with N=1 |
| `amithlon.tsc_trap=supervisor` | Have the supervisor answer the trapped `RDTSC`, not the kernel (slower; for tests) |
| `amithlon.tsc_sites` | Count the emulator's reads of the counter by address, in the kernel log (`loglevel=7`) |
| `amithlon_pci.claim=VVVV:DDDD[,...]` | PCI cards kept for the Amiga from the start |
| `amithlon_pci.trace=1` | Log every PCI command (needs `loglevel=7` to show) |
| `amithlon_pci.line_mode=1` | Handle PCI interrupts the way the original kernel did |
| `amithlon.memory=reserved`/`allocated` | Where Amiga memory comes from (default: reserved if the `memmap=` ranges are there) |
| `amithlon.pool=N` | MiB of Amiga fast memory when it is allocated (default 256, 32 to 1024) |
| `amithlon.display=bochs`/`firmware` | Force or forbid QEMU's own graphics driver |
| `amithlon.display=amdgpu`/`i915`/`gma500`/`nouveau` | Load that graphics chip driver even without such a chip, or without its firmware on the medium. Without the option the driver of the chip the firmware's picture is on is loaded: AMD, Intel (`gma500` for the Atoms' GMA 500, 600 and 3600, `i915` for the rest) or NVIDIA (`userspace/core_init.c`) |
| `amithlon.scale=fit`/`integer`/`stretch` | On a screen that cannot change its resolution: how a smaller Amiga screen is enlarged. `fit` (default): to the screen's height or width, pixels square, their edges one screen pixel soft where the factor is not whole. `integer`: by the largest whole factor, nothing smoothed. `stretch`: to the whole screen ([4.5](#45-screen-modes)) |
| `amithlon.mode=WxH`/`none` | The resolution added to the emulator's six screen modes, with its half, third and quarter. Default: that of a screen that has one of its own, none on QEMU's card. `none`: add nothing |
| `amithlon.display_cost` | Every ten seconds a `display:` line in the log with the time spent looking for changes of the picture and drawing them |
| `amithlon.cd=drive`/`image`/`none` | Real CD-ROM drives only, the image file on the medium only, or none: no unit at all, no `CD0:` (default: the file if it is there, as unit 0, and the real drives after it) ([4.11](#411-the-cd-rom-drive)) |
| `amithlon.cd_units=N` | How many CD-ROM units AmigaOS gets, 1 to 8: `CD0:` and up (`cdrom.device` units). Default: one for each drive found at the start and one more for a drive plugged in later, at least two ([4.11](#411-the-cd-rom-drive)) |
| `amithlon.cd_commands=all`/`strict` | Which SCSI commands of the Amiga's software reach the CD-ROM drive. `all` (default): every one but a short list that could harm a drive (firmware download, ATA pass-through, the manufacturer's own commands, and four more; `denied()` in `kernel/amithlon_sg_front/`). `strict`: only the few shapes of command that mounting and reading a data CD takes, as before 2026-10-12. A command that is not passed on is in the kernel log with the reason, at warning level (`loglevel=5` shows it on the serial line; the log file on a stick has it always) ([4.11](#411-the-cd-rom-drive)) |
| `amithlon.sound=C`, `C,D`, `analog`, `usb`, `hdmi`, `digital`, `off` | The sound card (and its output) by the numbers the `soundinit:` lines of the log give them; or the kind of output to prefer; or none. Default: `soundinit` chooses ([docs/SOUND.md](../docs/SOUND.md)) |
| `amithlon.volume=N` | The card's main volume: 100 is 0 dB, each percent less half a decibel. Without it the Amiga sets the volume itself, to full. A stick has 80 |
| `amithlon.sound_wait=N` | Seconds to wait for sound cards to appear (default 8; they take none in QEMU) |
| `amithlon.ip=A.B.C.D/N`, `dhcp`, `off` | The Amiga's network address and the length of its network part; or ask the DHCP server (the default); or none ([4.10](#410-the-network-address)) |
| `amithlon.gateway=A.B.C.D` | The router; with DHCP, in place of the server's |
| `amithlon.dns=A.B.C.D[,...]` | Up to three name servers; with DHCP, in place of the server's |
| `amithlon.net_wait=N` | Seconds to wait for a link and a DHCP answer (default 60). The boot does not wait with it |
| `amithlon.net_card=NAME` | The card the kernel calls NAME (`eth1`) is the Amiga's instead of `eth0`: for a machine with two whose cable is in the second. The two trade names before either is brought up |
| `amithlon.net_renew=N` | For tests: renew the DHCP lease every N seconds, whatever its length |
| `amithlon.wifi=off` | Leave wireless cards alone, whatever `amithlon/wifi.txt` on the medium says ([4.12](#412-a-wireless-network)) |
| `firmware_class.path=DIR` | The kernel's own option, on a stick's line: where the firmware files of wireless cards are, `/medium/amithlon/firmware` |
| `amithlon.wifi_rig=wpa2`/`wpa3`/`mixed`/`open` | For tests, with the image of `make rig` only: build a wireless network of software first. With `amithlon.wifi_rig_ssid=`, `_password=`, `_cable=keep`, `_restart=N` (`userspace/wifi_rig.c`) |
| `amithlon.medium=NAME` | The Amiga's disks are files on the partition with this GPT name |
| `amithlon.medium_wait=N` | Seconds to wait for that partition (default 30) |
| `amithlon.log=off` | No log file on the medium |
| `amithlon.hold=N` | Seconds to stay on, with the log on screen, before power-off; the power button ends the wait |
| `loglevel=7` | The kernel's own messages in the log (the default here is 4: warnings only) |

### 5.3 The guest kernel

`make kernel` runs `kernel-build/build.sh`, which builds Linux 7.2.7 with
the configuration in `kernel-build/amithlon.config`. That file is applied
on top of `allnoconfig` and says what each group of options is for.
Everything happens under `kernel-build/work/`; delete that directory to get
the space back. `kernel-build/build.sh signature` also checks the
release's PGP signature, fetching the signer's key from kernel.org into a
keyring of its own (needs `gpg`).

The build needs `bc` for one generated header and for the table of object
identifiers that the kernel reads certificates with. Where there is none,
`kernel-build/bc-timeconst.py` stands in for it; its output for HZ=1000 is
identical to the header in a distribution's 7.2.7 build tree. (Until
2026-10-13 it knew only the header, and the table was built wrong without
a word: [docs/ARCHITECTURE.md, 3.13](../docs/ARCHITECTURE.md#313-the-guest-kernel).
A kernel built here before that day cannot read a certificate; nothing
needed one before the wireless part did.)

To run the guest on the kernel the host is running instead, as this project
did at first:

```sh
make KERNEL=host initramfs
```

That needs the host kernel's build tree and uncompressed `vmlinux` under
`/usr/lib/modules/$(uname -r)/build`, and `zstd` or `xz` for its modules.
The modules are rebuilt whenever the kernel choice changes, and
`make initramfs` records the kernel image the initramfs was built for in
`build/initramfs.cpio.gz.kernel`, which is what `boot.py` boots.
`boot.py --kernel FILE` overrides that with any `bzImage`, or a `vmlinux`
that has the PVH entry point.

To move to another kernel version, change `VERSION` and `SHA256` in
`build.sh` (and the checksum of `timeconst.bc` in `bc-timeconst.py` if that
file changed). The part to check is the fast page fault, which attaches to
the kernel-internal function `__bad_area_nosemaphore` and reads its first
and third arguments (`kernel/amithlon_compat/fast_page_fault.c`). If the
function is gone the module does not load and the boot stops at
`coreinit: could not load /amithlon_compat.ko`; with `--append loglevel=7`
a good start logs `amithlon_compat: /dev/irq31 and /dev/amithlon_ram
ready, fast page fault attached`. If the function is there but its
arguments have changed, nothing says so: run `regress.py`.

### 5.4 Layout

| Path | Contents |
| --- | --- |
| `kernel/<module>/` | The five kernel modules: `amithlon_compat`, `amithlon_input_irq`, `amithlon_ps2`, `amithlon_pci`, `amithlon_sg_front`. |
| `userspace/` | One source file per program of the boot chain (`diskinit.c`, `pci_init.c`, `sound_init.c`, `netinit.c` with its wireless part `netinit_wifi.h`, `cd_init.c`, `core_init.c`, `session.c`), the CD-ROM helper `cd_bridge.c`, `hotkeys.c` for the keys of volume, brightness and keyboard light (with `alsa_control.h`, the mixer code it shares with `sound_init.c`), `wifi_rig.c` for the tests of the wireless part, and `sys.h`, which stands in for the C library. |
| `userspace/supervisor/` | The supervisor, built as `/supervisor`. |
| `include/` | What modules and programs share: the emulator's kernel interface (`amithlon_abi.h`, and `amithlon_pci_abi.h` for its PCI part), the memory ranges (`memory_map.h`), the CD-ROM bridge's messages (`amithlon_sg_bridge.h`), the port accesses the supervisor hands to `amithlon_ps2` (`amithlon_ps2.h`) and the rule by which keyboard bytes are paced (`amithlon_key_pace.h`). |
| `kernel-build/` | The guest kernel: the build script and its configuration. `work/` under it is build output. |
| `wifi-build/` | `wpa_supplicant` (and `hostapd`, for tests) from pinned source: the build script. `work/` under it is downloads and build output. |
| `Makefile` | Builds the programs and modules. The options are `KERNEL=own` or `host`, and `WIFI_DRIVERS=` and `FIRMWARE=` for the wireless part of the image. |
| `payload.sha256`, `extract_payload.py` | Which original files are needed, and the script that fetches them from the media. |
| `mkinitramfs.py` | Lists every file, directory and device node in the image, and packs it. |
| `boot.py` | The QEMU command lines of the two virtual machines, including the memory reservations of the default one. |
| `drive.py`, `regress.py` | A scripted user (mouse, keyboard, screenshots) and the test built on it. |
| `mkdisk.py`, `mkos39.py` | Make an empty Amiga disk image, or a FAT volume for exchanging files; install AmigaOS 3.9 on one. |
| `mksetupcd.py`, `amiga/` | The setup CD: its builder, and the Amiga-side scripts (`install`, `Start-Network`, `Configure-Network`) and network files that go on it; the `reboot` command comes from the update archive. Also in `amiga/`: `pcitest_x86.c`, the x86 test driver of the `pci` test; `ahiplay.s`, a 68k test player used for the sound measurements; and `scsicmd.s`, a 68k program that sends the CD-ROM drive one SCSI command, used by the `cdcmd`, `cdusb` and `cdstrict` tests. |
| `wavcheck.py`, `soundtest.py` | Sound recordings: level and tone of one, and a test signal with a comparison that finds dropouts, repeats and lost samples. |
| `mkusb.py` | Builds the image of a USB stick that starts the system on a real PC, or of an installed hard disk (`--harddisk`). |
| `mkiso.py` | Builds the image of the CD (or stick) that installs the system on a hard disk. |
| `mkgrub.py`, `getpfs3.py` | GRUB's boot programs and menu; fetches the PFS3 file system. |
| `safety.py` | Refuses devices wherever the scripts take the name of an image. |
| `mkkit.py`, `kit/` | The stick kit for testers ([4.13](#413-the-stick-kit-for-testers)), and the two files of it that are not here otherwise: `mkstick.py` and `README.txt`. |
| `payload/`, `build/`, `disk/` | Not in git: the original files, build output, and your Amiga disk images. Nor are `kernel-build/work/` and `wifi-build/work/`, or anything third-party: the firmware of wireless cards goes from the build host straight onto a stick. |

`mkinitramfs.py` can embed a different Amiga boot disk in the initramfs, in
place of the original (the one `--no-disk` boots): add `--disk FILE` to
the command that `make initramfs` prints.

### 5.5 What each script needs

Beyond Python 3 and QEMU:

| Script | Needs |
| --- | --- |
| `extract_payload.py` | `bsdtar`, `debugfs` (e2fsprogs) |
| `mkkit.py` | `make initramfs` and `make kit`'s open initramfs, the kernel's source tree (for the licence texts), systemd-boot and systemd-stub, `/usr/share/licenses` of the `linux-firmware` and `wireless-regdb` packages; for `--check`, what `mkusb.py` needs |
| `mksetupcd.py` | `bsdtar`, `xorriso`; `7z` for the newer `ahi.device`; the Amithlon update archive; `vasmm68k_mot` and a `gcc` that compiles with `-m32` for `PCGet`, `PCPut` and `PCDir` |
| `mkdisk.py --exchange` | `mkfs.vfat` |
| `mkos39.py` | KVM; what `mksetupcd.py` needs, unless `--no-setup`; `xorriso` for `--boingbag2` |
| `regress.py` | For `sound`, `net`, `usbnet`, the `wifi` tests, `touchpad`, `power`, `pci` and `os39`, what `mksetupcd.py` needs; for the `wifi` tests also `make wifi` and `make rig`; for `pci` also `xorriso` and a `gcc` that can compile with `-m32` (no 32-bit C library is needed); for `reset`, `xorriso` |
| `soundtest.py` | `numpy`, `scipy` |
| `mkusb.py` | `sfdisk`, `mkfs.vfat`, mtools (`mcopy`, `mmd`), `objcopy` and `objdump`, and the EFI programs of systemd-boot and systemd-stub, of systemd 257 or later; for wireless cards the firmware files in `/usr/lib/firmware` |
| `make wifi` | `gcc`, `make`, `perl`, `pkg-config`, `curl`, the kernel's headers for programs |
| `make initramfs` | `zstd` or `xz` if the regulatory database in `/usr/lib/firmware` is compressed |
| `boot.py --machine hw` | OVMF, and what `mkusb.py` needs unless `--stick` is given |

## 6. Where this came from

The sources were collected on 2026-10-11 from the build directories of
twelve separate Codex experiments (numbers 23 to 1157), which is where the
working image's binaries had been produced. Disks, screen modes, sound,
the network and everything after were added on top of that.

The code was then cleaned up without changing what it does: every
compile-time switch was resolved to the value in use, the diagnostic
modules, stages and logging from the investigation were removed, and the
supervisor, the boot chain, the CD-ROM bridge and `amithlon_compat` were
rewritten to be read. The file `programs.sha256` and `make check`, which
pinned the binaries Codex had built, are gone with that: no program is
byte-identical to the Codex build any more. `regress.py` is the check now.
The code as it was before the clean-up is in git history (commit `0d6bd5f`
and earlier), and the variants that were never used are under `modern/`.
The whole history since the handover is summarised in
[docs/CHANGES_SINCE_HANDOVER.md](../docs/CHANGES_SINCE_HANDOVER.md).
