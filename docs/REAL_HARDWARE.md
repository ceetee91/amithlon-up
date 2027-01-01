# Amithlon on a real PC, from a USB stick

This is the guide to starting the system on a real PC: what you need, how
to build the stick and write it safely, what to expect, what was tested and
where, and what is known not to work. How the parts work is in
[ARCHITECTURE](ARCHITECTURE.md#314-a-real-pc).

**State, 2026-10-14.** New since the two starts described below, and
seen in QEMU only: the Amiga can be given a disk or a partition of the PC
(sections 5 and 13), files can be exchanged through the stick
(section 14), and a laptop's keys for volume, screen brightness and
keyboard light act on the PC (section 15; only the volume keys have run,
in QEMU), and an AMD graphics chip gets its own driver, `amdgpu`, for the
panel's brightness (section 16; QEMU has no such chip, so it has not run
at all). **Started once on one real PC:** On 2026-10-13 the
project's owner started the stick on a Lenovo laptop (section 11 has the
whole result). It came up: Workbench, sound, a USB keyboard and mouse,
every screen mode, a clock that kept time. The laptop's own keyboard and
touchpad did nothing, there was no network (the laptop has no Ethernet
socket) and the power button did nothing. What was changed for those four
the same day is described below and has **not been back on the laptop
yet**: like everything else in this document that says "works" without
the word *real*, it was seen in QEMU, in a virtual machine made to look as
much like a current PC as QEMU allows (section 6), by the agent that did
the work and by `runtime/regress.py --machine hw`. One laptop is also all
the real hardware there has been. Section 8 lists what only a real test
can show, most likely trouble first. (A second start, the same day,
answered for those four: section 12. What was added after it, the
wireless network of sections 2, 7 and 10, has run in QEMU only.)

Statements are marked the way [ARCHITECTURE](ARCHITECTURE.md) marks them:
*ran it* (in QEMU, while writing this), *read it* (in the kernel's or
this project's source), *assumed* (general knowledge, not checked here),
and one more: ***real*** (what the owner saw on the laptop, or what that
start's log, `evidence/real-hardware/001-lenovo-82xx-ryzen5-7530u/log.txt`,
shows).
"UEFI" is the firmware of current PCs, the successor of the BIOS; "GPT"
is the partition table that goes with it.

## 1. What you need

- A PC with a 64-bit x86 processor and **UEFI firmware**. A machine that
  can only start in the old BIOS way cannot start the stick (section 9).
- **Secure Boot switched off** in the firmware setup. Nothing on the stick
  is signed.
- A USB stick of 1 GB or more. Everything on it is overwritten.
- A USB keyboard and a USB **mouse**: they work *(real)*, also plugged in
  while the Amiga runs. Take them along for a laptop too. A laptop's own
  keyboard is a PS/2 device inside as a rule and should work, but on the
  one laptop tried it gave no keys, and what was changed for that is
  untested there (section 10); its touchpad now has drivers and has never
  met a real one (section 7, input).
- A monitor on whatever output the firmware itself uses for its setup
  screen.
- For the network, optional: a cable from the machine's Ethernet socket
  to the router, or from a USB network adapter if it has no socket. The
  Amiga then gets its address from the router by itself. Or a wireless
  network, with its name and passphrase written into a text file on the
  stick: that part is new, has run in QEMU only, and is meant for the
  wireless cards that laptops have (sections 2, 7 and 10).

Nothing has to be installed on the machine, and nothing on its disks is
touched: see section 5.

## 2. Build the image

In `runtime/`, after the build described in
[runtime/README.md](../runtime/README.md) (`make kernel && make && make
initramfs`; with `make wifi` before `make initramfs` if the stick is to
join a wireless network):

```sh
python3 mkusb.py                         # writes build/amithlon-usb.img
```

`mkusb.py` only ever writes that file. Useful options (`--help` has all):

| Option | Meaning |
| --- | --- |
| `--disk FILE` | The Amiga boot disk. Default: the 9 MB Workbench of the original CD. A disk prepared in QEMU (`disk/boot.hdf` after the setup CD's `install`, or `disk/os39.hdf` from `mkos39.py`) is the better choice: it does not depend on the CD. |
| `--image FILE` | The second Amiga disk, `DH1:`, e.g. `disk/work.hdf`. Without it a new, unformatted one of `--work-size` MiB (default 512) is made. |
| `--iso FILE` | A CD image, e.g. the AmigaOS XL ISO. It is put on the stick and AmigaOS gets it as `CD0:`. **Give this if the boot disk is the CD's own Workbench**, which wants its CD (section 4). |
| `--pool MIB` | Amiga fast memory, 32 to 1024, default 256. |
| `--hold SECONDS` | How long the machine stays on, showing the log, after the emulator has ended (default 30). |
| `--ip ADDRESS/BITS`, `--gateway ADDRESS`, `--dns ADDRESS[,ADDRESS]` | Only for a network without a DHCP server: the Amiga's address, the router and the name servers, e.g. `--ip 192.168.1.50/24 --gateway 192.168.1.1 --dns 192.168.1.1`. Without them the Amiga asks the network at every start (section 7, network). |
| `--wifi-ssid NAME`, `--wifi-password TEXT`, `--wifi-country XX` | The wireless network to join: its name, its passphrase, and optionally the two letters of the country the machine is in. They are written to `amithlon/wifi.txt` on the stick, in the clear. Without them that file is there with the lines empty, to be filled in on the stick with any editor, which also keeps the passphrase out of the shell's history. |
| `--firmware-dir DIR` | Where the firmware files of wireless cards and graphics chips are copied from (default `/usr/lib/firmware`, where a Linux distribution has them; `none` for none). `--wifi-firmware mt7921` copies only that family's wireless firmware, 3 MB where all eight are 34 MB. |
| `--amdgpu-firmware none` | Leave out the firmware of AMD graphics chips, all of `amdgpu/`, about 38 MB (section 16). An AMD machine then keeps the firmware's picture. |
| `--exchange-size MIB` | The stick's second partition, for exchanging files: `PC0:` on the Amiga, a drive of its own on other computers (section 14). Default 1024 (1 GiB; 256 until 2026-10-23); 0 for none. |
| `--amiga-disk ITEM`, `--amiga-disk-overwrite VALUE` | Give the Amiga a disk or a partition of the PC: `serial=…`, `wwid=…`, `partuuid=…` or `partlabel=…`, with `:ro` for read-only; and the confirmation for one that carries something else. **Sections 5 and 13 first.** |
| `--timezone ZONE` | The time zone of the Amiga's clock: a name of the build machine's zone database (`Europe/Madrid`), a rule (`CET-1CEST,M3.5.0,M10.5.0/3`) or `utc`. Default: the zone the build machine is set to. It becomes `amithlon.timezone=` on the stick (section 10, "The clock is wrong"). |
| `--rtc local` | The PC's clock chip keeps local time, as on a machine that also runs Windows (default `utc`). It becomes `amithlon.rtc=local`. |
| `--deep-idle` | Leave `processor.max_cstate=1` off the stick: the processors that the emulator does not run on may then sleep deeply when idle. An experiment for a laptop on its battery (section 10, "How much power it draws"). |
| `--append TEXT` | More kernel command line options for every menu entry. |
| `--options TEXT` | Options written into `amithlon/options.txt` on the stick, which every start but the careful one adds (below). They can be changed there later; the kernel's own options cannot go there. |
| `--entry NAME` | The menu entry started by default: `careful`, `nogpu`, ... (default the normal one). Where `loader.conf` cannot be read, the normal one starts anyway. |

What the image contains: a GPT partition table with two partitions, and a
third of 1 MB with GRUB for a BIOS. (`--boot-loader systemd` makes the stick
as it was until 2026-12-29, for UEFI only.) The
second, `AMIGAXCHG`, is the FAT32 volume for exchanging files (section
14). The first is an EFI system partition named `AMITHLON`, FAT32. On it:

```
EFI/BOOT/BOOTX64.EFI          GRUB for UEFI; for a BIOS it is outside the file system (runtime/mkgrub.py)
amithlon/grub/grub.cfg        its menu (3 s)
amithlon/boot.cfg             your settings for it, and options for Linux itself, plain text
amithlon/vmlinuz, initramfs.cpio.gz   what the menu starts
amithlon/install/             what the installer needs (HARDDISK_INSTALL.md)
EFI/Linux/AMITHLON.EFI        for the menu's last entry, with systemd-boot: Linux 7.2.7 as built by "make kernel", the initramfs boot.py uses,
                              and the options of every menu entry, in one file (below)
amithlon/options.txt          more options for every start, plain text (below)
amithlon/boot.hdf, work.hdf   the Amiga's disks
amithlon/cd.iso               with --iso
amithlon/shared/              the files of PCGet and PCPut (section 14)
amithlon/pictures/            pictures of the screen, made with Print Screen (section 15); appears at the first press
amithlon/wifi.txt             the wireless network's name and passphrase; empty lines until filled in
amithlon/firmware/            firmware files of wireless cards, of AMD graphics chips (amdgpu/) and
                              of Intel's display (i915/*_dmc*), copied from the build host, and a
                              README.txt that lists each with
                              its SHA-256
amithlon/README.txt           a short version of this document
amithlon/log.txt              appears at the first start
```

(With the second partition the image is larger than its first partition
needs, and `mkfs.vfat` then chose clusters so large that the first
partition was no longer FAT32 by the count of its clusters; the firmware
of the hw machine did not start such a stick, "Not Found". `mkusb.py` now
sets the cluster size itself. *Ran:* found with the default stick of
2026-10-14, before any real machine saw one.)

**`EFI/Linux/AMITHLON.EFI`** is the whole system in one file: systemd's
stub with the kernel, the initramfs and the options of every menu entry
as sections of it (a "unified kernel image" with one "profile" for each
entry, built with `objcopy` from the host's `linuxx64.efi.stub`;
`mkusb.py`, `one_file()`). systemd-boot shows each profile as an entry
of its own, "Amithlon (careful: ...)", in the order the menu had before,
the normal start first and chosen. A firmware's own "boot from file"
can start the file too, and then gets the normal start. It needs
systemd-boot and systemd-stub of systemd 257 or later on the machine
that builds the stick; `mkusb.py` says so if they are older.

Until 2026-10-15 each entry was a text file, `loader/entries/*.conf`,
with the kernel and the initramfs as files of their own. A Dell
Precision M4600 (BIOS A19) never showed those entries
(2026-10-14):

```
../systemd/src/boot/boot.c:3466@run: No loader found. Configuration files in \loader\entries\*.conf are needed.
Error: Not Found returned from bootx64.efi
```

and with a one-file start beside them it showed only that one. The
reason, as far as systemd-boot's source goes (`src/boot/boot.c`, systemd
262): it lists `loader/entries` and takes the files whose name ends in
`.conf` (`valid_type1_filename()`). A firmware whose FAT driver gives only
the short 8.3 names shows `amithlon.conf` as `AMITHL~1.CON`, which does
not. It lists `EFI/Linux` and takes the files that end in `.efi`, which
the 8.3 name `AMITHLON.EFI` keeps. So everything is in that one file
now. `loader/loader.conf` is read by its name, and such a firmware may not
find it either: then systemd-boot waits for no menu and starts the
first entry, the normal one. Pressing the space bar a few times while
the machine starts from the stick brings the menu up.

**Confirmed on the M4600 (2026-10-15, `stick-2026-10-15f`):** the owner
reports that all the entries are shown now. Both starts used the normal
entry (its options line in the log).

The file is about 23 MB, the kernel and the initramfs once. The stick
had them twice before (as files and in the one-file start), so its first
partition is 22 MiB smaller now: 646 MiB in place of 668 with the default
firmware and a 512 MiB `work.hdf` (the whole image 904 MiB in place of
926), with the same 31 MiB free on it. *Ran:* on the hw machine, the menu
and its order, and `e` on the careful entry with a word added, which
reached the kernel's line (looked at on its screen and in `log.txt`);
the default and the careful entry start, each with its own options
(test `menu`). Not yet tried on the Dell.

**Options** are changed in two ways:

- `amithlon/options.txt` on the stick, plain text, with any editor on any
  computer: what is written there is added to every start. `/init` puts
  it behind the kernel's command line as soon as the stick is mounted,
  and puts the whole line over `/proc/cmdline`, where every later stage
  and the emulator read it (`userspace/diskinit.c`, `options_file`).
  Where an option is given twice, the one in the file counts. `log.txt`
  shows what was read, in the line `init: options from
  amithlon/options.txt:`. The careful entry has `amithlon.options=off`
  and leaves the file alone, so that it stays the way back.
- In the menu, `e` on an entry changes its options for one start
  (Secure Boot off, which the stick needs anyway).

The kernel's own options can only be changed with `e`, because the
kernel has acted on its line before the file can be read:
`acpi_backlight=`, `processor.max_cstate=`, `video=`, `nosmp`,
`loglevel=`, `console=`, `split_lock_detect=`, `i8042.*`, `psmouse.*`,
`hid_apple.*`, `intel_pstate=`, `amd_pstate=`, `cpufreq.*`. The same
holds for `amithlon.medium=`, which says where the file is. Everything the
programs on the stick read (`amithlon.*`, `amithlon_cpu=`, `nosleep`,
`console_level=`) works from the file, and so do `amdgpu.*`, which
`/coreinit` hands the driver itself. A lasting change of a kernel option
needs a new stick: `mkusb.py --append`.

The stick is an ordinary FAT volume. Any operating system can read it, the
Amiga disk images can be swapped by copying files, and the options of
every start are a line of text in `amithlon/options.txt`.

The firmware files are the one thing on the stick that is neither this
project's nor the original Amithlon's: they are the card makers'
programs for their cards, as the build host's Linux distribution packages
them (the `linux-firmware` collection), copied unchanged. Their makers
allow passing them on unchanged and nothing more. They are not in git;
a stick built on a host without them simply has none, and a wireless card
then says in the log which file it misses. On this host (Arch's
`linux-firmware` 20260916) 99 files are copied, 34 MB, and 26 that the
drivers also name are not in the package (older versions of files that
are, for the most part); the list on the stick has both.

## 3. Write it to the stick, and only to the stick

This is the one step that can destroy data, and it is yours: no script of
this project writes to a device. A wrong device name here overwrites a
disk of the machine you are sitting at.

1. With the stick **unplugged**, run `lsblk -o NAME,SIZE,TRAN,RM,MODEL`.
2. Plug the stick in and run it again. The stick is the line that is new.
   Its `TRAN` column says `usb`, `RM` says `1`, and size and model are the
   stick's. If anything about that line surprises you, stop.
3. Use the name that cannot be confused with a disk: the link under
   `/dev/disk/by-id/` that starts with `usb-` and does **not** end in
   `-partN`. `ls -l /dev/disk/by-id/usb-*` shows where it points.
4. Unmount anything the desktop mounted from the stick, then:

```sh
sudo dd if=build/amithlon-usb.img of=/dev/disk/by-id/usb-YOUR_STICK bs=4M conv=fsync status=progress
sync
```

Never type `of=/dev/sda` or `of=/dev/nvme0n1` from memory. Afterwards
`lsblk` shows two partitions on the stick, and a file manager shows a volume
`AMITHLON` with the directories above and a volume `AMIGAXCHG`.

## 4. The first start: what to expect

1. Enter the firmware's boot menu (F12, F11, F8 or Esc, depending on the
   maker) and choose the stick, in its "UEFI" form if it is listed twice.
2. A text menu with seven entries appears for three seconds. *(Ran it in
   QEMU; the menu is systemd-boot's.)* The first is the one to use; the
   others are for when something does not work (sections 10 and 16). If
   the normal start begins at once without a menu, press the space bar a
   few times while the machine starts from the stick (section 2, the
   Dell).
3. The screen stays as the firmware left it, with a few lines of text: one
   line from each boot stage (`init:`, `pciinit:`, ... `supervisor:`).
   With the normal entry the kernel itself prints only warnings. On a
   machine with an AMD or Intel graphics chip the screen should go dark
   for a moment after the line `coreinit: AMD graphics chip ...` or
   `coreinit: Intel graphics chip ...`, when the chip's own driver takes
   it over, and the text then goes on in the panel's own resolution
   (sections 16 and 17; seen on the Lenovo with AMD, *not yet* with
   Intel).
4. About five seconds after the menu *(in QEMU; a real stick may take
   longer to be found)* the Amiga's screen appears: 640x480, enlarged until
   it reaches the monitor's top and bottom, with black bars left and right
   on a wide monitor. On 1920x1200 that is 1600x1200, on 1920x1080
   1440x1080, on 2560x1440 1920x1440 *(ran the first two in QEMU)*. Where
   that is not a whole factor (2.5 and 2.25 in the first two) the edges of
   the Amiga's pixels are one monitor pixel soft; the option
   `amithlon.scale=integer` gives the smaller, exactly doubled picture
   that there was before 2026-10-13, and `amithlon.scale=stretch` fills
   the bars too (section 10, options).
5. With the CD's own Workbench as boot disk and `--iso`, the small
   Workbench of the original CD comes up, with the CD as `CD0:`. Without any CD that
   boot disk still starts, but a system requester comes up and the
   Workbench is not as it should be *(ran it; not looked into: that disk
   was made to be started from its CD)*.

**An older graphics chip** (before about 2007; Intel's before 2011) cannot
show the screen through OpenGL ES 3. It is tried with OpenGL 2.1, and if
that fails its self-test the CPU draws the screen and the 3D, slowly; the
log says which it was (`display: GPU presenter:`). *Assumed* to work, no
real one has run it, so a log of one is welcome. If the picture is wrong or
the PC hangs, start with `amithlon.gl21=0`
([readme_ppc.md](../readme_ppc.md#supervisor-userspacesupervisor)).

Other screen modes are chosen in `Prefs/ScreenMode` as always. Only modes
that fit the monitor's resolution are offered, because the resolution
cannot be changed (section 7). Since 2026-10-13 the list has **the
monitor's own resolution**, which the emulator's list of 2001 lacked:
`builtin: 1920x1200` on such a panel, in 8, 16 and 32 bits, and a
Workbench in it covers the panel pixel for pixel. Beside it are the whole
fractions of it that are at least 640x400 (`builtin: 960x600` there;
1920x1080, 1280x720 and 960x540 on a 3840x2160 panel), which are shown
exactly doubled, tripled or quadrupled: the full panel, larger and sharp.
To find them, scroll the list up: it is sorted by name as text, so
`1920x1200` stands above `640x400`. Choose a mode, press Save, and the
next start is in it *(test `native`, in QEMU; section 6)*.

A boot disk whose saved screen mode the machine does not offer (too large
for this monitor, or the "own resolution" of a monitor whose own
resolution is one of the old six) does not leave a black screen: the
Workbench opens at 640x480 in few colours, as a window that follows the
pointer over a screen of the saved size, and `Prefs/ScreenMode` can be
used to choose again *(ran it in QEMU; test `native`)*. A disk with "the
monitor's own resolution" saved comes up in the own resolution of
whatever monitor it meets *(test `native`)*.

**Switching off:** press the power button, briefly. AmigaOS has no
shutdown and is not asked; it is given two seconds to write what it still
holds, then everything is stopped, the Amiga's disks and the log are
written to the stick, the stick is unmounted and the machine switches
itself off, about three seconds after the press *(ran it in QEMU on both
virtual machines, test `power`: a line written by the Amiga in the moment
before the press is on its disk afterwards, and the stick's file system
is marked as properly closed)*. The same from an Amiga Shell, once the
setup CD is installed: `PowerOff`, and `RestartPC` to restart the PC.
Both are two-line scripts around the update's `C:AmithlonC/reboot`
(`reboot powerdown` and `reboot`), which wants 10000 bytes of stack
where a Shell of AmigaOS 3.9 has 8192 and otherwise only says so *(the
owner met that on 2026-10-13; `PowerOff` then ran on a copy of the
owner's AmigaOS 3.9 disk, once; the command itself with enough stack is
in the test `power`)*. The owner met it again on 2026-10-16, typing the
command itself to restart. Since then `install` also adds `Stack 20000`
to `S:Shell-Startup` when it sets no stack (the CD's Workbench sets
200000), so every new Shell has enough and `C:AmithlonC/reboot` works as
typed *(test `os39`: typed in a Shell of AmigaOS 3.9, it restarts the
PC)*. On a disk set up before, run `install` again, or add the line
yourself. The button works from
the moment the emulator starts, and ends the pause after a failed start.
On the laptop the button did nothing *(real, before this was written)*;
whether this kernel sees that button at all is for the next start to show
(section 10). If nothing happens, hold the button until the firmware
cuts the power, as before: what AmigaOS writes reaches the stick within
about a second either way *(ran it: the machine is killed without warning
in most tests)*; wait two seconds after the last disk activity. Closing a
laptop's lid does nothing: Linux has no driver that would notice it and
no suspend *(read it; what the laptop's own controller does with its
backlight is not Linux's doing)*.

**The clock.** The Amiga shows local time: that of the time zone of the
computer that made the stick, worked out from the PC's clock, which is
taken to keep UTC *(ran it in QEMU with a clock chip on UTC, test
`clock`; not yet on a real PC)*. If it is off by an hour or two, see
section 10. Setting the time in AmigaOS (the Time preferences, `SetClock
SAVE`) lasts until the PC is switched off and never changes the PC's own
clock *(test `clock`)*.

**An idle Amiga leaves the processor idle.** With nothing running, the
emulator takes a few percent of one processor *(measured in QEMU:
[MULTI_CPU](MULTI_CPU.md#an-idle-amiga); until 2026-10-13 it took a whole
one, and so it did on both real starts)*. What that does to a laptop's
fan and battery is in the log after the next start (section 10).

**Amiga reset (Ctrl-Amiga-Amiga)** works, also with USB input and the
setup installed *(ran it in QEMU after the reset fixes of
[RESETS](RESETS.md) were merged; when this document was first written a
reset left the Amiga without keyboard and mouse)*.

## 5. What the system does to the machine's disks: nothing, unless you name one

*(Read it; and ran it in QEMU as far as it can be seen there: the test
`realdisk` puts six disks into the machine and checks, by the checksum of
each image, that none is written to. Run by hand, once, and not in a
test: the refusal of an EFI system partition and of an ext4 partition,
a partition of random data refused and then given with the second
option, an empty partition and a FAT partition given, a name with an
underscore for a space, and a disk named together with one of its
partitions, where both are refused.)*

**Without `amithlon.disk=` on the options line** (which `mkusb.py` only
puts there for the stick's own exchange partition, and for what you name
with `--amiga-disk`):

- `/init` looks through the kernel's list of block devices for a partition
  whose GPT name is `AMITHLON`, reading only names from `/sys`. That one
  partition is mounted. No other partition of any disk is opened by any
  program of the system. The disks the kernel has found are listed in
  `log.txt` at every start, from what the kernel already knows (model,
  serial number, size, partitions): for that list nothing is read from a
  disk.
- The emulator would open `/dev/hda`, `/dev/sda` and so on if it found
  them: it looks for disks itself, as it did in 2001. It cannot. `/dev` in
  the initramfs is a fixed list of nodes without any disk, and is made
  read-only before the emulator starts. With six disks in the machine,
  `amithlon.device` has no unit for any of them (*test* `realdisk`).
- The CD-ROM bridge only ever takes a device that says it is a CD-ROM
  (SCSI type 5). A SATA disk or the stick itself is never handed to the
  emulator as a SCSI device. That matters more since 2026-10-12, because
  the Amiga's software may now send that one device nearly any SCSI
  command, writing included: the type is read when the drive is chosen
  (`cdinit`), and asked of the opened device again by the bridge and by
  the kernel module, each of which stops if the answer is not 5. The
  drive itself is protected from the commands that could ruin it
  (firmware download and the like; section 7, CD-ROM). A disc in a writer
  is not protected from a program that writes: that is what the program
  is for.
- The kernel has drivers for SATA and NVMe disks and reads their partition
  tables when it finds them. It writes nothing. No swap, no file system
  check, no RAID assembly, no hibernation image is looked for.
- Amiga memory is allocated from Linux, not taken from fixed addresses, so
  nothing the firmware keeps in memory is overwritten.

**With `amithlon.disk=`** the Amiga is given what the option names, and
only that; section 13 is the guide. What holds then:

- A disk or partition is named by something that does not change with
  what is plugged in: a disk's serial number or world-wide identifier, a
  partition's identifier or its name in a GPT. The kernel's own names
  (`sda`, `nvme0n1`) are not accepted. A name that fits two things is
  refused for both.
- `/init` creates one device node for each thing it accepts, and no other.
  The emulator finds that node and nothing else. For a partition the node
  is the partition: the emulator takes it for a whole disk, and no command
  from the Amiga, HDToolBox included, can reach a block outside it,
  because the kernel does not let a partition's device do that.
- Refused, each with a line in the log that says why: the boot medium and
  the disk it is on; anything mounted; a disk that already is one of the
  Amiga's; a disk with blocks that are not 512 bytes; and everything that
  **carries something the Amiga is not expected to be given**. Expected
  are: a whole disk that is an Amiga disk (it has an Amiga partition
  table, RDB, and no PC partitions) or is empty (its first 68 kB are
  zeros); a partition that has an RDB, is empty, or is FAT and not an EFI
  system partition. A whole disk with a PC's partition table, a partition
  with NTFS, ext4, a BitLocker or LUKS volume, or data nobody recognises:
  none of these is handed over because it was named. It takes a second
  option, `amithlon.disk_overwrite=`, that repeats the serial number or
  identifier, and the log says so and names it. That option means what it
  says: HDToolBox on the Amiga writes its partition table into the first
  blocks of whatever it is given, and for a whole disk those are the PC's
  partition table.
- `:ro` behind a name gives the disk for reading only, without that second
  option. The kernel then refuses every write to it (it is marked
  read-only before the emulator is started, and the emulator's own open of
  it is turned into one for reading: `runtime/userspace/supervisor/
  disks.h`). A write from the Amiga fails, AmigaOS shows "has a write
  error" and the disk is as it was (*test* `realdisk`: the image's
  checksum; *ran* with a formatted Amiga disk).
- The first 68 kB of a named disk are read before it is handed over, to
  see what it carries. `/init` never writes to any disk.
- The menu entry "careful" of the stick has no `amithlon.disk=`: nothing
  of the machine is given to the Amiga there, whatever the other entries
  say, and it leaves `amithlon/options.txt` alone (`amithlon.options=off`).

**What this does not cover**, and you should know before giving the Amiga
a disk with anything else on it:

- *What the Amiga does with what it was given.* A partition given to the
  Amiga belongs to it: formatting it is one command. Which partition an
  identifier means is yours to check; the log line of the start names the
  disk's model, the partition's size and what it carries.
- *The emulator itself writes one block in one case, unasked:* when it
  finds an Amiga partition table whose checksum is wrong in the way
  Windows 95 damaged them, it "repairs" it at start *(read, in the
  emulator: `amithlon_rdsk`)*. An old Amiga disk that you only want to
  look at is safe from that with `:ro`.
- *The Amiga's file systems do not know a disk is read-only.* Nothing is
  written, but software sees write errors and not "write protected".
- *x86 code loaded by an Amiga program runs inside the emulator, as the
  administrator of the Linux side.* That is how Amithlon's drivers work,
  and such code could create a device node for any disk by itself. The
  statements above are about the emulator and about AmigaOS software as it
  exists, none of which does that; they are not a wall against a program
  written to get at the PC's disks. (The same was true of the original.)
- *An Amiga program or driver that programs a PCI controller directly*
  (section 9, PCI). Nothing on the disks made here does.
- *A second disk that takes the name.* `/init` waits half a second after
  it has found what was named and looks again; a disk with the same serial
  number that the kernel finds later than that is not noticed. (Disks
  cloned with their partition identifiers, both in the machine: the one
  that is found is refused if the other is there in time.)

## 6. What was tested, and where

The stand-in for a real PC is `python3 boot.py --machine hw` *(ran it)*:

| | `--machine pc` (as before) | `--machine hw` |
| --- | --- | --- |
| QEMU machine | `pc` (i440FX) | `q35` |
| Firmware | SeaBIOS | UEFI: OVMF (edk2) as installed on the host in `/usr/share/edk2/x64/` |
| Kernel arrives by | `-kernel`, `-initrd`, `-append` | the firmware reads the stick: systemd-boot, then the kernel's EFI stub |
| Amiga memory | reserved with `memmap=` | allocated at run time |
| RAM, CPUs | 512 MiB, 2 | 4 GiB, 4 in the test runs |
| Disks | virtio, by serial number | files on the stick, a USB mass-storage device on xHCI |
| Keyboard, mouse | PS/2 | USB on xHCI; the machine has no PS/2 controller. With `--input bridge-ps2`: a PS/2 keyboard and mouse that Linux drives and no USB ones, as in a laptop |
| Display | `bochs` driver, switches mode | `simpledrm` on the firmware's framebuffer, fixed: 1280x1024, or `--screen WxH` up to 2560x1600 |
| CD-ROM | PIIX IDE; or `--cd usb`: a USB drive on xHCI | AHCI; or `--cd usb`: a USB drive; or `--cd image`: the ISO as a file on the stick |
| Network (`--net`) | e1000 (module) | e1000e (built in) |
| Sound (`--sound`) | AC97 | HD Audio: the ICH9 controller with QEMU's `hda-duplex` codec (`--sound-card` gives either machine any of them) |

`python3 regress.py --machine hw --cpus 4` runs the regression tests on it.
Each boot builds a stick image from the test's Amiga disks, starts it
through the firmware and copies the disks back out afterwards. Results of
the last run (2026-10-12, on the tree with the automatic network address;
28 minutes, on a host that was running another test at the same time),
with the screenshots it left:

| Test | Result on the hw machine | Left in `runtime/build/regress-hw/` |
| --- | --- | --- |
| `boot` | Pass. Started by UEFI from the stick; memory allocated (pool of 256 MiB at `0x10000000`, low memory above 4 GiB); Workbench 640x480 shown twice its size on the 1280x1024 screen, black around it; `log.txt` written to the stick | `boot/workbench.png`, `boot/log.txt`, `boot/serial.log` |
| `cd` | Pass. Shell opened with the USB mouse, `dir cd0:` from the drive on AHCI written to the boot disk | `cd/cd.png` |
| `cdcmd` | Pass (added 2026-10-12, when the CD-ROM path began to pass on every command; from the run of that tree, as the next two). On the AHCI drive an Amiga program's READ(12), READ TOC, 64 kB READ(10) and READ CD of 27 raw sectors return the image's bytes; PLAY AUDIO and MODE SELECT come back refused by the drive, with its sense data; WRITE BUFFER and a manufacturer's command are not passed on and are in `log.txt` with the reason, at the default log level; 256 kB at once is refused by the kernel, whose limit for this drive is 128 kB, and 2 MiB by the module; the disc is ejected by a command, changed, and `CD0:` shows the new one | `cdcmd/first.png`, `cdcmd/second.png`, `cdcmd/log.txt` |
| `cdusb` | Pass. The same on a USB CD-ROM drive on xHCI (120 kB a command here: the drive runs at USB 2 speed on this machine, where the pc machine's runs at USB 3 speed and carries 1 MiB): a MODE SELECT whose data the drive accepts, one it refuses because a byte was changed, 64 kB sent with WRITE and answered "write protected" | `cdusb/first.png`, `cdusb/log.txt` |
| `cdstrict` | Pass. With `amithlon.cd_commands=strict` on the stick's options line the CD is listed, one sector is read, and READ(12) and a 64 kB read are refused, with the reason in `log.txt` | `cdstrict/strict.png`, `cdstrict/log.txt` |
| `typing` | Pass. 630 characters through the USB keyboard, 504 of them as bursts | `typing/typed.png` |
| `usb` | Skipped: it is the `typing` test on a machine with only USB input, which this machine is | |
| `laptop` | Pass (added 2026-10-13, as the next three). The machine given a PS/2 keyboard and mouse and no USB ones: Ctrl-Alt-Del does not restart it, 630 characters arrive, and the log has the counts (294 key events and 303 keyboard interrupts after 30 s in one run). Then the same with the stick's options for "the emulator drives that keyboard itself" | `laptop/typed.png`, `laptop/serial.log`, `laptop-direct/` |
| `usbnet` | Pass. QEMU's USB network adapter on xHCI, which the kernel calls `usb0`: renamed, address by DHCP, gateway pinged. Then a machine started with no card: `ping 127.0.0.1` answers, the adapter is plugged in, and 20 s later the Amiga has its address and resolves a name | `usbnet/serial.log`, `usbnet-late/ping.png` |
| `wifi` | Pass (added 2026-10-13, as the next two; from the run of that tree). The stick's `amithlon/wifi.txt` names a network and its passphrase, each with a space in it; the card is a software radio and the access point (`hostapd`) has the machine's `e1000e` behind it. WPA2: joined after 7 s, address by DHCP from behind the access point, the Amiga pings the gateway with 1400-byte packets and resolves a name; the passphrase is neither in the serial log nor in `log.txt`, and the kernel took the regulatory database. WPA3: joined; the access point switched off for ten seconds, the loss and the return are in the log and four pings are answered afterwards | `wifi/ping.png`, `wifi-wpa3/ping.png` |
| `wifibad` | Pass. A wrong passphrase, and a network name with the wrong capitals: the Shell is used each time, the log says which it is (for the second, with the network that is in reach), and the Amiga is told `nocard` and has its stack on the loopback interface | `wifi-key/used.png`, `wifi-name/used.png` |
| `wificable` | Pass. With a network card that has a link beside the wireless one, the cable is used; with its link taken away before Linux starts, it is set aside after 5 s and the wireless network joined | |
| `touchpad` | Pass. QEMU's touch surface: a finger brings the pointer to the Shell's icon, two taps open the Shell, two fingers moved 6 mm turn the wheel one step | `touchpad/pointed.png`, `touchpad/scrolled.png` |
| `keys` | Pass (added 2026-10-14, run by itself and with `boot`, `typing`, `laptop`, `touchpad`, `sound`, `power`). The machine with a PS/2 keyboard as a laptop's: volume down three times and up once in the middle of a Shell line take HD Audio's Master from 64 (-10 dB, the stick's `amithlon.volume=80`) to 61, 58, 55 and back to 58, 3 dB a press; mute switches it off and on; the line arrives as typed; `/hotkeys` reports no backlight and no keyboard light | `keys/typed.png`, `keys/log.txt` |
| `picture` | Pass (added 2026-10-14, run with `boot`, `keys`, `native`, `log`). Print Screen, SysRq and F13 on the PS/2 keyboard: each press saves `amithlon/pictures/NNN-amiga.png` (640x480, 45 kB) and `NNN-screen.png` (1280x1024, 85 kB) on the stick; both decode, have the same pixels as each other and as QEMU's screenshot; about 250 ms a press, the picture still for 2 ms. The Workbench is in 8 bits here; 16 and 32 bits are `picturedeep` | `picture/screen.png`, `picture/shared/pictures/` |
| `picturedeep` | Pass (added 2026-10-15, run with `picture`; also on the pc machine). The same key with the Workbench saved in deeper modes, one press each: 1920x1080 in 16 bits on a 1920x1080 screen, as on the Dell M4600 (`001-amiga.png` and `001-screen.png` 107 kB each), and 800x600 in 32 bits shown 1.6 times its size on the 1280x1024 screen (53 kB and 132 kB); about 265 ms a press. The screen's picture is exactly the Amiga's as the presenter enlarges it, mixed edges included (100% of the pixels), and the same as QEMU's screenshot (100%); the Amiga's most common colours are the Workbench's (`adaaad 638abd ffffff 000000` in 16 bits, `aaaaaa 6688bb ffffff 000000` in 32), and in 16 bits every pixel is RGB565 widened | `picturedeep/1920x1080x16/second/screen.png`, `picturedeep/*/shared/pictures/` |
| `power` | Pass. The power button a moment after a line was written: off by itself, the line on the disk, the stick's FAT file system marked as closed. The same with the keyboard's power key, as `intel-hid` reports the button of many Intel laptops (added 2026-10-19). `C:AmithlonC/reboot powerdown` and `C:AmithlonC/reboot` end the same way. The button ends the 300 s pause of a start that failed | `power/button/serial.log`, `power/key/log.txt`, `power/held/held.png` |
| `disks` | Pass. `DH1:` formatted; files on both disk images on the stick read back after the machine was killed | `disks/first/written.png`, `disks/second/readback.png` |
| `display` | Pass. 800x600 in 16 bits saved and used at the next start, shown 1.6 times its size, from the left edge of the screen to the right (2026-10-13; 1:1 in the middle of the screen before) | `display/second/workbench.png` |
| `native` | Pass (added 2026-10-13, as the next). On firmware screens of 1920x1200, 1920x1080 and 1360x768 the screen's own resolution is in the ScreenMode preferences, is saved in 32, 8 and 16 bits, and the next start fills the screen with it, the pointer where the script put it; the first of those disks comes up at 1920x1080 on a screen of that size, and at 640x480 on a screen of 1024x768, for which no mode is added | `native/1920x1200/second/workbench.png` and the like |
| `scale` | Pass. A 640x480 Workbench on a screen of 1920x1200: 1600x1200 by default, 1280x960 with every Amiga pixel a square of one colour with `amithlon.scale=integer`, 1920x1200 with `amithlon.scale=stretch`; black where the picture is not, and the pointer where the script put it | `scale/fit/workbench.png`, `scale/integer/`, `scale/stretch/` |
| `sound` | Pass, on HD Audio (QEMU's ICH9 controller and `hda-duplex` codec): card found after 0.4 s, Master switched on and set to -10 dB by the stick's `amithlon.volume=80`, tone recorded | `sound/tone.wav`, `sound/play/serial.log` |
| `hda` | Pass. An AC97 card and an HD Audio card whose codec cannot record; `amithlon.sound=1` takes the second | `hda/tone.wav` |
| `usbsound` | Pass. A USB sound device on xHCI that plays at 48000 Hz only | `usbsound/tone.wav` |
| `net` | Pass, with the `e1000e` driver built into the kernel, on QEMU's network moved to 192.168.76.0/24: the address came from the DHCP server 0.5 s after the card was brought up; 1400-byte pings of the gateway, and `example.com` resolved | `net/ping.png`, `net/serial.log` |
| `static` | Pass. Address, router and two name servers from the stick's options line (`amithlon.ip=192.168.77.50/24` and so on); no DHCP | `static/ping.png` |
| `nodhcp` | Pass. A card with a link and nobody behind it: the Shell was in use while Linux was still asking; after the 40 s of this test the log said that no DHCP server had answered, and the stack ran without an address | `nodhcp/early.png`, `nodhcp/late.png` |
| `pci` | Pass. The Amiga's `powerne2k.device` drives its card, 68k and x86 code use the second card's registers, and that card copies to and from the allocated pool by DMA. After the Amiga reset the release code has run, the driver takes its card again and the script is run a second time (since the reset fix; the test was shortened on this machine before) | `pci/first.png`, `pci/second.png` |
| `reset` | Pass. `ColdReboot()` and Ctrl-Amiga-Amiga, each followed by use of the Shell with the USB keyboard and mouse, in one emulator process | `reset/used.png` |
| `counter` | Pass (added later the same day, with the remedy for the 4.29 GHz limit). With the emulator shown the counter at half its rate, the Amiga's clock counted 64 s in 64.4 s; with the kernel told its counter ran at 4.7 GHz, the halving came on by itself | `counter/forced/`, `counter/claimed/` |
| `clock` | Pass (added 2026-10-13). With the machine's clock chip on UTC and the stick made for New York, the Amiga's `date` was New York's time and `log.txt` on the stick was dated in it; the same for Auckland; with the chip on this host's local time and `amithlon.rtc=local`, this host's. A time saved to the Amiga's battery clock came back from it | `clock/west/`, `clock/east/`, `clock/chip-local/` |
| `log` | Pass. 520 lines on the serial port, none from the kernel | |
| `realdisk` | Pass (added 2026-10-14, as the next three). Six disks on the machine's SATA ports, on NVMe and on USB, with Amiga partition tables: without `amithlon.disk=` the Amiga has none and no image is written to; with it, a disk on SATA to read only (a write fails, the image is unchanged), a disk on USB and a partition of the GPT disk on NVMe to write (block 300 of each and nothing else); refused with the reason in `log.txt`: a serial number that two disks have, a whole disk with a GPT, a disk that is not there, the stick itself | `realdisk/second/second.png`, `realdisk/second/log.txt` |
| `bigdisk` | Pass. A 12 GiB disk on NVMe: partitions at 4.6 and 6.6 GiB formatted and written with FastFileSystem 45.9, every record of every file where it belongs, nothing below 4 GiB changed | `bigdisk/second/second.png` |
| `exchange` | Pass. The stick's second partition is `PC0:` on the CD's Workbench with nothing installed; long names, 5 MB there and back byte for byte, a drawer made by the Amiga | `exchange/use/exchanged.png` |
| `pcfiles` | Pass. `PCGet`, `PCPut` and `PCDir` on `amithlon/shared` of the stick: the same files there and back | `pcfiles/use/copied.png` |
| `os39` | Skipped: its setup runs on the pc machine and its checks read lines of the serial log that this machine's start does not write. (Until 2026-10-13 the reason was the enlarged picture; `drive.py` now places the pointer on it, checked.) | |

The rows of `display`, `native`, `scale`, `laptop`, `usbnet`, `touchpad`
and `power` are from runs of 2026-10-13; the other rows were not
rewritten. On the tree of that day with all of it merged
(`python3 regress.py --machine hw --cpus 4`) 24 tests passed and `usb` and
`os39` were skipped; on the pc machine 25 of the 26 passed and `scale` was
skipped, which has nothing to enlarge there. With the three tests of the
wireless part, added later that day, one full run on each machine, on a
host that was busy with other work (a load of 30 to 45 on 20
processors): on the hw machine 26 passed, `usb` and `os39` were skipped
and `laptop` failed with one of ten typed lines incomplete; on the pc
machine 24 passed, `scale` was skipped and `wifi`, `wifibad`, `touchpad`
and `power` failed, each because the Workbench was not up yet when the
scripted user double-clicked. Each of the five passed when run again
(`wifi`, `wifibad`, `wificable` on both machines, with `boot`, `net` and
`usbnet`), so every one of the 29 tests has passed on this tree on the
machines it applies to, but not all in one run. The four tests
of disks and the exchange of files, of 2026-10-14, were run by
themselves on both machines when they were written.
The test `clock` came
later that day, with the emulator sleeping when the Amiga is idle: on
that tree, before it was merged with the work on Wi-Fi and disks, a whole
run on the hw machine passed 24 tests, `clock` among them, and failed
`disks`, which passed when run again by itself (the host was busy: load
average above 30); on the pc machine see
[MULTI_CPU](MULTI_CPU.md#an-idle-amiga) for `typing` and `laptop`. With
`--append amithlon.tsc_shift=1`, which forces the scaled counter of
section 7 on in every boot, the results on both machines were the same
before the sound tests `hda` and `usbsound` were added.

**The whole of it in one run, 2026-10-14** (commit `38fd7b6`: Wi-Fi, disks,
the exchange of files, local time and the sleeping emulator in one tree;
host load 14 to 23): on the pc machine 33 of the 34 tests passed and
`scale` was skipped; on the hw machine 31 passed, `usb` and `os39` were
skipped and `wifi` failed. That failure was the test's and not the
network's: the Amiga had its address and its pings were answered, but a
kernel message had cut into the line of the serial log that the test
reads (`the Amiga gets 192.168.82[10.132] amithlon_sg_front: ...`). The
test now takes such a line for what it begins as, and passed when run
again.

**Again, 2026-10-14, with the keys for volume, brightness and keyboard
light merged** (commit `4ef4704`, 35 tests; host load about 6): on the pc
machine 34 passed and `scale` was skipped, on the hw machine 33 passed and
`usb` and `os39` were skipped. Every test passed at its first run. The
later tests of the hw run already had the netinit of `77e1fb4` (a cable
that gets its link late), whose own test was run by itself on the pc
machine.

**The keys and the 16 new kernel options, 2026-10-14** (commit `bf6bb49`):
not a whole run. `keys`, then `boot`, `typing`, `laptop`, `touchpad`,
`sound` and `power` were run on both machines (`--machine hw --cpus 4`
for the second; host load about 8), and all passed, each at the first
try. The other 28 tests were not run on this tree.

Also run by hand on the hw machine *(ran it, once each)*:

- The image as a user gets it: `python3 mkusb.py --iso "AmigaOS XL.iso"
  --work-size 64`, then `boot.py --machine hw --cd none --stick
  build/amithlon-usb.img`. The boot menu shows its three entries, the
  Workbench comes up with the CD from the image file and the new disk as
  "DH1:Uninitialized" (`runtime/build/hwtest/stick/screen-022.png`).

- `--cd image`: the `cd` and `cdcmd` tests pass with the CD as
  `amithlon/cd.iso` on the stick (`regress.py --machine hw --cd image cd
  cdcmd`). The drive made of the file carries 120 kB a command and answers
  "no such command" to PLAY AUDIO, MODE SELECT and READ CD; the commands
  after such a refusal work.
- No CD at all (`--append amithlon.cd=none`): boots, see section 4.
- A module that cannot load (`--append amithlon.memory=reserved`): the
  reason stays on the screen for the hold time
  (`build/hwtest/fail/fail.png`), and is in `log.txt`.
- `--append amithlon.display=bochs`: the native driver takes the screen
  over from the firmware's and switches modes as on the pc machine.
- `--screen 2560x1600`, the largest this firmware offers: `builtin:
  2560x1600` saved in 32 bits and used at the next start, 16.4 MB of
  picture (2026-10-13; `build/t/big32/`). And `--screen 1920x1080
  --append amithlon.mode=1366x768`: that mode saved in 16 bits, shown
  1.4 times its size.
- `mkusb.py --scale integer --mode 1600x1000`: both options are on the
  `options` line of the stick's three menu entries (the stick was not
  started; the same options reach the tests' sticks through `--append`).
- An Amiga reset from the CD's Workbench without the setup: comes back,
  keyboard and mouse work.

And on the pc machine: 4096 MiB of RAM (impossible before, because the
emulator's window for PCI cards then lies over RAM), and
`--append amithlon.memory=allocated amithlon.pool=512`, which put the pool
at `0x14000000` instead of the usual `0x10000000`; the Workbench came up
in both.

**One thing about the test machine itself.** OVMF with QEMU's xHCI
controller does not always start the stick. Sometimes it waits about 30
seconds before it loads the boot manager, and now and then it reports
`failed to load ... Not Found` and stops *(ran it: with only the stick
attached, 1 of 6 starts did not reach Linux within 15 seconds; with the
USB keyboard and mouse attached as well, 2 of 11 did not within 40 to 100
seconds and 2 more took 33; the host was busy with other work)*. The same
image started at once as a SATA disk, the one time that was tried. `boot.py` therefore switches the virtual machine on
again when that happens. This is between QEMU and its firmware; whether a
real firmware has moods of its own is for the real test.

## 7. How each part was made independent of QEMU

Short versions; the sources carry the detail.

**Boot path** (`mkusb.py`). systemd-boot starts one EFI program,
`EFI/Linux/AMITHLON.EFI`: systemd-stub with the kernel, the initramfs
and the command line of each menu entry in it (section 2). A file that
the firmware's FAT driver may only know by its 8.3 name is all it
needs. Options can still be changed on any computer, in
`amithlon/options.txt`, which `/init` adds to the command line, or for
one start in the menu (`e`). BIOS boot is not provided.

**Memory** (`include/memory_map.h`, `kernel/amithlon_compat/memory.c`,
`userspace/supervisor/memory.h`). What the emulator requires, from its
disassembly ([MEMORY_MODEL](MEMORY_MODEL.md)) and from running it:

| Range (Amiga address) | Must be | Position |
| --- | --- | --- |
| Chip `0`-`0x80000`, configuration page `0x81000`, `0x90000`-`0xa0000`, slow `0xc00000`-`0xd80000`, ROM area `0xf00000`-`0x1000000` | writable RAM, contents irrelevant at start | fixed in the Amiga's address space; mapped by the emulator from `/dev/mem` at those offsets |
| Low bank `0x100000`-`0xbf0000` | the same | reported by the kernel; kept as it was |
| Pool | writable RAM, executable | **anywhere**: the emulator takes its position from the kernel (ran it at `0x10000000` and `0x14000000`) |
| Window `0x50000000`-`0xb0000000` | mappable; contents only matter where a PCI card is | fixed |

On a PC the physical addresses below 16 MiB hold the firmware's and the
kernel's own things (in the hw machine: ACPI storage at `0x800000`, in the
middle of the low bank), so fixed reservations cannot be right in general.
The original solved this inside its patched kernel, which at boot gave the
emulator every page it did not need itself, wherever the machine's memory
map left one, and reported the ranges (`setup_arch` of the 2.4 patch); the
low addresses were simply taken. Here the supervisor already sees every
mapping the emulator makes, so:

- The module allocates the pool with `alloc_contig_range()` when it loads:
  at `0x10000000` if those pages can be had, otherwise the lowest free
  place between 32 MiB and `0x50000000`, with half the size if the full
  size cannot be found. The pool is mapped **at its physical address**, so
  an Amiga pointer into it is still what a PCI card must be given for DMA
  (ran it on the hw machine: the `pci` test's card copies to and from the
  pool).
- The first 16 MiB of the Amiga are one block allocated anywhere (in the
  hw runs above 4 GiB) and mapped at Amiga addresses 0 to 16 MiB. An Amiga
  pointer below 16 MiB is therefore **not** a physical address in this
  mode. Only DMA into chip or 24-bit memory would notice.
- The window is mapped from `/dev/amithlon_ram` page by page on first
  touch: the page of a PCI card that Linux does not drive where there is
  one (uncached), a spare page everywhere else. RAM size no longer
  matters, and the emulator cannot reach Linux's memory through it.
- No `memmap=`, no `mem=`, no second boot stage.

**Display** (`userspace/supervisor/presenter.h`, `core_init.c`). Staged:

1. *Implemented:* `simpledrm` on the firmware's framebuffer. One fixed
   resolution. Amiga modes larger than the screen are refused, so AmigaOS
   does not offer them; the screen's own resolution and its whole
   fractions are added to the emulator's modes; smaller screens are
   enlarged to the screen's height or width (`amithlon.scale=`), centred.
   [ARCHITECTURE 3.4](ARCHITECTURE.md#34-display-and-screen-modes) has how
   and why.
2. *Implemented 2026-10-14, works on the Lenovo:* `amdgpu` for AMD
   graphics, with its firmware on the stick (section 16). *Implemented
   2026-10-15, never run on a real chip:* `i915` for Intel graphics
   (section 17). Either only for the chip the firmware's picture is on.
   The presenter
   keeps such a device in its preferred mode, the monitor's own, and
   enlarges as with `simpledrm`; it takes a laptop's own panel if that is
   connected, and the display controller that already drives it. (Until
   then this stage was "switch to the Amiga's resolution if the device's
   list has it", which never ran.)
3. *Not done:* AMD chips before 2014, and Intel's newest (Lunar Lake on,
   driver `xe`). Machines with them keep stage 1. Nvidia's chips have
   `nouveau` since 2026-10-20 (section 21).

**Disks** (`userspace/diskinit.c`). Image files on the boot medium, bound
by symbolic links at the paths where the emulator opens its disk files;
`sync()` every second. A partition of the machine's own disk as an Amiga
disk is *not implemented*; it would be an explicit kernel option naming
the partition, never a default.

**CD-ROM** (`userspace/cd_init.c`). A real drive on AHCI or USB, chosen by
SCSI type; or `amithlon/cd.iso` on the stick, which the kernel's USB
mass-storage gadget presents as a USB CD-ROM drive on `dummy_hcd`, a USB
controller that is only software, so that the emulator's SCSI commands
have a real SCSI device to go to; or none.

What the Amiga's software may send the drive
([ARCHITECTURE 3.6](ARCHITECTURE.md#36-disks-and-the-cd-rom)): every SCSI
command, with data in either direction, except WRITE BUFFER, ATA
pass-through, SECURITY PROTOCOL OUT, PERSISTENT RESERVE OUT, SEND
DIAGNOSTIC with parameters, the SEND KEY that sets the DVD region, and the
manufacturers' own commands C0h to FFh. Those are answered as a drive
answers a command it does not have, and logged. That is what audio CDs
and writing need, and neither has been run: QEMU's drives can do neither
*(ran it: the commands arrive at QEMU's IDE, AHCI and USB drives and at
the image-file drive, and their answers arrive at an Amiga program;
tests `cdcmd`, `cdusb`)*. How much data one command carries is the
kernel's limit for the drive, which the log gives: 128 kB on SATA, 120 kB
on USB 2, 1 MiB on USB 3 *(read; ran it on QEMU's drives)*. The drive made
of the image file answers "no such command" to everything but reading,
and goes on working *(ran it)*.

**Input** (`kernel/amithlon_ps2/`, `userspace/core_init.c`;
[INPUT](INPUT.md)). `amithlon.input=bridge` is on the stick's command
line: Linux drives every keyboard and pointing device and the emulator
gets them as the PS/2 keyboard and mouse it knows. xHCI, EHCI, UHCI, OHCI
and USB HID were already in the kernel; USB keyboards and mice work
*(real)*.

- *A laptop's own keyboard* is a PS/2 keyboard to Linux (`atkbd` on the
  i8042 controller), and comes through the same way. That had never been
  run before the laptop: every machine with Linux's drivers in charge had
  been one without a PS/2 controller. It was run then *(ran it: QEMU's
  PS/2 keyboard and mouse with Linux's drivers and the bridge, on both
  virtual machines; test `laptop`)* and works there, so what made the
  laptop's keyboard silent is not that path as such. The kernel the laptop
  ran lacked the driver for the laptop's embedded controller
  (`CONFIG_ACPI_EC`, which a configuration built up from nothing leaves
  out since Linux 6.14); it has it now. Whether that was the cause is not
  known. Section 10 says how the next log tells.
- *A touchpad* of a laptop since about 2015 is an I2C device. The kernel
  now has what such a touchpad needs on AMD and Intel laptops: the I2C
  controller (DesignWare), the GPIO controller its interrupt comes
  through (`pinctrl-amd`; twelve Intel generations from Haswell to Meteor
  Lake), HID over I2C, and `hid-multitouch`. That driver makes the
  touchpad report where each finger is, and `amithlon_ps2` turns that
  into the mouse the emulator knows: one finger moves the pointer, two
  fingers moved up or down turn the wheel (if one of the two lies still,
  as a thumb does on the lower edge, the other moves the pointer), a tap
  is a click (one finger
  left, two right, three middle), a pad that is its own button is the
  left button, or the right one when pressed with two fingers on it, and
  while it is held any finger moves the pointer, so that the Amiga's menus
  and dragging work. A touch that begins within 0.3 s of a key press is
  ignored (a palm). *Ran it* with QEMU's virtio touch surface standing in
  (test `touchpad`: pointer movement to the pixel, also with a second
  finger lying still, taps, the wheel); the
  pad's button and the palm rule were *not run*, and neither was any of
  the kernel's I2C chain, which QEMU cannot present. `amithlon.touchpad=
  mouse` leaves `hid-multitouch` out: the touchpad then stays the plain
  mouse every such touchpad starts as, with its own idea of taps *(read
  it: the HID mouse collection that the Windows touchpad specification
  requires; not run)*. A touch screen is treated as a large touchpad.
- *A PS/2 touchpad* (laptops before that) is kept in its mouse mode with
  `psmouse.proto=imps` on the command line: Linux's driver would otherwise
  switch a Synaptics, ALPS or other pad it recognises to reporting
  positions. Without that option a pad that reports several fingers goes
  through the same conversion as above, and one that reports a single
  position moves nothing *(read it; neither was run on a real pad)*.
- *Ctrl-Alt-Del* did what it does on a Linux console when Linux drives the
  keyboard: it restarted the PC at once, with nothing written out *(ran
  it in QEMU with the image of 2026-10-12)*. `/init` now tells the kernel
  to leave those keys alone *(ran it; test `laptop`)*.

**Switching off** (`userspace/session.c`, `userspace/sys.h`,
`userspace/supervisor/power.h`). The kernel's small power button driver
(`CONFIG_ACPI_TINY_POWER_BUTTON`) sends process 1 a signal when the
button is pressed; process 1 is `/session`, which lets AmigaOS run for
two more seconds, stops everything, syncs, unmounts the stick and powers
off through ACPI. The Amiga's `reboot` command of the Amithlon update
makes Linux's `reboot()` call from inside the emulator; the supervisor
does not let it through, which would cut the power with nothing written,
and asks `/session` for the same orderly end. Power management stays out
of the kernel (`CONFIG_PM` off, as the sound part wants): ACPI's power-off
does not need it *(read it; ran it in QEMU, where the machine goes off)*.
The laptop's lid has no driver. Many Intel laptops since about 2019
("Modern Standby") report the button not to ACPI's power button but to
Intel's HID event device or its "virtual button" device. Their drivers,
`intel-hid` and `intel-vbtn`, make a press the power key, and
`amithlon_ps2` sends process 1 the same signal for that key
(`power_key()` in `kernel/amithlon_ps2/main.c`). Without them an ASUS
TUF Dash F15 of 2022 could only be switched off by holding the button: in
eight starts its log had no "was pressed" line, though it was written on
for minutes after (2026-10-18). With the two drivers its button works,
as `Intel HID 5 button array` (2026-10-19, section 19) *(ran; in QEMU
test `power` presses the keyboard's own power key)*.

**Sound** (`userspace/sound_init.c`, `userspace/supervisor/sound.h`;
[SOUND](SOUND.md)). The kernel has the HD Audio controller driver with
the codec drivers of real machines (Realtek first of all), USB sound and
the Xonar cards built in. `soundinit` no longer assumes one card: it
waits for the cards, lists them and their outputs in the log, chooses an
analog output with something connected before a USB device before
anything else, and switches that card's mixer on, which on a normal Linux
a saved state does and here nothing would. The stick sets the volume to
10 dB below full. Two things in Amithlon's driver would have made real
cards silent or loud and are handled in the supervisor: it gives up on a
card that cannot record, and it sets the volume to full each time it
opens the card. *Ran it,* all on QEMU's emulated cards.

**Network** (`userspace/netinit.c`, `amiga/Start-Network`,
`amiga/Configure-Network`;
[ARCHITECTURE 3.7](ARCHITECTURE.md#37-network)). The kernel has the
drivers of the wired cards of current mainboards built in: `e1000e`,
`igb` and `igc` for Intel's, `r8169` for Realtek's (which covers the
2.5-gigabit RTL8125 as well; read it in the driver's device list), next
to the older `e1000`, `8139too`, `ne2k-pci` and `virtio_net` as modules.
For a machine without an Ethernet socket there are the drivers of USB
network adapters: `asix` (AX88772, USB 2) and `ax88179_178a` (AX88179,
USB 3), `r8152` (Realtek RTL8152, 8153, 8156), and the two classes that
need no chip driver, `cdc_ether` and `cdc_ncm`, with `rndis_host` for a
phone that shares its connection over USB. A USB adapter is found a
second or more after the kernel starts and can be plugged in at any time;
`netinit` leaves a watcher behind that takes the first Ethernet interface
whenever it appears, gives it the name `eth0` if the kernel called it
`usb0`, and asks for an address then, and the Amiga's script, which has
the TCP/IP stack running on its loopback interface meanwhile, asks the
Linux side every five seconds and configures itself when the answer is
there *(ran it: QEMU's USB network adapter, there from the start and
plugged in after the Amiga was up; test `usbnet`; the driver there is
`cdc_ether`, and none of the others has carried a packet)*. The wired adapters
sold for game consoles are built on the two ASIX chips *(assumed, from
memory: which chip is in which adapter was not checked, and no such
adapter has been tried)*; the log names any USB device by its vendor and
product numbers, which settles what an adapter is. The Realtek driver
asks for a firmware file with corrections for its chip, which is not in
the image; it says `unable to load firmware patch` and works without
*(read it)*.
**Wireless** (`userspace/netinit_wifi.h`, `wifi-build/`;
[ARCHITECTURE 3.7](ARCHITECTURE.md#37-network) has how it works and why
it is built this way). For a laptop with no Ethernet socket, which the
first real machine was. The kernel builds the drivers of eight families
of wireless cards as modules: `mt7921e` (MediaTek MT7921, MT7922, MT7920,
MT7902) and `mt7925e`; Intel's `iwlwifi` with `iwlmvm`, `iwlmld` and
`iwldvm`; Realtek's `rtw88` (RTL8822BE, 8822CE, 8723DE, 8821CE) and
`rtw89` (RTL8851BE, 8852AE, 8852BE, 8852BTE, 8852CE, 8922AE); and
`ath9k`, `ath10k` and `ath11k` for Qualcomm Atheros. `netinit` loads the
one whose card is on the PCI bus, the card's firmware comes from
`amithlon/firmware/` on the stick, `wpa_supplicant` joins the network
that `amithlon/wifi.txt` names, and from then on the card is the wire
that the paragraph above describes, under the same name `eth0`: the
address by DHCP, the Amiga's stack, the same scripts on the Amiga's disk.
A cable with a link is used first. The Amiga starts whether or not the
network is joined, and gets its address when it is. *Ran it,* in QEMU,
where the card is a software radio (`mac80211_hwsim`) and the access
point is `hostapd` on a second one, with QEMU's network behind it: WPA2,
WPA3, a wrong passphrase, a network that is not there, an access point
that goes away and comes back, a cable with and without a link (tests
`wifi`, `wifibad`, `wificable`, on both virtual machines). *Read it:*
which firmware files each driver asks for; for the MT7921 they are
`mediatek/WIFI_MT7961_patch_mcu_1_2_hdr.bin` and
`mediatek/WIFI_RAM_CODE_MT7961_1.bin`, and a stick built here has both.
*Not run, and not runnable here:* every one of those drivers, the
loading of any firmware file, a real radio, a real access point.

Linux only carries frames for the Amiga's own TCP/IP stack. The Amiga
used to have the address of QEMU's network written into a file on its
disk; now `netinit` asks the network's DHCP server at every start, with
the card's hardware address, and passes the answer (address, netmask,
router, name servers) to the Amiga, which configures its stack from it in
the background while the Workbench comes up. Linux itself still has no
address. The lease is renewed for as long as the machine runs. For a
network without DHCP the same settings can be given on the options line
(`amithlon.ip=`, `amithlon.gateway=`, `amithlon.dns=`, section 10). *Ran
it,* against QEMU's DHCP server on networks other than its default, on
both virtual machines; `e1000` and `e1000e` are the only two drivers that
have carried a packet. *Assumed:* that a home router answers the same
four messages the same way, and that `r8169` works without the firmware
files Realtek supplies for some of its chips, which are not in the image
(the driver then prints a warning and goes on; read it).

**The Amiga's disk must have been set up with a setup CD built on
2026-10-12 or later** for this, or have had the two network scripts of
such a CD copied to it since: an older disk has QEMU's address written
into its start script and has no network on a real one
([runtime/README.md, 4.10](../runtime/README.md#410-the-network-address)
has the two commands).

**Log** (`userspace/diskinit.c`). Standard output of every boot stage and
of the emulator is a pseudo-terminal read by a log writer, which copies it
to the screen, to the first serial port, and to `amithlon/log.txt`
together with all kernel messages (also those the screen does not show).
The logs of the 20 starts before are kept in `amithlon/logs`, numbered and
named after the machine as its firmware tells the kernel (the DMI line:
`012-Apple-Inc.-iMac14.txt`), so that a round of tests on several
computers loses nothing. Until 2026-10-14 only one was kept, as
`log-previous.txt`. Since 2026-10-27 its second line says what the system
was built from: `init: this system was built from commit b3ab592 of
2026-10-27`, with `, with changes not committed (c0c8ac1f)` behind it
when `runtime/` differed from that commit, the eight characters being a
hash of the difference (`version()` in `mkinitramfs.py`, written to
`/version` in the initramfs). There is no time of building in it: two
builds of the same tree are identical.

**CPU and time** ([MULTI_CPU](MULTI_CPU.md),
[CPU_FREQUENCY_LIMIT](CPU_FREQUENCY_LIMIT.md)). The kernel now has
`intel_pstate` and `amd_pstate` with the performance governor, so that the
one thread the emulator is can use turbo; `processor.max_cstate=1` keeps
idle processors out of deep sleep states. Both are *assumed* right and
were not, and cannot be, tried in QEMU. The emulator runs on CPU 0, which
on a processor with two kinds of core is a fast one as a rule (assumed);
`amithlon_cpu=N` chooses another. **The 4.29 GHz limit:** the emulator
cannot hold the rate of a time-stamp counter faster than 4294.967 MHz,
and on such a processor the Amiga's clock and timers would run several
times too fast. The module now sees that by itself and shows the emulator
the counter at half its rate: `RDTSC` faults in the emulator and is
answered inside the kernel, about a thousand times a second at three
microseconds each as measured in QEMU. `log.txt` then has the line
`amithlon_compat: the time-stamp counter runs at ... more than the
emulator can hold; the emulator is shown it shifted right by 1`. This was
tested by forcing it on a 3 GHz counter (`amithlon.tsc_shift=1`); it has
*never run on a counter above the limit*, because none was at hand and
QEMU could not be made to present one. To know beforehand which case a
machine is: `dmesg | grep -i 'tsc.*MHz'` on any Linux.

## 8. What only the real machine can show

One laptop has now answered some of this (section 11), and its answers
are noted where they apply. First what was changed after that start and
has not been on any real machine, most likely failure first:

- **The laptop's own keyboard is still dead.** Its cause was not found:
  the path works in QEMU, and the one concrete lack that was found, the
  embedded controller's driver, is a guess at the cause. The log of the
  next start will say on which side of Linux's keyboard driver the keys
  are lost, and the stick has two menu entries that try other ways
  (section 10).
- **The touchpad does nothing.** Four kernel drivers in a row that have
  never run here, on a kernel without power management, which those
  drivers are normally used with; then a conversion that has only met
  QEMU's touch surface. If the kernel part fails the log says where
  (section 10). If only the feel is wrong, `amithlon.touchpad=mouse` is
  the way back.
- **The power button does nothing, or acts unasked.** Whether its press
  arrives depends on the laptop's firmware reporting it through ACPI in
  a way the small driver takes; on AMD laptops that goes through the
  embedded controller or a GPIO pin, both new in this kernel. A firmware
  that reports presses nobody made would switch the machine off by
  itself: `amithlon.power_button=off` stops that.
- **The USB network adapter is not taken.** Which chip the owner's adapter
  has is a guess. The log names it.
- **The wireless network** (added after the second start, section 12; not
  on the laptop yet). Everything below the kernel's wireless layer is
  unseen: QEMU has no wireless card, and the tests use radios made of
  software. In the order in which I expect trouble on the laptop's
  MT7921:
  1. *The firmware is not loaded.* The two files are on the stick under
     the names the driver's source has, compressed as Arch packages them,
     and the kernel's loader is pointed at the stick; but no firmware
     file of any kind has ever been loaded by this kernel, from this
     place, in this compression. The kernel's line `Direct firmware load
     for ... failed` would say so, or the driver's own `mt7921e` lines.
  2. *The driver on this kernel.* The kernel has no `CONFIG_PM` (the
     sound part wants it so); in `mt7921e` that only takes suspend and
     waking by radio away (read), as it did for the touchpad's drivers,
     which then worked. But nothing of the driver has run here: 600 kB of
     modules that were compiled and never loaded with a card.
  3. *The radio is switched off.* A "flight mode" left on by Windows, or
     the laptop's wireless key. Linux can see that and `netinit` says so,
     but nothing here can switch it back on: the laptop maker's driver
     for that key is not in the kernel.
  4. *The network is found and not joined.* `wpa_supplicant` has joined
     `hostapd` here and no router. WPA2 and WPA3 are standards and it is
     the program every Linux uses, so this is the least of the worries;
     routers with "WPA2/WPA3 mixed" modes, with band steering, or with a
     5 GHz channel that needs radar detection are the usual cases that
     differ.
  5. *It works and is slow or drops.* Signal; the 2.4 GHz band shared
     with the card's Bluetooth half (which has no driver here and should
     therefore be silent, assumed); and power saving. The 802.11 kind is
     off in this kernel, but `mt7921e` also lets its card doze after a
     short idle time by itself, which is on by default (read:
     `pm.enable` in the driver's `init.c`) and has no switch here. The
     `joined` line has the signal; the times of a row of pings say the
     rest.
  6. *Regulatory rules.* The database is in the image and the kernel
     accepts it, but which channels this card then uses in Spain is the
     card's firmware's and the driver's affair as much as the
     database's. A network on channel 12 or 13, or on 6 GHz, is where it
     would show: add `country=ES` to the file.
  The other seven driver families have the same list, with less reading
  behind them: each was compiled and its firmware names collected, and
  nothing more. For Intel's cards in particular, `iwlwifi` picks one of
  three halves after reading the firmware and would ask a `modprobe`
  program for it; here all three are loaded beforehand, which the
  driver's source provides for (read) and nothing has shown.
- **The embedded controller's driver changes something else.** It is new
  on that machine, and with it the firmware's ACPI code can do what it
  could not before: fan, battery and key events now reach Linux, which
  ignores them.

Then the list as it was written before any real start, in order of how
likely I thought trouble was. None of it was, or could be, seen in QEMU.

1. **The firmware does not start the stick.** Secure Boot on, a boot menu
   that only lists disks, firmware that wants the file system or the
   partition table some other way. Nothing but OVMF and one Lenovo
   firmware *(real)* has read this stick.
2. **Keyboard or mouse do nothing.** The xHCI and HID path was tested with
   QEMU's two devices only. Wireless receivers, gaming keyboards with
   several interfaces, mice that report positions: untested. *(Real, one
   start: a USB keyboard and the receiver of a wireless mouse, both behind
   a hub and plugged in three and a half minutes after the start, worked
   "perfectly".)*
3. **Sound: silence, or the wrong output.** The drivers for HD Audio and
   USB sound are in the kernel and a boot stage chooses an output and
   switches its mixer on, but all of it has only met QEMU's emulated
   cards, whose codec has one output and one volume control. A real codec
   has dozens of controls and several outputs. Section 10 says what to
   look at; [SOUND](SOUND.md) lists what QEMU could not show.
   The same goes for the **network**: the address is asked of the
   network's DHCP server by a client written for this project, which has
   only ever talked to QEMU's server, through a card driver that has only
   ever been one of two emulated Intel cards. A real router, a real
   Realtek or Intel card and a real cable have not been tried. Section 10
   says what the log shows; `amithlon.ip=` sets an address by hand if the
   asking is what fails.
   And for the **CD-ROM drive** beyond reading a data disc. Playing an
   audio CD, reading its tracks and writing a disc have never been run,
   because no virtual drive can do them; all that is known is that the
   commands get to a drive and the answers get back. Where I expect
   trouble, most likely first: a program that asks for more data in one
   command than the kernel carries to the drive (128 kB on SATA, 120 kB
   on USB 2), which then fails outright; a USB drive or its bridge chip
   that takes a command it does not know badly (a reset of the device,
   which the kernel's lines in the log show) where a SATA drive just says
   no; a program that wants one of the commands that are held back, above
   all the manufacturers' audio commands of old SCSI drives; a drive
   whose answers to the emulator's own questions at start differ from
   QEMU's in a way the emulator minds (one such difference, in the
   session information of a disc, is already corrected in `cd_bridge.c`);
   writing that stalls because the bridge looks for work a thousand
   times a second and no faster. Section 10 says what the log shows.
4. **The clock is wrong** on a processor above the 4.29 GHz limit: the
   scaled counter that is meant to prevent it (section 7) has only run
   forced, on a slower machine. Compare the Amiga's `date` with a watch
   for five minutes. `amithlon.tsc_trap=supervisor` on the kernel command
   line tries the other way of answering the emulator's reads. *(Real, on
   a counter of 2.0 GHz, below the limit: exact over five minutes by
   stopwatch, although that laptop's firmware had left the counters of
   its cores out of step.)*
5. **The picture is slow or tears.** Every changed row is converted and
   then copied once more by `simpledrm` into the firmware's framebuffer.
   In a virtual machine a Workbench at the monitor's own 1920x1200 in 32
   bits cost 5 to 10% of one processor standing still and a frame of 25 ms
   when all of it changed, and one of 2560x1600 about the same
   ([ARCHITECTURE 3.4](ARCHITECTURE.md#34-display-and-screen-modes)); on
   the first real laptop every mode up to 1280x1024 in 32 bits worked
   (the owner, 2026-10-13, before the monitor's own resolution was
   offered). What the real framebuffer adds is not known: start once with
   `amithlon.display_cost` and send the `display:` lines of `log.txt`,
   which have the time per ten seconds and the longest frame. A screen
   larger than 2560x1600 was never enlarged onto, because QEMU's firmware
   offers none; 3840x2160 as an Amiga mode ran on QEMU's own card only.
   A width that is not a multiple of 8 (1366) comes out askew in QEMU,
   with this system and before it, so it has not been seen right; real
   firmware reports its row length, which the kernel uses (*assumed*).
   An Amiga screen 1366 pixels wide is itself in order: shown on a screen
   of 1920x1080 it was right (*ran it*).
   The framebuffer may also have a format that QEMU's does not (the
   kernel converts; untested).
6. **Timing under real interrupts.** Processor sleep states, turbo
   changes, firmware interrupts (SMI) and split-lock detection (switched
   off on the stick's command line because a program of 2001 may trip it)
   all affect the emulator's timer and speed; none exists in a virtual
   machine.
7. **The stick is found late or not at all.** `/init` waits 30 seconds for
   the partition (`amithlon.medium_wait=N`). If it does not come, the
   Amiga starts from the copy of the boot disk in memory, says so on the
   screen, and nothing is kept.
8. **Memory.** The allocation was only ever asked for on freshly started
   virtual machines with a simple memory map. A machine whose memory
   below 1280 MiB is cut up by firmware regions may give a smaller pool
   (the log says how much) or none (the start stops with a message).
9. **Power-off in the middle of a write** can damage the FAT file system
   or an Amiga disk on it. The image files never change size, which keeps
   the FAT structures themselves quiet, but nothing was tested by pulling
   a real stick.
10. **Heat, noise and the battery.** The emulator now sleeps when the
    Amiga has nothing to run, which in QEMU takes an idle Workbench from a
    whole processor to a few percent of one. What a real laptop draws
    with that, nobody has measured: the log of the next start has the
    figures (section 10, "How much power it draws"). Idle processors
    still only halt (`processor.max_cstate=1`) and the governor asks for
    full speed; both can be changed for a try. Fans are left to the
    firmware. Whether the sleeping costs anything in sound or in the
    feel of the keyboard on real hardware is also for that start to show;
    `nosleep` on the options line is the way back.
11. **The PC's clock.** The stick takes it to keep UTC and makes local
    time of it. A machine that also runs Windows keeps local time there,
    and the Amiga is then off by the zone until the stick is told
    (`amithlon.rtc=local`; section 10, "The clock is wrong"). Never run
    on a real PC.
12. **The keys for brightness and keyboard light**, and whether there is
    a backlight to set at all without a graphics driver (section 15). The
    `hotkeys:` lines at the start of the log say what Linux found. The
    firmware's way did not work on the Lenovo (section 15); the AMD
    graphics driver and its backlight are the next try there (section
    16), never run. Also new and never run: the MacBook trackpad's driver
    (`bcm5974`) and the iMac's Ethernet (`tg3`).
13. **The AMD graphics driver** (section 16): whether it takes the screen,
    whether the picture keeps changing on the laptop's panel, and its
    backlight. All three on the Lenovo, 2026-10-15.
14. **The Intel graphics driver** (section 17): the same on the MacBook
    Air, the iMac, the OptiPlex and the M4600, and on the OptiPlex
    whether the sound still comes.

## 9. Known not to work, or not done

- **BIOS-only machines** start the stick since 2026-12-29: GRUB sets a VESA
  mode, which `simpledrm` takes over. Seen in QEMU only, with SeaBIOS.
- **Sound over HDMI or DisplayPort.** The codec drivers are there and the
  outputs are listed in the log, but a monitor only gets sound when the
  graphics card's own driver switches it on in the picture signal, and
  there is no such driver here (section 7, display), except `amdgpu` for
  AMD chips since 2026-10-14, with which nobody has tried it, and `i915`
  for Intel's, whose link to the sound is switched off (section 17). Use the
  analog sockets, the laptop's speakers or a USB device.
- **Sound on laptops with a separate amplifier chip** for the speakers
  (several models since about 2021) and **digital microphones**: no
  drivers. The headphone socket of such a laptop should work (assumed).
- **Recording** was never tried on any card.
- **Wireless networks other than a home's.** What is joined is one
  network, named in a file, with WPA2 or WPA3 and a passphrase, or open
  (section 7, network). Not: networks that want a user name or a
  certificate (WPA-Enterprise: companies, universities, eduroam);
  networks that open a web page to log in (hotels); choosing among
  several known networks; a network with only the old WEP.
- **Wireless cards without a driver here:** Broadcom's, the older Realtek
  ones (RTL8188EE, 8192CE, 8723BE and their kind), Qualcomm's Wi-Fi 7
  cards, Intel's of before 2009, and every wireless adapter on USB.
- **Giving the network's name or passphrase from the Amiga.** They are
  typed on another computer, into the file on the stick. Designed only:
  an Amiga command that writes the file through a small x86 helper, the
  way the Amiga's network driver reaches Linux, and a `netinit` that
  notices the change.
- **Bluetooth**, of the same card or any other.
- **A second network card.** The Amiga uses the first one the kernel
  finds, `eth0`, also when the cable is in the other; since 2026-10-19
  `amithlon.net_card=eth1` in `amithlon/options.txt` gives it the other
  (seen on an ASUS Rampage V Edition 10, cable in its I211; test
  `netcard`). Choosing by link by itself is not done. The log names both
  (section 10).
- **PCI cards for Amiga drivers** ([PCI](PCI.md)).
  I/O-port cards should work as in QEMU. A card's memory is only
  reachable if it lies in `0x50000000`-`0xb0000000` or can be moved
  there, which a machine with 3 GiB of RAM or more below 4 GiB does not
  allow: RAM is at those addresses. Designed only: give the Amiga
  addresses in the window that are not the card's real ones, since the
  window is now filled in by the module page by page anyway, and
  translate the base address registers it reads. An IOMMU, if the
  firmware has left one switched on in a way that translates without the
  kernel's doing, would break DMA; the kernel has no IOMMU support, which
  normally means no translation (assumed).
- **More CD-ROM drives than units.** Since 2026-10-15 every drive is a
  unit of its own (`CD0:`, `CD1:`, ...), with one spare for a drive
  plugged in later (section 10). A drive plugged in when every unit
  already has one waits for the next start.
- **Macs with Apple's T2 chip** (2018 to 2020): no keyboard, trackpad,
  Touch Bar, speakers or Wi-Fi of their own (section 18).
- **The manufacturers' own SCSI commands** (C0h to FFh) for the CD-ROM
  drive, and firmware updates from the Amiga: held back on purpose.
- **Disks of the machine**: they can be given to the Amiga since
  2026-10-14 (section 13), and none has been tried on a real machine.
  Starting from the machine's own disk: [HARDDISK_INSTALL](HARDDISK_INSTALL.md).
  Not done: disks plugged in while the Amiga runs, disks with 4096-byte blocks, card readers, floppies.
- **Native graphics drivers** (section 7, display, stage 3).
- **Tablets and game controllers.** A touch screen works as a touchpad,
  not as a screen. Touchpads that are neither PS/2 devices nor HID
  devices on I2C or USB (a few older laptops have a maker's own I2C
  protocol) have no driver.
- **A shutdown of AmigaOS.** The power button and the Amiga's `reboot
  powerdown` end the session in good order on the Linux side; AmigaOS
  itself is given two seconds and then stopped, as if its power had been
  cut.

## 10. When it does not work: what to send

`amithlon/log.txt` on the stick, or the file in `amithlon/logs` named
after that computer if the failed start was not the last one. It holds every kernel message from the first line and
everything the boot stages and the emulator printed. Read the stick on any
computer.

If there is no `log.txt`, the system did not get as far as mounting the
stick. Then:

1. Start the entry "with all kernel messages" and photograph the screen
   when it stops moving.
2. Start the "careful" entry. If that works, the difference is one of: the
   other processors, the frequency driver, the graphics driver, the CD,
   the size of the pool. Remove its extra options one at a time (press `e`
   in the menu).
3. If the screen goes black a few seconds into the start on a machine
   with an AMD or Intel graphics chip, start the entry "without the
   graphics card's own driver" (sections 16, 17).
4. If nothing at all appears after the menu, the kernel did not start or
   has no display: note the last thing on the screen.

A machine with a serial port prints the same log there at 115200 baud.

**When it does work**, how fast is worth a line too: `Speed Work:` in an
Amiga Shell (since 2026-10-16, after the setup CD's `install`) prints
its numbers in about ten seconds, and since 2026-10-17 also saves them on
the stick by itself: `amithlon/shared/speed-<machine>-<date>-<time>.txt`,
with the machine's and the processor's names at the top. Nothing else to
type; bring the stick back. What they mean, and those of QEMU to compare
with: [SPEED](SPEED.md).

### A laptop's own keyboard gives no keys

This is what happened on the first real machine, and why is not known.
What is known *(real, from that log)*: Linux found the controller and the
keyboard (`i8042: PNP: PS/2 Controller [PNP0303:KBD0] at 0x60,0x64 irq
1`, `input: AT Translated Set 2 keyboard`), the bridge took the keyboard
(`amithlon_ps2: using AT Translated Set 2 keyboard`), the same keyboard
had worked in the boot menu a moment before, and a USB keyboard plugged
in later worked through the same bridge. And *(ran it)* the same
arrangement works in QEMU. The log now says where the keys stop. Start
the normal entry, wait until the Workbench has been up for half a minute,
press a dozen keys of the laptop's keyboard, press the power button, and
read `amithlon/log.txt` on another computer. The lines to find, here in
the form they have:

```
ACPI: EC: EC started
amithlon_ps2: using AT Translated Set 2 keyboard (PS/2)
amithlon_ps2: first key from AT Translated Set 2 keyboard
session: at the end: interrupt 1 (IO-APIC 1-edge i8042) has come 297 times
session: at the end: the PS/2 controller's status is 0x1c: no byte is waiting
session: at the end: the emulator has used the controller's ports 1201 times and taken 288 bytes from the keyboard and 121 from the mouse
session: at the end: keyboard: sending, interrupt requested by the emulator and raised 288 times, 0 keys not passed on
session: at the end: AT Translated Set 2 keyboard (PS/2): 288 key events, 0 button events, 0 movements, 0 touches
```

(The counts are those of a run of the `laptop` test in QEMU, where the
same lines say `after 30 seconds`. The `ACPI: EC` line is the kernel's
and is what a laptop is expected to print; QEMU's machines have no
embedded controller, and the exact words were not seen here. The two
`amithlon_ps2:` lines are the kernel's too. The `session:` lines come four times: `at the start`, which
is when the emulator is started, `after 30 seconds`, `after 5 minutes`
and `at the end`.)

1. **`AT Translated Set 2 keyboard (PS/2): 0 key events` and `interrupt 1
   ... has come` a handful of times or never.** Nothing from the keyboard
   reaches Linux. This is the case I expect if the fault is still there.
   - No line with `ACPI: EC:` near the top of the log: the driver of the
     embedded controller did not start; send the log.
   - Start the entry **"if a laptop's own keyboard is dead: its controller
     reset, no commands to it"**, which adds `i8042.reset=1 i8042.nomux=1
     i8042.dumbkbd=1`. If the keyboard works there, take the three options
     off one at a time (`e` in the menu) to find the one.
   - Look at the lines `the PS/2 controller's status is 0x..`. **"a byte
     is waiting to be fetched"** in every report after keys were pressed:
     the keyboard did send, and the interrupt that should have made
     Linux fetch the byte never came. The firmware then describes that
     interrupt line wrongly. The kernel has a list of boards where it
     does (`drivers/acpi/resource.c`), none of them this one, and on AMD
     processors from Zen on it takes the firmware's word for the
     keyboard's line *(read it)*; a line `ACPI: IRQ 1 override` in the log
     would say it did otherwise. Send the log: that can be corrected for
     the board. **"no byte is waiting"** throughout: the keyboard, or the
     controller in front of it, sends nothing.
   - `i8042.nopnp=1` (take the controller's place from tradition, not from
     the firmware's description) and `i8042.direct=1` (no translation of
     scan codes in the controller) are the two left to try.
   - Start the entry **"the emulator drives that keyboard itself"**: no
     driver of Linux, as in 2001. If the keyboard works there and nowhere
     else, Linux's keyboard driver and this controller do not get on.
     Nothing on USB is a keyboard or a mouse to the Amiga in that entry.
2. **`interrupt 1` counts up with the keys, `key events` stays 0.** Bytes
   arrive that the driver does not take for keys. Look for `atkbd` lines
   in the log (`Unknown key pressed`), and try `i8042.direct=1`.
3. **`key events` counts up, and so does `taken ... bytes from the
   keyboard`.** The keys reached the emulator. The fault is between it and
   AmigaOS: send the log.
4. **`key events` counts up, `taken 0 bytes from the keyboard`, or `keys
   not passed on` counts up, or `interrupt not requested`.** The fault is
   in `amithlon_ps2` or the supervisor: send the log.
5. **No `input: AT Translated Set 2 keyboard` at all.** Linux did not find
   a keyboard on the controller: `i8042.reset=1`, `i8042.nopnp=1`.

### The touchpad does nothing, or behaves badly

A touchpad is found by four drivers in turn, and each says so in the
kernel's part of `log.txt` *(read it: none of this has run)*. On an AMD
laptop, in this order:

```
i2c_designware AMDI0010:00: ...           (only if something is wrong: the controller is silent when it works)
input: ELAN0001:00 04F3:3140 Mouse as ...     the touchpad, as a mouse
input: ELAN0001:00 04F3:3140 Touchpad as ...  the touchpad, by fingers
hid-multitouch 0018:04F3:3140.0001: input,hidraw0: I2C HID v1.00 Mouse [ELAN0001:00 04F3:3140] on i2c-ELAN0001:00
amithlon_ps2: using ELAN0001:00 04F3:3140 Touchpad (I2C; a touch surface with 31 by 31 units to the millimetre, which is its own button)
amithlon_ps2: first touch from ELAN0001:00 04F3:3140 Touchpad
session: after 30 seconds: ELAN0001:00 04F3:3140 Touchpad (I2C, touch surface): 0 key events, 2 button events, 0 movements, 412 touches
```

(The names and numbers are a maker's; these are an example.)

1. **No `input:` line with `Touchpad` or `Mouse` from an I2C device.** The
   chain broke before the touchpad. Look for lines with `i2c_designware`,
   `i2c_hid`, `pinctrl` or `AMDI`/`INT34`: `controller timed out` and `lost
   arbitration` mean the controller's interrupt is not arriving; `failed
   to reset device` or `failed to retrieve report` that the touchpad is
   not powered or its own interrupt is missing. No such line at all: the
   firmware's description names a controller this kernel has no driver
   for. Send the log; the lines that begin `ACPI:` and `pnp` name what the
   machine has.
2. **`using ... Touchpad (I2C; a touch surface ...)` is there, `touches`
   stays 0.** The touchpad was found and sends nothing: its interrupt
   (the GPIO driver). Send the log.
3. **`touches` counts up and the pointer does not move, or moves badly.**
   The conversion. `amithlon.touchpad=mouse` takes it out: the touchpad
   is then left as the plain mouse it starts as, with the maker's own
   taps. `amithlon.touchpad_speed=N` (percent, default 100) changes how
   far the pointer goes for a finger's millimetre; `amithlon.touchpad_taps=
   off` makes taps no clicks, if resting fingers click by themselves.
4. **A PS/2 touchpad** (older laptops; the log has `psmouse` lines) is a
   mouse to Linux because of `psmouse.proto=imps` on the options line.

What to send back: whether the pointer follows a finger, whether a tap
clicks, whether two fingers scroll (with the setup CD installed, in a
Shell, they fetch earlier commands back), whether pressing the pad with
two fingers on it opens the Amiga's menus, and those lines.

### The power button does nothing

`/session` says at the start which power buttons Linux has, by their ACPI
names: ACPI's own (`PNP0C0C`, `LNXPWRBN`) and Intel's HID event and
virtual button devices (`INT33D5`, `INTC10..`, `INT33D6`), which report
the button as a key:

```
session: the power button (PNP0C0C:00, INTC1070:00) switches the machine off in good order
```

and at a press (the first line only when it came as a key)

```
amithlon_ps2: power key from Intel HID events
session: the power button was pressed: the PC is switched off in 2 seconds, the time AmigaOS gets to write to its disks
session: switching off
```

1. **`Linux has found no power button`**: the firmware describes none
   that the drivers know. Send the log.
2. **The first line is there and a press writes nothing.** The press does
   not arrive. On a laptop with Intel's device listed,
   `intel_hid.enable_5_button_array=1` is worth a try: some firmware sends
   the button to it only that way. It is an option of Linux itself, so it
   goes on the line of the boot menu ("e"), not in `options.txt`. Send the
   log. Until
   that is solved: `C:AmithlonC/reboot powerdown` in an Amiga Shell does
   the same, and holding the button still cuts the power.
3. **The machine switches itself off, with the "was pressed" line in the
   log, and nobody pressed anything.** The firmware reports presses of
   its own. `amithlon.power_button=off` makes `/session` ignore the
   button.
4. **"switching off" is in the log and the machine stays on.** Linux's
   power-off through ACPI did not work on this machine. Send the log.

### No sound, or sound from the wrong place

Sound needs the setup CD's install on the Amiga side first
([SETUP_AND_PATCHES](SETUP_AND_PATCHES.md)); then `copy SYS:tone.aiff
AUDIO:` (`Work:tone.aiff` on the CD's Workbench) plays three seconds of
tone, 440 Hz left and 880 Hz right. The stick is set to 10 dB below the
card's full volume (`amithlon.volume=80`).

What the Linux side found and did is in `log.txt`, in the lines that
begin `soundinit:`; [SOUND](SOUND.md) has a complete example. Read them in
this order:

1. **"N sound devices with a driver (P PCI, U USB), C cards after T ms".**
   No such line and "soundinit: no sound card" instead: no driver took
   any sound device. Start the entry "with all kernel messages" and look
   in `log.txt` for lines with `snd_hda_intel`, `snd_hda_codec` or
   `usb ... audio`; a line like "no codecs found" or "Skipping" says why.
   C smaller than N after 8000 ms: a driver took a device and never made
   a card of it; the same kernel lines say why. "No i915 binding for
   Intel HDMI/DP codec" means the HDMI codec is the only one: then
   `coreinit: the HD Audio controller ... given to its driver again` and
   a second round of `soundinit:` lines follow, after `i915 has the
   screen`, which choose again with the HDMI outputs.
2. **"card C: NAME (driver D)" and "card C: chips: ..."** One pair for each
   card. "chips" names the codec, for example "Realtek ALC892", with its
   vendor and device number. The HDMI outputs of a graphics card are a
   card of their own ("HDA ATI HDMI", "HDA NVidia").
3. **"card C: X Jack: connected / nothing connected".** One line for each
   socket the codec knows. "Phantom Jack" is an output that cannot report
   and counts as connected: a laptop's speakers, the sockets of an older
   mainboard. If the socket you are using says "nothing connected", the
   codec does not see the plug.
4. **"card C device D: output "NAME" (KIND...)".** Every output there is.
   "NOT 16-bit stereo" marks one that Amithlon's driver cannot use (a
   studio interface); "not at 44100 Hz" one that will play with AHI
   converting, which works.
5. **"using card C device D".** The choice. If it is not the output you
   are listening to, put `amithlon.sound=C` or `amithlon.sound=C,D` with
   the right numbers on the options line (in the menu: `e`). Typical: the
   speakers are on the mainboard's codec but a USB headset or a webcam
   with a loudspeaker got a higher score, or the other way round.
6. **"card C: X Playback Switch: on, was off" and "X Playback Volume: V of
   A..B (-10.00 dB), was W".** Every mixer control that was set. The
   output stage you are listening to should be among them (Speaker,
   Headphone, Front, Line Out, Master). If it is missing, its control has
   a name the rule in `runtime/userspace/sound_init.c` leaves alone or
   does not recognise: that is a fault to report, with these lines.
   "Auto-Mute Mode is ..." tells what a plug in the headphone socket does
   to the speakers.
7. **"/dev/dsp0 (14:M) is card C device D ... OSS direct mode".** The
   Amiga's driver has a device. If the tone still cannot be played
   ("Can't open AUDIO: for output" in the Shell), the trouble is between
   the driver and that device; the emulator's own log has the driver's
   messages (`dumplog >RAM:log` from the CD's
   `AMIthlon/Extras/Testprogs`, then `search RAM:log dsp`).

If all seven look right and nothing is heard: try `amithlon.volume=100`,
the other sockets, and headphones in place of speakers (item 3: a wrongly
detected plug mutes the speakers). Then send `log.txt`.

What to send back in any case, because nothing but a real machine can
say: the `soundinit:` lines; whether the tone played, on which output; and
how it sounded: a clean tone that ends softly is right; ticking, a hiccup,
an end that breaks off or a click at start or end are what
[SOUND](SOUND.md) describes for QEMU and what the real card is to be
compared with.

### No network

The network needs the setup CD's install on the Amiga side, from a setup
CD built on 2026-10-12 or later (section 7, network), and a cable; for a
wireless network see [below](#no-wireless-network), and come back here
once the log says `joined`. Then `ping` of the router's address, and of a name such as
`example.com`, should answer in an Amiga Shell a few seconds after the
Workbench is up.

What the Linux side found is in `log.txt`, in the lines that begin
`netinit:`. In QEMU a good start looks like this:

```
netinit: eth0 is up (driver e1000e, card 0000:00:01.0, hardware address 52:54:00:12:34:56)
netinit: DHCP after 520 ms (server 192.168.76.2, lease 86400 s): the Amiga gets 192.168.76.15/24, gateway 192.168.76.2, name server 192.168.76.3
```

(From the `net` test on the hw machine. The time counts from the moment
`netinit` brought the card up, and most of it is the card finding its
link: half a second here, two seconds with the other emulated card; a
real card and switch take a few seconds, assumed.)

1. **"no network card yet; one that appears later (a USB adapter) is
   taken then"**, and nothing after it: no driver took a card. Look in
   `log.txt` for the card's driver (`e1000e`, `igb`, `igc`, `r8169`; for a
   USB adapter `asix`, `ax88179_178a`, `r8152`, `cdc_ether`, `cdc_ncm`,
   `rndis_host`); if there is no line of any of them, the card is one the
   kernel has no driver for. A USB adapter is in the log in any case, as
   `usb 2-1: New USB device found, idVendor=0b95, idProduct=1790` and
   `Product:`/`Manufacturer:` lines after it: those two numbers say what
   it is. For a card inside the machine, a line of `lspci -nn` from any
   Linux on it does. Send the log. **"that network card appeared N s
   after this stage looked for one"** is the same line's good ending: a
   USB adapter that the kernel found late, or that was plugged in.
   **"the kernel calls this network adapter usb0; it is now eth0"** is
   in order too.
2. **"eth0 is up (driver D, card C, hardware address H)"**: the card that
   is used. **"there is a second network card, eth1"**: the machine has
   two and the Amiga uses the first; put the cable in the other socket,
   or write `amithlon.net_card=eth1` into `amithlon/options.txt`.
   **"amithlon.net_card=eth1: that card is now eth0"**: the option did
   that, and the "eth0 is up" line after it is the card that was eth1.
3. **"eth0 has no link after 60 s (no cable?)"**: the card never saw the
   other end. Cable, socket, switch; or the driver cannot bring this card
   up, which the kernel's own lines would say (a USB adapter's driver
   writes a line such as "ax88179 - Link status is: 1" when it sees one).
   The Amiga starts without a network, and since 2026-10-14 the Linux side
   keeps watching: **"eth0 has a link, N s after it was brought up"**
   follows when a cable is plugged in, and the address after it (test
   `usbnet`). Before, it gave up for good. Seen on 2026-10-14 on a
   MacBook Air (ASIX AX88179 adapter) and an iMac 2013 (tg3): neither
   driver ever reported a link, with the adapter, cable and router port
   that had given one on the Lenovo (owner). On 2026-10-15 both worked
   (`evidence/real-hardware/stick-2026-10-15d/`): the AX88179 reported a
   link 12.5 s after the start and the iMac's `tg3` 16 s after (1000 Mbps),
   each with an address by DHCP 3.5 and 4.4 s later, and the owner had a
   working network on both. What failed the day before is not known and
   did not come back; the PHY line had nothing to report. Since
   then the line after it says what the card's PHY, the chip at the
   socket, reports: **"eth0's PHY: no link, negotiation not done, nothing
   heard from the other end (cable, port, or the card itself)"** means not
   a pulse came down the cable; **"the other end has offered its speeds"**
   means the two ends hear each other and do not agree, which points at
   the driver or at energy saving (EEE) rather than the cable. The four
   numbers are the PHY's registers 0, 1, 4 and 5, in hexadecimal, for
   whoever reads the log. "does not let its PHY be read": the driver
   keeps it to itself. *(Ran in QEMU, test `usbnet`; QEMU's card claims
   the other end has offered its speeds even with its cable pulled, so
   only a real card says something there.)*
4. **"eth0 has a link, but no DHCP server answered within 60 s"**: the
   cable is good and nobody handed out an address. Either the network has
   no DHCP server (then give the address on the options line, below), or
   this project's DHCP client and that server do not get on, which is a
   fault to report with the log.
5. **"DHCP after N ms (server S, lease L s): the Amiga gets A/B, gateway
   G, name server N"**: this is what the Amiga was told. Compare it with
   what another computer on the same network has. If the line is right and
   the Amiga still has no network, the trouble is on the Amiga side: in a
   Shell, `type T:Network-Settings` must show the same values, `ifconfig
   eth0` the address, and `type AmiTCP:db/resolv.conf` the name server.
   `T:Network-Settings` missing means `S:Configure-Network` did not run:
   the disk was set up before this existed.
6. **"the DHCP server has refused to renew ..." / "now hands out ..."**,
   hours into a session: the Amiga cannot be given another address while
   it runs. Restart it.

Pings that answer by number but not by name: the name server. Overrule it
with `amithlon.dns=`.

### No wireless network

*(Nothing of this part has met a real wireless card: the lines are as
they came in QEMU, from radios that are software. Section 8 lists what
that leaves open.)*

What it takes: a stick built after `make wifi` (section 2); the network's
name and passphrase in `amithlon/wifi.txt` on the stick; the card's
firmware in `amithlon/firmware/`, where `mkusb.py` puts it; no network
cable with a link, because a cable is used first; and the setup CD's
install on the Amiga side, as for any network. Then `ping` answers in an
Amiga Shell some ten seconds after the Workbench is up.

To fill in the file: plug the stick into any computer, open
`amithlon/wifi.txt` in a text editor, and write the name behind `ssid=`
and the passphrase behind `password=`, each exactly as the access point
has it, capital and small letters included. Save, eject the stick
properly, start the laptop from it.

Everything the Linux side did is in `log.txt`, in the lines that begin
`netinit: Wi-Fi:`. A good start, in QEMU:

```
netinit: Wi-Fi: the kernel calls the wireless card wlan0; it is now eth0, the name the Amiga's driver opens
netinit: eth0 is up (driver mac80211_hwsim, card hwsim0, hardware address 02:00:00:00:00:00)
netinit: Wi-Fi: looking for the network "Rig Net"
netinit: Wi-Fi: wpa_supplicant: SME: Trying to authenticate with 02:00:00:00:01:00 (SSID='Rig Net' freq=2437 MHz)
netinit: Wi-Fi: wpa_supplicant: Trying to associate with 02:00:00:00:01:00 (SSID='Rig Net' freq=2437 MHz)
netinit: Wi-Fi: wpa_supplicant: Associated with 02:00:00:00:01:00
netinit: Wi-Fi: wpa_supplicant: WPA: Key negotiation completed with 02:00:00:00:01:00 [PTK=CCMP GTK=CCMP]
netinit: Wi-Fi: joined "Rig Net" after 7 s: access point 02:00:00:00:01:00, 2437 MHz, signal -30 dBm, security WPA2-PSK, cipher CCMP
netinit: DHCP after 6717 ms (server 192.168.82.2, lease 86400 s): the Amiga gets 192.168.82.15/24, gateway 192.168.82.2, name server 192.168.82.3
```

(From the `wifi` test, where the card is a software radio. On the laptop
of section 11 one line should come before these, `netinit: Wi-Fi:
wireless card 14c3:7961 on the PCI bus, driver mt7921e`, and the driver
in the second is then `mt7921e`. The lines with `wpa_supplicant:` are
that program's own words for the steps of joining.)

Go down this list to the first line that is missing or different:

1. **No line with `Wi-Fi` at all.** The kernel has no driver for this
   card, or the machine has none. `lspci -nn` on any Linux on the machine
   names the card's two numbers; the drivers here are for MediaTek
   MT7921, MT7922, MT7920 and MT7925, Intel since about 2009, Realtek
   RTL8822BE/CE, 8723DE, 8821CE and the RTL885x and RTL8922 of Wi-Fi 6
   and 7, and Qualcomm Atheros of 2008 to about 2022. Send the numbers.
2. **"wireless card V:D on the PCI bus, driver N"** and then **"there is
   no amithlon/wifi.txt on the boot medium"** or **"amithlon/wifi.txt on
   the boot medium names no network (ssid= is empty)"**: the card is
   known and the file is missing or not filled in. **"this system was
   built without /wpa_supplicant"**: the stick was built without `make
   wifi`. **"amithlon.wifi=off"**: the option is on the options line.
3. **"none of the firmware files that driver N may ask for is in
   amithlon/firmware on the boot medium"**, or after it a kernel line
   **"Direct firmware load for mediatek/... failed with error -2"**, and
   20 seconds later **"the wireless card's driver has made no interface
   in 20 s"**: the card's firmware file is not on the stick. The kernel's
   line has its name. Copy that file from `/lib/firmware` of a Linux (as
   it is there, also with `.zst` or `.xz` at its end) into
   `amithlon/firmware/` on the stick, in the same directory under the
   same name. The stick's `amithlon/firmware/README.txt` lists what was
   put there and what the build host did not have.
4. **"the kernel calls the wireless card wlan0; it is now eth0"** and
   **"eth0 is up (driver D, ...)"**: the card works as far as Linux is
   concerned. **"the card's radio is switched off"** in its place: the
   laptop's wireless key, switch, or a "flight mode" that another
   operating system left on; switch it on (on some laptops only that
   other system or the firmware setup can). **"eth0 has a link: the cable
   is the Amiga's network, and the wireless card is not used"**: there is
   a network cable with a link; that is as intended.
5. **"no network named "X" is in reach"**, and with it **"in reach: "A"
   2437 MHz -48 dBm, "B" ..."**: the card hears networks and none has
   that name. Compare the name letter by letter with the list (capitals
   count, and so does a space at the end). If the right network is not in
   the list at all, it is out of range, or on a frequency that the card
   does not have or does not use before it knows which country it is in
   (a network on 6 GHz only, for one): add `country=` to the file and see
   whether the list changes.
   **"no network at all is in reach"**: the radio is off after all, the
   antenna is not connected, or the driver has trouble that the kernel's
   lines near it tell of. A network that hides its name is found all the
   same, if the name is right.
6. **""X" was found, and its access point does not accept the
   passphrase"**: wrong `password=`. A passphrase has 8 to 63 characters;
   every one counts, also spaces inside it. **""X" was found, and joining
   it fails (REASON)"**: the access point turned the card away for
   another reason than the key that the kernel or `wpa_supplicant` could
   tell: a list of allowed devices on the router, too many devices, a
   signal too weak for the exchange. The `wpa_supplicant:` lines before
   it say at which step.
7. **"joined "X" after N s: access point A, F MHz, signal S dBm, security
   K, cipher C"**: the card is on the network. S is the signal: -30 to
   -60 dBm is good, -75 is weak, below -85 packets get lost. F says which
   band (24xx is 2.4 GHz, 5xxx is 5 GHz). From here on the lines are
   those of any network ([above](#no-network), from item 4): the DHCP
   line, or "no DHCP server answered".
8. **""X" is not joined after 60 s; the Amiga starts without a network
   and gets one if the network is joined later"**: none of the above led
   to a connection within `amithlon.net_wait` seconds. The lines before
   it say which case it is. The Amiga is running by then and its TCP/IP
   stack has only its loopback interface; if the network is joined later
   (an access point that was off), the Amiga takes its address then,
   without a restart.
9. **"the connection to "X" is lost (reason N); looking for the network
   again"**, later **"back on "X" after N s"**: the access point went
   away and came back, or the card moved out of range and back. The
   Amiga keeps its address through it. Lines of this kind every few
   minutes on a network that other devices hold: the signal, or the
   driver; send the log. **"moved to access point A"**: a network with
   several access points, and the card changed to another one.
10. **"wpa_supplicant has ended (status N after T s)"**: the program that
    holds the connection stopped. It is started again; three times in a
    row and `netinit` gives up for this start. That is a fault to report,
    with the log.

If the `joined` and `DHCP` lines are there and the Amiga still has no
network, the trouble is on the Amiga side, as with a cable: `type
T:Network-Settings`, `ifconfig eth0`.

What to send back in any case, because no software radio could say: the
`netinit:` lines; the kernel's lines of the card's driver (`mt7921e` on
the laptop of section 11), which say whether the firmware loaded and
which version; whether `ping` of the router and of a name answers, and
how long a ping takes (a few milliseconds is right; a hundred, now and
then, would mean the card sleeps although it was told not to); whether a
large download runs through; and whether the connection is still there
after an hour.

### The clock is wrong

*(Ran it in QEMU, test `clock`; a real PC has not been started with it.)*

The Amiga's clock is the PC's clock, taken to be UTC, moved to a time
zone. Two lines near the top of `log.txt` say what the system understood:

```
init: the clock: it is 2026-10-13 16:38 UTC, which in the zone CET-1CEST,M3.5.0,M10.5.0/3 is 2026-10-13 18:38 (CEST)
init: the clock: the PC's clock chip was read as UTC. If the time above is wrong by what the zone is off UTC, the chip keeps local time: amithlon.rtc=local
```

Compare the second time of the first line with a watch.

| It is | Cause | Remedy |
| --- | --- | --- |
| right | | |
| ahead by exactly what the zone is ahead of UTC (in Madrid: two hours in summer, one in winter) | The PC's clock chip keeps local time. Windows sets it so; so does a firmware setup in which somebody typed the time off a watch | Add `amithlon.rtc=local` to the options (or `mkusb.py --rtc local`) |
| UTC itself, and the line says `no time zone is given` or `is not understood` | The stick has no `amithlon.timezone=`, or a damaged one | Put it on the options line: the stick's `README.txt` has the rule for the common zones and says where to find any other |
| the time of another zone | The stick was made on a computer set to that zone | Change `amithlon.timezone=` |
| off by minutes, or years | The PC's clock is wrong (an empty battery on the mainboard gives a date years back) | Set it in the firmware setup. Linux does not set it and has no network time |

How to tell which a machine has without starting the stick: if Windows on
it shows the right time and the firmware setup shows the same, the chip
keeps local time; if the setup's clock is off by the zone, UTC. A machine
that only runs Linux keeps UTC.

The zone is a rule, not a number: `CET-1CEST,M3.5.0,M10.5.0/3` says an
hour ahead of UTC, and two from the last Sunday of March to the last
Sunday of October. The clock is therefore right in winter and in summer
without anybody touching the stick. An Amiga that is *running* when the
clocks change is not moved: it shows the old time until it is reset or
started again (AmigaOS reads the clock only then). The one zone whose
clocks no rule can describe is Morocco's, which sets them back for
Ramadan by a table; there the rule is right outside that month.

The time set from the Amiga side (the Time preferences, `SetClock SAVE`)
is kept until the PC is switched off, through Amiga resets, and is in the
log (`supervisor: the Amiga set its clock, N seconds ahead of the PC's`).
It does not reach the PC's clock chip, which another operating system
may own; the next start shows the PC's time again.

The files on the stick (`log.txt`, the Amiga's disk files) are dated in
the same local time, as other systems expect of a FAT volume *(test
`clock` on the hw machine)*.

### How much power it draws: the `session:` lines on processors and power

*(The lines were written and read in QEMU, where there are no power
figures to read; what a real machine writes there has not been seen.)*

When the emulator is started, 30 seconds and 5 minutes later, and at the
end, `/session` writes how busy the machine is. With
`amithlon.power_report=N` it does so every N seconds as well. For an
answer to "what does an idle Workbench cost on this laptop": start it,
leave it alone for six minutes on its battery, switch off, and read the
lines that begin `session: after 5 minutes:`.

```
session: after 5 minutes: processor time, as share of one processor since the last report (and ms in all): session/1 0.0% (148), netinit/48 0.0% (10), cdbridge/61 0.2% (196), supervisor/62 0.0% (139), display/63 0.3% (350), linuxrc/65 0.0% (85)
session: after 5 minutes: processor time, as share of one processor since the last report (and ms in all): linuxrc/67 0.5% (1722), linuxrc/76 0.0% (12), linuxrc/77 0.0% (1), linuxrc/78 0.0% (3)
session: after 5 minutes: share of the time since the last report with nothing to run: CPU 0 96.3%, CPU 1 96.6%
session: after 5 minutes: idle states of CPU 0 since Linux started: POLL 12 ms in 304 sleeps, C1 291034 ms in 81211 sleeps
session: after 5 minutes: processor frequency driver amd-pstate-epp, governor performance, CPU 0 at 1996 MHz; idle driver acpi_idle
session: after 5 minutes: memory: 321 MB that Linux could still give out, of 405 MB
session: after 5 minutes: processor package 0 drew 3210 mW on average since the last report
session: after 5 minutes: mains adapter ADP0: not connected, the machine runs on its battery
session: after 5 minutes: battery BAT0: Discharging, 78% full, 35100 mWh left, rate 9420 mW
```

(The first three lines are what a run in QEMU wrote, with its "after 90
seconds" changed; the others are made up to show the form, and no machine
has written them yet.)

### Power management on or off

Since 2026-10-25 the kernel has runtime power management (`CONFIG_PM`): a
driver may put its device to sleep while it is idle. Before, it had none,
not by decision but because the kernel's configuration starts from
nothing; and gma500, the driver of the Atoms' graphics, does not work
without it (BUGS_TO_REPORT, 5). The sound card is
still never put to sleep (`SND_HDA_POWER_SAVE_DEFAULT=0`).

Each report then says which devices are asleep:

```
session: power management on: a driver may put its device to sleep while it is idle (amithlon.pm=off keeps every device awake)
session: after 5 minutes: asleep: pci 0000:00:14.0, usb 1-3, ...
session: after 5 minutes: 23 devices may be put to sleep by their drivers, 6 asleep now (above)
```

`amithlon.pm=off` in `amithlon/options.txt` keeps every device awake:

```
session: power management off (amithlon.pm=off): 23 devices kept awake that their drivers could have put to sleep; USB devices plugged in later stay awake too
```

To measure what it does on a machine, start it twice, once with the
option and once without, and do the same each time: C:Speed (its file in
`amithlon/shared` has the time, which the log of the same start has
too), then six minutes left alone on the battery. Compare the speeds, the
lines `processor package ... drew` and `battery ... rate`, and whether
anything behaved differently: a mouse that misses its first movement
after a pause, a USB stick or drive that is slow to answer, a touchpad
that wakes late. The emulator's speed is not expected to change: the
processor's own sleep and speed are not part of this (`processor.max_cstate`
and `cpufreq.default_governor` are).

*(The lines above are made up to show the form: written 2026-10-25, before
any start with power management.)*

| Line | What it says |
| --- | --- |
| `processor time` | Every process that has used any: the share of one processor it took since the last report, and its milliseconds since it began. `linuxrc` is the emulator, each of its threads with a number of its own: the one with the large figure runs the Amiga. On an idle Workbench it should be near 1%; near 100% means it does not sleep (is `nosleep` on the options line?). `display` is the picture, `cdbridge` the CD-ROM drive, `netinit` the DHCP client. A kernel thread (`kworker/...`) is listed only if it has done real work |
| `nothing to run` | For each processor, the share of the time it was idle. CPU 0 is the emulator's |
| `idle states` | For the first and the last processor: the time spent in each sleep state and how often it was entered. As the stick is made there is `C1` only (and `POLL`, a short wait before it). With `--deep-idle`, the last processor shows deeper states (`C2`, `C3`) and the first has them marked `(switched off)` |
| `frequency` | Which driver sets the processor's speed and by which rule. Not there: the processor runs at the speed the firmware left |
| `memory` | What Linux could still give out (`MemAvailable`), of all the memory it has. The Amiga's memory is taken at the start, so this should not move; a figure that keeps falling over hours is a leak on the Linux side. In QEMU it stayed at 321 of 405 MB for an hour of test `soak` |
| `processor package` | The processor's own energy counter, as average power since the last report: the processor only, with its graphics, not the screen or anything else. Line missing: the processor has no such counter or the kernel does not know it |
| `mains adapter`, `battery` | Whether the machine is on the mains; how full the battery is and the rate at which it is being charged or emptied. **On battery, the rate is what the whole machine draws**, screen included: the figure to compare between two starts. On the mains it says nothing about consumption. Lines missing: no battery, or one the kernel's ACPI driver does not find |

Things to try, one at a time, each judged by the battery's rate after
five idle minutes *(none of them has run on a real machine)*:

- `nosleep` on the options line: how it was until 2026-10-13. The
  emulator's processor never rests.
- `mkusb.py --deep-idle`, or deleting `processor.max_cstate=1` from the
  options line: the processors the emulator does not use may sleep deeply.
  `/session` keeps the emulator's own in the lightest state, so that its
  timer is not delayed, and says so (`session: CPU 0, the emulator's, is
  kept out of deep sleep`).
- `cpufreq.default_governor=powersave`: the processor weighs speed against
  power by itself, where "performance" asks for speed alone. The Amiga's
  clock does not depend on the processor's speed; whether the Amiga feels
  slower is the thing to watch.

### The CD-ROM drive does not do what a program asks

Everything the Linux side knows about the drive and about each command
that went wrong is in `log.txt`. In QEMU a good start looks like this:

```
cdinit: CD-ROM drive ready as /dev/sga: QEMU QEMU DVD-ROM, sg0; one command carries up to 128 kB
cdinit: 2 CD-ROM units for AmigaOS, cdrom.device units 0 to 1 (/dev/sga to /dev/sgb): 1 with a drive, 1 waiting for one plugged in later
cdinit: every command of the Amiga's software reaches the drive, except the few that could harm it (listed in the kernel's log when one comes)
cdbridge: /dev/sga: the drive is QEMU QEMU DVD-ROM, sg0, known by QEMU QEMU DVD-ROM 2.5+ at pci0000:00/0000:00:01.1/ata2
cdbridge: /dev/sgb: no drive yet; the first one plugged in is taken
cdbridge: ready
cdbridge: the drive is open for reading and writing (the emulator asked for access mode 2)
```

**Several drives** (since 2026-10-15). Every CD-ROM drive is a unit of
its own: `/dev/sga` is `cdrom.device` unit 0 and `CD0:`, `/dev/sgb` unit 1
and `CD1:`, and so on. The machine's own drive comes before a USB one.
There is always one unit more than there were drives at the start (at
least two), for a drive plugged in later. AmigaOS mounts `CD0:` by
itself; the setup CD's `install` adds `CD1:` (run it again on a disk set
up before 2026-10-15). On the Dell M4600 the built-in DVD writer (TSSTcorp
TS-U633J, `sg1`) was taken at the start and a USB Slimtype eSAU108
plugged in at 10.8 s (`sg3`) was ignored by design. It was unplugged and
plugged back twice, each time found by Linux within a second, with no USB
error and no power trouble
(`stick-2026-10-15f/003-Dell-Inc.-Precision-M4600.txt`). Now the first is
`CD0:` and the USB drive becomes `CD1:` when it is plugged in, with the
line **"cdbridge: /dev/sgb: a drive plugged in is taken: ..."**.

**Two drives on the M4600 (2026-10-16, two starts,
`stick-2026-10-16a`).** It works. In both starts the built-in drive was
`/dev/sga` and the USB Slimtype `/dev/sgb`: `cdrom.device` units 0 and 1.
The Slimtype was connected from the start, but Linux saw it only at
10.8 s, the same in both starts, 5 s after `cdinit` had looked, so it was
taken as plugged in later (`a drive plugged in is taken: Slimtype eSAU108
2, sg3, USB 1c6b:a220 serial ...`). In the second start the owner pulled
it out at 89.9 s and put it back at 106.2 s: `is gone (error 19)`, then
`the same drive is back after 14.5 s`, and AmigaOS found it again. The
owner: "It was recognized again after unplugging then plugging it again."
In QEMU the same is test `cdmulti`.

1. **"cdinit: no CD-ROM drive (amithlon.cd=none); AmigaOS will have no
   CD0:"**: the option said so. Without it there are always units:
   **"... 0 with a drive, 2 waiting for one plugged in later"** means the
   kernel had found no device that says it is a CD-ROM drive when `cdinit`
   gave up, three seconds after it started (and after the seconds the
   machine needed to find the stick). A drive that comes later is taken by
   the first free unit (**"cdbridge: /dev/sga: a drive plugged in is
   taken"**), and AmigaOS has it as `CD0:`. The kernel's own lines say
   what it did find: look for `scsi`, `sr`, `ata` and `usb-storage`.
2. **"CD-ROM drive ready as /dev/sgX: MAKER MODEL, sgN; one command
   carries up to N kB"**: a drive that was taken, one line for each, in
   the order of the units: `/dev/sga` is `CD0:`, `/dev/sgb` `CD1:`. N is
   the most data the kernel carries to this drive in one command. With
   more drives than units (`amithlon.cd_units=`) the last ones are left
   alone, and a line says so.
3. **"amithlon_sg_front: command XX not passed to the drive: REASON.
   Command bytes ..., DIRECTION, N bytes; ANSWER (K so far)"**: a program
   sent a command that this system holds back, and was told that the
   drive does not know it. The reason is in the line. If it is one of the
   seven kinds that could harm a drive and the program cannot do without
   it, that is a decision to revisit, with this line; if the line says
   `amithlon.cd_commands=strict is set`, take that option off. A line that
   says **"more data than one command can carry here"** is a program
   asking for more than 1 MiB at once.
4. **"cdbridge: the kernel did not take command ... with N bytes of data,
   direction D: error 22"**: the command asked for more data than the
   kernel carries to this drive in one go (item 2). The program has to be
   told to use smaller pieces: a smaller buffer or fewer sectors per read
   in an audio program, a smaller "transfer" or "chunk" size in a program
   that writes. Other error numbers are worth reporting.
5. **"cdbridge: command ... did not complete: host status H, driver status
   D, after T ms"**: the command got to the kernel and did not come back
   from the drive properly: a time limit that ran out (host status 3), a
   USB device that reset or vanished (7, 1), a cable. The kernel's own
   lines just before it say more. The program on the Amiga is told that
   the command failed ("aborted command", B/00/00), as for a read error.
6. **"cdbridge: /dev/sgX: the drive (MAKER MODEL, sgN) is gone (error
   19)"**: the unit's drive went away while the Amiga ran. Until it is
   back, AmigaOS is told that there is no disc in it; the other units go
   on. The bridge knows each unit's drive by what the start's line
   **"cdbridge: /dev/sgX: the drive is ..., known by ..."** says: for a
   USB drive its USB numbers and serial number, for another its maker,
   model, revision and port. It looks once a second, and when the kernel
   reports a new device, and takes:
   - **"the same drive is back after T s: MAKER MODEL, sgM"**: the drive
     the unit had, under whatever number;
   - **"another drive, plugged in after the first went away, is taken
     after T s"**: a new drive, once the first has been away 5 s. That is
     for swapping drives; the 5 s give a drive that resets itself its
     chance first. A new drive goes to a unit whose drive is away before
     it goes to a unit that never had one;
   - **"a drive plugged in is taken: ...; AmigaOS has it as cdrom.device
     unit U"**: a new drive, by a unit that had none.

   A drive that was there all along without a unit (only with more drives
   than units; **"finds every unit taken and is left alone"**, and later
   **"1 other CD-ROM drive was there while it was in use; never taken in
   its place"**) is never taken: a reset of one drive does not move the
   Amiga to the other. When a drive is taken, AmigaOS is told that the
   disc may have changed, and `CDn:` reads the disc again after a few
   seconds.
   If the lines come by themselves, again and again, with the kernel's
   **"usb 1-1: USB disconnect"** before each, the drive resets itself:
   a USB drive that gets too little power from its port does that, most
   often when it starts to spin. A Y cable into two ports, or a hub with
   its own power supply, helps.
7. **Nothing of the above, and the program still fails**: the drive
   answered and the program did not like the answer. That is between the
   program and the drive, as on a real Amiga, but the first use of every
   command is in the log too (**"amithlon_sg_front: first command XX for
   the drive: bytes ..., time limit T ms"**), which shows what the program
   tried and in which order. Send the log with the name of the program
   and of the drive.

What to send back in any case, because no virtual drive could say: whether
an audio CD plays (in AmigaOS 3.9: PlayCD, in `Utilities`), whether a
program can read audio tracks, whether a disc can be written and read
back, and the `cdinit:`, `cdbridge:` and `amithlon_sg_front:` lines of
that start.

Options that help when looking (in the menu, `e`, or in
`amithlon/options.txt`; `loglevel=7` only with `e`):

| Option | Effect |
| --- | --- |
| `loglevel=7` | All kernel messages on the screen |
| `amithlon.hold=600` | Keep the machine on and the log on screen after the emulator has ended |
| `amithlon.log=off` | No log file (if the log itself is suspected) |
| `amithlon.cd=none` / `drive` / `image` | No CD-ROM; only real drives; only `cd.iso` |
| `amithlon.cd_units=N` | N CD-ROM units, 1 to 8 (`CD0:` and up). Default: one per drive found at the start and one more, at least two |
| `amithlon.cd_commands=strict` | Only the few commands that reading a data CD takes reach the CD-ROM drive, as before 2026-10-12. Without it (or with `=all`) every command does, except a short list that could harm a drive ([below](#the-cd-rom-drive-does-not-do-what-a-program-asks)) |
| `amithlon.scale=fit` / `integer` / `stretch` | How an Amiga screen smaller than the monitor is shown. `fit` (default): enlarged to the monitor's height or width, shapes kept, pixel edges one monitor pixel soft where the factor is not whole. `integer`: by a whole factor only, nothing smoothed, black around it. `stretch`: over the whole monitor |
| `amithlon.mode=WxH` / `none` | The resolution that is added to the emulator's screen modes, with its whole fractions, in place of the monitor's own (not larger than the monitor); `none`: only the six the emulator has always had |
| `amithlon.display_cost` | Every ten seconds a `display:` line in the log: how long looking for changes and drawing them took, and the longest single frame |
| `amithlon.pool=64` | Smaller fast memory |
| `amithlon.sound=C` / `C,D` / `analog` / `usb` / `hdmi` / `digital` / `off` | Sound card C (and its output D) by the numbers in the log; or a kind of output to prefer; or no sound |
| `amithlon.volume=N` | Sound volume: 100 is the card's full volume (0 dB), each percent less half a decibel. The stick has 80 |
| `amithlon.sound_wait=N` | Seconds to wait for sound cards (default 8) |
| `amithlon.ip=A.B.C.D/N` | The Amiga's address and the length of its network part, e.g. `192.168.1.50/24`, without asking a DHCP server. Pick an address the router does not hand out. `amithlon.ip=off`: no address |
| `amithlon.gateway=A.B.C.D` | The router's address. Needed with `amithlon.ip=` to reach anything beyond the own network; with DHCP it replaces the server's |
| `amithlon.dns=A.B.C.D[,A.B.C.D]` | Name servers (usually the router's address again). Needed with `amithlon.ip=` to use names; with DHCP it replaces the server's |
| `amithlon.net_wait=N` | Seconds to wait for a link and a DHCP answer (default 60). The start of the Amiga does not wait for it. For a wireless network: how long until the Amiga is told to start its stack without it; the network is still joined when it comes |
| `amithlon.net_card=eth1` | The Amiga's network card is the one the kernel calls `eth1` instead of `eth0`: for a machine with two sockets whose cable is in the second (the log says "there is a second network card, eth1") |
| `amithlon.wifi=off` | Leave the wireless card alone, whatever `amithlon/wifi.txt` says |
| `firmware_class.path=/medium/amithlon/firmware` | On the stick's line already: where the kernel looks for the firmware files of wireless cards |
| `amithlon.touchpad=mouse` | Leave a touchpad the plain mouse it starts as: no `hid-multitouch`, none of this system's conversion of fingers |
| `amithlon.touchpad_speed=N` | Pointer speed of a touchpad in percent (default 100: 10 pointer steps for a millimetre) |
| `amithlon.touchpad_taps=off` | A tap on a touchpad is no click |
| `amithlon.power_button=off` | Ignore the power button |
| `amithlon.timezone=RULE` | The time zone of the Amiga's clock, as its rule (`CET-1CEST,M3.5.0,M10.5.0/3`); `UTC0` for none. `mkusb.py` puts the build machine's there ([above](#the-clock-is-wrong)) |
| `amithlon.rtc=local` | The PC's clock chip keeps local time, not UTC |
| `nosleep` | An option of the emulator itself: it never sleeps, and takes a whole processor whatever the Amiga does, as before 2026-10-13 |
| `amithlon.power_report=N` | Every N seconds, the lines on processor time and power ([above](#how-much-power-it-draws-the-session-lines-on-processors-and-power)) |
| `amithlon.pm=off` | No device is put to sleep by its driver while it is idle ([below](#power-management-on-or-off)) |
| `processor.max_cstate=1` | On the stick's line already: idle processors only halt. Taken off (`mkusb.py --deep-idle`), all but the emulator's may sleep deeply |
| `cpufreq.default_governor=powersave` | The processor chooses its speed with an eye on power. Default: `performance` |
| `i8042.reset=1`, `i8042.nomux=1`, `i8042.dumbkbd=1`, `i8042.nopnp=1`, `i8042.direct=1` | Options of Linux's driver for the PS/2 controller, for a laptop keyboard that gives no keys ([above](#a-laptops-own-keyboard-gives-no-keys)): reset and test the controller at the start; do not look for a multiplexer; never send the keyboard a command; take the controller's ports and interrupt from tradition, not from the firmware; no scan code translation in the controller |
| `amithlon.input=ps2 i8042.nokbd=1 i8042.noaux=1` | The emulator drives the PS/2 controller itself and Linux keeps away from it; nothing on USB is a keyboard or mouse then. The three belong together |
| `psmouse.proto=imps` | On the stick's line already: a PS/2 touchpad stays a wheel mouse. Taken off, Linux's driver puts a touchpad it recognises into its own mode |
| `amithlon_cpu=N` | Run the emulator on processor N |
| `amithlon.tsc_shift=1` | Show the emulator the time-stamp counter at half its rate even if it is not too fast for it (0: at its own rate, but through the same trap); `amithlon.tsc_trap=supervisor` has the supervisor answer the emulator's reads, not the kernel ([CPU_FREQUENCY_LIMIT](CPU_FREQUENCY_LIMIT.md)) |
| `nosmp` | One processor only |
| `intel_pstate=disable`, `amd_pstate=disable` | No frequency driver |
| `amithlon.medium_wait=N` | Seconds to wait for the stick |

## 11. The first real start: a Lenovo laptop, 2026-10-13

*(Real, all of it: what the owner reported, and what the log of that
start shows. The log is in git:
`evidence/real-hardware/001-lenovo-82xx-ryzen5-7530u/log.txt`, 6722 lines,
every kernel message included. One start of one machine; the stick was
built from the tree of 2026-10-12, before anything in this document that
is dated later.)*

**The machine.** A Lenovo laptop, product `82XX`, board `LNVNB161216`,
firmware L7CN23WW of 2024-09-10 (UEFI 2.7, Phoenix). AMD Ryzen 5 7530U,
12 logical processors, 14 GiB of memory usable. A 1920x1200 panel. Sound:
Realtek ALC257 on HD Audio, and the HDMI outputs of the graphics chip as
a second card. An NVMe disk, which was not touched. A MediaTek wireless
card (PCI `14c3:7961`) and no Ethernet socket. A PS/2 keyboard as far as
Linux is concerned, and a touchpad that is not a PS/2 device.

**What the owner saw.**

| | Result |
| --- | --- |
| Start | The stick started; the Workbench came up |
| Sound | "Perfect". MP3 playback, and several AVI videos playing at once, without slowing down |
| USB keyboard and mouse | "Perfect" |
| Screen modes | All that were offered work, 1024x768 in 32 bits among them |
| The Amiga's clock | Exact over five minutes, by stopwatch |
| The laptop's own keyboard | No keys arrived |
| The touchpad | Nothing |
| Network | None: there is no card the system could use |
| Power button | Nothing; the machine was switched off by holding it for ten seconds |

**What the log adds.**

- *Timing.* Linux started `/init` 0.26 s after it was started itself. The
  stick, a USB 2 device, was only readable after 3.2 s; the modules were
  loaded from 3.5 s on and the emulator started at 6.6 s.
- *Memory.* The pool of 256 MiB was allocated at its usual address,
  `0x10000000`; the first 16 MiB of the Amiga at physical `0x109000000`,
  above 4 GiB.
- *Display.* `display: the screen is 1920x1200 (1 video modes)`, the
  firmware's picture through `simpledrm`. The log has 20 screen modes
  being set, in 640x480, 800x600, 1152x864 and 1280x1024 and in 8, 16 and
  32 bits. The 1024x768 that the owner names is not among them.
- *Sound.* `soundinit` found both cards at once, chose `card 1 device 0`,
  "ALC257 Analog", because its speaker counts as connected, switched
  Master on (it was off, at 0) and set it to 74 of 87, which is -9.75 dB.
  The two last lines of the log, `ioctl: SNDCTL_DSP_SETTRIGGER: Broken
  pipe`, are the Amiga's sound driver's; nobody has looked at when they
  come.
- *The clock.* The firmware had left the time-stamp counters of the cores
  far out of step, and Linux gave the counter up as its own clock (`TSC
  synchronization [CPU#0 -> CPU#2]: Measured 3508140200 cycles TSC warp
  between CPUs, turning off TSC clock`; `amithlon_compat: ... time-stamp
  counter at 1996319 kHz, NOT synchronised between CPUs`). The emulator
  reads the counter itself and is kept on CPU 0, so it only ever sees one
  core's, and the Amiga's clock was right all the same. 1996 MHz is far
  below the 4.29 GHz limit; that remedy was not in play.
- *Keyboard.* `i8042: PNP: PS/2 Controller [PNP0303:KBD0] at 0x60,0x64 irq
  1`, `PS/2 appears to have AUX port disabled`, `input: AT Translated Set
  2 keyboard`, and at 6.5 s `amithlon_ps2: using AT Translated Set 2
  keyboard`. No error of the keyboard driver anywhere. The log has no line
  of the embedded controller's driver (`ACPI: EC:`), because that kernel
  did not have it. A USB hub with a keyboard and a wireless receiver was
  plugged in 215 s after the start and each of their seven input devices
  was taken by `amithlon_ps2` within a second.
- *Interrupt lines.* `ACPI: IRQ 10 override to edge(!), high(!)` and the
  same for IRQ 6: the two lines of this board's I2C controllers, one of
  which the touchpad should be on. No such line for IRQ 1, the
  keyboard's, which on an AMD processor of this kind the kernel takes as
  the firmware describes it.
- *Network.* `netinit: no network card`. With no card the Amiga's script
  did not even put the TCP/IP stack's programs on the Shell's path, so
  `ping` was "not available"; that is changed (section 7).
- *Not asked for, and harmless:* `GPT:Primary header thinks Alt. header is
  not at the end of the disk`, because the stick is larger than the image
  written to it. At 450 s the kernel enabled six PCI devices that have
  no Linux driver, with lines such as `memory region 0 stays at ... where
  the Amiga cannot reach it`: something on the Amiga looked at the PCI
  bus, which is what those lines are for ([PCI](PCI.md)).

**What was done about the four failures** is in section 7 (input,
switching off, network) and section 10 (what to look at). None of it has
been back on the laptop.

## 12. The second real start: the same laptop, 2026-10-13

*(Real: what the owner reported at the keyboard, and what the log shows.
The log is in git:
`evidence/real-hardware/002-lenovo-82xx-ryzen5-7530u/log.txt`, 18639
lines. One start, of the machine of section 11, with a stick built from
commit `6878140`: the first with the laptop fixes, the screen's own
resolution and the scaling. Nothing here was repeated.)*

| | Result | In the log |
| --- | --- | --- |
| The laptop's own keyboard | Works | `ACPI: EC: EC started`, which the first start's kernel did not have a driver for; the first key 300 s after the start, 40 key events by the end, 46 keyboard interrupts. Six interrupts and no key in the first 30 s, when only the USB keyboard was used |
| The touchpad | Works | `SYNA2BA6:00 06CB:CE78` on I2C behind `AMDI0010`, taken by `hid-multitouch` and by `amithlon_ps2` as a touch surface that is its own button; 19295 touch reports and 166 button events by the end |
| The wheel of a USB mouse | Works | |
| The screen's own resolution | `1920x1200` was chosen in the ScreenMode preferences and used | `supervisor: screen modes added to the emulator's: 1920x1200, 960x600`; `screen mode 1920x1200, 32 bits` |
| A USB network adapter, plugged in ten minutes after the start | Works: `ping amiga.com` answered | The adapter sold for the Nintendo Switch is an ASIX AX88179 (`0b95:1790`), driver `ax88179_178a`, `eth0` 617 s after the network stage first looked. DHCP from a real router after 5.5 s: 172.26.0.42/24, gateway and name server 172.26.0.1 |
| Switching off from the Amiga | `PowerOff` in a Shell switched the machine off | `supervisor: the Amiga asks for the PC to be switched off`, `session: switching off` |

What this start does not show: which of the changes made the keyboard
work (the embedded controller's driver is the only one that touches it,
and that it was the cause is an inference); the power button itself (the
kernel found it, `PNP0C0C:00`, but it was not pressed); the touchpad's
taps, two-finger gestures and palm rule one by one; anything about the
cost of the picture at 1920x1200. The laptop also has a touch screen
(`WACF2200:00 056A:52C6`, a Wacom device on I2C), which `amithlon_ps2`
attached to and which reported nothing; what touching it does is not
known. As at the first start, the firmware had left the time-stamp
counters of the cores out of step and the kernel stopped using them as
its clock.

## 13. Giving the Amiga a real disk

*(Everything here ran in QEMU, with virtual disks on SATA, NVMe and USB:
tests `realdisk` and `bigdisk`. **No real disk has been tried.** Section 5
says what the system guarantees and what it does not; read it first.)*

### What the emulator does with a disk

It was established by experiment, with the emulator's own log
(`console_level=9` on the options line shows its disk scan), and by
reading its code:

| What it is given | What AmigaOS gets |
| --- | --- |
| A disk with an Amiga partition table (RDB) | Its partitions, mounted at start under their names (`DH0:` ...); a name that exists already gets a number behind it (`DH2.1:`). A file system stored in the table is loaded and used *(ran)* |
| A PC disk with an MBR and a partition of type 0x76 | The partition as a disk of its own (unit 10 + the disk's unit), whose RDB is then read as above *(ran)*. The original's way of sharing a disk with Windows |
| A PC disk with a GPT | Nothing: the emulator sees the GPT's protective MBR, a partition of type EE, and ignores it *(ran)*. The disk is still a unit, and HDToolBox would write an RDB over the GPT |
| **A single partition, given as if it were a disk** | Whatever is in it, as above: an RDB inside a partition of a GPT disk is found and mounted *(test `realdisk`)*. **The recommended way to share a disk**, because the Amiga cannot reach the rest of it |
| An empty disk or partition | A unit that HDToolBox lists, to be partitioned *(ran: listed)* |
| A FAT volume | Nothing by itself (the emulator's own mounting of FAT partitions needs a patch and a setting that are not installed here). The volume made by `mkdisk.py --exchange` is mounted, as `PC0:` (section 14) |

Every disk given is an "IDE disk" to the emulator: `/dev/hda` is unit 0 of
`amithlon.device`, `/dev/hdb` unit 1, up to unit 7, in the order of the
items of `amithlon.disk=` *(test `realdisk`: units 0 to 2)*. The Amiga's
disk images are units 100 and 101, or 200 and 201, depending on the
machine's CD-ROM drive *(ran: both seen)*; nothing depends on those.

### Steps

1. **Find the name.** Start the stick once and look at `amithlon/log.txt`
   on it afterwards. Near the top:

   ```
   init: the disks of this machine. None is given to the Amiga unless amithlon.disk= names it:
   init:   nvme0n1: Samsung SSD 970 EVO 500GB, 465 GiB, serial=S466NX0K123456
   init:     nvme0n1p1: 260 MiB, partuuid=5e1c…, partlabel=EFI_system_partition
   init:     nvme0n1p3: 64 GiB, partuuid=9b0d1c2e-…, partlabel=Amiga
   init:   sda: ATA WDC WD5000, 465 GiB, serial=WD-WCC2E…
   ```

   On Linux, `lsblk -o NAME,SIZE,MODEL,SERIAL,PARTUUID,PARTLABEL` shows the
   same names.
2. **Decide what to give.**
   - *A partition of the PC's disk for a permanent Amiga installation.*
     Make the partition with the PC's own tools (GParted, Windows' disk
     management), leave it unformatted, and give it a GPT name if you
     like. If the space held something before, the partition still starts
     with that, and it will be refused as "data that is not recognised"
     (or as the file system it was): either wipe its beginning yourself or
     confirm with `amithlon.disk_overwrite=`.
   - *A whole spare SSD or disk.* If it is new or wiped, it is given as it
     is. If it still has a partition table, it takes the confirmation.
   - *An Amiga hard disk on a SATA port or a USB adapter.* It has an RDB
     and is given as it is. Give it with `:ro` the first time: nothing can
     be changed then, and you see that the right disk is meant and that its
     partitions come up.
3. **Put it on the options line**: on the stick, write into
   `amithlon/options.txt`, on a line of its own, for example

   ```
   amithlon.disk=partlabel=AMIGAXCHG,partuuid=9b0d1c2e-…
   ```

   (keep `partlabel=AMIGAXCHG`, the stick's exchange partition, if the
   line has it: the option is one list). Or build the stick with it:

   ```sh
   python3 mkusb.py --amiga-disk partuuid=9b0d1c2e-… [--amiga-disk-overwrite 9b0d1c2e-…]
   ```

   Up to eight items. `serial=` and `wwid=` name whole disks, `partuuid=`
   and `partlabel=` partitions; an underscore stands for a space; `:ro`
   behind an item gives it for reading only.
4. **Start, and read the log**: it says for each item what it is (kernel
   name, model, size), what it carries, and whether and as what it was
   given, or why not:

   ```
   init: amithlon.disk: partuuid=9b0d… is nvme0n1p3, a partition of nvme0n1 (Samsung SSD 970 EVO 500GB), 64 GiB
   init:   it carries nothing (its first 68 kB are zeros)
   init:   given to the Amiga as /dev/hdb, to read and to write
   ```

5. **Partition and format it on the Amiga**, once, with HDToolBox of
   AmigaOS 3.9 (`SYS:Tools/HDToolBox`; set its tool type
   `SCSI_DEVICE_NAME=amithlon.device`, or start it from a Shell as
   `HDToolBox amithlon.device`). It lists the disks given as "AMITHLON",
   address 0, 1, ... *(ran: an empty disk on NVMe and one with an RDB were
   listed with their sizes; partitioning with it was not run)*. For a disk
   or partition **above 4 GiB**, add the FastFileSystem to the disk in
   HDToolBox ("Add/Update file systems", `L:FastFileSystem`, version 45)
   and see the table below.

   The scripted way, for a disk you can write an image to: make the image
   with `mkdisk.py` (which partitions; it does not format) and copy it onto
   the disk or partition yourself, with the care of section 3:

   ```sh
   python3 mkdisk.py /tmp/amiga.hdf --size 61000 --parts DH2:8000,DH3
   sudo dd if=/tmp/amiga.hdf of=/dev/disk/by-partuuid/9b0d1c2e-… bs=4M conv=sparse,fsync status=progress
   ```

   (`--size` in MiB, not larger than the target.) No script of this
   project does that for you. Then on the Amiga: `format drive DH2: name
   Work quick ffs intl`.

### More than 4 GiB

*(Ran: a 12 GiB disk with partitions of 1 GiB at the start, 2 GiB from
4.6 GiB and 5.5 GiB from 6.6 GiB; 8 or 16 MiB files of numbered 512-byte
records written to each and copied between them, and every record looked
for in the image afterwards.)*

| File system of the partition | Result |
| --- | --- |
| FastFileSystem 45.9 (AmigaOS 3.9; on the CD's boot disk and on every disk `mkos39.py` makes) | **Correct.** Every record where it belongs, above 4 GiB; a file copied from one high partition to the other is intact; nothing below 4 GiB changed *(test `bigdisk`)* |
| FastFileSystem 40.1 (the Kickstart ROM) | **Destroys data, silently.** Format, copy and list report no error, `Info` shows the sizes; but everything written above 4 GiB is in the image 4 GiB lower, on top of other partitions *(ran)* |

Which one a partition gets is not written in the partition: the emulator
loads the file systems stored in the partition tables of the disks it
finds, and every FFS partition gets the newest one loaded. With a boot
disk from this project (`boot.hdf` from the CD, `os39.hdf`), that is 45.9
for every disk *(ran: a 12 GiB disk without a stored file system got
45.9)*. Without one, it is the ROM's. So:

- `mkdisk.py` stores 45.9 on every disk it makes that is larger than 4000
  MiB, and allows disks up to 2 TiB.
- On a disk partitioned with HDToolBox, add the file system to the disk
  as said above, and check with `version DH2: full` that it says 45.
- Not run: a partition in which data lies more than 4 GiB from the
  partition's own start (the 5.5 GiB partition was filled from its
  middle); a disk larger than 12 GiB; the limits of FFS itself.

### Not done

- **Starting from the machine's own disk** is done since 2026-12-29, for a
  whole disk: [HARDDISK_INSTALL](HARDDISK_INSTALL.md). Not beside another
  system on the same disk.
- **Plugging a disk in while the Amiga runs.** The emulator looks for
  disks when it starts and at an Amiga reset (*ran:* after a reset the
  disks given, one of them read-only, were found again as the same
  units); `/init` has run long before.
- **Disks with 4096-byte blocks**, card readers (no driver), a floppy.

## 14. Exchanging files with the Amiga

*(Ran in QEMU on both machines: tests `exchange` and `pcfiles`, each with a
text file with a long name and five megabytes of random bytes, there and
back, compared byte for byte. Not tried on a real stick, and not with
another operating system writing to it.)*

The PC that runs the Amiga runs nothing else, so files travel on the
stick: put them on it at another computer, start the Amiga. There are two
places on the stick, and each has its use.

### PC0:, the stick's second partition

A stick made by `mkusb.py` has a second partition, `AMIGAXCHG`, 1 GiB
unless `--exchange-size` says otherwise (0 for none). Other computers show
it as a second drive of the stick, a FAT32 volume. AmigaOS has it as the
drive `PC0:` with the volume name `AMIGAXCHG`, on the Workbench like any
disk, with long file names, **and nothing has to be installed for that**:
it is there on the CD's small Workbench too.

- At another computer: copy files to the drive `AMIGAXCHG`, eject the
  stick properly.
- On the Amiga: they are in `PC0:`. What the Amiga writes there is on the
  drive at the other computer.
- **Windows shows only `AMIGAXCHG`.** The first partition, `AMITHLON`,
  with the boot files, the logs and `amithlon\shared`, is the EFI system
  partition, to which Windows gives no drive letter (a tester's Windows,
  2026-10-18). Getting at it there takes `diskpart` in an administrator's
  command prompt (`list disk`, `select disk N`, `select partition 1`,
  `assign letter=Z`; afterwards `remove letter=Z`) and a copy from that
  prompt, since Explorer may refuse it. Windows before Windows 10 version
  1703 shows only the first partition of a USB stick, and so probably
  neither *(not tried)*. Linux shows both; macOS may need `diskutil
  mount` for the first *(not tried)*.
- Do not format `AMIGAXCHG` with another system: the Amiga would no longer
  see it (below, why). Deleting everything on it is fine.
- Switch the Amiga off with the power button or `PowerOff`, as always:
  what it wrote is on the stick within a second, but only an orderly end
  leaves nothing half done.

How it works: the Amiga cannot share the first partition, which Linux has
mounted, since two systems must not write one file system. So the second
partition is handed to the emulator as a disk of its own
(`amithlon.disk=partlabel=AMIGAXCHG` on the stick's options line; section
13). For the emulator to mount it by itself, the volume carries, in the
reserved sectors that FAT sets aside behind its first block and that no
system looks into, an Amiga partition table whose single partition is the
whole volume, and the FAT95 file system (2.17, by Torsten Jager, the one
on the original CD) stored in that table the way AmigaOS 3.9's own file
system is stored on an Amiga disk. The emulator finds the table, loads
FAT95 from it and mounts the partition as `PC0:`. `mkdisk.py`
(`fat_bridge`) writes those blocks; formatting the volume elsewhere removes
them.

The same volume can be made as a file for any other use:
`python3 mkdisk.py share.img --size 256 --exchange`. Written to a second
USB stick (by you, with `dd`), and that stick named with
`amithlon.disk=serial=…`, it is an exchange stick of its own. In QEMU,
`boot.py --exchange DIRECTORY` makes such a volume from a directory of the
host and brings the directory up to date when QEMU ends.

What is known of FAT95 here: reading and writing files of 5 MB, long
names, a directory made by the Amiga, on volumes of 70 to 130 MiB, with
`fsck.vfat` finding nothing wrong afterwards *(ran)*, and since
2026-10-24 on 1 GiB, the size `mkusb.py` gives the partition, both as
the stick's partition and as a disk of its own *(ran, in QEMU: the
`exchange` test)*. On a real stick the 256 MiB partition of the earlier
default was seen mounted and not written to. The Amithlon
update's `README.msdos` says of the version before this one that it "did
some nasty things to Windows2000 and/or WindowsXP partitions". It is a
file system of 2001: for files that matter, the second way is the safer
one, and keep nothing on `AMIGAXCHG` that exists nowhere else.

### PCGet, PCPut and PCDir, the directory amithlon/shared

After the setup CD's `install` (or by copying, below) three commands are
in `C:`. They work on one directory, `amithlon/shared` on the stick's
first partition (which Windows does not show without `diskpart`, above):

```
PCDir                              list it
PCGet "Some long name.lha"         fetch a file from it into the current directory
PCGet "Some long name.lha" RAM:x   ... under another name
PCPut Work:picture.iff             put a file there
PCPut Work:picture.iff "A better name.iff"
```

Here Linux reads and writes the file, with its own FAT file system, and
the Amiga only passes the bytes: no second file system is involved. A
name may contain `/` for a directory inside `shared` that exists already;
a name that leads out of it is refused. The commands need no special
stack; the return code is 20 on failure, with a line that says what
Linux answered.

How it works: `PCGet` and the others are 68k programs
(`runtime/amiga/pcfile.s`) that have the emulator load an x86 file,
`pcfile.elf` (`pcfile_x86.c`), as Amithlon's own `xcat` does, and call
its functions, which make Linux system calls. `/init` makes `/shared` a
link to the directory on the stick. Each run of a command leaves about
2 kB of Amiga memory in use until the next start (the loaded x86 file is
not given back; *ran*).

**For an Amiga disk that is installed already** (set up with an earlier
setup CD): start with the new setup CD in the drive (`boot.py --iso
build/setup.iso`, or `cd.iso` on the stick) and either run `execute
CD0:install` again, which is harmless, or copy only the new files:

```
copy CD0:C/PCGet CD0:C/PCPut CD0:C/PCDir C:
copy CD0:C/pcfile.elf C:AmithlonC
protect C:PCGet rwed
protect C:PCPut rwed
protect C:PCDir rwed
```

`PC0:` needs none of this, only a stick built with the new `mkusb.py`
(or the option and partition added to an old one, which amounts to
building a new one: the Amiga's disks are the files `boot.hdf` and
`work.hdf`, copy them over, or name them with `--disk` and `--image`).

### What was looked at and not built

- **A stick plugged in while the Amiga runs.** The emulator looks for
  disks when it starts. A drive that is always there and is backed by
  whatever stick is plugged in, with disk-change signalling as for a CD,
  would take a program on the Linux side that watches for sticks and a
  block device it can redirect; the kernel here has neither loop devices
  nor the device mapper. Not done.
- **The emulator's own FAT mounting** (`setconfig dosmount`, with
  `patch1_msdos.o`): it mounts the DOS partitions of an MBR disk, wants a
  patch that rewrites the emulator's disk device, and its readme warns of
  it. The partition table in the volume itself does the same without it.
- **CrossDOS** of AmigaOS (`L:CrossDOSFileSystem`, mount file `PC0` in
  `Storage/DOSDrivers`): made for FAT12 and FAT16 floppies and
  cartridges, where a volume of the size wanted here is FAT32. Not tried.
- **A handler that shows the shared directory as an AmigaDOS volume**:
  three commands are small, a handler is a file system of its own.

## 15. The keys for volume, brightness and keyboard light

*Since 2026-10-14. The volume keys ran in QEMU (test `keys`, on both
machines, with a PS/2 keyboard as a laptop has); everything else in this
section has not run anywhere, because a virtual machine has no backlight,
no keyboard light and no such keys besides the volume ones.*

### What the keys do

These keys mean nothing to the Amiga, and the emulator never got them.
Now `/hotkeys` acts on them, on the PC's side (how:
[ARCHITECTURE 3.5](ARCHITECTURE.md#35-keyboard-and-mouse)). They come from
any keyboard: the laptop's own, a USB keyboard with media keys (its
"Consumer Control" part), one plugged in later.

| Key | What happens |
| --- | --- |
| Volume up, down | The main volume of the sound card the Amiga plays on (Master, where the card has one; the one `amithlon.volume=` set) goes up or down 3 dB. Held down, it repeats. A press while the sound is muted switches it on again |
| Mute | The sound off; again, on |
| Brightness up, down | The screen's backlight, a twentieth of its range a press |
| Keyboard light on/off | Off, and back to the level it had (to full the first time) |
| Keyboard light up, down | An eighth of its range a press |

Nothing of these keys reaches the Amiga: a line typed around them in a
Shell arrives as typed *(ran it, test `keys`)*.

On the owner's machines, as far as reading the drivers goes *(read it;
none of it seen)*:

- **The Lenovo 82XX**: the volume keys (Fn+F1 to F3, or without Fn,
  as the firmware's setting has it) come from the laptop's own PS/2
  keyboard, as in the test. Brightness comes as a key from ACPI's video
  driver ("Video Bus" in the log). *(This paragraph as first written; the
  log answered it below, and since then the backlight is the AMD
  driver's: section 16.)* The backlight to set was that same
  driver's, `acpi_video0`, of kind "firmware", which existed only because
  the stick's command line had `acpi_backlight=video`: the kernel had no
  driver for the AMD graphics, and without one the kernel never registers
  ACPI's backlight by itself. Whether the firmware's way of setting the
  brightness works on this laptop was for the log to say. The keyboard
  light (Fn+Space) is switched by the laptop's firmware by itself; Linux
  is not told of a key, `ideapad-laptop` only shows the light as
  `platform::kbd_backlight`, and `/hotkeys` does nothing with it.
- **The MacBook Air 2015**: `hid-apple` makes Fn+F1/F2 brightness,
  Fn+F5/F6 keyboard light, Fn+F10 to F12 mute and volume. Without Fn, F1
  to F12 stay function keys, as the Amiga knows them
  (`hid_apple.fnmode=2` on the stick's line; `=1` turns that round). The
  keyboard light is the Apple SMC's, `smc::kbd_backlight`. A backlight for
  the screen is the open question: a MacBook Air's is normally set by the
  Intel graphics driver, which this kernel does not have, and whether
  ACPI's video driver or `apple_bl` can set it on this model is not known.
  If the log says "no screen backlight", the brightness keys do nothing on
  it, and nothing else is wrong.
- **The iMac 2013**: its keyboard (the Bluetooth one, which the Mac's
  firmware presents as the USB keyboard 05ac:820a) is not one that
  `hid-apple` knows, so F1 to F12 are function keys; a USB keyboard with
  volume keys works there.

If the brightness does not change on a machine and the log shows a
backlight of kind "firmware", put `acpi_backlight=vendor` (or, on a Mac
with two graphics chips, `acpi_backlight=apple_gmux`) at the end of the
options line with `e` in the boot menu: the last one counts. It is an
option of the kernel, so `amithlon/options.txt` cannot give it; for
good, build the stick with `mkusb.py --append acpi_backlight=vendor`.
Since 2026-10-14 the stick's line has no `acpi_backlight=` of its own
(section 16 says why), so a machine without a graphics driver here may
show no backlight at all where it showed `acpi_video0` before;
`acpi_backlight=video` at the end of the line brings that back, and the
entry "without the graphics card's own driver" has it. Not on a machine
with Intel graphics: there ACPI's device only exists once `i915` is
loaded (section 17), so that entry has no backlight there.

Without `amithlon.volume=` on the command line (the stick has 80), the
Amiga sets Master to full whenever its sound driver opens the card, over
whatever the keys set.

### What to look for in the log

Every line begins `hotkeys:`. At the start, what there is:

```
hotkeys: volume keys: card 1, Master Playback Volume 64 of 0..87 (-17.25 dB); sound on
hotkeys: at the start: screen backlight "acpi_video0", kind firmware, level 50 of 100
hotkeys: at the start: keyboard light "platform::kbd_backlight", level 0 of 2
```

or, where there is none:

```
hotkeys: at the start: no screen backlight that Linux can set: the brightness keys do nothing
hotkeys: at the start: no keyboard light that Linux can set
```

(the levels above are made up; the "none" lines are what QEMU gives).
Then one line for every press, with the device it came from and the new
level:

```
hotkeys: volume down (AT Translated Set 2 keyboard): Master Playback Volume 61 of 0..74 (-13.00 dB)
hotkeys: mute (AT Translated Set 2 keyboard): sound off (Master Playback Switch off)
hotkeys: brightness up (Video Bus): "acpi_video0" 55 of 100
hotkeys: keyboard light up (Apple Inc. Apple Internal Keyboard / Trackpad): "smc::kbd_backlight" 160 of 255
```

and a line for each failure: `could not set "..." to N (error E)`, `there
is no screen backlight to change`, `no sound card to change`. The
`session:` reports count the keys as well: `keys for volume, brightness,
keyboard light and pictures: N passed to /hotkeys, M lost`.

How to read it:

- **A key pressed and no `hotkeys:` line**: the key did not reach Linux as
  one of these keys. Look at the `session:` line of the keyboard
  (`... N key events`): if its count rose, Linux saw a key, but another one
  (the laptop may send a different code; its firmware's Fn lock may be the
  other way round). If even that did not rise, the key never reached
  Linux: on a Lenovo, brightness then needs ACPI's video driver to see
  the firmware's event, which `ACPI: Video Device [...]` in the kernel's
  part of the log says it found.
- **A line, and nothing changes on the screen**: the device took the value
  and the hardware ignored it. The firmware's backlight is the usual
  suspect; see `acpi_backlight=` above.
- **Each press two steps**: a driver acted on the key as well. For ACPI's
  video driver `/hotkeys` switches that off at its start (and says so if
  it cannot).
- **The brightness device appears after the start**: `the brightness keys
  now set "..."`. Drivers register late; it is looked for again at every
  key.

### What the owner's machines did, 2026-10-14

From the logs in `evidence/real-hardware/stick-2026-10-14c/` and
`stick-2026-10-14d/`, and what the owner saw:

- **Lenovo 82XX.** Volume and mute work (Fn+F1 to F3); the aeroplane key
  switches the Wi-Fi off and on, by `ideapad-laptop`'s radio switch.
  **Brightness does not work, by either of the firmware's ways.** With
  `acpi_backlight=video` the keys arrive from the Video Bus and
  `acpi_video0` is set from 99 down to 71 of 99; with
  `acpi_backlight=vendor` the backlight is `ideapad`'s, 0 to 11, and the
  keys move it from 0 to 5 and back. Both drivers take the values, and
  the screen stays as it was. On this laptop the panel's light is driven
  by the AMD graphics chip itself, which only a graphics driver (amdgpu)
  or a small driver for that one register could set; neither exists
  here. **The keyboard light**: `ideapad-laptop` registers
  `platform::kbd_backlight` (levels 0 and 1) because the firmware says it
  has one; no keyboard-light key reached Linux (in one start the keyboard
  sent an unknown code, `e00c`; which key sends it is not known), and the
  owner saw no light. Whether this model has a keyboard light is not sure: on Lenovos
  that have one, the firmware switches it by itself on Fn+Space, under
  any system.
- **MacBook Air 2015.** Volume and mute work. The brightness keys arrive,
  and there is no screen backlight Linux can set (as feared above: it
  needs the Intel graphics driver). The keyboard light keys set
  `smc::kbd_backlight` to 31 and 62 of 255; the owner saw no light. The
  trackpad works through `bcm5974` (thousands of touches and some 60
  clicks in the log).
- **iMac 2013.** Volume and mute work on a USB keyboard with those keys
  (a Microsoft Internet Keyboard Pro); its other media keys are left alone
  on purpose.
  **Two starts with USB DVD drives, 2026-10-15**
  (`evidence/real-hardware/stick-2026-10-15e/`). In the first
  (`005-...`) the drive was a TSSTcorp SE-S084C. Data CDs read at first.
  At 28.5 s the drive **reset itself** (`usb 1-1: USB disconnect`, and a
  moment later the same drive as a new USB device): it got too little
  power from the iMac's port. Linux found it again as `sg3`, but the
  bridge kept the vanished `sg1`, and every command failed from then on
  with error 19. The drive went and came back three more times (at 47,
  76 and 148 s; at 148 s it was a Slimtype eSAU108, put in by the owner),
  and the Amiga reset at 178 s could not open it at all (error 6). The
  owner also says that pulling a drive out and plugging it in again never
  worked. **Fixed** the same day: the bridge now answers "no disc" while
  the drive is gone, takes the same drive back (known by its USB serial
  number), or a newly plugged one after 5 s, and tells AmigaOS that the
  disc may have changed (the CD-ROM part of
  [10](#the-cd-rom-drive-does-not-do-what-a-program-asks), item 6; test
  `cdplug`). In the second start (`006-...`) the drive was the Slimtype
  eSAU108 on a Y cable into two ports, and it worked throughout: a data
  CD and a PC DVD read, and PLAY AUDIO reached the drive.
- **Dell Precision M4600** (Core i7 of 2011, Nvidia Quadro 1000M without a
  driver here, panel 1920x1080; log and photos in
  `evidence/real-hardware/stick-2026-10-14e/`). It started from
  `EFI/Linux/amithlon.efi`, at the panel's own resolution. That was
  the only menu entry its systemd-boot showed, on every start: the
  `.conf` entries never appeared (its FAT driver gives only 8.3 names, as
  far as can be told). Since 2026-10-15 every entry is in that one file,
  `EFI/Linux/AMITHLON.EFI` (section 2), which should show them all
  there; *not yet tried*. Brightness
  works: the firmware changes it by itself, and Linux has no backlight
  device and sees no key. Sound, the power button and the built-in
  Ethernet (`e1000e`) work; the cable, plugged in three minutes after the
  start, gave a link and an address three seconds later, and before that
  the PHY line said "nothing heard from the other end". The volume
  buttons gave nothing at all to Linux, not even an unknown code from the
  keyboard; `dell-wmi`, which reports the keys Dell's firmware sends as WMI
  events, is in the kernel since (not yet tried). A USB Ethernet adapter
  plugged in later became `eth1` and was not used: the Amiga has only the
  first card. The Wi-Fi card (Intel, `iwlwifi`) had no firmware, because
  that stick was made with `--wifi-firmware mt7921`. **Thin horizontal
  lines** of stray pixels appeared while videos played (ACTION, in colour
  on that 16-bit screen), and stayed on the still background; not seen on
  the other machines. Cause not known: the presenter draws from its own
  copy of each row and the video memory is ordinary memory, so the lines
  are either in the Amiga's own picture or come from the copy of
  `simpledrm` into the firmware's framebuffer on the Nvidia chip.
  **To find out which**, press Print Screen when the lines are on the
  screen, once or a few times, and bring the stick back: see the next
  part. **Second start, 2026-10-15** (stick with `amdgpu`, `dell-wmi` and
  the picture key; `stick-2026-10-15a/002-precision-m4600.txt`): **no
  lines** this time, with videos played again, so no picture was taken;
  what made them the first time is not known. The owner found no volume
  keys on this machine, and `dell-wmi` reported no event in the whole
  session. The Wi-Fi card (Intel AC 7260) now got its firmware
  (`7260-17.ucode`) and was left alone because the cable had a link; it is
  still to be tried without the cable. Its DVD writer (TSSTcorp
  TS-U633J) was the Amiga's CD-ROM drive. With an audio CD put in after
  seven minutes, the Workbench showed two icons, one of them the audio
  disc, and the log has the drive being read (READ CAPACITY, READ TOC,
  READ of block 16 to look for a file system) and then READ SUB-CHANNEL
  and PLAY AUDIO MSF from 00:02:00 to 59:54, the whole disc: a player
  told the drive to play. No command was held back and none failed.
  PlayCD said there was no CD drive; which program sent the play command
  is not in the log. A drive that plays by itself sends the sound to its
  own analog output, which in a laptop usually goes nowhere: for sound
  through the speakers a player has to read the tracks as data and play
  them through AHI.
  **Third start, 2026-10-15**, without the cable
  (`stick-2026-10-15a/003-precision-m4600-wifi.txt`): **no Wi-Fi.** The
  wired card had no link and was set aside after 5 s, and the wireless
  card became `eth0`, as meant. Then `wpa_supplicant` died at once,
  three times, with signal 4, and was not started again. The kernel's
  line says why: `trap invalid opcode` at 0x6be2f6. That instruction is
  `vpbroadcastd %xmm3,%ymm3`, which is AVX2, and this Core i7 (Sandy
  Bridge) has AVX but no AVX2. It was in glibc's `__tunables_init`, which
  runs before `main`: `wpa_supplicant` was linked with the build host's
  static glibc, and CachyOS builds that for processors of 2013 and later
  (x86-64-v3). The rest of the image is built here with `-nostdlib` for
  plain x86-64 and has no such code. **Fixed** the same day:
  `wifi-build/build.sh` now builds `wpa_supplicant` on musl, from pinned
  source, for any x86-64 processor, and the Wi-Fi tests run on a
  processor without AVX, where the old program fails the same way
  (ARCHITECTURE, the Wi-Fi part: "Its C library is musl").
  **Fourth start, 2026-10-15**, stick with that fix, without the cable
  (`stick-2026-10-15c/precision-m4600-wifi-cd.txt`): **Wi-Fi works.** The
  card joined the owner's 5 GHz WPA2 network and the Amiga had an address
  7.6 s after `netinit` began looking. **CD:** PlayCD found the drive when
  started from a Shell as `SYS:Utilities/PlayCD DOSDEV=CD0` (the owner
  says so: without the option it does not find Amithlon's drive by
  itself, and says to give DOSDEV, or DEVICE and UNIT); its Eject button opened the tray (START STOP
  UNIT); PAUSE and PLAY AUDIO reached the drive too, with no sound as
  expected (the drive's audio is not wired to the sound chip: the codec
  lists only microphone inputs). The AmigaOS 3.9 CD, a data disc, was
  read and worked; it showed two icons, one for the data and one for
  audio, and PlayCD listed one track of about 5 minutes. Only the first
  use of each command is logged, so what the disc's table of contents
  holds is not in the log.
- **Dell OptiPlex 3060** (desktop, Core i5-8400, 16 GiB, Intel UHD 630
  without a driver here, a 1920x1200 monitor; 2026-10-15, log in
  `evidence/real-hardware/stick-2026-10-15a/`). The first start of the
  stick with `amdgpu` and the picture key, and everything the owner tried
  worked: the power button, the monitor's own resolution (1920x1200 set
  in the Amiga's ScreenMode, the firmware's picture through `simpledrm`),
  the speed, sound (Realtek ALC3234: many videos played, the sound fine
  throughout, the owner says), the built-in Ethernet (`r8169`,
  an address by DHCP 2.9 s after it was up). Its DVD drive (HL-DT-ST
  DU90N) was found as the Amiga's CD-ROM drive, the first real optical
  drive behind the bridge; what the Amiga did with it is not in the log.
  Its idle processor package drew 4.3-4.4 W with the Workbench open: only
  the C1 sleep state, as `processor.max_cstate=1` on the stick's command
  line asks. The internal NVMe disk (with Windows) was listed and, as
  meant, not given to the Amiga. Neither the AMD driver (no AMD chip) nor
  `dell-wmi` (no keys of the machine's own) had anything to do.

### A picture of the screen: Print Screen

*Since 2026-10-14. Ran in QEMU (tests `picture` and `picturedeep`, both
machines, PS/2 keyboard, the Workbench in 8, 16 and 32 bits); not yet
on a real machine.*

Print Screen saves a picture of the screen on the stick, in
`amithlon/pictures`. On an Apple keyboard that has F13 (the large
aluminium ones), F13 does the same. The Amiga does not get either key; it
never did anything with Print Screen anyway (the emulator's key table has
no Amiga key for it). A Mac's own keyboard, a MacBook's, has neither key,
and there is no other way yet (a small Amiga Shell command could be one;
see [TODO](TODO.md)). The key does nothing when the emulator reads the
keyboard itself (`amithlon.input=ps2`, the menu entries for a dead
keyboard).

Each press saves two files, numbered on from the highest number there:

| File | What it is |
| --- | --- |
| `001-amiga.png` | The Amiga's own picture: its video memory, at the Amiga's resolution (640x480, or 1920x1080 on a screen mode of the panel's size), turned into 24-bit colour and nothing else |
| `001-screen.png` | What was put on the screen: the surface the presenter drew, at the monitor's resolution (1920x1080 on the Dell), with the Amiga's picture enlarged into it as it was shown |

Both are exact, lossless pictures of the pixels; any program that shows
PNG files opens them. How to read them, for the Dell's lines or any other
fault in the picture:

- **The fault is in both**: the Amiga drew it. It is in the emulator's
  video memory: the Amiga's program, its graphics driver or the
  emulator.
- **Only in `-screen.png`**: the presenter drew it, when it copied or
  enlarged the picture (`userspace/supervisor/presenter.h`).
- **In neither**, but on the screen: it comes from after us, from
  `simpledrm`'s copy into the firmware's framebuffer, or from the
  graphics chip and the firmware's framebuffer itself.

A picture of a moving video is the moment of the press; the two files are
taken a few milliseconds apart, so the video's own picture may differ a
little between them. Lines that stay on the still background are the ones
to compare.

In the log, one line for each press:

```
hotkeys: Print Screen (AT Translated Set 2 keyboard): a picture of the screen is being saved
display: picture 001 in amithlon/pictures: 001-amiga.png, the Amiga's 640x480 in 8 bits, 45 kB; 001-screen.png, the screen's 1280x1024, 85 kB; 243 ms, the picture stood still 2 ms
```

(from the test). It names both files, the Amiga's screen mode, the
screen's size, how long saving took and how long the picture on the screen
stood still for it. If the stick is full or cannot be written to, the
line says `not written (error 28, the medium is full)` or `(error 30, the
medium is read-only)` instead of the size, and the session goes on. A
press while the last picture is still being written is left out, with a
line saying so. No `hotkeys:` line at all means the key did not reach
Linux as Print Screen; the keyboard's `session:` line counts what it
sent, as for the other keys above.

### Also new in the kernel for the owner's other machines

- **The MacBook Air's trackpad** (and that of the MacBook Pro of 2013 to
  2015): the driver `bcm5974`, built in, takes it; the log should show
  `amithlon_ps2: using bcm5974 (USB; a touch surface ...)`, and the
  trackpad then works like the touchpads of section 10, pad click
  included. The driver does not give the pad's size, so it is taken to be
  100 mm wide; if the pointer is too slow or fast,
  `amithlon.touchpad_speed=N`. *(read it; not run: QEMU has no such
  device)*
- **The iMac's Ethernet** (Broadcom BCM57766, PCI 14e4:1686): the driver
  `tg3`, built in. When the interface comes up it asks for a small
  firmware file, `tigon/tg357766.bin`, which is not on the stick; the
  driver says so in the log and works without it, with its energy saving
  off. *(read it in `tg3.c`.)* On the owner's iMac (2026-10-14) the
  driver found the card and wrote no such line, and the card got no link
  (see [No network](#no-network), item 3).
- `amithlon_ps2: not using applesmc (...)`: the Mac's motion sensor, which
  is an input device too, is left alone on purpose.

## 16. The AMD graphics driver

**On the Lenovo, 2026-10-15** (log in
`evidence/real-hardware/stick-2026-10-15b/lenovo-amdgpu.txt`): it works.
The chip (1002:15e7) got `amdgpu`, which had the screen 1.4 s after
loading began; the picture was the panel's own 1920x1200 over `eDP`, and
the owner says it looks perfect and kept up. The brightness keys moved
`amdgpu_bl1` (kind raw) one twentieth of its range a press, from 15 up to
65535 and back, and the panel followed: the first real machine where the
brightness keys work through Linux. Sound, the volume keys and the Wi-Fi
(MediaTek `mt7921e`, an address 18.6 s after the start) worked in the same
start. The processor package drew 1.2 W at the end, the whole laptop 8.4 W
from its battery. No error from the driver in the log.

*Since 2026-10-14. Until the Lenovo, not run on any real machine. In QEMU, which has no AMD
graphics chip, only this ran: the driver and its ten helper modules load
without harm when forced with `amithlon.display=amdgpu` (test `boot` on
both machines with that option: "amdgpu loaded (11 modules, 1769 ms), but
there is no AMD graphics chip for it", then `bochs` or `simpledrm` as
before), and without that option the check for an AMD chip finds none and
loads nothing. The whole run on the hw machine passed but for `laptop`
(`usb` and `os39` skipped, the three wireless tests first skipped for want
of the test image and then passed with it); on the pc machine `boot`,
`cd`, `laptop`, `display`, `native`, `sound`, `net`, `static`, `keys`,
`power`, `reset` and `log` passed and `typing` failed. `laptop` and
`typing` lost one to three typed characters at a host load of 25 to 35,
the failure section 6 describes for a busy host; run again with the image
from before this change (the main tree's kernel and initramfs), both
failed the same way, so it is not this change. The stick was built and
its `amithlon/firmware/amdgpu/` listed (699 files). Everything else here
is read from the driver's source in Linux 7.2.7.*

**Why.** The Lenovo's brightness keys reached Linux and set ACPI's and
Lenovo's backlight devices, and the panel did not change (section 15): its
light is driven by the graphics chip. Only the chip's own driver, `amdgpu`,
has a backlight device that drives it: `amdgpu_bl0` or `amdgpu_bl1`, of the
kind "raw", which `/hotkeys` now takes before any other. The driver also
reads the panel's own modes from the panel.

**What happens at the start.** `/coreinit` lists the display controllers
on the PCI bus and takes the one the firmware's picture is on (its
`boot_vga` is 1; section 17 says more). If that one is AMD's (vendor
`0x1002`), and the stick has `amithlon/firmware/amdgpu/`, it loads
`amdgpu` and the modules it needs and waits up to 15 seconds for the
screen of that chip. (Until 2026-10-15 any AMD chip was enough, also a
second one beside an Intel chip that has the panel.) The driver reads the
chip's firmware files from the stick, takes the screen over from the
firmware's picture (the screen goes dark for a moment) and shows the text
console again in the panel's resolution. The Amiga's picture then goes to
the panel's own mode, enlarged as before (`amithlon.scale`). Lines to look
for in `log.txt`:

```
coreinit: graphics chip 1002:15e7 at 0000:04:00.0, the one the firmware's picture is on (boot_vga 1)
coreinit: AMD graphics chip 1002:15e7: loading its driver, amdgpu
coreinit: amdgpu has the screen, card1, 2400 ms after the start of loading (11 modules; parameters dcdebugmask=0x410)
coreinit: graphics driver amdgpu and Amithlon kernel interface loaded; input through the Linux input layer
display: the screen is 1920x1200 (amdgpu, eDP, 9 video modes); Amiga screens up to that size, ...
hotkeys: at the start: screen backlight "amdgpu_bl1", kind raw, level 200 of 255
hotkeys: brightness up (Video Bus): "amdgpu_bl1" 213 of 255
```

(the first line is new since 2026-10-15 and the second has lost the
address; the times, the levels and the number of modes are made up;
1002:15e7 is what the 7530U's graphics reported, *real*; and
which `amdgpu_blN` it gets follows the card's number). The kernel's own
lines begin `amdgpu 0000:04:00.0:`
or `[drm]`; with `loglevel=4` only warnings and errors reach the screen,
and all of them reach `log.txt`.

**If the screen goes black and stays black,** or the picture stops
changing, start the menu entry "without the graphics card's own driver"
(`amithlon.display=firmware acpi_backlight=video`): everything as before
this driver, the brightness keys on ACPI's device again. Then send that
first start's `log.txt` (in `amithlon/logs` once a later start has
replaced it). What to look for in it:

- `coreinit: amdgpu has shown no screen ... after it was loaded`: the
  driver gave up. Its reason is in the kernel's lines with `amdgpu`, most
  likely `Direct firmware load for amdgpu/... failed`: a file that is not
  on the stick. If the firmware's picture was gone by then, the machine
  powers off with a message naming the entry above.
- `amdgpu found no monitor on its chip; the screen stays the firmware's`:
  the driver did not see the panel or monitor. Nothing is lost but the
  backlight.
- `graphics chip 1002:... at ..., not the one the firmware's picture is
  on`: a second chip; `amdgpu` is not loaded for it.
- `could not load /gpu/...`: a module did not load (error 2: missing, 8:
  not for this kernel).
- `but amdgpu's firmware is not on the boot medium`: the stick was made
  with `--amdgpu-firmware none` or without `/usr/lib/firmware/amdgpu` on
  the build host; the screen stays the firmware's.
- A picture that comes and then freezes while the Amiga goes on (the
  pointer stops, sound goes on): what panel self refresh would do. The
  driver is told not to use it (`dcdebugmask=0x410`, which also switches
  off panel replay on newer chips); if it happens anyway, that is the
  first thing to look at. `amdgpu.NAME=VALUE` at the end of the options
  line is passed on to the driver, after that one.

**The brightness.** The stick's line no longer has `acpi_backlight=video`.
With it, `amdgpu` would not register its backlight at all and would leave
the panel to ACPI's device, which is the one that did nothing on the
Lenovo. Without it the kernel decides (read in
`drivers/acpi/video_detect.c`): when `amdgpu` says it has a backlight of
its own, it gets it on every machine whose firmware is written for
Windows 8 or later, which is every laptop since about 2012; on an older
one ACPI's device is registered instead, as `amdgpu` itself asks for. The
price: on a machine without a graphics driver here (Intel, older AMD),
ACPI's device is no longer registered at all, because the kernel waits for
a graphics driver to ask for it. On the owner's two Macs there was none
anyway. `acpi_backlight=video` at the end of the options line brings it
back. The brightness keys still arrive from ACPI's video driver ("Video
Bus"), which reports them whatever backlight is used. If each press makes
two steps, perhaps the firmware also tells the driver itself, through
AMD's own ACPI interface ("ATIF"), which `amdgpu` answers by changing the
brightness (*assumed*, not read through); the levels in the log would then
jump by more than a twentieth.

**What it costs.** The kernel image grows by 4 KB (the display core is in
the module; built in are only small libraries it selects, and the HD Audio
driver's support for talking to the graphics driver about HDMI sound).
The initramfs grows by 4.9 MB, to 16.1 MB, and the modules take 21.7 MB of
memory unpacked, on every machine, AMD or not. The firmware is all of
`amdgpu/` from the build host, 699 files, 37.7 MB on the stick
(`--amdgpu-firmware none` leaves it out): the driver names 636 files in
its module information, 37 of which this host does not have, and decides
which ones a chip needs while it starts, so a selection could leave a
machine without a picture. The chip of the Lenovo ("green_sardine",
display core DCN 2.1) needs 11 of them.

**Not done:** AMD chips
before 2014 (SI and CIK, which this kernel leaves out; they keep the
firmware's picture), more than one monitor, and sound over HDMI through
`amdgpu`, which may now work and has not been tried. Intel's driver is
section 17.

## 17. The Intel graphics driver

*Since 2026-10-15. Not run on any real machine. QEMU has no Intel
graphics chip, and the host that built it has none to pass on. In QEMU
only this ran: forced with `amithlon.display=i915`, the driver and its
five helpers load without harm and the system goes on as before (test
`boot` on both machines: "i915 loaded (6 modules, 314 ms), but there is
no Intel graphics chip for it", then `simpledrm` or `bochs`); forced
`amdgpu` still does the same; without the option nothing is loaded,
since QEMU's card (1234:1111) is neither AMD's nor Intel's. On hw `boot`,
`keys`, `native`, `picture` and `log` passed, on pc `boot`, `display`,
`native`, `keys`, `picture` and `log`. The log shows
`snd_hda_core.gpu_bind=0` at the head of `Kernel command line:`, and the
sound tests (`keys`) found the sound card as before. The stick was built
and its `amithlon/firmware/i915/` listed (18 files). Everything else here is read from the driver's
source in Linux 7.2.7 and from the owner's logs of 2026-10-14 and 15.*

**Why.** The same as for AMD (section 16), for the owner's four Intel
machines. With the firmware's picture (`simpledrm`) there is one mode and
no backlight that Linux can set: the MacBook Air's brightness keys did
nothing. Linux's driver for Intel graphics, `i915`, knows the panel's
modes and gives a laptop's panel its backlight. It drives Intel graphics
from 2004 to 2024 (up to Meteor Lake and Arrow Lake). Newer chips (Lunar
Lake on) need Intel's other driver, `xe`, which is not here; they keep
the firmware's picture.

**Which chip gets it.** Only the one the firmware's picture is on: the PCI
display controller whose `boot_vga` is 1. The kernel's VGA arbiter gives
that to the device whose memory holds the firmware's picture, and only
failing that to the one that answers at the old VGA addresses
(`drivers/pci/vgaarb.c`). So on a laptop with two chips the driver goes
to the one that has the panel, and never to the other. The same rule now
holds for `amdgpu`. A chip without `boot_vga` (a display controller that is
not VGA-compatible) is taken only if it is the only one.

**What happens at the start.** As for AMD: `/coreinit` loads `i915` and
its helper modules (`/gpu/i915`), waits up to 15 seconds for the card of
that chip, and the driver takes the screen over from the firmware's
picture (dark for a moment). `i915` needs no firmware for a picture. From
Skylake (2015) on it loads a small program for the display's power saving
states (DMC); the stick has all that `i915.ko` names, 18 files of 140 KB
together (the Coffee Lake of the OptiPlex takes `kbl_dmc_ver1_04.bin`).
The driver's firmware for the GPU's engines (GuC, HuC, GSC) is for
drawing and video, which nothing here does, and is not on the stick; the
chips that cannot start their engines without it (Alder Lake P on) say
so and show the picture all the same. Without the right DMC file
the driver says so and keeps the display fully powered, which costs a
little power and nothing else. The driver keeps its own settings for
panel self refresh: unlike `amdgpu` it takes the presenter's report of
what changed on the screen (`DRM_IOCTL_MODE_DIRTYFB`), so a panel that
refreshes itself is told to take the new picture. `i915.NAME=VALUE` at
the end of the options line is passed on to the driver.

**The sound.** The driver comes with HD Audio's link to it, which cannot
be left out. With that link the HD Audio controller of an Intel chipset
from Skylake on (the OptiPlex's) would wait for `i915` before starting at
all, its analogue sound too, and here the sound starts before the
graphics driver, or without it with the entry "without the graphics
card's own driver". The kernel therefore has
`snd_hda_core.gpu_bind=0` built into its command line, in front of the
boot loader's: the sound starts as before, without sound over HDMI. It
shows at the start of the log's `Kernel command line:` (not in the
earlier `Command line:`, which is the boot loader's). `snd_hda_core.gpu_bind=1`
at the end of the options line would undo it, and then the OptiPlex
would probably have no sound until `i915` is loaded.

**The brightness.** Which backlight device appears is the kernel's choice
(`drivers/acpi/video_detect.c`). On a machine with Intel graphics ACPI's
video driver does not start at all until `i915` starts it
(`intel_opregion_present()` in `drivers/acpi/acpi_video.c`): that is why
the Macs and the Dell had no backlight device, even with
`acpi_backlight=video` on the line. With `i915` loaded there should be
one: `intel_backlight` (kind raw, the chip's own) or `acpi_video0` (kind
firmware, ACPI's), whichever the kernel picks. If the log shows one that
does not change the screen, put `acpi_backlight=native` (for
`intel_backlight`) or `acpi_backlight=video` (for ACPI's) at the end of
the options line. `apple_bl` and `apple-gmux` play no part on these Macs:
`apple_bl` is for Macs of 2008 to 2010 with an ACPI device the Macs here
do not have, and `apple-gmux` is for MacBook Pros with two graphics
chips; neither appeared in any of their logs.

**What to look for on each machine.** In every case `log.txt` should have,
after the soundinit lines:

```
coreinit: graphics chip 8086:1626 at 0000:00:02.0, the one the firmware's picture is on (boot_vga 1)
coreinit: Intel graphics chip 8086:1626: loading its driver, i915
coreinit: i915's firmware for the power saving states of the display (i915/) is on the boot medium
coreinit: i915 has the screen, card1, 900 ms after the start of loading (6 modules; parameters none)
coreinit: graphics driver i915 and Amithlon kernel interface loaded; input through the Linux input layer
display: the screen is 1366x768 (i915, eDP, 4 video modes); Amiga screens up to that size, ...
hotkeys: at the start: screen backlight "intel_backlight", kind raw, level 900 of 1388
```

(the times, the levels and the number of modes are made up). The
kernel's own lines begin `i915 0000:00:02.0:` or `[drm]`, among them
`[drm] Initialized i915 ... for 0000:00:02.0 on minor 1`.

- **MacBook Air 2015** (MacBookAir7,1, 8086:1626, Broadwell HD 6000,
  panel 1366x768). The Intel chip is the only one and `boot_vga` 1 in its
  log. Look for: the display line with `1366x768 (i915, eDP, ...)`, and
  the hotkeys line naming a backlight. The kernel lists only
  MacBookAir7,2 by name (for `intel_backlight`); the 7,1 should come to
  the same, since its ACPI tables gave no ACPI backlight before, but
  that is *assumed*. Then Fn+F1 and Fn+F2: `hotkeys: brightness up (...)`
  lines with the level changing, and the panel following. Broadwell has
  no DMC, so no firmware line from the driver. The stick's normal entries
  have no `acpi_backlight=`: right for this.
- **iMac 2013** (iMac14,1, 8086:0d22, Haswell Iris Pro 5200, panel
  1920x1080). The display line should say `DisplayPort`, not `eDP`:
  Apple connects the iMac's panel as a plain DisplayPort monitor, and so
  `i915` makes no backlight of its own for it. The kernel names this
  model for ACPI's backlight instead (`video_detect.c`), so the hotkeys
  line should name `acpi_video0`, kind firmware. The brightness keys of
  an Apple USB keyboard (Fn+F1, F2) then set it. No DMC on Haswell.
- **Dell OptiPlex 3060** (8086:3e92, Coffee Lake UHD 630, a 1920x1200
  monitor). A desktop: no backlight, and none is expected. Look for
  `1920x1200 (i915, DisplayPort, ...)` or `HDMI-A`, the monitor's list of
  modes in place of one, and the driver's line
  `Finished loading DMC firmware i915/kbl_dmc_ver1_04.bin`. And the sound:
  the `soundinit:` lines should be as before (its HD Audio controller is
  the one that would wait for `i915`). If the sound has gone, that is
  the first thing to report.
- **Dell Precision M4600** (8086:0126, Sandy Bridge HD 3000, and an Nvidia
  Quadro 1000M, 10de:0dda). Two chips; the log should list both, the
  Intel chip as the one the firmware's picture is on. In all three of its
  logs the kernel chose the Intel chip, and the Nvidia chip, which comes
  later on the bus, did not take that over, as it would have if the
  firmware's picture had been in its memory. So the panel is on the Intel
  chip (the laptop's Optimus setting), and `i915` is loaded for it; it
  would not be if the Nvidia chip had the picture. Look for
  `1920x1080 (i915, LVDS, ...)` and a backlight: on a machine of 2011
  most likely `acpi_video0` (kind firmware), *assumed*. No DMC on Sandy
  Bridge. If the screen goes black here, the entry without the driver
  gives the picture back; send that first start's log.

  **Result (2026-10-15, two starts, `stick-2026-10-15f`).** It works.
  `i915` found the Sandy Bridge chip and had the screen 1.3 s after
  loading began: `the screen is 1920x1080 (i915, LVDS, 2 video modes)`.
  The second start ran the Workbench at 1920x1080 in 16 bits. i915 skipped
  its own `intel_backlight` (`Skipping intel_backlight registration`)
  because ACPI's video driver had started. That gave two firmware
  backlights, `acpi_video1` and `acpi_video0`, both at 15 of 15. The
  brightness keys came as Video Bus events and set `acpi_video1`, one
  step a press from 15 down to 5 and back. The owner: "intel driver seems
  to be working fine. Screen brightness works." So the panel follows
  `acpi_video1`, not `acpi_video0` as assumed. Wi-Fi took its address by
  DHCP in 4.5 s on both starts.

**If the screen goes black and stays black,** start the entry "without
the graphics card's own driver" (`amithlon.display=firmware`), as in
section 16, and send the first start's `log.txt`. What to look for in it:
`i915 has shown no screen for ... after it was loaded` (the driver gave
up: its reason is in the kernel's lines with `i915`), `i915 found no
monitor on its chip` (it saw no panel; the firmware's picture stays), or
`could not load /gpu/...`. A picture that freezes while the Amiga goes
on would be panel self refresh after all: try `i915.enable_psr=0` at the
end of the options line. With that entry the brightness keys do nothing
on an Intel machine (ACPI's backlight needs `i915`).

**What it costs.** The kernel image grows by 16 KB, to 7.19 MB (`i915` is a
module; built in are a few small things it selects: the relay files of
its error log, the MIPI DSI panel helpers, the frame buffer helpers for
memory behind the PCI bus, and HD Audio's link to it). The initramfs
grows by 1.7 MB, to 17.3 MB, on every machine: `i915.ko` and
`intel-gtt.ko`, 7.1 MB unpacked; its other helpers are those of `amdgpu`
and are in the image once. The firmware is 18 files, 140 KB, on the
stick. `GPU_DRIVERS=amdgpu make initramfs` leaves `i915` out.

**Not done:** `xe` (Lunar Lake and later), more than one
monitor, and sound over HDMI from an Intel chip (switched off, above).

## 18. A Mac with Apple's T2 chip: MacBook Pro 2019, 2026-10-15

A MacBook Pro 16-inch of 2019 (`MacBookPro16,1`, firmware 2103.160.2,
Core i9 with 16 threads, AMD Radeon Pro 5300M/5500M `1002:7340` and
Intel UHD 630 `8086:3e9b`), connected to a Satechi USB-C dock (VIA Labs
hubs and a DisplayLink "Hybrid Dock 1229", `17e9:6000`). The owner
expected little: "a notoriously shitty computer to work with Linux".
Log: `stick-2026-10-15g/001-macbookpro-2019.txt`.

**What worked.**
- It started from the stick, through the dock.
- `amdgpu` had the screen 3.4 s after loading began (the Radeon is the
  chip the firmware's picture is on; the Intel chip was left alone):
  `3072x1920 (amdgpu, eDP, 12 video modes)`. ScreenMode offered
  3072x1920, 1536x960, 1024x640 and 768x480, and the Workbench ran at
  3072x1920 in 8, 16 and 32 bits. The owner: "native resolutions
  available and working even the highest jaw-dropping native resolution
  that makes AmigaOS UI controls look microscopic".
- The power button switched it off in good order.
- A USB keyboard and a Logitech receiver plugged into the dock while the
  Amiga ran were taken at once (48 keys and 4658 mouse movements counted).
- A backlight was found: `gmux_backlight`, Apple's graphics switcher,
  kind platform. No key reached it (below).
- The package drew 8.4 W on average in the report at five minutes.

**What did not, and why.**
- **The start took two minutes.** The kernel's `applesmc` driver (Apple's
  System Management Controller, built into the kernel for the keyboard
  light of older Macs) waited from 4.9 s to 57.5 s and again to 115.2 s,
  then gave up (`applesmc: driver init failed (ret=-5)`). On a T2 Mac the
  SMC is behind the T2 and does not answer at the old I/O ports, and
  every key it tries ends in a time-out. Nothing else is slow: from
  115 s on the start was as on any machine. The owner took it for a
  crash and nearly switched the machine off. **Fixed the same day:**
  `applesmc` is now a module. `coreinit` does not load it when the T2's
  bridge (`106b:1801`) is on the PCI bus, and logs `a Mac with Apple's T2
  chip: applesmc is not loaded`. Elsewhere it loads it in a process of
  its own, started before the graphics driver, so that a controller that
  answers badly cannot hold the start up either. On a Mac whose
  controller answers, the driver is ready in a fifth of a second (the
  MacBook Air, 2026-10-14), well before `/hotkeys` looks for the keyboard
  light. Test `macsmc`: QEMU poses as a Mac with its own model of the
  controller, which knows only a few keys and keeps the driver waiting
  for 25 s and more; the Workbench is there at 14 s all the same.
- **Switching off.** It went dark, but the owner was not sure it was
  really off. The log ends with `session: switching off`, the last line
  before the firmware is asked to cut the power, so it cannot tell. T2
  Macs under Linux are known to leave the T2 running at times. Open: what
  stayed lit (Touch Bar, fans), and whether a short press of the button
  started it again.
- **Keyboard, trackpad and Touch Bar of the machine itself.** On T2 Macs
  these are USB devices of the T2, reached only through `apple-bce`, a
  driver that is not part of Linux (the t2linux project keeps it). The
  Touch Bar holds the brightness and volume keys, so these did nothing
  either. Not fixable without that driver.
- **Speakers.** They are behind the T2 too. The sound went to the dock's
  own USB audio, the only device with an output besides HDMI: card 0,
  "DisplayLink Hybrid Dock 1229", which plays at 48000 Hz only. Not
  tried.
- **Wi-Fi.** A Broadcom BCM4364 (`14e4:4464`). Linux's `brcmfmac` knows
  it, but the firmware must be taken from macOS, and the driver is not
  in the image (section 9): `netinit: no network card yet`.
- **The dock's network socket.** Nothing on the dock became a network
  card: the log has no Ethernet device on it at all, only the hubs, the
  DisplayLink device (whose sound was used), and USB "Billboard"
  devices. The owner has never had it working under Linux either.

## 19. A tester's laptop: ASUS TUF Dash F15, 2026-10-18

The first machine of a tester rather than the owner, with the tester
image (`mkusb.py --disk disk/os39-ready.hdf --iso build/setup.iso`): an
ASUS TUF Dash F15 FX517ZM (firmware FX517ZM.319 of 2023, Core i7-12650H
with 16 threads, 32 GB, Intel graphics on the panel and an Nvidia
GeForce beside it, Intel Wi-Fi 6 `8086:51f0`). Ten starts,
the longest 10.5 minutes. The logs are not in the repository: they carry
the serial numbers of the tester's disks.

**What worked.**
- The screen: `1920x1080 (i915, eDP, 2 video modes)`. The tester went
  through 640x480, 1280x1024 and 1920x1080 in 8 and 32 bits.
- The keyboard, the touchpad (I2C, `ASUP1205`) and a USB mouse, also when
  the mouse's receiver was plugged in while the Amiga ran. The volume and
  brightness keys (`intel_backlight`).
- Sound, through the speakers (the tester, asked). Not through the HD
  Audio controller, which found no codec (`snd_hda_intel 0000:00:1f.3: no
  codecs found!`), but through an ASUS USB chip, `0b05:6206`, "C-Media(R)
  Audio", on an internal USB port: on this laptop that chip drives the
  speakers. A few `SNDCTL_DSP_SETTRIGGER: Broken pipe` lines in two
  starts, as on the Lenovo.
- The CD image as `CD0:`, `AMIGAXCHG` as `PC0:`, the Amiga's restart
  twice. The two NVMe disks were listed and not given to the Amiga.
- xSysInfo: 1,298,952 Dhrystones, 7393 MIPS, 138 MFLOPS. Its memory
  speeds, 4295 MB/s for chip, fast and ROM alike, are 2^32 bytes a second:
  the copy took less time than its timer can measure.

**What did not.**
- **The power button.** Eight starts ended with the button held down,
  because a short press did nothing: no "was pressed" line, though the
  log went on for minutes after. Section 7 has the cause and the fix of
  2026-10-19 (`intel-hid`, `intel-vbtn`, the power key in
  `amithlon_ps2`). **With it the button works** (the tester, the same
  day): `intel-hid INTC1070:00: platform supports 5 button array`,
  `/session` listed `PNP0C0C:00, INTC1070:00`, and a short press came as
  `amithlon_ps2: power key from Intel HID 5 button array` (twice, 84 ms
  apart: the second changed nothing), then `switching off`. So the
  inference was right: this laptop never presses the ACPI button.
- `i915/adlp_guc_70.bin` is not among the firmware files on the stick, so
  the graphics chip's engines were declared "wedged". The screen does not
  need them.
- No network: `wifi.txt` was left empty and no cable was plugged in.
- **The logs on Windows.** The tester could not find them: `AMITHLON` is
  the EFI system partition, to which Windows gives no drive letter. It
  showed only `AMIGAXCHG`. Section 14 had said the opposite; `diskpart`
  (`select disk N`, `select partition 1`, `assign letter=Z`) and a copy
  from an administrator's command prompt got them out.

**The same tester's Intel NUC 11** (`NUC11TNHi5`, Core i5-1135G7, 16 GB),
one start of 70 s with the image of 2026-10-19:
- The screen: a 3440x1440 monitor on DisplayPort, `i915, DisplayPort, 40
  video modes`; the Workbench at 3440x1440 in 16 and 32 bits.
- The network by cable: `igc` (Intel 2.5 GbE), DHCP after 15 ms.
- The power button, as ACPI's (`LNXPWRBN:00, PNP0C0C:00`; no Intel HID
  device on this machine): off in good order.
- A USB mouse (MOSART) moved and clicked; no keyboard key was counted in
  that start.
- **No sound.** The HD Audio controller (`8086:a0c8`) gave up: `No i915
  binding for Intel HDMI/DP codec`, then `Cannot probe codecs, giving
  up`, and `soundinit: no sound card`. The stick's command line has
  `snd_hda_core.gpu_bind=0`, so the HDMI codec cannot wait for the
  graphics driver, and on this machine, where it is the only codec, the
  whole card failed with it. **Changed 2026-10-19:** once i915 has the
  screen, `/coreinit` switches the binding on, gives such a controller to
  its driver again and runs `/soundinit` once more
  (`sound_after_graphics()` in `userspace/core_init.c`). The sound then
  goes to the monitor, if it has speakers or a headphone socket. *Not yet
  tried on the NUC; QEMU has no Intel graphics, so no test runs this
  path: the tests show only that machines whose sound worked before are
  left as they were.* **2026-10-26, on the NUC with the image of
  2026-10-25: still no sound, and no `coreinit` line about the
  controller.** The function never got past its first test: it took an
  existing `/dev/dsp0` to mean that `/soundinit` had chosen a card, and
  the initramfs has that node from the start, card or no card. So this
  path had never run. The same test kept `sound_after_nouveau()` from
  choosing a card on a machine that had none before. **Fixed 2026-10-27:**
  both now ask whether the OSS emulation is loaded
  (`/sys/module/snd_pcm_oss`), which `/soundinit` does only once it has
  chosen a card. *Still not tried on the NUC.*

## 20. A tester's desktop: ASRock Z590 Pro4, 2026-10-19

*Four starts with the image of 2026-10-19, logs in
`evidence/real-hardware/stick-2026-10-19-javier-asrock-z590/`, and the
tester's own report.*

The machine: ASRock Z590 Pro4, Core i9-11900, 48 GB, an Nvidia RTX 3060
Ti (`10de:2484`) with the monitor on HDMI, Realtek RTL8125B (2.5 GbE),
Realtek ALC897, a Logitech USB receiver and a "2.4G Mouse".

- **Every start reached the Workbench**, and the power button switched
  off in good order each time. The longest start ran 8.5 minutes.
- **The screen**: `simpledrm`, since this image had no driver for Nvidia's
  chips: 1920x1080 in three starts and 1024x768 in one, in which the
  tester saw the firmware's own screen in 1024x768 as well. With
  `simpledrm` the screen keeps whatever the firmware chose.
- **The network by cable**: `r8169`, link at 1 Gbps, DHCP every time
  (192.168.1.10, after 5 to 9 s). The driver asked for
  `rtl_nic/rtl8125b-2.fw`, which the stick did not have, and went on
  without it. **Changed 2026-10-20:** the stick has the firmware of the
  network drivers built into the kernel (`r8169`, `r8152`, `tg3`: 40
  files, 70 KB; `WIRED_FIRMWARE` in `mkinitramfs.py`).
- **Sound**: `soundinit` chose the ALC897's analogue output; headphones in
  the 3.5 mm socket played. The monitor's own speakers did not, because
  the sound to the monitor goes through the Nvidia card's HDMI, and only
  the card's driver can switch that on: all four HDMI outputs of the
  card's sound part said `nothing connected`. See section 21.
- **The AVI player froze** in one start: its window could not be closed,
  while the rest of AmigaOS went on. The owner has seen the same on
  another machine, and further copies of the player worked or hung at
  random. Nothing in the logs: no line from the emulator, and it never
  took more than 14 % of a processor, where a hang of the emulator
  itself takes a whole one. Taken to be the player's own fault.
- **The log file**: in one start a kernel message stood in the middle of
  a line of `soundinit` (`Front Playback Vol[0.000] Command line: ...`).
  The log writer wrote the programs' output in whatever pieces it came
  in. **Changed 2026-10-20:** it writes their lines whole
  (`log_writer()` in `userspace/diskinit.c`); test `boot` on hw checks
  for a cut line.
- The tester had made a third partition on the stick between starts
  (`sdd3`); it did no harm, and nothing gave it to the Amiga.

## 21. The Nvidia graphics driver

*Since 2026-10-20. Not run on any real machine yet. QEMU has no Nvidia
chip, and the host that built it has none. In QEMU only this ran: forced
with `amithlon.display=nouveau`, the driver and its seven helpers load
without harm and the system goes on as before (test `boot` on both
machines: "nouveau loaded (8 modules, 110 ms), but there is no NVIDIA
graphics chip for it"); without the option nothing is loaded. On pc
`boot`, `display`, `native`, `keys`, `picture` and `log` passed, on hw
`boot`, `keys`, `native`, `picture` and `log`, all with the kernel
rebuilt by clang 23. A stick with all its firmware (443 MiB, 932 files,
130 MB) started on hw to the Workbench, with "379 firmware files of the
medium under a second name" in its log; that the kernel then finds a
file by such a link was not tried, as no card in QEMU asks for one.*

**Why.** As for AMD and Intel (sections 16 and 17): with `simpledrm` an
Nvidia card keeps the mode its firmware chose (1024x768 on a 1920x1080
monitor, section 20), and the HDMI sound of the card cannot work, since
only the card's driver sets it up. Many machines have an Nvidia card.

**What was done.**
- The kernel has `nouveau`, the free driver for Nvidia's chips, as a
  module (`kernel-build/amithlon.config`). `/coreinit` loads it, with its
  seven helpers in the order `mkinitramfs.py` writes into `/gpu/nouveau`,
  when the Nvidia chip is the one the firmware's picture is on, just as
  `amdgpu` and `i915` (`userspace/core_init.c`). On a laptop with Intel
  graphics on the panel and an Nvidia chip beside it (the Dell M4600,
  the ASUS TUF Dash F15) the Intel chip has the picture, and `nouveau` is
  not loaded. `amithlon.display=nouveau` forces it, `=firmware` and the
  menu entry "without the graphics card's own driver" leave it out, and
  `nouveau.NAME=VALUE` on the command line is passed on to it.
- **Firmware.** From the RTX 20 series (Turing) on, the driver starts the
  chip's own processor (GSP) with Nvidia's firmware for it. The RTX 40
  and 50 series cannot show a picture without it; the RTX 20 and 30
  series can, by the driver's older way, but take the firmware when it is
  there. The older chips need only small files, for drawing. The firmware
  comes in two versions, 570.144 and 535.113.01, and the driver takes
  570.144 first (`drivers/gpu/drm/nouveau/nvkm/subdev/gsp/`), the only
  one the RTX 50 series knows; so the stick has that version only: 208
  files, 68 MB, of which 52 MB is one file for every chip from GA102 on
  and 14 MB one for Turing. Like `amdgpu`, `nouveau` removes the
  firmware's picture before it reads its files, so `/coreinit` loads it
  only if `amithlon/firmware/nvidia/` is on the stick.
  `mkusb.py --nvidia-firmware none` leaves it out.
- **One file, many names.** Linux's firmware collection has links: the
  52 MB file is the same under twelve chips' names, and FAT has no links,
  so it would have been on the stick twelve times; `amdgpu/` had 8 MB of
  the same kind. Now `mkusb.py` puts each file on once and writes the
  other names into `amithlon/firmware/links.txt` (379 of them), and
  `/init` makes each a link in `/lib/firmware` to the file on the stick
  (`firmware_links()` in `userspace/diskinit.c`). The kernel looks there
  after `firmware_class.path` (`fw_path` in
  `drivers/base/firmware_loader/main.c`). The log says
  `init: N firmware files of the medium under a second name`.

**What to look for in the log**: the lines `coreinit: NVIDIA graphics
chip ...: loading its driver, nouveau` and `coreinit: nouveau has the
screen`, the kernel's lines with `nouveau`, among them `RM version:
570.144` on an RTX 20 or newer, and `display:` with the monitor's
resolution.

**Sound over the card's HDMI** (2026-10-20, not yet run on a real card).
Without `nouveau` the card's HDMI/DP outputs say "nothing connected"
(the tester's log, section 20): only the graphics driver tells the codec of
the monitor and switches sound on in the signal. `/soundinit` chooses
before `/coreinit` loads `nouveau`, so once `nouveau` has the screen
`/coreinit` waits up to 2 s for a monitor that takes sound to show in
`/proc/asound/cardN/eld#*`, then unloads the OSS emulation and starts
`/soundinit late`, which chooses again (`sound_after_nouveau()`). An
analog output with something in a socket still comes first (score 40
against 25); `amithlon.sound=hdmi` puts the monitor first. With
`amithlon.sound` naming a card or another kind nothing is chosen again.
In the log:

    coreinit: nouveau has the screen and a monitor on its HDMI/DP takes sound (sound card 1, after 120 ms): choosing a sound card once more
    soundinit: once more, now that the graphics driver is there
    soundinit: card 1: HDMI/DP,pcm=3 Jack: connected

or `no monitor on its HDMI/DP that takes sound ... the sound card chosen
stays`. On the tester's machine the rear "Line Out Jack" said "connected" in
all four starts; if nothing is plugged in there, the board reports it
wrongly and the analog output keeps winning until `amithlon.sound=hdmi`.

**Not done:** more than one monitor.

## 22. The same tester again: the ASUS TUF and a ThinkPad X270, 2026-10-20

*Four starts with the image of 2026-10-20 (nouveau, firmware links, whole
log lines), two on each machine. The logs are not in the repository: they
carry the serial numbers of the tester's disks.*

- **The firmware links work.** Every start made its 379 links
  (`init: 379 firmware files of the medium under a second name`), and the
  kernel loaded a file through one: `iwlwifi-8265-36.ucode`, which in
  linux-firmware is a link to `intel/iwlwifi/iwlwifi-8265-36.ucode`
  (`loaded firmware version 36.c8e8e144.0 8265-36.ucode`). The first
  time this was seen working.
- **ASUS TUF Dash F15**, as in section 19: the screen at 1920x1080 by
  `i915` (the Nvidia chip beside it is left alone, as it should be:
  `not the one the firmware's picture is on`), sound through the C-Media
  USB chip, the touchpad, a USB mouse. Still no `i915/adlp_guc_70.bin`,
  so the chip's engines are "wedged"; the screen does not need them.
- **Lenovo ThinkPad X270** (20HMS14300, Core i5-7200U, 8 GB, 1366x768
  panel), a new machine:
  - The screen: `1366x768 (i915, eDP)`; the brightness keys work
    (`hotkeys: brightness up (Video Bus): "intel_backlight"`).
  - Sound: the Realtek ALC298, the speakers (`Speaker Phantom Jack`).
  - Keyboard and the Synaptics touchpad (PS/2).
  - The power button (`LNXPWRBN:00`): off in good order.
  - **Wi-Fi**, the third card to join a network: Intel Wireless 8265
    (`8086:24fd`, `iwlwifi`). The wired port had no cable, so after 5 s
    the wireless card became the Amiga's; WPA2 on 5 GHz in 3 s and DHCP
    at once.
  - `eth1` is the machine's LTE modem (Fibocom L831-EAU, USB, `cdc_ncm`,
    with the made-up address 00:00:11:12:13:14). `netinit` mentions it as
    a second network card; harmless, but it is no card for a cable.
- **The log file**: three lines of `/session` ran into the next one
  (`logwriter/163 0.0% (23)session: after 30 seconds: ...`), as one had
  in an earlier log of a MacBook Air. Those lines are 259 characters long;
  `print()` cut its messages at 255 and so took the line end off.
  **Changed 2026-10-20:** 511 characters, and a message cut still ends its
  line (`userspace/sys.h`); test `boot` on hw checks for a program's
  message in the middle of a line.

## 23. The same tester: an industrial board and an Atom Mini-ITX, 2026-10-22

*Three starts with the image of 2026-10-20, all ended with the power
button in good order. The logs are not in the repository: they carry the
serial numbers of the tester's disks. A third machine, a video
surveillance computer, did not start at all and left no log; nothing is
known of it.*

- **An industrial board** (no maker or model in its firmware, BIOS of
  2021; Celeron N2930, Bay Trail, 8 GB, two SATA disks, two Realtek
  network ports): **works.**
  - The screen: `1280x800 (i915, VGA)`, through the VGA socket; the
    Amiga switched among 1280x800 and 1024x768 in 8 and 16 bits.
  - Sound: the Realtek ALC662. Wired network: `r8169`, DHCP for the
    Amiga at once; the second port is mentioned and left alone.
  - A Logitech keyboard receiver and a 2.4 GHz mouse, through USB.
  - A second start of a minute and a half had the mouse and the volume
    keys, but not one ordinary key from the keyboard reached Linux
    (`Logitech USB Receiver (USB): 0 key events`); the same receiver
    gave 70 in the start before. Most likely the keyboard itself (asleep
    or not paired); nothing in the log points at the stick.
- **A Mini-ITX board** (PD14TI, BIOS of 2013; Atom D2550, Cedarview,
  4 GB): **works**, and showed one thing to change.
  - The graphics chip, `8086:0be2`, is a GMA 3600: a PowerVR design that
    `i915` does not know. coreinit loaded `i915` for it all the same, as
    for every Intel chip, waited the full 15 s for a screen
    (`i915 has shown no screen for 0000:00:02.0 15022 ms after it was
    loaded`) and then used the firmware's picture: 1280x1024, one mode,
    every Amiga screen enlarged to it. The 14 lines
    `Unhappy about ioctl: Invalid argument` are the emulator trying
    24-bit modes on that picture, which has none; harmless.
    **Changed 2026-10-22:** the kernel builds Linux's driver for these
    chips, `gma500_gfx` (GMA 500, 600 and 3600, the Atoms of 2008 to
    2012; 0.4 MB, no firmware), and coreinit loads it instead of `i915`
    for exactly the chips in its table (`gpus[]` in
    `userspace/core_init.c`). The image grows by 92 KB; the kernel itself
    is unchanged. Test `boot` passes on both machines, and on hw with
    `amithlon.display=gma500` ("gma500 loaded (1 modules, 3 ms), but
    there is no Intel graphics chip for it"). Not yet seen on the board
    itself.
  - Sound: the Realtek ALC662. Wired network: `e1000e`, but no link
    (`eth0 has no link after 60 s (no cable?)`).
  - Keyboard and mouse through USB, as on the industrial board.
  - The PC's clock chip says 2010-01-01: its battery is flat or the time
    was never set, and the Amiga takes the date from it.
  - No processor frequency driver and no idle driver: the D2550 has
    neither in Linux. The processor was 60 to 90% idle all the same.

## 24. The same tester: the ASUS TUF, the NUC and both Atoms, 2026-10-26

*Five starts with an image of 2026-10-25 or 26: it has power management
(section "Power management on or off" above; the line
`session: power management on` is in every log), and not the NUC's sound
fix of 2026-10-27 below. The log has no version of its own; that is
read from those two. Every start ended with the power button in good
order. The logs are not in the repository. The tester reported "audio
problems" without saying on which machine.*

- **No crash.** The supervisor's line for a task that dies of a fault
  (section 3.11 of ARCHITECTURE) never appears. On each machine the
  emulator started over once or more without dying of a signal: a new
  `Starting standalone UAE-JIT` after its configuration was read again.
  On the ASUS and the D2550 it came after a run of screen mode changes
  (1920x1080, 640x480, 1280x800, 1024x768, in 8, 16 and 32 bits): most
  likely a setting saved that restarts the emulator. Not asked yet.
- **ASUS TUF Dash F15**, two starts (3 and 6.5 minutes): as on
  2026-10-24. Sound to the "C-Media" USB device (card 2); the chipset's
  HD Audio still says `no codecs found!`, so whatever is wired to it
  plays nothing. Package 9.3 W, battery 31 to 37 W, as before power
  management; the NVIDIA chip, with no driver, is not among the devices
  put to sleep.
- **Intel NUC 11**, 3.3 minutes, a 3440x1440 monitor on DisplayPort:
  **still no sound**, and no `coreinit` line about the HD Audio
  controller. See section 19: `sound_after_graphics()` never ran. Fixed
  2026-10-27, not yet tried.
- **Atom D2550 (PD14TI)**, 2 minutes: **`gma500` has the screen** ("gma500
  has the screen, card0, 562 ms"), 1280x800 on VGA with 13 modes, where
  2026-10-22 had only the firmware's picture. Sound on the ALC662,
  keyboard and mouse through USB.
- **Celeron N2930 (the industrial board)**, 4 minutes: `i915`, 1280x800
  on VGA; sound on the ALC662; the package drew 0.7 to 0.85 W.

## 25. The same tester: X270, ASUS TUF, ThinkPad L470 and both Atoms, 2026-10-27 to 29

*Seven starts with the tester image of 2026-10-27 (no version line yet in
its log). The logs are not in the repository. With the tester's notes.*

- **ThinkPad X270** (`20K5S2CG00`): i915 at 1366x768, sound, Wi-Fi joined
  in 3 s and DHCP. The log stops in the middle: the stick was pulled out
  just before the power button was pressed, the tester says.
- **ASUS TUF Dash F15**, two starts of 11 and 5 minutes: as before; Wi-Fi
  joined, sound to the C-Media USB device. The second ended with a
  restart that AmigaOS asked for.
- **ThinkPad L470** (`20J5S0Q300`), new: i915 (`8086:5916`) at 1366x768,
  sound on the HD Audio, Wi-Fi joined in 3 s, keyboard from the start;
  the package drew 2 W. Off with the power button in good order.
- **Celeron N2930 (Bay Trail)**: i915 at 1024x768 on VGA, 5 modes (a
  different monitor from 2026-10-26); the Workbench came up in 16
  colours, which is AmigaOS's own setting on the disk, and the tester set
  1024x768 with ScreenMode.
- **Atom D2550 (PD14TI): did not start the Amiga, twice.** The kernel says
  `Initramfs unpacking failed: no cpio magic`: the start image came
  damaged into memory, and what came after the damage was not unpacked:
  `gma500` (`this image has no gma500`) and the emulator itself
  (`supervisor: the emulator exited with status 127`). The same stick
  started the X270, the ASUS, the L470 and the N2930 in the same days, so
  the file on it is sound. The image was loaded to the same addresses as
  on 2026-10-26 (`RAMDISK: [mem 0xc71eb000-0xc837ffff]`), when the image
  of then started on this board. What changes it, the firmware's reading
  of the stick (EFI 2.0 of 2013) or the memory, is not known. Since
  2026-10-30 `/init` says so in the log in capitals when `/linuxrc` is
  missing, instead of leaving only the exit status 127.
- **F12 stayed held after F12-R**, on the laptops and on desktops with USB
  keyboards: fixed, [RESETS](RESETS.md#the-emulators-own-keys).
